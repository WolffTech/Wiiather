#include "http_cache.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "util/utc.h"

#define CACHE_ENTRIES 32
#define CACHE_BYTES (256 * 1024)
#define MAX_BODY (64 * 1024)
#define MAX_FRESHNESS 3600
#define MAX_RESPONSE_AGE 86400
#define DEFAULT_RETRY 60
#define MAX_BACKOFF 900
#define PROVIDER_HOSTS 2

struct HttpProvider {
	const char *hosts[PROVIDER_HOSTS];
	unsigned interval_ms;
	uint64_t retry_at;
	uint64_t last_request_ms;
	unsigned backoff;
	bool has_request;
	bool skip_cache;
	bool date_includes_age;
};

HttpProvider *http_provider(const char *host, bool verified)
{
	static HttpProvider providers[] = {
		{ .hosts = { "api.weather.gov" }, .interval_ms = 500 },
		{ .hosts = { "forecast.weather.gov" }, .interval_ms = 500 },
		{ .hosts = { "www.spc.noaa.gov" }, .interval_ms = 10000, .skip_cache = true },
		{ .hosts = { "mesonet.agron.iastate.edu", "iem.weather.im" }, .interval_ms = 2000,
			.date_includes_age = true },
	};
	if (!verified)
		return NULL;
	for (size_t i = 0; i < sizeof providers / sizeof providers[0]; i++)
		for (size_t j = 0; j < PROVIDER_HOSTS && providers[i].hosts[j]; j++)
			if (strcasecmp(host, providers[i].hosts[j]) == 0)
				return &providers[i];
	return NULL;
}

bool http_provider_cooling_down(const HttpProvider *provider, uint64_t now)
{
	return provider && now < provider->retry_at;
}

void http_provider_failure(HttpProvider *provider, uint64_t now)
{
	if (!provider)
		return;
	unsigned delay = provider->backoff ? provider->backoff * 2 : DEFAULT_RETRY;
	provider->backoff = delay < MAX_BACKOFF ? delay : MAX_BACKOFF;
	provider->retry_at = now + provider->backoff;
}

unsigned http_provider_pace_delay(const HttpProvider *provider, uint64_t now_ms)
{
	if (!provider || !provider->has_request || now_ms < provider->last_request_ms)
		return 0;
	uint64_t elapsed = now_ms - provider->last_request_ms;
	if (elapsed >= provider->interval_ms)
		return 0;
	return (unsigned)(provider->interval_ms - elapsed);
}

void http_provider_note_request(HttpProvider *provider, uint64_t now_ms)
{
	if (!provider)
		return;
	provider->last_request_ms = now_ms;
	provider->has_request = true;
}

typedef struct {
	char url[256], accept[32];
	uint64_t stored, expires;
	time_t date;
	size_t len;
	char body[];
} Entry;

static Entry *entries[CACHE_ENTRIES];
static size_t count, bytes;

static void evict(size_t i)
{
	bytes -= sizeof(Entry) + entries[i]->len + 1;
	free(entries[i]);
	count--;
	memmove(entries + i, entries + i + 1, (count - i) * sizeof *entries);
}

void http_cache_invalidate(const char *url)
{
	for (size_t i = count; i > 0; i--)
		if (strcmp(entries[i - 1]->url, url) == 0)
			evict(i - 1);
}

HttpLookup http_cache_lookup(HttpProvider *provider, const char *url, const char *accept, uint64_t now, HttpResponse *out)
{
	if (!provider)
		return HTTP_CACHE_MISS;
	for (size_t i = count; i > 0; i--) {
		Entry *e = entries[i - 1];
		if (now >= e->expires) {
			evict(i - 1);
			continue;
		}
		if (strcmp(e->url, url) || strcmp(e->accept, accept))
			continue;
		char *body = malloc(e->len + 1);
		if (!body) {
			evict(i - 1);
			break;
		}
		memcpy(body, e->body, e->len + 1);
		*out = (HttpResponse){ .status = 200, .body = body, .len = e->len,
			.date = e->date ? e->date + (time_t)(now - e->stored) : 0 };
		return HTTP_CACHE_HIT;
	}
	return http_provider_cooling_down(provider, now) ? HTTP_COOLDOWN : HTTP_CACHE_MISS;
}

