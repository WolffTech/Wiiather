#include "displays.h"

#include <grrlib.h>

#define CURRENT_CONDITIONS_MS 9000 // ws4kp's default baseDelay
#define EXTENDED_SCREEN_MS 9000
#define LATEST_OBSERVATIONS_MS 9000
#define ALMANAC_MS 9000
#define HOURLY_GRAPH_MS 9000
#define REGIONAL_SCREEN_MS 9000
#define SPC_OUTLOOK_MS 9000

const char *const display_names[DISPLAY_COUNT] = {
	[DISPLAY_HAZARDS] = "Hazards",
	[DISPLAY_CURRENT] = "Current Conditions",
	[DISPLAY_LATEST_OBSERVATIONS] = "Latest Obs.",
	[DISPLAY_HOURLY] = "Hourly Forecast",
	[DISPLAY_HOURLY_GRAPH] = "Hourly Graph",
	[DISPLAY_TRAVEL] = "Travel Forecast",
	[DISPLAY_REGIONAL] = "Regional Forecast",
	[DISPLAY_LOCAL] = "Local Forecast",
	[DISPLAY_EXTENDED] = "Extended Forecast",
	[DISPLAY_ALMANAC] = "Almanac",
	[DISPLAY_SPC_OUTLOOK] = "SPC Outlook",
	[DISPLAY_RADAR] = "Local Radar",
};

typedef struct {
	size_t (*screen_count)(const DisplayData *d);
	u32 (*screen_ms)(const DisplayData *d, size_t screen);
	void (*draw)(const DisplayData *d, size_t screen, u32 time_ms);
} Display;

// Rotation time since the screen started, for displays that animate from their
// start. It runs at the Speed setting's rate, unlike the icon animations.
static u32 screen_elapsed_ms;

static size_t hazards_count(const DisplayData *d)
{
	return d->hazards.shown_count > 0;
}

static u32 hazards_screen_ms(const DisplayData *d, size_t screen)
{
	return hazards_ms(&d->hazards);
}

static void hazards_display_draw(const DisplayData *d, size_t screen, u32 time_ms)
{
	hazards_draw(&d->hazards, screen_elapsed_ms);
}

static size_t current_count(const DisplayData *d)
{
	return d->has_current;
}

static u32 current_ms(const DisplayData *d, size_t screen)
{
	return CURRENT_CONDITIONS_MS;
}

static void current_draw(const DisplayData *d, size_t screen, u32 time_ms)
{
	gfx_image(IMG_BACKGROUND_1, 0, 0);
	header_draw(d->stale ? "Recent" : "Current", "Conditions", true);
	current_conditions_draw(&d->current, time_ms);
}

static size_t latest_observations_count(const DisplayData *d)
{
	return d->latest_observations.count > 0;
}

static u32 latest_observations_ms(const DisplayData *d, size_t screen)
{
	return LATEST_OBSERVATIONS_MS;
}

static void latest_observations_screen(const DisplayData *d, size_t screen, u32 time_ms)
{
	gfx_image(IMG_BACKGROUND_1, 0, 0);
	header_draw("Latest", "Observations", true);
	latest_observations_draw(&d->latest_observations);
}

static size_t hourly_count(const DisplayData *d)
{
	return d->hourly.count > 0;
}

static u32 hourly_ms(const DisplayData *d, size_t screen)
{
	return hourly_view_ms(&d->hourly);
}

static void hourly_draw(const DisplayData *d, size_t screen, u32 time_ms)
{
	gfx_image(IMG_BACKGROUND_1, 0, 0);
	header_draw("Hourly Forecast", NULL, false);
	hourly_view_draw(&d->hourly, screen_elapsed_ms, time_ms);
}

static size_t hourly_graph_count(const DisplayData *d)
{
	return d->hourly_graph.ready;
}

static u32 hourly_graph_ms(const DisplayData *d, size_t screen)
{
	return HOURLY_GRAPH_MS;
}

