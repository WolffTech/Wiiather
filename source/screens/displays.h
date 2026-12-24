// The display rotation: each display shows one or more screens for a set
// time, and displays without data are skipped, like ws4kp's navigation.
#pragma once
#include <gctypes.h>

#include "config.h"
#include "diagnostics.h"
#include "screens.h"
#include "util/rotation.h"

extern const char *const display_names[DISPLAY_COUNT];

// Formatted data for every display, rebuilt when the weather changes.
typedef struct {
	uint32_t loading_displays;
	bool has_current;
	bool stale;
	CurrentConditionsText current;
	HourlyView hourly;
	HourlyGraphView hourly_graph;
	TravelForecastView travel;
	RegionalForecastView regional;
	LocalForecastPages local;
	ExtendedForecastView extended;
	LatestObservationsView latest_observations;
	AlmanacView almanac;
	SpcOutlookView spc_outlook;
	RadarView radar;
	HazardsView hazards;
} DisplayData;

DisplayDiagnostic displays_diagnostic(const DisplayData *data, const WeatherSnapshot *snap, const Config *config,
	DisplayId id);

void displays_prepare(const WeatherSnapshot *snap, DisplayData *out, uint32_t dirty);

// Refreshes displays that depend on the date as well as the data. Call every
// frame.
void displays_tick(const WeatherSnapshot *snap, DisplayData *data);

// Advances to the next screen when the current one's time is up, skipping
// displays hidden in `config`.
void rotation_update(Rotation *r, DisplayData *data, const Config *config, u32 now_ms, RotationCommand command);

// `rotation_ms` is the clock given to rotation_update; `now_ms` drives the
// icon animations.
void displays_draw(const Rotation *r, const DisplayData *data, const Config *config, u32 rotation_ms, u32 now_ms);

void rotation_indicator_draw(bool paused);

// Whether the current display shows the bottom bar (ws4kp's okToDrawCurrentConditions).
bool displays_scroll_visible(const Rotation *r);

// The bottom bar (ws4kp's currentweatherscroll): the most severe alert's
// crawl, then each current conditions line for 4 s, paused while hidden.
typedef struct {
	size_t item; // 0 is the hazard crawl, then the conditions lines
	bool shown;
	u32 started_ms;
	u32 paused_elapsed_ms;
} ScrollBar;

// Advances the bar, and draws it if `visible`. Without `conditions`, only
// hazard crawls show.
void scroll_bar_draw(ScrollBar *bar, const DisplayData *d, bool visible, bool conditions, u32 now_ms);
