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
	http_cache_record(nws, url, ACCEPT, now, headers, response.len, &response);
}

static void test_hits(void)
{
	char headers[] = "cAcHe-CoNtRoL: public, MAX-AGE = \"30\" \r\nAge: 10\r\nExpires: Wed, 14 Oct 2026 17:00:00 GMT\r\n";
	char body[] = "a\0b";
	HttpResponse response = { .status = 200, .body = body, .len = 3, .date = date };
	http_cache_record(nws, URL, ACCEPT, 100, headers, response.len, &response);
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
	assert(http_cache_lookup(nws, URL, ACCEPT, 160, &hit) == HTTP_CACHE_HIT);
	free(hit.body);
	assert(http_cache_lookup(nws, point, ACCEPT, 210, &hit) == HTTP_CACHE_MISS);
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
	record(URL, 200, 404, "Cache-Control: max-age=120");
	assert(http_cache_lookup(nws, URL, ACCEPT, 200, &hit) == HTTP_CACHE_MISS);
}

static void assert_retry_at(uint64_t retry_at)
{
	HttpResponse hit;
	assert(http_provider_cooling_down(nws, retry_at - 1));
	assert(http_cache_lookup(nws, OTHER, ACCEPT, retry_at - 1, &hit) == HTTP_COOLDOWN);
	assert(!http_provider_cooling_down(nws, retry_at));
	assert(http_cache_lookup(nws, OTHER, ACCEPT, retry_at, &hit) == HTTP_CACHE_MISS);
}

static void test_rate_limit(void)
{
	HttpProvider *other = http_provider("forecast.weather.gov", true);
	assert(other && other != nws);
	record(URL, 300, 200, "Cache-Control: max-age=60");
	record(OTHER, 300, 429, "Retry-After: 25\r\nCache-Control: max-age=300");
	HttpResponse hit;
	assert(http_cache_lookup(nws, URL, ACCEPT, 301, &hit) == HTTP_CACHE_HIT);
	free(hit.body);
	assert(http_cache_lookup(other, "https://forecast.weather.gov/", ACCEPT, 301, &hit) == HTTP_CACHE_MISS);
	assert_retry_at(360);

	record(OTHER, 360, 429, "Retry-After: 0");
	assert_retry_at(480);
	record(OTHER, 480, 429, "");
	assert_retry_at(720);
	record(OTHER, 720, 429, "Retry-After: -1");
	assert_retry_at(1200);
	record(OTHER, 1200, 429, "Retry-After: 99999999999999999999999");
	assert_retry_at(2100);
	record(OTHER, 2100, 429, "Retry-After: 1200");
	assert_retry_at(3300);

	record(URL, 3300, 200, "");
	record(OTHER, 3300, 429, "");
	assert_retry_at(3360);
	record(OTHER, 3360, 429, "retry-after: Wed, 14 Oct 2026 17:00:00 GMT");
	assert_retry_at(3993);
}

static void test_backoff(void)
{
	HttpProvider *other = http_provider("forecast.weather.gov", true);
	record(URL, 4500, 200, "Cache-Control: max-age=120");
	record(OTHER, 4500, 503, "Cache-Control: max-age=120\r\nRetry-After: 5");
	assert(http_provider_cooling_down(nws, 4500));
	assert(!http_provider_cooling_down(other, 4500));
	HttpResponse hit;
	assert(http_cache_lookup(nws, URL, ACCEPT, 4501, &hit) == HTTP_CACHE_HIT);
	free(hit.body);
	assert_retry_at(4560);

	http_provider_failure(nws, 4560);
	http_provider_failure(other, 4560);
	assert(http_provider_cooling_down(other, 4619));
	assert(!http_provider_cooling_down(other, 4620));
	assert_retry_at(4680);
	record(OTHER, 4680, 500, "");
	assert_retry_at(4920);
	record(OTHER, 4920, 599, "");
	assert_retry_at(5400);
	http_provider_failure(nws, 5400);
	assert_retry_at(6300);
	record(OTHER, 6300, 502, "");
	assert_retry_at(7200);

	record(OTHER, 7200, 200, "Cache-Control: no-store");
	http_provider_failure(nws, 7200);
	assert_retry_at(7260);
}

static void test_server_retry_after(void)
{
	record(URL, 7300, 200, "");
	record(OTHER, 7300, 503, "Retry-After: 1200");
	assert_retry_at(8500);
	record(OTHER, 8500, 502, "Retry-After: Wed, 14 Oct 2026 17:00:00 GMT\r\nAge: 33");
	assert_retry_at(9100);
	record(OTHER, 9100, 504, "Retry-After: invalid");
	assert_retry_at(9340);
	record(OTHER, 9340, 429, "Retry-After: 25");
	assert_retry_at(9820);
}

