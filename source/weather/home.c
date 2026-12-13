#include "home.h"

#include <string.h>

#define POINT_CHECK_SECONDS (24 * 60 * 60)

void home_begin_pass(HomeGrid *home, uint64_t now)
{
	home->now = now;
	home->remapped = false;
}

static bool resolve(HomeGrid *home, char *err, size_t err_len)
{
	NwsPoint point;
	if (!nws_get_point(home->location.lat, home->location.lon, &point, err, err_len))
		return false;
	if ((home->point.forecast_url[0] && !point.forecast_url[0]) ||
	    (home->point.forecast_grid_data_url[0] && !point.forecast_grid_data_url[0]))
		return false;
	home->point = point;
	home->has_point = true;
	home->next_check = home->now + POINT_CHECK_SECONDS;
	return true;
}

bool home_resolve(HomeGrid *home, char *err, size_t err_len)
{
	if (!home->has_point || home->now >= home->next_check)
		resolve(home, err, err_len);
	return home->has_point;
}

static bool remap(HomeGrid *home, const char *url, char *err, size_t err_len)
{
	if (home->remapped)
		return false;
	home->remapped = true;
	GridUrl previous;
	strcpy(previous, url);
	return resolve(home, err, err_len) && strcmp(previous, url) != 0;
}

bool home_observation(HomeGrid *home, Observation *out, char *err, size_t err_len)
{
	GridResult result = nws_get_current_observation(&home->point, out, err, err_len);
	if (result == GRID_NOT_FOUND && remap(home, home->point.observation_stations_url, err, err_len))
		result = nws_get_current_observation(&home->point, out, err, err_len);
	return result == GRID_OK;
}

bool home_forecast(HomeGrid *home, Units units, Forecast *out, char *err, size_t err_len)
{
	GridResult result = nws_get_forecast(&home->point, units, out, err, err_len);
	if (result == GRID_NOT_FOUND && remap(home, home->point.forecast_url, err, err_len))
		result = nws_get_forecast(&home->point, units, out, err, err_len);
	return result == GRID_OK;
}

bool home_hourly(HomeGrid *home, HourlyForecast *out, char *err, size_t err_len)
{
	GridResult result = nws_get_hourly(&home->point, out, err, err_len);
	if (result == GRID_NOT_FOUND && remap(home, home->point.forecast_grid_data_url, err, err_len))
		result = nws_get_hourly(&home->point, out, err, err_len);
	return result == GRID_OK;
}
