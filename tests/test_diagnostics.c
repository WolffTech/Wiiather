#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "screens/diagnostics.h"

static Config config;
static WeatherSnapshot snap = { .status = WEATHER_READY, .has_utc_offset = true };

static DisplayDiagnostic check(DisplayId id, size_t screens, size_t items, DiagnosticState expected)
{
	DisplayDiagnostic d = display_diagnostic(&config, &snap, id, screens, items);
	assert(d.state == expected);
	assert(d.summary[0] && d.detail[0] && d.label && d.source);
	return d;
}

static void test_radar(void)
{
	FetchReport *r = &snap.reports.radar;
	check(DISPLAY_RADAR, 0, 0, DIAG_WAITING);
	assert(loading_displays(&snap) == (1u << DISPLAY_RADAR));
	fetch_begin(r, 100, 600);
	snap.reports.radar_image = 4;
	snap.reports.radar_total = 6;
	DisplayDiagnostic d = check(DISPLAY_RADAR, 0, 0, DIAG_LOADING);
	assert(strstr(d.summary, "4 of 6"));
	fetch_finish(r, 115, "TLS read timed out");
	d = check(DISPLAY_RADAR, 0, 0, DIAG_FAILED);
	assert(strstr(d.detail, "4 of 6") && strstr(d.detail, "timed out"));
	assert(d.attempted == 100 && !d.succeeded && d.next == 700);
	d = check(DISPLAY_RADAR, RADAR_STEPS, 3, DIAG_PARTIAL);
	assert(d.in_rotation && strstr(d.summary, "3 of 6") && strstr(d.detail, "timed out"));

	fetch_begin(r, 700, 600);
	fetch_finish(r, 720, NULL);
	d = check(DISPLAY_RADAR, RADAR_STEPS, RADAR_IMAGES, DIAG_READY);
	assert(d.succeeded == 720 && !strstr(d.detail, "timed out"));
	snap.reports.radar_stale = true;
	d = check(DISPLAY_RADAR, RADAR_STEPS, RADAR_IMAGES, DIAG_OLDER);
	assert(d.in_rotation && strstr(d.summary, "20 minutes"));
	snap.reports.radar_stale = false;
	fetch_begin(r, 1300, 600);
	fetch_finish(r, 1320, "HTTP 503");
	d = check(DISPLAY_RADAR, RADAR_STEPS, RADAR_IMAGES, DIAG_OLDER);
	assert(d.succeeded == 720 && d.attempted == 1300 && strstr(d.detail, "503"));
	strcpy(snap.point.state, "AK");
	assert(!(loading_displays(&snap) & (1u << DISPLAY_RADAR)));
	check(DISPLAY_RADAR, 0, 0, DIAG_SKIPPED);
	strcpy(snap.point.state, "MI");
}

static void test_outlook(void)
{
	FetchReport *days = snap.reports.spc;
	for (size_t i = 0; i < SPC_DAYS; i++) {
		fetch_begin(&days[i], 100 + i, 300);
		fetch_finish(&days[i], 110 + i, "HTTP 503");
	}
	check(DISPLAY_SPC_OUTLOOK, 0, 0, DIAG_FAILED);
	for (size_t i = 0; i < 2; i++) {
		fetch_begin(&days[i], 500 + i, 3600);
		fetch_finish(&days[i], 510 + i, NULL);
	}
	DisplayDiagnostic d = check(DISPLAY_SPC_OUTLOOK, 0, 2, DIAG_PARTIAL);
	assert(!d.in_rotation && strstr(d.detail, "Day 3") && d.next == 402);
	d = check(DISPLAY_SPC_OUTLOOK, 1, 2, DIAG_PARTIAL);
	assert(d.in_rotation);
	fetch_begin(&days[2], 520, 3600);
	assert(!(loading_displays(&snap) & (1u << DISPLAY_SPC_OUTLOOK)));
	check(DISPLAY_SPC_OUTLOOK, 0, 2, DIAG_LOADING);
	fetch_finish(&days[2], 530, NULL);
	d = check(DISPLAY_SPC_OUTLOOK, 0, 3, DIAG_SKIPPED);
	assert(d.succeeded == 530 && d.next == 4100);
	check(DISPLAY_SPC_OUTLOOK, 1, 3, DIAG_READY);
}

