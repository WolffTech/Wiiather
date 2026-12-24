#pragma once
#include <stdint.h>
#include <time.h>

#include "alerts.h"
#include "config.h"
#include "home.h"
#include "latest_obs.h"
#include "products.h"
#include "radar.h"
#include "regional.h"
#include "spc.h"
#include "travel_cities_gen.h"

// Status of the current observation, which every display depends on.
typedef enum {
	WEATHER_LOADING, // no data yet; `message` describes progress
	WEATHER_READY,
	WEATHER_FAILED, // no data; `message` holds the error, retry is scheduled
} WeatherStatus;

// Travel Forecast cities, each kept from an earlier fetch if a later one fails.
typedef struct {
	bool has_day[TRAVEL_CITY_COUNT];
	TravelDay days[TRAVEL_CITY_COUNT];
} TravelForecast;

// Regional Forecast sites around the location, each kept from an earlier
// fetch if a later one fails.
typedef struct {
	RegionalFrame frame;
	size_t count; // 0 until the location's state is known
	RegionalSite sites[REGIONAL_MAX_SITES];
	RegionalData data[REGIONAL_MAX_SITES];
} RegionalForecast;

typedef struct {
	FetchReport current, alerts, forecast, hourly, latest, radar;
	FetchReport travel, regional_observations, regional_forecasts;
	FetchReport spc[SPC_DAYS];
	size_t radar_image, radar_total;
	bool radar_stale;
} WeatherReports;

typedef struct {
	WeatherReports reports;
	uint32_t hidden_displays;
	WeatherStatus status;
	char message[128];
	NwsPoint point;
	Location location; // zeroed until one is set
	Units units; // for the displays; the forecast records its own
	bool has_utc_offset;
	long utc_offset; // RTC (local time) minus UTC in seconds, a multiple of 15 minutes
	Observation observation;
	bool has_forecast; // kept from an earlier refresh if a later one fails
	Forecast forecast;
	bool has_hourly; // kept from an earlier refresh if a later one fails
	HourlyForecast hourly;
	bool has_latest_observations; // kept from an earlier refresh if a later one fails
	LatestObservations latest_observations;
	SpcOutlook spc_outlook;
	TravelForecast travel; // doesn't depend on the location, so kept when it changes
	RegionalForecast regional;
	Alerts alerts; // kept from earlier fetches if later ones fail, minus expired ones
	uint32_t alert_fetches; // attempts so far; ws4kp re-shows viewed alerts every tenth
	time_t updated; // RTC time of the last current conditions, 0 before any
	uint64_t ca_date; // the CA bundle in use as YYYYMMDDhhmmss, 0 until the network is up
	uint32_t generation; // increments whenever any data changes
} WeatherSnapshot;

// Starts the background thread that brings up the network and refreshes
// weather for the location periodically. Without a location, it waits for
// weather_set_location. `config->dir` is the app's folder, which holds the downloaded
// CA bundle.
void weather_start(const Config *config);

// Applies display and unit changes, refetching the forecast when its units change.
void weather_configure(const Config *config);

// Switches to a new location, dropping the old location's data.
void weather_set_location(const Location *location);

typedef enum {
	WEATHER_DIRTY_CURRENT = 1u << 0,
	WEATHER_DIRTY_FORECAST = 1u << 1,
	WEATHER_DIRTY_HOURLY = 1u << 2,
	WEATHER_DIRTY_LATEST = 1u << 3,
	WEATHER_DIRTY_SPC = 1u << 4,
	WEATHER_DIRTY_TRAVEL = 1u << 5,
	WEATHER_DIRTY_REGIONAL = 1u << 6,
	WEATHER_DIRTY_ALERTS = 1u << 7,
	WEATHER_DIRTY_ALMANAC = 1u << 8,
	WEATHER_DIRTY_RADAR = 1u << 9,
	WEATHER_DIRTY_ALL = (1u << 10) - 1,
} WeatherDirty;

// Copies the latest state. Safe to call every frame.
bool weather_snapshot_update(WeatherSnapshot *out, uint32_t *dirty);

// Copies the Local Radar's images for the current location if they changed
// since `*generation`, and updates it. They're too large to copy with every
// snapshot.
bool weather_radar(uint32_t *generation, RadarImages *out);
