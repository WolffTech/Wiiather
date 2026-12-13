#pragma once
#include <stdint.h>

#include "forecast.h"
#include "hourly.h"
#include "location.h"
#include "obs.h"

typedef enum { GRID_OK, GRID_NOT_FOUND, GRID_FAILED } GridResult;

typedef char GridUrl[160];

typedef struct {
	char city[48];
	char state[8];
	GridUrl observation_stations_url;
	GridUrl forecast_url;
	GridUrl forecast_grid_data_url;
	char time_zone[48];
} NwsPoint;

bool nws_get_point(double lat, double lon, NwsPoint *out, char *err, size_t err_len);

// Walks the nearby stations until one has usable data, like ws4kp, patching
// gaps from the METAR report and forecast.weather.gov's MapClick feed.
GridResult nws_get_current_observation(const NwsPoint *point, Observation *out, char *err, size_t err_len);

// The 12-hour forecast in `units`, with expired periods removed.
GridResult nws_get_forecast(const NwsPoint *point, Units units, Forecast *out, char *err, size_t err_len);

// Gridpoint data expanded to hours from the server's current hour.
GridResult nws_get_hourly(const NwsPoint *point, HourlyForecast *out, char *err, size_t err_len);

typedef struct {
	Location location;
	NwsPoint point;
	bool has_point;
	uint64_t now, next_check;
	bool remapped;
} HomeGrid;

void home_begin_pass(HomeGrid *home, uint64_t now);
bool home_resolve(HomeGrid *home, char *err, size_t err_len);
bool home_observation(HomeGrid *home, Observation *out, char *err, size_t err_len);
bool home_forecast(HomeGrid *home, Units units, Forecast *out, char *err, size_t err_len);
bool home_hourly(HomeGrid *home, HourlyForecast *out, char *err, size_t err_len);
