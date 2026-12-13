// Port of ws4kp's Regional Forecast (regionalforecast.mjs, regional-forecast.ejs,
// _regional-forecast.scss): the map around the location with each site's
// observation, then its next two forecast periods.
#include <stdio.h>
#include <string.h>

#include "render/gfx.h"
#include "screens.h"
#include "weather/nws.h"

#define MAIN_TOP 90
#define MAIN_HEIGHT 310

// Offsets from each site's anchor, measured in Chrome.
#define NAME_LEFT (-40)
#define NAME_TOP (-35)
#define ICON_LEFT 4
#define ICON_TOP (-9)
#define ICON_MAX_HEIGHT 32
#define TEMP_LEFT (-40)
#define TEMP_TOP (-5)
#define TEMP_WIDTH 40

static const TextStyle name_style = { FONT_STAR4000_20, RGBA_WHITE, true, false, 0 };
static const TextStyle temp_style = { FONT_STAR4000_LARGE_28, RGBA_YELLOW, true, false, 0 };

static MapId map_id(RegionalMap map)
{
	switch (map) {
	case REGIONAL_MAP_ALASKA:
		return MAP_ALASKA;
	case REGIONAL_MAP_HAWAII:
		return MAP_HAWAII;
	case REGIONAL_MAP_CONUS:
		break;
	}
	return MAP_CONUS;
}

void regional_forecast_prepare(const RegionalForecast *regional, Units units, RegionalForecastView *out)
{
	out->map = map_id(regional->frame.map);
	out->origin_x = regional->frame.origin_x;
	out->origin_y = regional->frame.origin_y;
	// Sites without data are left off the map.
	out->count = 0;
	for (size_t s = 0; s < REGIONAL_SCREENS; s++) {
		RegionalScreen *screen = &out->screens[out->count];
		screen->count = 0;
		const RegionalPeriod *first = NULL;
		for (size_t i = 0; i < regional->count; i++) {
			const RegionalPeriod *period = regional_period(&regional->data[i], s);
			if (!period)
				continue;
			if (!first)
				first = period;
			const RegionalSite *site = &regional->sites[i];
			RegionalLabel *label = &screen->labels[screen->count++];
			memcpy(label->name, site->name, sizeof label->name);
			label->x = site->x;
			label->y = site->y;
			label->icon = nws_small_icon(period->icon_url);
			snprintf(label->temperature, sizeof label->temperature, "%d",
				units_temperature_convert(period->temperature, UNITS_US, units));
		}
		if (!first)
			continue;
		// ws4kp titles the forecasts after the first site's periods.
		screen->observations = s == 0;
		if (screen->observations)
			snprintf(screen->title_bottom, sizeof screen->title_bottom, "Observations");
		else
			snprintf(screen->title_bottom, sizeof screen->title_bottom, "%s%s",
				forecast_weekday_name(first->weekday), first->is_daytime ? "" : " Night");
		out->count++;
	}
}

static void draw_label(const RegionalLabel *label, u32 time_ms)
{
	f32 x = label->x, y = MAIN_TOP + label->y;

	// img { max-height: 32px } keeps the aspect ratio.
	IconId icon = label->icon;
	const IconAsset *a = &icon_assets[icon];
	f32 h = a->h > ICON_MAX_HEIGHT ? ICON_MAX_HEIGHT : a->h;
	gfx_icon_scaled(icon, x + ICON_LEFT, y + ICON_TOP, a->w * h / a->h, h, time_ms);

	gfx_text(&name_style, x + NAME_LEFT, y + NAME_TOP, ALIGN_LEFT, label->name);

	// Right-aligned in its box; text too wide starts at the box's left edge
	// and overflows to the right.
	const char *temp = label->temperature;
	f32 w = gfx_text_width(temp_style.font, temp);
	gfx_text(&temp_style, x + TEMP_LEFT + (w < TEMP_WIDTH ? TEMP_WIDTH - w : 0), y + TEMP_TOP, ALIGN_LEFT, temp);
}

void regional_forecast_draw(const RegionalForecastView *view, size_t screen, u32 time_ms)
{
	gfx_clip(0, MAIN_TOP, SCREEN_WIDTH, MAIN_HEIGHT);
	gfx_map(view->map, view->origin_x, view->origin_y, REGIONAL_MAP_SCALE, 0, MAIN_TOP, SCREEN_WIDTH, MAIN_HEIGHT);
	const RegionalScreen *page = &view->screens[screen];
	for (size_t i = 0; i < page->count; i++)
		draw_label(&page->labels[i], time_ms);
	gfx_clip_reset();
}
