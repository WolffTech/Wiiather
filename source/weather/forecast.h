// NWS 12-hour forecast periods and ws4kp's Local/Extended/Travel Forecast
// shaping (localforecast.mjs, extendedforecast.mjs, travelforecast.mjs). Pure
// logic, testable on the host.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include "units.h"
#include "util/scroll_timing.h"

#define FORECAST_MAX_PERIODS 14

typedef struct {
	char name[32]; // "This Afternoon"
	char weekday[4]; // "Thu", from the start time's local date
	time_t end; // UTC
	bool is_daytime;
	bool has_temperature;
	int temperature; // in the forecast's units
	char short_forecast[64];
	char detailed_forecast[512];
	char icon_url[160];
} ForecastPeriod;

typedef struct {
	Units units; // of the temperatures and the text
	size_t count;
	ForecastPeriod periods[FORECAST_MAX_PERIODS];
} Forecast;

// Drops periods that ended at or before `now` (UTC), keeping order.
bool forecast_drop_expired(Forecast *f, time_t now);

// "Thu" for an ISO 8601 timestamp's own calendar date, or "" if unparseable.
void forecast_weekday(const char *iso_time, char out[4]);

// "Thursday" for "Thu", or "" if unknown.
const char *forecast_weekday_name(const char *weekday);

// Local Forecast shows the first six periods as "Name...Text".
#define LOCAL_FORECAST_PERIODS 6
void forecast_local_text(const ForecastPeriod *p, char *out, size_t out_len);

typedef struct {
	char weekday[4];
	char icon_url[160];
	char text[24];
	bool has_low, has_high;
	int low, high;
} ExtendedDay;

// Pairs day and night periods into days, skipping a leading night period.
size_t forecast_extended_days(const Forecast *f, ExtendedDay *out, size_t max);

// ws4kp's two-word summary: "Chance Showers And Thunderstorms" -> "Showers T'Storms".
void forecast_shorten(const char *text, char *out, size_t out_len);

typedef struct {
	char weekday[4]; // of the daytime period
	char icon_url[160]; // the daytime period's
	int high, low;
	time_t end;
} TravelDay;

// The first daytime period's high and the following night's low, skipping a
// leading night period. False if either is missing.
bool forecast_travel_day(const Forecast *f, TravelDay *out);

// Travel Forecast shows a list that fits for 5 s.
#define TRAVEL_SCROLL_TIMING ((ScrollTiming){ 75, 75, 125 })