static void test_spc(void)
{
	HttpProvider *spc = http_provider("www.spc.noaa.gov", true);
	const char *url = "https://www.spc.noaa.gov/products/outlook/day1otlk_cat.nolyr.geojson";
	HttpResponse response = { .status = 200, .body = "abc", .len = 3, .date = date };
	char headers[] = "Cache-Control: max-age=3600\r\nAge: 15";
	http_cache_record(spc, url, ACCEPT, 100, headers, response.len, &response);
	assert(response.date == date + 15);
	HttpResponse hit;
	assert(http_cache_lookup(spc, url, ACCEPT, 101, &hit) == HTTP_CACHE_MISS);
	response.status = 429;
	char retry[] = "Retry-After: 600";
	http_cache_record(spc, url, ACCEPT, 200, retry, response.len, &response);
	assert(http_cache_lookup(spc, url, ACCEPT, 500, &hit) == HTTP_COOLDOWN);
	assert(http_cache_lookup(spc, url, ACCEPT, 800, &hit) == HTTP_CACHE_MISS);
}

static void test_bounds(void)
{
	static char body[65538];
	HttpResponse response = { .status = 200, .body = body, .len = sizeof body - 1 };
	char headers[] = "Cache-Control: max-age=7200";
	HttpResponse hit;
	http_cache_record(nws, URL, ACCEPT, 800, headers, response.len, &response);
	assert(http_cache_lookup(nws, URL, ACCEPT, 800, &hit) == HTTP_CACHE_MISS);
	response.len = 60000;
	char url[128];
	for (int i = 0; i < 5; i++) {
		char fresh[] = "Cache-Control: max-age=7200";
		snprintf(url, sizeof url, "%s&n=%d", URL, i);
		http_cache_record(nws, url, ACCEPT, 800, fresh, response.len, &response);
	}
	assert(http_cache_lookup(nws, URL "&n=0", ACCEPT, 801, &hit) == HTTP_CACHE_MISS);
	assert(http_cache_lookup(nws, url, ACCEPT, 801, &hit) == HTTP_CACHE_HIT);
	assert(!hit.date && hit.len == response.len);
	free(hit.body);
	assert(http_cache_lookup(nws, url, ACCEPT, 4400, &hit) == HTTP_CACHE_MISS);
}

static void test_gzip_wire_length(void)
{
	const char *gzip_url = "https://api.weather.gov/gridpoints/DTX/1,2/stations?limit=6";
	char body[] = "{\"type\":\"FeatureCollection\",\"features\":[]}";
	HttpResponse response = { .status = 200, .body = body, .len = sizeof body - 1, .date = date };
	char headers[] = "HTTP/1.1 200 OK\r\nCache-Control: max-age=120\r\nContent-Encoding: gzip\r\nContent-Length: 24\r\n";
	http_cache_record(nws, gzip_url, ACCEPT, 1000, headers, 24, &response);
	HttpResponse hit;
	assert(http_cache_lookup(nws, gzip_url, ACCEPT, 1010, &hit) == HTTP_CACHE_HIT);
	assert(hit.len == response.len && strcmp(hit.body, body) == 0);
	free(hit.body);

	const char *trunc_url = "https://api.weather.gov/gridpoints/DTX/3,4/stations?limit=6";
	char trunc_headers[] =
		"HTTP/1.1 200 OK\r\nCache-Control: max-age=120\r\nContent-Encoding: gzip\r\nContent-Length: 24\r\n";
	http_cache_record(nws, trunc_url, ACCEPT, 1000, trunc_headers, 18, &response);
	assert(http_cache_lookup(nws, trunc_url, ACCEPT, 1010, &hit) == HTTP_CACHE_MISS);
}

