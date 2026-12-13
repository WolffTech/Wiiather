#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "weather/home.h"

static const NwsPoint original = {
	.observation_stations_url = "old/stations",
	.forecast_url = "old/forecast",
	.forecast_grid_data_url = "old",
};

static const NwsPoint replacement = {
	.observation_stations_url = "new/stations",
	.forecast_url = "new/forecast",
	.forecast_grid_data_url = "new",
};

static char error[128];
static const NwsPoint *mapping;
static int lookups, requests;
static GridResult first, retry;

bool nws_get_point(double lat, double lon, NwsPoint *out, char *err, size_t err_len)
{
	assert(lat == 42 && lon == -83 && err && err_len);
	lookups++;
	*out = mapping ? *mapping : (NwsPoint){ 0 };
	return mapping != NULL;
}

static GridResult request(const char *url, const char *old_url, const char *new_url)
{
	assert(!strcmp(url, requests ? new_url : old_url));
	return requests++ ? retry : first;
}

GridResult nws_get_current_observation(const NwsPoint *point, Observation *out, char *err, size_t err_len)
{
	assert(out && err && err_len);
	return request(point->observation_stations_url, original.observation_stations_url, replacement.observation_stations_url);
}

GridResult nws_get_forecast(const NwsPoint *point, Units units, Forecast *out, char *err, size_t err_len)
{
	assert(units == UNITS_METRIC && out && err && err_len);
	return request(point->forecast_url, original.forecast_url, replacement.forecast_url);
}

GridResult nws_get_hourly(const NwsPoint *point, HourlyForecast *out, char *err, size_t err_len)
{
	assert(out && err && err_len);
	return request(point->forecast_grid_data_url, original.forecast_grid_data_url, replacement.forecast_grid_data_url);
}

static HomeGrid setup(void)
{
	HomeGrid home = { .location = { .lat = 42, .lon = -83 } };
	home_begin_pass(&home, 100);
	lookups = requests = 0;
	mapping = &original;
	assert(home_resolve(&home, error, sizeof error));
	assert(lookups == 1);
	mapping = &replacement;
	first = GRID_NOT_FOUND;
	retry = GRID_OK;
	return home;
}

static void test_daily(void)
{
	HomeGrid home = setup();
	home_begin_pass(&home, 100 + 86400 - 1);
	assert(home_resolve(&home, error, sizeof error));
	assert(lookups == 1);
	home_begin_pass(&home, 100 + 86400);
	mapping = NULL;
	assert(home_resolve(&home, error, sizeof error));
	assert(lookups == 2 && !strcmp(home.point.forecast_url, "old/forecast"));
	home_begin_pass(&home, 100 + 86400 + 600);
	mapping = &replacement;
	assert(home_resolve(&home, error, sizeof error));
	assert(lookups == 3 && !strcmp(home.point.forecast_url, "new/forecast"));
}

static void test_remap(void)
{
	Observation obs;
	Forecast forecast;
	HourlyForecast hourly;
	HomeGrid home = setup();
	assert(home_observation(&home, &obs, error, sizeof error));
	assert(lookups == 2 && requests == 2);
	home = setup();
	assert(home_forecast(&home, UNITS_METRIC, &forecast, error, sizeof error));
	assert(lookups == 2 && requests == 2);
	home = setup();
	assert(home_hourly(&home, &hourly, error, sizeof error));
	assert(lookups == 2 && requests == 2);
}

static void test_limits(void)
{
	Observation obs;
	HourlyForecast hourly;
	HomeGrid home = setup();
	first = GRID_FAILED;
	assert(!home_observation(&home, &obs, error, sizeof error));
	assert(lookups == 1 && requests == 1);
	home = setup();
	mapping = &original;
	assert(!home_observation(&home, &obs, error, sizeof error));
	assert(lookups == 2 && requests == 1);
	home = setup();
	mapping = NULL;
	assert(!home_observation(&home, &obs, error, sizeof error));
	assert(lookups == 2 && requests == 1 && !strcmp(home.point.forecast_url, "old/forecast"));
	home = setup();
	retry = GRID_NOT_FOUND;
	assert(!home_observation(&home, &obs, error, sizeof error));
	assert(lookups == 2 && requests == 2);
	assert(!home_hourly(&home, &hourly, error, sizeof error));
	assert(lookups == 2 && requests == 3);
}

int main(void)
{
	test_daily();
	test_remap();
	test_limits();
	puts("all tests passed");
	return 0;
}
