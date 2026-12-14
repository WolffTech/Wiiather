#include "diagnostics.h"

#include <stdio.h>

uint32_t loading_displays(const WeatherSnapshot *snap)
{
	const WeatherReports *r = &snap->reports;
	uint32_t loading = 0;
	if (r->latest.loading)
		loading |= 1u << DISPLAY_LATEST_OBSERVATIONS;
	if (r->hourly.loading)
		loading |= (1u << DISPLAY_HOURLY) | (1u << DISPLAY_HOURLY_GRAPH);
	if (r->forecast.loading)
		loading |= (1u << DISPLAY_LOCAL) | (1u << DISPLAY_EXTENDED);
	if (r->travel.loading)
		loading |= 1u << DISPLAY_TRAVEL;
	if (r->regional_observations.loading || r->regional_forecasts.loading)
		loading |= 1u << DISPLAY_REGIONAL;
	if (radar_supported(snap->point.state) && (!r->radar.attempted || r->radar.loading || r->radar.error[0]))
		loading |= 1u << DISPLAY_RADAR;
	return loading;
}

static const char *source_name(DisplayId id)
{
	switch (id) {
	case DISPLAY_RADAR:
		return "Iowa Environmental Mesonet";
	case DISPLAY_SPC_OUTLOOK:
		return "NOAA Storm Prediction Center";
	case DISPLAY_ALMANAC:
		return "Calculated on this Wii";
	default:
		return "National Weather Service";
	}
}

static DisplayDiagnostic status(DisplayDiagnostic d, DiagnosticState state, const char *label, const char *summary)
{
	d.state = state;
	d.label = label;
	snprintf(d.summary, sizeof d.summary, "%s", summary);
	if (!d.detail[0])
		snprintf(d.detail, sizeof d.detail, "%s", summary);
	return d;
}

static void include_times(DisplayDiagnostic *d, const FetchReport *r)
{
	if (r->attempted > d->attempted)
		d->attempted = r->attempted;
	if (r->succeeded > d->succeeded)
		d->succeeded = r->succeeded;
	if (r->next && (!d->next || r->next < d->next))
		d->next = r->next;
}

static DisplayDiagnostic outlook(DisplayDiagnostic d, const WeatherReports *reports, size_t days)
{
	size_t failed = 0;
	bool loading = false;
	for (size_t i = 0; i < SPC_DAYS; i++) {
		const FetchReport *r = &reports->spc[i];
		include_times(&d, r);
		loading |= r->loading;
		if (r->error[0] && !failed) {
			failed = i + 1;
			snprintf(d.detail, sizeof d.detail, "Day %zu: %s", failed, r->error);
		}
	}
	if (loading)
		return status(d, DIAG_LOADING, "Loading", "Checking the three outlook days.");
	if (failed && !days)
		return status(d, DIAG_FAILED, "Failed", "No usable outlook days.");
	if (!d.attempted)
		return status(d, DIAG_WAITING, "Waiting", "Waiting for the first outlook check.");
	if (failed || days != SPC_DAYS) {
		char summary[64];
		snprintf(summary, sizeof summary, "%zu of %d days available. %s", days, SPC_DAYS,
			d.in_rotation ? "In rotation." : "Skipped.");
		return status(d, days == SPC_DAYS ? DIAG_OLDER : DIAG_PARTIAL,
			days == SPC_DAYS ? "Older data" : "Incomplete", summary);
	}
	if (!d.in_rotation)
		return status(d, DIAG_SKIPPED, "No local risk", "Outside all 3 days' SPC risk areas.");
	return status(d, DIAG_READY, "Ready", "Local risk on at least one day.");
}

