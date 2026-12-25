#include "https.h"

#include <errno.h>
#include <network.h>
#include <ogc/lwp_watchdog.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <zlib.h>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#include "cacert_pem.h"
#include "http_cache.h"
#include "util/utc.h"

#define USER_AGENT "Wiiather/" WIIATHER_VERSION " (https://github.com/WolffTech/Wiiather; nick@wolff.tech)"
#define IO_TIMEOUT_MS 15000
#define CONNECT_POLL_US 10000
#define MAX_RESPONSE (4 * 1024 * 1024)
#define MAX_REDIRECTS 3
#define DNS_CACHE_SIZE 8
#define DNS_CACHE_TTL_SECS 300
#define TLS_SESSION_SLOTS 8

typedef struct {
	char host[128];
	uint8_t ip[4];
	uint64_t expires;
	bool valid;
} DnsEntry;

typedef struct {
	char host[128];
	unsigned short port;
	uint64_t used_at;
	bool active;
	mbedtls_ssl_session session;
} TlsSessionSlot;

static mbedtls_entropy_context entropy;
static mbedtls_ctr_drbg_context drbg;
static mbedtls_x509_crt ca_chain;
static mbedtls_ssl_config ssl_conf_verified;
static mbedtls_ssl_config ssl_conf_unverified;
static bool configs_initialized;
static DnsEntry dns_cache[DNS_CACHE_SIZE];
static TlsSessionSlot tls_sessions[TLS_SESSION_SLOTS];
static bool initialized;
static bool trust_failed;
static time_t last_date, last_date_rtc;

static void set_err(char *err, size_t err_len, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(err, err_len, fmt, ap);
	va_end(ap);
}

static void set_tls_err(char *err, size_t err_len, const char *what, int ret)
{
	char buf[96];
	mbedtls_strerror(ret, buf, sizeof buf);
	set_err(err, err_len, "%s: %s (-0x%04x)", what, buf, (unsigned)-ret);
}

static void tls_sessions_clear(void)
{
	for (size_t i = 0; i < TLS_SESSION_SLOTS; i++) {
		if (tls_sessions[i].active) {
			mbedtls_ssl_session_free(&tls_sessions[i].session);
			tls_sessions[i].active = false;
		}
	}
}

static TlsSessionSlot *tls_session_find(const char *host, unsigned short port)
{
	for (size_t i = 0; i < TLS_SESSION_SLOTS; i++) {
		if (tls_sessions[i].active && tls_sessions[i].port == port &&
		    strcasecmp(tls_sessions[i].host, host) == 0)
			return &tls_sessions[i];
	}
	return NULL;
}

static void tls_session_evict(const char *host, unsigned short port)
{
	TlsSessionSlot *slot = tls_session_find(host, port);
	if (!slot)
		return;
	mbedtls_ssl_session_free(&slot->session);
	slot->active = false;
}

static void tls_session_save(const char *host, unsigned short port, const mbedtls_ssl_context *ssl)
{
	mbedtls_ssl_session fresh;
	mbedtls_ssl_session_init(&fresh);
	if (mbedtls_ssl_get_session(ssl, &fresh) != 0) {
		mbedtls_ssl_session_free(&fresh);
		return;
	}

	TlsSessionSlot *slot = tls_session_find(host, port);
	if (!slot) {
		slot = &tls_sessions[0];
		for (size_t i = 0; i < TLS_SESSION_SLOTS; i++) {
			if (!tls_sessions[i].active) {
				slot = &tls_sessions[i];
				break;
			}
			if (tls_sessions[i].used_at < slot->used_at)
				slot = &tls_sessions[i];
		}
	}
	if (slot->active)
		mbedtls_ssl_session_free(&slot->session);
	snprintf(slot->host, sizeof slot->host, "%s", host);
	slot->port = port;
	slot->used_at = ticks_to_millisecs(gettime());
	slot->session = fresh;
	slot->active = true;
}