static void test_regional(void)
{
	FetchReport *obs = &snap.reports.regional_observations;
	FetchReport *forecast = &snap.reports.regional_forecasts;
	snap.regional.count = 2;
	fetch_begin(obs, 100, 600);
	fetch_begin(forecast, 105, 3600);
	fetch_round_result(obs, 110, true, false);
	fetch_round_result(forecast, 115, false, false);
	check(DISPLAY_REGIONAL, 1, 0, DIAG_LOADING);
	fetch_round_result(obs, 120, true, true);
	fetch_round_result(forecast, 125, false, true);
	DisplayDiagnostic d = check(DISPLAY_REGIONAL, 1, 0, DIAG_PARTIAL);
	assert(strstr(d.summary, "forecast") && d.next == 700);
	fetch_begin(forecast, 3705, 3600);
	fetch_round_result(forecast, 3710, true, false);
	fetch_round_result(forecast, 3715, true, true);
	d = check(DISPLAY_REGIONAL, 3, 0, DIAG_READY);
	assert(strstr(d.summary, "3 pages"));
}

static void test_shared_sources(void)
{
	fetch_begin(&snap.reports.forecast, 100, 1800);
	uint32_t forecasts = (1u << DISPLAY_LOCAL) | (1u << DISPLAY_EXTENDED);
	assert((loading_displays(&snap) & forecasts) == forecasts);
	fetch_finish(&snap.reports.forecast, 110, NULL);
	assert(!(loading_displays(&snap) & forecasts));
	check(DISPLAY_LOCAL, 2, 0, DIAG_READY);
	check(DISPLAY_EXTENDED, 0, 0, DIAG_FAILED);
	config_set_display_shown(&config, DISPLAY_EXTENDED, false);
	check(DISPLAY_EXTENDED, 2, 0, DIAG_OFF);
	snap.hidden_displays = config.hidden_displays;
	config_set_display_shown(&config, DISPLAY_EXTENDED, true);
	check(DISPLAY_EXTENDED, 2, 0, DIAG_WAITING);
	snap.hidden_displays = 0;
	check(DISPLAY_EXTENDED, 2, 0, DIAG_READY);

	fetch_begin(&snap.reports.alerts, 100, 60);
	fetch_finish(&snap.reports.alerts, 110, NULL);
	check(DISPLAY_HAZARDS, 0, 0, DIAG_SKIPPED);
	snap.alerts.count = 1;
	check(DISPLAY_HAZARDS, 1, 0, DIAG_READY);
	DisplayDiagnostic d = check(DISPLAY_HAZARDS, 0, 0, DIAG_SKIPPED);
	assert(strstr(d.summary, "already shown"));
	fetch_begin(&snap.reports.alerts, 160, 60);
	fetch_finish(&snap.reports.alerts, 170, "HTTP 503");
	check(DISPLAY_HAZARDS, 0, 0, DIAG_FAILED);
}

static void test_cached_data(void)
{
	FetchReport *travel = &snap.reports.travel;
	fetch_begin(travel, 100, 3600);
	fetch_round_result(travel, 105, true, false);
	fetch_round_result(travel, 111, false, true);
	DisplayDiagnostic d = check(DISPLAY_TRAVEL, 1, TRAVEL_CITY_COUNT, DIAG_PARTIAL);
	assert(d.in_rotation && d.succeeded == 105 && !travel->loading);

	fetch_begin(&snap.reports.hourly, 100, 1800);
	fetch_finish(&snap.reports.hourly, 105, NULL);
	check(DISPLAY_HOURLY, 1, 24, DIAG_READY);
	check(DISPLAY_HOURLY_GRAPH, 1, 36, DIAG_READY);
	snap.has_utc_offset = false;
	check(DISPLAY_HOURLY_GRAPH, 0, 0, DIAG_WAITING);
	check(DISPLAY_ALMANAC, 0, 0, DIAG_WAITING);
	snap.has_utc_offset = true;
	check(DISPLAY_ALMANAC, 1, 0, DIAG_READY);

	fetch_begin(&snap.reports.current, 200, 600);
	fetch_finish(&snap.reports.current, 205, NULL);
	snap.observation.stale = true;
	check(DISPLAY_CURRENT, 1, 0, DIAG_OLDER);
}

int main(void)
{
	test_radar();
	test_outlook();
	test_regional();
	test_shared_sources();
	test_cached_data();
	puts("all tests passed");
}