static DisplayDiagnostic regional(DisplayDiagnostic d, const WeatherSnapshot *snap, size_t pages)
{
	const FetchReport *obs = &snap->reports.regional_observations;
	const FetchReport *forecast = &snap->reports.regional_forecasts;
	include_times(&d, obs);
	include_times(&d, forecast);
	if (!d.attempted)
		return status(d, DIAG_WAITING, "Waiting", "Waiting for regional sites.");
	if (obs->loading || forecast->loading) {
		snprintf(d.detail, sizeof d.detail, "Received %zu observations and %zu forecasts for %zu sites.",
			obs->received, forecast->received, snap->regional.count);
		return status(d, DIAG_LOADING, "Loading", "Updating regional maps.");
	}
	if (pages == 0)
		return status(d, DIAG_FAILED, "Unavailable", "No sites have usable map data.");
	if (obs->error[0] && forecast->error[0])
		return status(d, DIAG_OLDER, "Older data", "Both map updates failed.");
	if (forecast->error[0])
		return status(d, DIAG_PARTIAL, "Incomplete", "Regional forecast update failed.");
	if (obs->error[0])
		return status(d, DIAG_PARTIAL, "Incomplete", "Regional observation update failed.");
	if (pages < REGIONAL_SCREENS)
		return status(d, DIAG_PARTIAL, "Incomplete", "Some map pages have no current data.");
	snprintf(d.detail, sizeof d.detail, "%zu observations, %zu forecasts. Wait on the map to see all 3 pages.",
		obs->received, forecast->received);
	return status(d, DIAG_READY, "Ready", "3 pages. Right skips the forecast maps.");
}