static bool init_ssl_config(mbedtls_ssl_config *conf, bool verify, char *err, size_t err_len)
{
	mbedtls_ssl_config_init(conf);
	int ret = mbedtls_ssl_config_defaults(conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
		MBEDTLS_SSL_PRESET_DEFAULT);
	if (ret != 0) {
		mbedtls_ssl_config_free(conf);
		set_tls_err(err, err_len, "TLS config", ret);
		return false;
	}
	mbedtls_ssl_conf_authmode(conf, verify ? MBEDTLS_SSL_VERIFY_REQUIRED : MBEDTLS_SSL_VERIFY_NONE);
	mbedtls_ssl_conf_ca_chain(conf, &ca_chain, NULL);
	mbedtls_ssl_conf_rng(conf, mbedtls_ctr_drbg_random, &drbg);
	mbedtls_ssl_conf_read_timeout(conf, IO_TIMEOUT_MS);
#if defined(MBEDTLS_SSL_SESSION_TICKETS) && defined(MBEDTLS_SSL_CLI_C)
	mbedtls_ssl_conf_session_tickets(conf, MBEDTLS_SSL_SESSION_TICKETS_ENABLED);
#if defined(MBEDTLS_SSL_PROTO_TLS1_3)
	mbedtls_ssl_conf_tls13_enable_signal_new_session_tickets(
		conf, MBEDTLS_SSL_TLS1_3_SIGNAL_NEW_SESSION_TICKETS_ENABLED);
#endif
#endif
	return true;
}

bool https_init(char *err, size_t err_len)
{
	if (initialized)
		return true;

	psa_status_t status = psa_crypto_init();
	if (status != PSA_SUCCESS) {
		set_err(err, err_len, "psa_crypto_init failed (%d)", (int)status);
		return false;
	}

	mbedtls_entropy_init(&entropy);
	mbedtls_ctr_drbg_init(&drbg);
	static const char pers[] = "wiiather";
	int ret = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
		(const unsigned char *)pers, sizeof pers - 1);
	if (ret != 0) {
		set_tls_err(err, err_len, "DRBG seed", ret);
		return false;
	}

	mbedtls_x509_crt_init(&ca_chain);
	if (!configs_initialized) {
		if (!init_ssl_config(&ssl_conf_verified, true, err, err_len))
			return false;
		if (!init_ssl_config(&ssl_conf_unverified, false, err, err_len)) {
			mbedtls_ssl_config_free(&ssl_conf_verified);
			return false;
		}
		configs_initialized = true;
	}
	if (!https_set_ca(cacert_pem, cacert_pem_size, err, err_len))
		return false;
	initialized = true;
	return true;
}

bool https_set_ca(const void *pem, size_t len, char *err, size_t err_len)
{
	// mbedTLS needs the PEM NUL-terminated, and bin2o data is not.
	char *copy = malloc(len + 1);
	if (!copy) {
		set_err(err, err_len, "out of memory loading CA bundle");
		return false;
	}
	memcpy(copy, pem, len);
	copy[len] = '\0';
	mbedtls_x509_crt chain;
	mbedtls_x509_crt_init(&chain);
	int ret = mbedtls_x509_crt_parse(&chain, (const unsigned char *)copy, len + 1);
	free(copy);
	// A positive return means some certificates were skipped, which is fine.
	if (ret < 0 || chain.version == 0) {
		mbedtls_x509_crt_free(&chain);
		set_tls_err(err, err_len, "CA bundle", ret < 0 ? ret : MBEDTLS_ERR_X509_INVALID_FORMAT);
		return false;
	}
	mbedtls_x509_crt_free(&ca_chain);
	ca_chain = chain;
	if (configs_initialized) {
		mbedtls_ssl_conf_ca_chain(&ssl_conf_verified, &ca_chain, NULL);
		mbedtls_ssl_conf_ca_chain(&ssl_conf_unverified, &ca_chain, NULL);
	}
	tls_sessions_clear();
	return true;
}

bool https_take_trust_failure(void)
{
	bool failed = trust_failed;
	trust_failed = false;
	return failed;
}