static char *trim(char *s)
{
	s += strspn(s, " \t");
	size_t len = strlen(s);
	while (len && (s[len - 1] == ' ' || s[len - 1] == '\t'))
		s[--len] = '\0';
	return s;
}

static long seconds(const char *value)
{
	if (!value || !*value || value[strspn(value, "0123456789")])
		return -1;
	unsigned long n = strtoul(value, NULL, 10);
	return n <= INT32_MAX ? (long)n : -1;
}

static bool cache_control(char *value, long *max_age)
{
	while (value) {
		char *directive = strsep(&value, ",");
		char *name = trim(strsep(&directive, "="));
		if (!strcasecmp(name, "no-cache") || !strcasecmp(name, "no-store") || !strcasecmp(name, "private"))
			return false;
		if (!strcasecmp(name, "max-age")) {
			if (!directive || *max_age >= 0)
				return false;
			char *age = trim(directive);
			size_t n = strlen(age);
			if (n >= 2 && age[0] == '"' && age[n - 1] == '"') {
				age[n - 1] = '\0';
				age++;
			}
			*max_age = seconds(age);
			if (*max_age < 0)
				return false;
		} else if (directive && strchr(directive, '"')) {
			return false;
		}
	}
	return true;
}

static time_t retry_delay(const char *value, time_t date)
{
	long delay = seconds(value);
	if (delay >= 0)
		return delay;
	time_t until;
	if (value && date && utc_parse_http_date(value, &until))
		return until > date ? until - date : 0;
	return DEFAULT_RETRY;
}

void http_cache_record(HttpProvider *provider, const char *url, const char *accept, uint64_t now, char *headers,
	size_t wire_len, HttpResponse *response)
{
	if (!provider)
		return;
	bool retryable = response->status == 429 || (response->status >= 500 && response->status < 600);
	if (response->status >= 200 && response->status < 300) {
		provider->backoff = 0;
		provider->retry_at = 0;
	}
	if (response->status != 200 && !retryable)
		return;

	long max_age = -1, age = 0;
	time_t expires = 0;
	const char *retry = NULL;
	bool cacheable = !provider->skip_cache, have_age = false;
	char *save;
	for (char *line = strtok_r(headers, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
		char *value = strchr(line, ':');
		if (!value)
			continue;
		*value++ = '\0';
		value = trim(value);
		if (!strcasecmp(line, "Cache-Control"))
			cacheable &= cache_control(value, &max_age);
		else if (!strcasecmp(line, "Age") && !have_age) {
			age = seconds(value);
			have_age = true;
		} else if (!strcasecmp(line, "Expires"))
			utc_parse_http_date(value, &expires);
		else if (!strcasecmp(line, "Vary") && strchr(value, '*'))
			cacheable = false;
		else if (!strcasecmp(line, "Content-Length")) {
			long expected = seconds(value);
			if (expected < 0 || (size_t)expected != wire_len)
				cacheable = false;
		}
		else if (!strcasecmp(line, "Retry-After"))
			retry = value;
	}

	time_t lifetime = max_age;
	if (max_age < 0 && expires && response->date)
		lifetime = expires - response->date;
	if (response->date && !provider->date_includes_age && age > 0 && age <= MAX_RESPONSE_AGE)
		response->date += age;
	if (retryable) {
		http_provider_failure(provider, now);
		uint64_t retry_at = now + retry_delay(retry, response->date);
		if (retry_at > provider->retry_at)
			provider->retry_at = retry_at;
		return;
	}

	Entry *e;
	if (!cacheable || age < 0 || age > MAX_RESPONSE_AGE || lifetime <= age || !response->len ||
	    response->len > MAX_BODY || strlen(url) >= sizeof e->url || strlen(accept) >= sizeof e->accept)
		return;

	size_t size = sizeof *e + response->len + 1;
	while (count == CACHE_ENTRIES || bytes + size > CACHE_BYTES)
		evict(0);
	e = malloc(size);
	if (!e)
		return;
	strcpy(e->url, url);
	strcpy(e->accept, accept);
	e->stored = now;
	time_t ttl = lifetime - age;
	e->expires = now + (ttl < MAX_FRESHNESS ? ttl : MAX_FRESHNESS);
	e->date = response->date;
	e->len = response->len;
	memcpy(e->body, response->body, e->len + 1);
	entries[count++] = e;
	bytes += size;
}