static void hourly_graph_draw(const DisplayData *d, size_t screen, u32 time_ms)
{
	gfx_image(IMG_BACKGROUND_1_CHART, 0, 0);
	header_title_draw("Hourly Graph", NULL);
	hourly_graph_view_draw(&d->hourly_graph);
}

static size_t travel_count(const DisplayData *d)
{
	return d->travel.count > 0;
}

static u32 travel_ms(const DisplayData *d, size_t screen)
{
	return travel_forecast_ms(&d->travel);
}

static void travel_draw(const DisplayData *d, size_t screen, u32 time_ms)
{
	gfx_image(IMG_BACKGROUND_1, 0, 0);
	header_draw("Travel Forecast", d->travel.title_bottom, false);
	travel_forecast_draw(&d->travel, screen_elapsed_ms, time_ms);
}

static size_t regional_count(const DisplayData *d)
{
	return d->regional.count;
}

static u32 regional_ms(const DisplayData *d, size_t screen)
{
	return REGIONAL_SCREEN_MS;
}

static void regional_draw(const DisplayData *d, size_t screen, u32 time_ms)
{
	gfx_image(IMG_BACKGROUND_1, 0, 0);
	const RegionalScreen *page = &d->regional.screens[screen];
	header_draw(page->observations ? "Regional" : "Forecast for", page->title_bottom, false);
	regional_forecast_draw(&d->regional, screen, time_ms);
}

static size_t local_count(const DisplayData *d)
{
	return d->local.page_count;
}

static u32 local_ms(const DisplayData *d, size_t screen)
{
	return local_forecast_page_ms(&d->local, screen);
}

static void local_draw(const DisplayData *d, size_t screen, u32 time_ms)
{
	gfx_image(IMG_BACKGROUND_1, 0, 0);
	header_draw("Local", "Forecast", true);
	local_forecast_draw(&d->local, screen);
}

static size_t extended_count(const DisplayData *d)
{
	return d->extended.count ? EXTENDED_SCREENS : 0;
}

static u32 extended_ms(const DisplayData *d, size_t screen)
{
	return EXTENDED_SCREEN_MS;
}

static void extended_draw(const DisplayData *d, size_t screen, u32 time_ms)
{
	gfx_image(IMG_BACKGROUND_2, 0, 0);
	header_draw("Extended", "Forecast", false);
	extended_forecast_draw(&d->extended, screen, time_ms);
}

static size_t almanac_count(const DisplayData *d)
{
	return d->almanac.ready;
}

static u32 almanac_ms(const DisplayData *d, size_t screen)
{
	return ALMANAC_MS;
}

static void almanac_draw(const DisplayData *d, size_t screen, u32 time_ms)
{
	gfx_image(IMG_BACKGROUND_3, 0, 0);
	header_draw("Almanac", NULL, false);
	almanac_view_draw(&d->almanac);
}

static size_t spc_outlook_count(const DisplayData *d)
{
	return d->spc_outlook.ready;
}

static u32 spc_outlook_ms(const DisplayData *d, size_t screen)
{
	return SPC_OUTLOOK_MS;
}

static void spc_outlook_draw(const DisplayData *d, size_t screen, u32 time_ms)
{
	gfx_image(IMG_BACKGROUND_6, 0, 0);
	header_draw("Storm Prediction", "Center Outlook", false);
	spc_outlook_view_draw(&d->spc_outlook);
}

static size_t radar_count(const DisplayData *d)
{
	return radar_view_ready(&d->radar) ? RADAR_STEPS : 0;
}

static u32 radar_ms(const DisplayData *d, size_t screen)
{
	return radar_step_ms(screen);
}

static void radar_draw(const DisplayData *d, size_t screen, u32 time_ms)
{
	radar_view_draw(&d->radar, radar_step_image(screen, d->radar.count));
}