typedef struct {
	char host[128];
	char path[512];
	unsigned short port;
} Url;

static bool parse_url(const char *url, Url *out)
{
	static const char scheme[] = "https://";
	if (strncasecmp(url, scheme, sizeof scheme - 1) != 0)
		return false;
	const char *host = url + sizeof scheme - 1;
	size_t host_len = strcspn(host, ":/?");
	if (host_len == 0 || host_len >= sizeof out->host)
		return false;
	memcpy(out->host, host, host_len);
	out->host[host_len] = '\0';

	const char *rest = host + host_len;
	out->port = 443;
	if (*rest == ':') {
		out->port = (unsigned short)strtoul(rest + 1, (char **)&rest, 10);
	}
	if (*rest == '\0')
		rest = "/";
	if (*rest == '?') {
		if (snprintf(out->path, sizeof out->path, "/%s", rest) >= (int)sizeof out->path)
			return false;
	} else if (snprintf(out->path, sizeof out->path, "%s", rest) >= (int)sizeof out->path) {
		return false;
	}
	return true;
}

static int bio_send(void *ctx, const unsigned char *buf, size_t len)
{
	s32 sock = *(s32 *)ctx;
	s32 ret = net_send(sock, buf, (s32)len, 0);
	if (ret == -EAGAIN)
		return MBEDTLS_ERR_SSL_WANT_WRITE;
	if (ret < 0)
		return MBEDTLS_ERR_NET_SEND_FAILED;
	return ret;
}

static s32 poll_readable(s32 sock, uint32_t timeout_ms)
{
	struct pollsd pfd = { .socket = sock, .events = POLLIN };
	if (!timeout_ms)
		return net_poll(&pfd, 1, -1);
	u64 now = gettime();
	u64 deadline = now + millisecs_to_ticks(timeout_ms);
	s32 ready = 0;
	while (ready == 0 && now < deadline) {
		ready = net_poll(&pfd, 1, (s32)ticks_to_millisecs(deadline - now));
		now = gettime();
	}
	return ready;
}

static int bio_recv_timeout(void *ctx, unsigned char *buf, size_t len, uint32_t timeout_ms)
{
	s32 sock = *(s32 *)ctx;
	s32 ready = poll_readable(sock, timeout_ms);
	if (ready == 0)
		return MBEDTLS_ERR_SSL_TIMEOUT;
	if (ready < 0)
		return MBEDTLS_ERR_NET_RECV_FAILED;
	s32 ret = net_recv(sock, buf, (s32)len, 0);
	if (ret == -EAGAIN)
		return MBEDTLS_ERR_SSL_WANT_READ;
	if (ret < 0)
		return MBEDTLS_ERR_NET_RECV_FAILED;
	return ret;
}

static bool dns_cache_lookup(const char *host, uint64_t now, uint8_t ip[4])
{
	for (size_t i = 0; i < DNS_CACHE_SIZE; i++) {
		DnsEntry *e = &dns_cache[i];
		if (!e->valid || strcasecmp(e->host, host) != 0)
			continue;
		if (now >= e->expires) {
			e->valid = false;
			return false;
		}
		memcpy(ip, e->ip, 4);
		return true;
	}
	return false;
}

static void dns_cache_store(const char *host, uint64_t now, const uint8_t ip[4])
{
	DnsEntry *slot = NULL;
	for (size_t i = 0; i < DNS_CACHE_SIZE; i++) {
		DnsEntry *e = &dns_cache[i];
		if (e->valid && strcasecmp(e->host, host) == 0) {
			slot = e;
			break;
		}
		if (!slot)
			slot = e;
		else if (!e->valid || now >= e->expires) {
			if (slot->valid && now < slot->expires)
				slot = e;
		} else if (slot->valid && now < slot->expires && e->expires < slot->expires) {
			slot = e;
		}
	}
	snprintf(slot->host, sizeof slot->host, "%s", host);
	memcpy(slot->ip, ip, 4);
	slot->expires = now + DNS_CACHE_TTL_SECS;
	slot->valid = true;
}

