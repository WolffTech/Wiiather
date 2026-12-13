#pragma once
#include <stdint.h>

#include "https.h"

typedef struct HttpProvider HttpProvider;
typedef enum { HTTP_CACHE_MISS, HTTP_CACHE_HIT, HTTP_RATE_LIMITED } HttpLookup;

HttpProvider *http_provider(const char *host, bool verified);
HttpLookup http_cache_lookup(HttpProvider *provider, const char *url, const char *accept, uint64_t now, HttpResponse *out);
void http_cache_record(HttpProvider *provider, const char *url, const char *accept, uint64_t now, char *headers,
	HttpResponse *response);
void http_cache_invalidate(const char *url);