// ws4kp's order, limited to the displays ported so far.
static const Display displays[DISPLAY_COUNT] = {
	[DISPLAY_HAZARDS] = { hazards_count, hazards_screen_ms, hazards_display_draw },
	[DISPLAY_CURRENT] = { current_count, current_ms, current_draw },
	[DISPLAY_LATEST_OBSERVATIONS] = { latest_observations_count, latest_observations_ms, latest_observations_screen },
	[DISPLAY_HOURLY] = { hourly_count, hourly_ms, hourly_draw },
	[DISPLAY_HOURLY_GRAPH] = { hourly_graph_count, hourly_graph_ms, hourly_graph_draw },
	[DISPLAY_TRAVEL] = { travel_count, travel_ms, travel_draw },
	[DISPLAY_REGIONAL] = { regional_count, regional_ms, regional_draw },
	[DISPLAY_LOCAL] = { local_count, local_ms, local_draw },
	[DISPLAY_EXTENDED] = { extended_count, extended_ms, extended_draw },
	[DISPLAY_ALMANAC] = { almanac_count, almanac_ms, almanac_draw },
	[DISPLAY_SPC_OUTLOOK] = { spc_outlook_count, spc_outlook_ms, spc_outlook_draw },
	[DISPLAY_RADAR] = { radar_count, radar_ms, radar_draw },
};

// Hidden displays have no screens, so the rotation skips them like
// displays without data.
static size_t screen_count(const DisplayData *data, DisplayId id, const Config *config)
{
	return config_display_shown(config, id) ? displays[id].screen_count(data) : 0;
}

DisplayDiagnostic displays_diagnostic(const DisplayData *data, const WeatherSnapshot *snap, const Config *config,
	DisplayId id)
{
	size_t items = 0;
	switch (id) {
	case DISPLAY_LATEST_OBSERVATIONS:
		items = data->latest_observations.count;
		break;
	case DISPLAY_HOURLY:
		items = data->hourly.count;
		break;
	case DISPLAY_HOURLY_GRAPH:
		items = data->hourly_graph.ready ? data->hourly_graph.graph.count : 0;
		break;
	case DISPLAY_TRAVEL:
		items = data->travel.count;
		break;
	case DISPLAY_SPC_OUTLOOK:
		for (size_t i = 0; i < SPC_DAYS; i++)
			items += data->spc_outlook.rows[i].available;
		break;
	case DISPLAY_RADAR:
		items = data->radar.count;
		break;
	default:
		break;
	}
	return display_diagnostic(config, snap, id, screen_count(data, id, config), items);
}

void displays_prepare(const WeatherSnapshot *snap, DisplayData *out, uint32_t dirty)
{
	if (dirty & WEATHER_DIRTY_CURRENT) {
		out->has_current = snap->status == WEATHER_READY;
		out->stale = snap->observation.stale;
		if (out->has_current)
			format_current_conditions(&snap->observation, snap->units, &out->current);
	}
	if (dirty & WEATHER_DIRTY_FORECAST) {
		if (snap->has_forecast) {
			local_forecast_prepare(&snap->forecast, &out->local);
			extended_forecast_prepare(&snap->forecast, snap->units, &out->extended);
		} else {
			out->local.page_count = 0;
			out->extended.count = 0;
		}
	}
	if (dirty & WEATHER_DIRTY_HOURLY) {
		hourly_view_prepare(snap, &out->hourly);
		hourly_graph_view_prepare(snap, &out->hourly_graph);
	}
	if (dirty & WEATHER_DIRTY_TRAVEL)
		travel_forecast_prepare(&snap->travel, snap->units, &out->travel);
	if (dirty & WEATHER_DIRTY_REGIONAL)
		regional_forecast_prepare(&snap->regional, snap->units, &out->regional);
	if (dirty & WEATHER_DIRTY_LATEST) {
		if (snap->has_latest_observations)
			latest_observations_prepare(&snap->latest_observations, snap->units, &out->latest_observations);
		else
			out->latest_observations.count = 0;
	}
	if (dirty & WEATHER_DIRTY_ALMANAC)
		almanac_view_prepare(snap, &out->almanac);
	if (dirty & WEATHER_DIRTY_SPC)
		spc_outlook_view_prepare(snap, &out->spc_outlook);
	if (dirty & WEATHER_DIRTY_RADAR)
		radar_view_prepare(snap, &out->radar);
	if (dirty & WEATHER_DIRTY_ALERTS)
		hazards_prepare(snap, &out->hazards);
}