static void dns_cache_evict(const char *host)
{
	for (size_t i = 0; i < DNS_CACHE_SIZE; i++) {
		if (dns_cache[i].valid && strcasecmp(dns_cache[i].host, host) == 0)
			dns_cache[i].valid = false;
	}
}

static s32 connect_with_timeout(s32 sock, struct sockaddr_in *addr, uint32_t timeout_ms)
{
	int nonblocking = 1;
	s32 ret = net_ioctl(sock, FIONBIO, &nonblocking);
	if (ret < 0)
		return ret;
	u64 deadline = gettime() + millisecs_to_ticks(timeout_ms);
	while ((ret = net_connect(sock, (struct sockaddr *)addr, sizeof *addr)) == -EINPROGRESS || ret == -EALREADY) {
		if (gettime() >= deadline)
			return -ETIMEDOUT;
		usleep(CONNECT_POLL_US);
	}
	if (ret < 0 && ret != -EISCONN)
		return ret;
	nonblocking = 0;
	return net_ioctl(sock, FIONBIO, &nonblocking);
}

static s32 tcp_connect_ip(const uint8_t ip[4], unsigned short port, const char *host, char *err, size_t err_len)
{
	s32 sock = net_socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
	if (sock < 0) {
		set_err(err, err_len, "socket() failed (%d)", sock);
		return -1;
	}
	struct sockaddr_in addr = { 0 };
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	memcpy(&addr.sin_addr, ip, 4);
	s32 ret = connect_with_timeout(sock, &addr, IO_TIMEOUT_MS);
	if (ret < 0) {
		net_close(sock);
		set_err(err, err_len, "connect to %s failed (%d)", host, ret);
		return -1;
	}
	return sock;
}

static s32 tcp_connect(const Url *url, char *err, size_t err_len)
{
	uint8_t cached_ip[4];
	bool from_cache = dns_cache_lookup(url->host, ticks_to_secs(gettime()), cached_ip);
	if (from_cache) {
		s32 sock = tcp_connect_ip(cached_ip, url->port, url->host, err, err_len);
		if (sock >= 0)
			return sock;
		dns_cache_evict(url->host);
	}

	struct hostent *he = net_gethostbyname(url->host);
	if (!he || he->h_length != 4 || !he->h_addr_list[0]) {
		set_err(err, err_len, "DNS lookup failed for %s", url->host);
		return -1;
	}
	uint8_t ip[4];
	memcpy(ip, he->h_addr_list[0], 4);
	if (from_cache && memcmp(ip, cached_ip, 4) == 0)
		return -1;
	s32 sock = tcp_connect_ip(ip, url->port, url->host, err, err_len);
	if (sock >= 0)
		dns_cache_store(url->host, ticks_to_secs(gettime()), ip);
	return sock;
}

// Growable buffer for the raw response.
typedef struct {
	char *data;
	size_t len, cap;
} Buffer;

static bool buffer_reserve(Buffer *b, size_t extra)
{
	if (b->len + extra + 1 <= b->cap)
		return true;
	size_t cap = b->cap ? b->cap : 16384;
	while (cap < b->len + extra + 1)
		cap *= 2;
	char *data = realloc(b->data, cap);
	if (!data)
		return false;
	b->data = data;
	b->cap = cap;
	return true;
}

typedef enum { EXCHANGE_OK, EXCHANGE_ERROR, CONNECTION_FAILED } ExchangeResult;

