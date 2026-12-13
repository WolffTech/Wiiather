#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net/http_cache.h"
#include "util/utc.h"

#define URL "https://api.weather.gov/gridpoints/DTX/1,2/forecast?units=us"
#define OTHER "https://api.weather.gov/gridpoints/DTX/1,2/forecast?units=si"
#define ACCEPT "application/geo+json"

static HttpProvider *nws;
static time_t date;

static void record(const char *url, uint64_t now, int status, const char *fields)
{
	char headers[256];
	snprintf(headers, sizeof headers, "HTTP/1.1 %d\r\n%s\r\n", status, fields);
	HttpResponse response = { .status = status, .body = "abc", .len = 3, .date = date };
	http_cache_record(nws, url, ACCEPT, now, headers, &response);
}

static void test_hits(void)
{
	char headers[] = "cAcHe-CoNtRoL: public, MAX-AGE = \"30\" \r\nAge: 10\r\nExpires: Wed, 14 Oct 2026 17:00:00 GMT\r\n";
	char body[] = "a\0b";
	HttpResponse response = { .status = 200, .body = body, .len = 3, .date = date };
	http_cache_record(nws, URL, ACCEPT, 100, headers, &response);
	assert(response.date == date + 10);
	body[0] = 'x';
	HttpResponse hit;
	assert(http_cache_lookup(NULL, URL, ACCEPT, 101, &hit) == HTTP_CACHE_MISS);
	assert(http_cache_lookup(nws, OTHER, ACCEPT, 101, &hit) == HTTP_CACHE_MISS);
	assert(http_cache_lookup(nws, URL, "application/json", 101, &hit) == HTTP_CACHE_MISS);
	assert(http_cache_lookup(nws, URL, ACCEPT, 102, &hit) == HTTP_CACHE_HIT);
	assert(hit.status == 200 && hit.len == 3 && !memcmp(hit.body, "a\0b", 4));
	assert(hit.date == date + 12);
	hit.body[0] = 'y';
	free(hit.body);
	assert(http_cache_lookup(nws, URL, ACCEPT, 119, &hit) == HTTP_CACHE_HIT);
	assert(hit.date == date + 29 && hit.body[0] == 'a');
	free(hit.body);
	assert(http_cache_lookup(nws, URL, ACCEPT, 120, &hit) == HTTP_CACHE_MISS);

	record(URL, 120, 200, "Expires: Wed, 14 Oct 2026 16:50:00 GMT\r\nAge: 3");
	assert(http_cache_lookup(nws, URL, ACCEPT, 149, &hit) == HTTP_CACHE_HIT);
	free(hit.body);
	assert(http_cache_lookup(nws, URL, ACCEPT, 150, &hit) == HTTP_CACHE_MISS);
}

static void test_invalidate(void)
{
	const char *point = "https://api.weather.gov/points/42.3000,-83.0000";
	record(point, 150, 200, "Cache-Control: max-age=600");
	record(URL, 150, 200, "Cache-Control: max-age=30");
	record(OTHER, 150, 429, "Retry-After: 10");
	http_cache_invalidate(point);
	HttpResponse hit;
	HttpLookup blocked = http_cache_lookup(nws, OTHER, ACCEPT, 151, &hit);
	assert(blocked != HTTP_CACHE_MISS && blocked != HTTP_CACHE_HIT);
	assert(http_cache_lookup(nws, point, ACCEPT, 151, &hit) == blocked);
	assert(http_cache_lookup(nws, point, ACCEPT, 160, &hit) == HTTP_CACHE_MISS);
	assert(http_cache_lookup(nws, URL, ACCEPT, 160, &hit) == HTTP_CACHE_HIT);
	free(hit.body);
}

static void test_skipped(void)
{
	const char *fields[] = {
		"",
		"Cache-Control: public, s-maxage=300",
		"Cache-Control: max-age=0\r\nExpires: Wed, 14 Oct 2026 17:00:00 GMT",
		"Cache-Control: max-age=30\r\nCache-Control: No-Store",
		"Cache-Control: NO-CACHE, max-age=30",
		"Cache-Control: max-age=30\r\nVary: *",
		"Cache-Control: max-age=30\r\nAge: 30",
		"Cache-Control: max-age=30\r\nAge: 30\r\nAge: 0",
		"Cache-Control: max-age=30\r\nAge: invalid",
		"Cache-Control: max-age=30\r\nContent-Length: 4",
		"Cache-Control: max-age=5s",
		"Cache-Control: custom=\"a,max-age=30,b\"",
		"Cache-Control: max-age=20, max-age=30",
	};
	HttpResponse hit;
	for (size_t i = 0; i < sizeof fields / sizeof fields[0]; i++) {
		record(URL, 200, 200, fields[i]);
		assert(http_cache_lookup(nws, URL, ACCEPT, 200, &hit) == HTTP_CACHE_MISS);
	}
	record(URL, 200, 503, "Cache-Control: max-age=120");
	assert(http_cache_lookup(nws, URL, ACCEPT, 200, &hit) == HTTP_CACHE_MISS);
}