void displays_tick(const WeatherSnapshot *snap, DisplayData *data)
{
	if (almanac_view_outdated(&data->almanac))
		almanac_view_prepare(snap, &data->almanac);
	if (hourly_view_outdated(&data->hourly))
		hourly_view_prepare(snap, &data->hourly);
	if (hourly_graph_view_outdated(&data->hourly_graph))
		hourly_graph_view_prepare(snap, &data->hourly_graph);
	data->loading_displays = loading_displays(snap);
	radar_view_update(snap, &data->radar);
}

static size_t display_screen_count(DisplayId id, const void *ctx)
{
	return displays[id].screen_count(ctx);
}

static uint32_t display_screen_ms(DisplayId id, size_t screen, const void *ctx)
{
	return displays[id].screen_ms(ctx, screen);
}

static void display_on_finish(DisplayId id, void *ctx)
{
	DisplayData *data = ctx;
	// ws4kp shows alerts once, until they change or ten fetches pass.
	if (id == DISPLAY_HAZARDS)
		hazards_mark_viewed(&data->hazards);
}

void rotation_update(Rotation *r, DisplayData *data, const Config *config, u32 now_ms, RotationCommand command)
{
	static const RotationCallbacks callbacks = {
		display_screen_count,
		display_screen_ms,
		display_on_finish,
	};
	RotationInput input = {
		.command = command,
		.new_alert = data->hazards.new_alert && data->hazards.shown_count > 0,
		.loading_displays = data->loading_displays,
	};
	data->hazards.new_alert = false;
	rotation_step(r, config, now_ms, input, &callbacks, data);
}

void rotation_indicator_draw(bool paused)
{
	const f32 x = SCREEN_WIDTH - 51;
	const f32 y = SCREEN_HEIGHT - 56;
	GRRLIB_Rectangle(x, y, 26, 26, 0x001040FF, true);
	GRRLIB_Rectangle(x, y, 26, 26, RGBA_WHITE, false);
	if (paused) {
		GRRLIB_Rectangle(x + 7, y + 6, 4, 14, RGBA_YELLOW, true);
		GRRLIB_Rectangle(x + 15, y + 6, 4, 14, RGBA_YELLOW, true);
	} else {
		guVector triangle[] = { { x + 8, y + 5, 0 }, { x + 21, y + 13, 0 }, { x + 8, y + 21, 0 } };
		u32 colors[] = { RGBA_YELLOW, RGBA_YELLOW, RGBA_YELLOW };
		GRRLIB_NGoneFilled(triangle, colors, 3);
	}
}

void displays_draw(const Rotation *r, const DisplayData *data, const Config *config, u32 rotation_ms, u32 now_ms)
{
	if (r->waiting && r->display == r->selected) {
		if (r->display == DISPLAY_RADAR)
			radar_view_draw(&data->radar, 0);
		else {
			gfx_image(IMG_BACKGROUND_1, 0, 0);
			header_draw("Wiiather", NULL, false);
			status_message_draw(display_names[r->display], "Downloading weather data.");
		}
		header_logo_draw();
		return;
	}
	if (r->active && r->screen < screen_count(data, r->display, config)) {
		const Display *d = &displays[r->display];
		screen_elapsed_ms = rotation_ms - r->started_ms;
		d->draw(data, r->screen, now_ms);
		// Hazards fill the screen without a header.
		if (d->draw != hazards_display_draw)
			header_logo_draw();
		return;
	}
	gfx_image(IMG_BACKGROUND_1, 0, 0);
	header_draw("Wiiather", NULL, false);
	status_message_draw("No display data available",
		"None of your enabled displays have data right now. Press A to open Settings.");
	header_logo_draw();
}

bool displays_scroll_visible(const Rotation *r)
{
	// Hazards and the radar fill the screen; ws4kp sets
	// okToDrawCurrentConditions = false.
	return rotation_scroll_visible(r);
}