static ExchangeResult tls_exchange(const Url *url, const char *accept, bool verify, HttpProvider *provider, Buffer *raw,
	char *err, size_t err_len)
{
	s32 sock = tcp_connect(url, err, err_len);
	if (sock < 0)
		return CONNECTION_FAILED;

	mbedtls_ssl_context ssl;
	mbedtls_ssl_init(&ssl);
	const mbedtls_ssl_config *conf = verify ? &ssl_conf_verified : &ssl_conf_unverified;
	ExchangeResult result = EXCHANGE_ERROR;
	int ret;

	if ((ret = mbedtls_ssl_setup(&ssl, conf)) != 0 || (ret = mbedtls_ssl_set_hostname(&ssl, url->host)) != 0) {
		set_tls_err(err, err_len, "TLS setup", ret);
		goto done;
	}
	bool used_cached_session = false;
	if (verify) {
		TlsSessionSlot *cached = tls_session_find(url->host, url->port);
		if (cached) {
			cached->used_at = ticks_to_millisecs(gettime());
			used_cached_session = mbedtls_ssl_set_session(&ssl, &cached->session) == 0;
		}
	}
	mbedtls_ssl_set_bio(&ssl, &sock, bio_send, NULL, bio_recv_timeout);

	bool saved_ticket = false;
	while ((ret = mbedtls_ssl_handshake(&ssl)) != 0) {
		if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE)
			continue;
		if (ret == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) {
			if (verify) {
				tls_session_save(url->host, url->port, &ssl);
				saved_ticket = true;
			}
			continue;
		}
		if (used_cached_session)
			tls_session_evict(url->host, url->port);
		uint32_t flags = verify ? mbedtls_ssl_get_verify_result(&ssl) : 0;
		if (flags == UINT32_MAX)
			flags = 0;
		if (flags & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE)) {
			set_err(err, err_len, "%s certificate date invalid. Check the Wii clock.", url->host);
		} else if (flags & MBEDTLS_X509_BADCERT_NOT_TRUSTED) {
			trust_failed = true;
			set_err(err, err_len, "Can't verify %s. Wiiather may need updating.", url->host);
		} else {
			result = CONNECTION_FAILED;
			set_tls_err(err, err_len, "TLS handshake", ret);
		}
		goto done;
	}

	char request[1024];
	int req_len = snprintf(request, sizeof request,
		"GET %s HTTP/1.1\r\n"
		"Host: %s\r\n"
		"User-Agent: " USER_AGENT "\r\n"
		"Accept: %s\r\n"
		"Accept-Encoding: gzip\r\n"
		"Connection: close\r\n\r\n",
		url->path, url->host, accept);
	if (req_len >= (int)sizeof request) {
		set_err(err, err_len, "request too long");
		goto done;
	}
	unsigned wait_ms = http_provider_pace_delay(provider, ticks_to_millisecs(gettime()));
	if (wait_ms > 0)
		usleep(wait_ms * 1000);
	http_provider_note_request(provider, ticks_to_millisecs(gettime()));
	for (int sent = 0; sent < req_len;) {
		ret = mbedtls_ssl_write(&ssl, (const unsigned char *)request + sent, req_len - sent);
		if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE)
			continue;
		if (ret < 0) {
			result = CONNECTION_FAILED;
			set_tls_err(err, err_len, "TLS write", ret);
			goto done;
		}
		sent += ret;
	}

	for (;;) {
		if (!buffer_reserve(raw, 16384)) {
			set_err(err, err_len, "out of memory");
			goto done;
		}
		ret = mbedtls_ssl_read(&ssl, (unsigned char *)raw->data + raw->len, raw->cap - raw->len - 1);
		if (ret > 0) {
			raw->len += ret;
			if (raw->len > MAX_RESPONSE) {
				set_err(err, err_len, "response too large");
				goto done;
			}
			continue;
		}
		if (ret == 0 || ret == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY)
			break;
		if (ret == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) {
			if (verify) {
				tls_session_save(url->host, url->port, &ssl);
				saved_ticket = true;
			}
			continue;
		}
		if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE)
			continue;
		result = CONNECTION_FAILED;
		set_tls_err(err, err_len, "TLS read", ret);
		goto done;
	}
	if (verify && !saved_ticket)
		tls_session_save(url->host, url->port, &ssl);
	raw->data[raw->len] = '\0';
	mbedtls_ssl_close_notify(&ssl);
	result = EXCHANGE_OK;

done:
	mbedtls_ssl_free(&ssl);
	net_close(sock);
	return result;
}

