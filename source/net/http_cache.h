#pragma once
#include <stdint.h>

#include "https.h"

typedef struct HttpProvider HttpProvider;
typedef enum { HTTP_CACHE_MISS, HTTP_CACHE_HIT, HTTP_COOLDOWN } HttpLookup;

HttpProvider *http_provider(const char *host, bool verified);
bool http_provider_cooling_down(const HttpProvider *provider, uint64_t now);
void http_provider_failure(HttpProvider *provider, uint64_t now);
unsigned http_provider_pace_delay(const HttpProvider *provider, uint64_t now_ms);
void http_provider_note_request(HttpProvider *provider, uint64_t now_ms);
HttpLookup http_cache_lookup(HttpProvider *provider, const char *url, const char *accept, uint64_t now, HttpResponse *out);
void http_cache_record(HttpProvider *provider, const char *url, const char *accept, uint64_t now, char *headers,
	size_t wire_len, HttpResponse *response);
void http_cache_invalidate(const char *url);
