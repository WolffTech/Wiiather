#pragma once
#include <stdbool.h>
#include <stddef.h>

#include "alerts.h"
#include "assets_gen.h"
#include "home.h"
#include "latest_obs.h"
#include "obs.h"
#include "regional.h"
#include "spc.h"
#include "travel_cities_gen.h"

// One Travel Forecast city's day, from its 12-hour forecast.
bool nws_get_travel_day(const TravelCity *city, TravelDay *out);

// A Regional Forecast site and the lookups its fetches need, cached because
// gridpoints and their stations don't move.
typedef struct {
	RegionalSite site; // its gridpoint is filled in once looked up
	char station_id[8]; // "" until looked up
} RegionalSource;

bool nws_get_regional_observation(RegionalSource *source, RegionalPeriod *out);
bool nws_get_regional_forecast(RegionalSource *source, RegionalPeriods *out);

// The nearest stations with complete latest observations, as ws4kp picks them.
bool nws_get_latest_observations(double lat, double lon, LatestObservations *out);

IconId nws_large_icon(const char *icon_url);
IconId nws_small_icon(const char *icon_url);

// Active alerts for the location, selected and ordered like ws4kp's Hazards,
// with expired ones dropped. `now` receives the server's clock (UTC, 0 if unknown).
bool nws_get_alerts(double lat, double lon, Alerts *out, time_t *now, char *err, size_t err_len);

SpcDay nws_get_spc_day(double lat, double lon, size_t day, char *err, size_t err_len);