// Finds a header value in the header block. Returns its length, or -1.
static int find_header(const char *headers, const char *name, const char **value)
{
	size_t name_len = strlen(name);
	for (const char *line = strstr(headers, "\r\n"); line && line[2] != '\r'; line = strstr(line + 2, "\r\n")) {
		const char *h = line + 2;
		if (strncasecmp(h, name, name_len) == 0 && h[name_len] == ':') {
			const char *v = h + name_len + 1;
			while (*v == ' ' || *v == '\t')
				v++;
			*value = v;
			return (int)strcspn(v, "\r");
		}
	}
	return -1;
}

// Decodes a chunked body in place. Returns the decoded length, or -1.
static long dechunk(char *body, size_t len)
{
	char *src = body, *dst = body, *end = body + len;
	for (;;) {
		char *line_end;
		unsigned long size = strtoul(src, &line_end, 16);
		line_end = strstr(line_end, "\r\n");
		if (!line_end || line_end + 2 > end)
			return -1;
		src = line_end + 2;
		if (size == 0)
			break;
		if (src + size > end)
			return -1;
		memmove(dst, src, size);
		dst += size;
		src += size + 2; // skip trailing CRLF
		if (src > end)
			return -1;
	}
	*dst = '\0';
	return dst - body;
}

typedef enum { GUNZIP_OK, GUNZIP_ERROR, GUNZIP_TOO_LARGE, GUNZIP_OOM } GunzipResult;

static GunzipResult gunzip(const char *src, size_t src_len, size_t max_len, char **out, size_t *out_len)
{
	if (src_len == 0)
		return GUNZIP_ERROR;
	z_stream zs = { 0 };
	zs.next_in = (Bytef *)src;
	zs.avail_in = (uInt)src_len;
	if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK)
		return GUNZIP_ERROR;

	size_t cap = src_len * 2;
	if (cap < 4096)
		cap = 4096;
	if (cap > max_len + 2)
		cap = max_len + 2;
	char *buf = malloc(cap);
	if (!buf) {
		inflateEnd(&zs);
		return GUNZIP_OOM;
	}

	size_t len = 0;
	GunzipResult status = GUNZIP_ERROR;
	for (;;) {
		if (len >= cap - 1) {
			if (len > max_len) {
				status = GUNZIP_TOO_LARGE;
				break;
			}
			size_t next_cap = cap < (max_len + 2) / 2 ? cap * 2 : max_len + 2;
			if (next_cap <= cap) {
				status = GUNZIP_TOO_LARGE;
				break;
			}
			char *grown = realloc(buf, next_cap);
			if (!grown) {
				status = GUNZIP_OOM;
				break;
			}
			buf = grown;
			cap = next_cap;
		}
		zs.next_out = (Bytef *)(buf + len);
		zs.avail_out = (uInt)(cap - 1 - len);
		int ret = inflate(&zs, Z_NO_FLUSH);
		len = (size_t)((char *)zs.next_out - buf);
		if (len > max_len) {
			status = GUNZIP_TOO_LARGE;
			break;
		}
		if (ret == Z_STREAM_END) {
			if (zs.avail_in == 0) {
				status = GUNZIP_OK;
				break;
			}
			if (inflateReset(&zs) != Z_OK)
				break;
			continue;
		}
		if (ret != Z_OK)
			break;
		if (zs.avail_in == 0 && zs.avail_out > 0)
			break;
	}

	inflateEnd(&zs);
	if (status != GUNZIP_OK) {
		free(buf);
		return status;
	}
	buf[len] = '\0';
	char *shrunk = realloc(buf, len + 1);
	*out = shrunk ? shrunk : buf;
	*out_len = len;
	return GUNZIP_OK;
}

static long parse_content_length(const char *value, int len)
{
	while (len > 0 && (value[len - 1] == ' ' || value[len - 1] == '\t'))
		len--;
	if (len <= 0)
		return -1;
	unsigned long n = 0;
	for (int i = 0; i < len; i++) {
		if (value[i] < '0' || value[i] > '9')
			return -1;
		if (n > (unsigned long)INT32_MAX / 10)
			return -1;
		n = n * 10 + (unsigned long)(value[i] - '0');
		if (n > (unsigned long)INT32_MAX)
			return -1;
	}
	return (long)n;
}