static void test_pacing(void)
{
	HttpProvider *iem = http_provider("mesonet.agron.iastate.edu", true);
	HttpProvider *mapclick = http_provider("forecast.weather.gov", true);
	assert(iem && mapclick && iem != mapclick);
	assert(http_provider_pace_delay(NULL, 1000) == 0);
	assert(http_provider_pace_delay(iem, 1000) == 0);

	http_provider_note_request(iem, 1000);
	assert(http_provider_pace_delay(iem, 1000) == 2000);
	assert(http_provider_pace_delay(iem, 1050) == 1950);
	assert(http_provider_pace_delay(iem, 2999) == 1);
	assert(http_provider_pace_delay(iem, 3000) == 0);
	assert(http_provider_pace_delay(iem, 3001) == 0);
	assert(http_provider_pace_delay(iem, 900) == 0);
	assert(http_provider_pace_delay(mapclick, 1005) == 0);
	http_provider_note_request(mapclick, 1005);
	assert(http_provider_pace_delay(mapclick, 1504) == 1);
	assert(http_provider_pace_delay(mapclick, 1505) == 0);
	HttpProvider *spc = http_provider("www.spc.noaa.gov", true);
	http_provider_note_request(spc, 1000);
	assert(http_provider_pace_delay(spc, 10999) == 1);
	assert(http_provider_pace_delay(spc, 11000) == 0);

	const char *radar_url = "https://mesonet.agron.iastate.edu/cache/tile.png";
	char body[] = "png";
	HttpResponse response = { .status = 200, .body = body, .len = 3, .date = date };
	char headers[] = "Cache-Control: max-age=300\r\nContent-Length: 3\r\n";
	http_cache_record(iem, radar_url, "image/png", 10, headers, 3, &response);
	HttpResponse hit;
	assert(http_cache_lookup(iem, radar_url, "image/png", 11, &hit) == HTTP_CACHE_HIT);
	free(hit.body);
	assert(http_provider_pace_delay(iem, 1050) == 1950);
}

static HttpLookup fetch_redirected_radar(uint64_t now, int status, const char *fields, HttpResponse *response)
{
	const char *origin_url = "https://mesonet.agron.iastate.edu/archive/data/n0r.png";
	const char *mirror_url = "https://iem.weather.im/archive/data/n0r.png";
	HttpProvider *origin = http_provider("mesonet.agron.iastate.edu", true);
	HttpProvider *mirror = http_provider("iem.weather.im", true);
	HttpLookup lookup = http_cache_lookup(origin, origin_url, "image/png", now, response);
	if (lookup != HTTP_CACHE_MISS)
		return lookup;

	http_provider_note_request(origin, now * 1000);
	char redirect[] = "Location: https://iem.weather.im/archive/data/n0r.png\r\n";
	*response = (HttpResponse){ .status = 302, .body = "", .date = date };
	http_cache_record(origin, origin_url, "image/png", now, redirect, 0, response);
	assert(http_provider_pace_delay(mirror, now * 1000) == 2000);

	lookup = http_cache_lookup(mirror, mirror_url, "image/png", now, response);
	if (lookup != HTTP_CACHE_MISS)
		return lookup;
	char headers[256];
	snprintf(headers, sizeof headers, "%s", fields);
	*response = (HttpResponse){ .status = status, .body = "png", .len = 3, .date = date };
	http_cache_record(mirror, mirror_url, "image/png", now, headers, 3, response);
	return HTTP_CACHE_MISS;
}

static void test_radar_redirect(void)
{
	HttpProvider *origin = http_provider("mesonet.agron.iastate.edu", true);
	assert(origin && origin == http_provider("iem.weather.im", true));
	HttpResponse response;

	assert(fetch_redirected_radar(1000, 429, "Retry-After: 600", &response) == HTTP_CACHE_MISS);
	assert(fetch_redirected_radar(1599, 200, "", &response) == HTTP_COOLDOWN);
	assert(fetch_redirected_radar(1600, 503, "", &response) == HTTP_CACHE_MISS);
	assert(http_provider_cooling_down(origin, 1719));
	assert(!http_provider_cooling_down(origin, 1720));

	const char *cached = "Cache-Control: max-age=3600\r\nCache-Control: public\r\nAge: 3173";
	assert(fetch_redirected_radar(1720, 200, cached, &response) == HTTP_CACHE_MISS);
	assert(response.date == date);
	assert(fetch_redirected_radar(2146, 200, cached, &response) == HTTP_CACHE_HIT);
	assert(response.date == date + 426);
	free(response.body);
	assert(fetch_redirected_radar(2147, 429, "", &response) == HTTP_CACHE_MISS);
	assert(http_provider_cooling_down(origin, 2206));
	assert(!http_provider_cooling_down(origin, 2207));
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
	test_rate_limit();
	test_spc();
	test_bounds();
	test_gzip_wire_length();
	test_pacing();
	test_radar_redirect();
	test_backoff();
	test_server_retry_after();
	puts("all tests passed");
	return 0;
}