static void test_cooldown(void)
{
	HttpProvider *other = http_provider("forecast.weather.gov", true);
	assert(other && other != nws);
	record(URL, 300, 200, "Cache-Control: max-age=60");
	record(OTHER, 300, 429, "Retry-After: 25\r\nCache-Control: max-age=300");
	HttpResponse hit;
	assert(http_cache_lookup(nws, URL, ACCEPT, 301, &hit) == HTTP_CACHE_HIT);
	free(hit.body);
	assert(http_cache_lookup(other, "https://forecast.weather.gov/", ACCEPT, 301, &hit) == HTTP_CACHE_MISS);
	assert(http_cache_lookup(nws, OTHER, ACCEPT, 324, &hit) == HTTP_RATE_LIMITED);
	assert(http_cache_lookup(nws, OTHER, ACCEPT, 325, &hit) == HTTP_CACHE_MISS);

	record(OTHER, 400, 429, "retry-after: Wed, 14 Oct 2026 16:50:00 GMT");
	assert(http_cache_lookup(nws, URL, ACCEPT, 432, &hit) == HTTP_RATE_LIMITED);
	assert(http_cache_lookup(nws, URL, ACCEPT, 433, &hit) == HTTP_CACHE_MISS);
	record(OTHER, 500, 429, "Retry-After: -1");
	assert(http_cache_lookup(nws, URL, ACCEPT, 559, &hit) == HTTP_RATE_LIMITED);
	assert(http_cache_lookup(nws, URL, ACCEPT, 560, &hit) == HTTP_CACHE_MISS);
	record(OTHER, 600, 429, "");
	assert(http_cache_lookup(nws, URL, ACCEPT, 659, &hit) == HTTP_RATE_LIMITED);
	assert(http_cache_lookup(nws, URL, ACCEPT, 660, &hit) == HTTP_CACHE_MISS);
	record(OTHER, 660, 429, "Retry-After: 99999999999999999999999");
	assert(http_cache_lookup(nws, URL, ACCEPT, 719, &hit) == HTTP_RATE_LIMITED);
	assert(http_cache_lookup(nws, URL, ACCEPT, 720, &hit) == HTTP_CACHE_MISS);
}

static void test_spc(void)
{
	HttpProvider *spc = http_provider("www.spc.noaa.gov", true);
	const char *url = "https://www.spc.noaa.gov/products/outlook/day1otlk_cat.nolyr.geojson";
	HttpResponse response = { .status = 200, .body = "abc", .len = 3, .date = date };
	char headers[] = "Cache-Control: max-age=3600\r\nAge: 15";
	http_cache_record(spc, url, ACCEPT, 100, headers, &response);
	assert(response.date == date + 15);
	HttpResponse hit;
	assert(http_cache_lookup(spc, url, ACCEPT, 101, &hit) == HTTP_CACHE_MISS);
	response.status = 429;
	char retry[] = "Retry-After: 600";
	http_cache_record(spc, url, ACCEPT, 200, retry, &response);
	assert(http_cache_lookup(spc, url, ACCEPT, 500, &hit) == HTTP_RATE_LIMITED);
	assert(http_cache_lookup(spc, url, ACCEPT, 800, &hit) == HTTP_CACHE_MISS);
}

static void test_bounds(void)
{
	static char body[65538];
	HttpResponse response = { .status = 200, .body = body, .len = sizeof body - 1 };
	char headers[] = "Cache-Control: max-age=7200";
	HttpResponse hit;
	http_cache_record(nws, URL, ACCEPT, 800, headers, &response);
	assert(http_cache_lookup(nws, URL, ACCEPT, 800, &hit) == HTTP_CACHE_MISS);
	response.len = 60000;
	char url[128];
	for (int i = 0; i < 5; i++) {
		char fresh[] = "Cache-Control: max-age=7200";
		snprintf(url, sizeof url, "%s&n=%d", URL, i);
		http_cache_record(nws, url, ACCEPT, 800, fresh, &response);
	}
	assert(http_cache_lookup(nws, URL "&n=0", ACCEPT, 801, &hit) == HTTP_CACHE_MISS);
	assert(http_cache_lookup(nws, url, ACCEPT, 801, &hit) == HTTP_CACHE_HIT);
	assert(!hit.date && hit.len == response.len);
	free(hit.body);
	assert(http_cache_lookup(nws, url, ACCEPT, 4400, &hit) == HTTP_CACHE_MISS);
}

int main(void)
{
	nws = http_provider("api.weather.gov", true);
	assert(nws && nws == http_provider("API.WEATHER.GOV", true));
	assert(!http_provider("api.weather.gov", false));
	assert(!http_provider("raw.githubusercontent.com", true));
	assert(!http_provider("ipinfo.io", true));
	assert(utc_parse_http_date("Wed, 14 Oct 2026 16:49:27 GMT", &date));
	test_hits();
	test_invalidate();
	test_skipped();
	test_cooldown();
	test_spc();
	test_bounds();
	puts("all tests passed");
	return 0;
}