static bool is_gzip_encoding(const char *value, int len)
{
	while (len > 0 && (value[len - 1] == ' ' || value[len - 1] == '\t'))
		len--;
	return (len == 4 && strncasecmp(value, "gzip", 4) == 0) ||
	       (len == 6 && strncasecmp(value, "x-gzip", 6) == 0);
}

static ExchangeResult parse_response(Buffer *raw, HttpResponse *out, char **headers_out, size_t *wire_len_out,
	char *location, size_t location_len, char *err, size_t err_len)
{
	char *body = strstr(raw->data, "\r\n\r\n");
	if (!body || sscanf(raw->data, "HTTP/%*s %d", &out->status) != 1) {
		set_err(err, err_len, "malformed HTTP response");
		return CONNECTION_FAILED;
	}
	size_t header_len = (size_t)(body - raw->data) + 2;
	body[2] = '\0'; // terminate the header block after the last header's CRLF
	const char *headers = raw->data;
	body += 4;
	size_t body_len = raw->len - (size_t)(body - raw->data);

	const char *value;
	int value_len;
	location[0] = '\0';
	if ((value_len = find_header(headers, "Location", &value)) > 0 && (size_t)value_len < location_len) {
		memcpy(location, value, value_len);
		location[value_len] = '\0';
	}
	char date[40];
	if ((value_len = find_header(headers, "Date", &value)) > 0 && (size_t)value_len < sizeof date) {
		memcpy(date, value, value_len);
		date[value_len] = '\0';
		if (!utc_parse_http_date(date, &out->date))
			out->date = 0;
	}
	bool skip_body = out->status == 429 || (out->status >= 500 && out->status < 600) ||
			 (out->status >= 300 && out->status < 400 && location[0]);
	if (skip_body) {
		char *headers_copy = malloc(header_len + 1);
		if (!headers_copy) {
			set_err(err, err_len, "out of memory");
			return EXCHANGE_ERROR;
		}
		memcpy(headers_copy, headers, header_len + 1);
		raw->data[0] = '\0';
		char *shrunk = realloc(raw->data, 1);
		out->body = shrunk ? shrunk : raw->data;
		out->len = 0;
		raw->data = NULL;
		raw->len = raw->cap = 0;
		*headers_out = headers_copy;
		*wire_len_out = 0;
		return EXCHANGE_OK;
	}

	bool chunked = false;
	if ((value_len = find_header(headers, "Transfer-Encoding", &value)) > 0 &&
	    strncasecmp(value, "chunked", 7) == 0) {
		long decoded = dechunk(body, body_len);
		if (decoded < 0) {
			set_err(err, err_len, "malformed chunked body");
			return CONNECTION_FAILED;
		}
		body_len = (size_t)decoded;
		chunked = true;
	}

	size_t wire_len = body_len;
	if (!chunked && (value_len = find_header(headers, "Content-Length", &value)) > 0) {
		long expected = parse_content_length(value, value_len);
		if (expected >= 0 && wire_len < (size_t)expected) {
			set_err(err, err_len, "truncated HTTP response");
			return CONNECTION_FAILED;
		}
	}

	bool gzipped = (value_len = find_header(headers, "Content-Encoding", &value)) > 0 &&
		       is_gzip_encoding(value, value_len);

	char *headers_copy = malloc(header_len + 1);
	if (!headers_copy) {
		set_err(err, err_len, "out of memory");
		return EXCHANGE_ERROR;
	}
	memcpy(headers_copy, headers, header_len + 1);

	if (gzipped && (body_len > 0 || out->status == 200)) {
		GunzipResult gz = gunzip(body, body_len, MAX_RESPONSE, &out->body, &out->len);
		if (gz != GUNZIP_OK) {
			free(headers_copy);
			if (gz == GUNZIP_OOM) {
				set_err(err, err_len, "out of memory");
				return EXCHANGE_ERROR;
			}
			if (gz == GUNZIP_TOO_LARGE) {
				set_err(err, err_len, "response too large");
				return EXCHANGE_ERROR;
			}
			set_err(err, err_len, "gzip decompression failed");
			return CONNECTION_FAILED;
		}
		free(raw->data);
		raw->data = NULL;
		raw->len = raw->cap = 0;
	} else {
		memmove(raw->data, body, body_len);
		raw->data[body_len] = '\0';
		char *shrunk = realloc(raw->data, body_len + 1);
		out->body = shrunk ? shrunk : raw->data;
		out->len = body_len;
		raw->data = NULL;
		raw->len = raw->cap = 0;
	}

	*headers_out = headers_copy;
	*wire_len_out = wire_len;
	return EXCHANGE_OK;
}