DisplayDiagnostic display_diagnostic(const Config *config, const WeatherSnapshot *snap, DisplayId id,
	size_t screens, size_t items)
{
	DisplayDiagnostic d = { .source = source_name(id) };
	const WeatherReports *r = &snap->reports;
	if (!config_display_shown(config, id))
		return status(d, DIAG_OFF, "Off", "Turn on under Settings > Displays.");
	if (snap->hidden_displays & (1u << id))
		return status(d, DIAG_WAITING, "Waiting", "Close Settings to apply changes.");
	if (id != DISPLAY_CURRENT && snap->status != WEATHER_READY) {
		snprintf(d.detail, sizeof d.detail, "%.100s", snap->message);
		return status(d, DIAG_WAITING, "Waiting", "Rotation needs current conditions.");
	}
	d.in_rotation = screens > 0 && snap->status == WEATHER_READY;
	if (id == DISPLAY_ALMANAC)
		return screens ? status(d, DIAG_READY, "Ready", "Sun and moon data calculated locally.") :
			status(d, DIAG_WAITING, "Waiting", "Waiting for the local time offset.");
	if (id == DISPLAY_SPC_OUTLOOK)
		return outlook(d, r, items);
	if (id == DISPLAY_REGIONAL)
		return regional(d, snap, screens);
	if (id == DISPLAY_RADAR && !radar_supported(snap->point.state))
		return status(d, DIAG_SKIPPED, "Unsupported", "Radar excludes Alaska and Hawaii.");

	const FetchReport *report;
	char summary[64];
	switch (id) {
	case DISPLAY_CURRENT:
		report = &r->current;
		snprintf(summary, sizeof summary, "Observation from %s.", snap->observation.station_id);
		break;
	case DISPLAY_HAZARDS:
		report = &r->alerts;
		snprintf(summary, sizeof summary, "Active alerts: %zu", snap->alerts.count);
		break;
	case DISPLAY_LATEST_OBSERVATIONS:
		report = &r->latest;
		snprintf(summary, sizeof summary, "Reporting stations: %zu", items);
		break;
	case DISPLAY_HOURLY:
	case DISPLAY_HOURLY_GRAPH:
		report = &r->hourly;
		snprintf(summary, sizeof summary, "Forecast hours: %zu", items);
		break;
	case DISPLAY_TRAVEL:
		report = &r->travel;
		snprintf(summary, sizeof summary, "%zu of %d cities available.", items, TRAVEL_CITY_COUNT);
		break;
	case DISPLAY_LOCAL:
	case DISPLAY_EXTENDED:
		report = &r->forecast;
		snprintf(summary, sizeof summary, "Forecast pages: %zu", screens);
		break;
	case DISPLAY_RADAR:
		report = &r->radar;
		snprintf(summary, sizeof summary, "Radar images in loop: %zu", items);
		break;
	default:
		return status(d, DIAG_OFF, "Off", "Unknown display.");
	}
	include_times(&d, report);
	if (report->loading) {
		if (id == DISPLAY_RADAR && r->radar_image)
			snprintf(summary, sizeof summary, "Downloading image %zu of %zu.", r->radar_image, r->radar_total);
		else if (id != DISPLAY_TRAVEL)
			snprintf(summary, sizeof summary, "%s", id == DISPLAY_RADAR ?
				"Checking the radar archive." : "Fetching weather data.");
		return status(d, DIAG_LOADING, screens ? "Updating" : "Loading", summary);
	}
	if (report->error[0]) {
		if (id == DISPLAY_RADAR && r->radar_image) {
			snprintf(summary, sizeof summary, "Image %zu of %zu failed.", r->radar_image, r->radar_total);
			snprintf(d.detail, sizeof d.detail, "Image %zu of %zu: %s", r->radar_image, r->radar_total, report->error);
		} else {
			snprintf(summary, sizeof summary, "%s", screens ? "Update failed. Showing older data." :
				"Could not load weather data.");
			snprintf(d.detail, sizeof d.detail, "%s", report->error);
		}
		if (id == DISPLAY_RADAR && screens && items < RADAR_IMAGES && !r->radar_stale) {
			snprintf(summary, sizeof summary, "Showing %zu of %d images. Retrying.", items, RADAR_IMAGES);
			return status(d, DIAG_PARTIAL, "Incomplete", summary);
		}
		return status(d, screens ? DIAG_OLDER : DIAG_FAILED, screens ? "Older data" : "Failed", summary);
	}
	if (!report->attempted)
		return status(d, DIAG_WAITING, "Waiting", "Waiting for the first update.");
	if (id == DISPLAY_HAZARDS && !screens)
		return status(d, DIAG_SKIPPED, snap->alerts.count ? "Viewed" : "No alerts", snap->alerts.count ?
			"Active alerts already shown." : "No active alerts.");
	if ((id == DISPLAY_HOURLY || id == DISPLAY_HOURLY_GRAPH || id == DISPLAY_RADAR) && !snap->has_utc_offset)
		return status(d, DIAG_WAITING, "Waiting", "Waiting for the local time offset.");
	if (!screens)
		return status(d, DIAG_FAILED, "Unavailable", id == DISPLAY_RADAR ?
			"Could not prepare radar images." : "No usable data for this display.");
	if (id == DISPLAY_CURRENT && snap->observation.stale) {
		snprintf(summary, sizeof summary, "Observation is over %d minutes old.", OBS_STALE_SECONDS / 60);
		return status(d, DIAG_OLDER, "Older data", summary);
	}
	if (id == DISPLAY_RADAR && r->radar_stale) {
		snprintf(summary, sizeof summary, "Newest radar image is at least %d minutes old.", RADAR_STALE_SECONDS / 60);
		return status(d, DIAG_OLDER, "Older data", summary);
	}
	if (id == DISPLAY_RADAR && items < RADAR_IMAGES)
		return status(d, DIAG_PARTIAL, "Incomplete", summary);
	if (id == DISPLAY_TRAVEL && (items < TRAVEL_CITY_COUNT || report->received < TRAVEL_CITY_COUNT)) {
		snprintf(d.detail, sizeof d.detail, "Updated %zu of %d cities. %zu have usable forecasts.",
			report->received, TRAVEL_CITY_COUNT, items);
		return status(d, DIAG_PARTIAL, "Incomplete", summary);
	}
	return status(d, DIAG_READY, "Ready", summary);
}