static bool get(const char *url_str, const char *accept, bool verify, HttpResponse *out, char *err, size_t err_len)
{
	*out = (HttpResponse){ 0 };
	if (!initialized) {
		set_err(err, err_len, "https_init not called");
		return false;
	}

	char current[640];
	snprintf(current, sizeof current, "%s", url_str);
	bool weather = verify;
	for (int hop = 0; hop <= MAX_REDIRECTS; hop++) {
		Url url;
		if (!parse_url(current, &url)) {
			set_err(err, err_len, "unsupported URL: %.60s", current);
			return false;
		}
		HttpProvider *provider = http_provider(url.host, weather);
		weather = provider != NULL;
		HttpLookup lookup = http_cache_lookup(provider, current, accept, ticks_to_secs(gettime()), out);
		if (lookup == HTTP_CACHE_HIT)
			return true;
		if (lookup == HTTP_COOLDOWN) {
			set_err(err, err_len, "Waiting to retry %s.", url.host);
			return false;
		}

		Buffer raw = { 0 };
		char *headers = NULL;
		size_t wire_len = 0;
		char location[512];
		ExchangeResult result = tls_exchange(&url, accept, verify, provider, &raw, err, err_len);
		if (result == EXCHANGE_OK)
			result = parse_response(&raw, out, &headers, &wire_len, location, sizeof location, err, err_len);
		uint64_t now = ticks_to_secs(gettime());
		if (result == EXCHANGE_OK)
			http_cache_record(provider, current, accept, now, headers, wire_len, out);
		else if (result == CONNECTION_FAILED)
			http_provider_failure(provider, now);
		free(headers);
		free(raw.data);
		if (result != EXCHANGE_OK)
			return false;
		if (out->date) {
			last_date = out->date;
			last_date_rtc = time(NULL);
		}

		bool redirect = out->status >= 300 && out->status < 400 && location[0];
		if (!redirect)
			return true;
		http_response_free(out);
		if (location[0] == '/')
			snprintf(current, sizeof current, "https://%s%s", url.host, location);
		else
			snprintf(current, sizeof current, "%s", location);
	}
	set_err(err, err_len, "too many redirects");
	return false;
}

bool https_get(const char *url, const char *accept, HttpResponse *out, char *err, size_t err_len)
{
	return get(url, accept, true, out, err, err_len);
}

bool https_host_cooling_down(const char *host)
{
	return http_provider_cooling_down(http_provider(host, true), ticks_to_secs(gettime()));
}

bool https_host_pacing(const char *host)
{
	return http_provider_pace_delay(http_provider(host, true), ticks_to_millisecs(gettime())) > 0;
}

bool https_get_unverified(const char *url, const char *accept, HttpResponse *out, char *err, size_t err_len)
{
	return get(url, accept, false, out, err, err_len);
}

void http_response_free(HttpResponse *res)
{
	free(res->body);
	*res = (HttpResponse){ 0 };
}

bool https_last_date(time_t *utc, time_t *rtc)
{
	*utc = last_date;
	*rtc = last_date_rtc;
	return last_date != 0;
}
