// Port of ws4kp's Local Radar (radar.mjs, radar.ejs, _radar.scss): the
// newest composite images, stretched over the radar map and looped.
#include <grrlib.h>
#include <stdio.h>

#include "render/gfx.h"
#include "screens.h"

// .main.radar
#define MAIN_TOP 113
#define MAIN_HEIGHT 367
// GX textures are made of 4x4 blocks.
#define TEXTURE_HEIGHT ((RADAR_HEIGHT + 3) / 4 * 4)

// The header's precipitation scale, measured in Chrome. The table's collapsed
// 2px borders surround each box.
#define SCALE_CENTER 460
#define SCALE_LEFT 383
#define SCALE_TOP 60
#define SCALE_BORDER 2
#define SCALE_BOX_WIDTH 17
#define SCALE_BOX_HEIGHT 24
#define SCALE_BOXES 8

static const TextStyle title_style = { FONT_ARIAL_BOLD_38, RGBA_WHITE, true, false, 0 };
static const TextStyle precip_style = { FONT_STAR4000_24, RGBA_WHITE, true, true, 0 };
static const TextStyle time_style = { FONT_STAR4000_SMALL_32, RGBA_WHITE, true, false, 0 };

// radar.ejs repeats box-7 rather than using box-8.
static const u32 scale_colors[SCALE_BOXES] = { 0x31D216FF, 0x1C8A12FF, 0x145A0FFF, 0x0A280AFF, 0xC4B346FF,
	0xBE4813FF, 0xAB0E0EFF, 0xAB0E0EFF };

static GRRLIB_texImg *textures[RADAR_IMAGES];
static time_t texture_times[RADAR_IMAGES];
static bool texture_valid[RADAR_IMAGES];
static double cached_lat, cached_lon;
static bool cached_location_valid;

void radar_view_prepare(const WeatherSnapshot *snap, RadarView *out)
{
	// The images themselves arrive through radar_view_update().
	out->has_utc_offset = snap->has_utc_offset;
	out->utc_offset = snap->utc_offset;
	radar_map_origin(snap->location.lat, snap->location.lon, &out->map_x, &out->map_y);
	if (!cached_location_valid || cached_lat != snap->location.lat || cached_lon != snap->location.lon) {
		cached_lat = snap->location.lat;
		cached_lon = snap->location.lon;
		cached_location_valid = true;
		for (size_t i = 0; i < RADAR_IMAGES; i++)
			texture_valid[i] = false;
	}
}

void radar_view_update(const WeatherSnapshot *snap, RadarView *view)
{
	const WeatherReports *reports = &snap->reports;
	view->downloading = reports->radar_image;
	view->total = reports->radar_total;
	view->retrying = reports->radar.error[0] != 0;
	view->stale = reports->radar_stale;
	static RadarImages images; // too large for the stack
	if (!weather_radar(&view->generation, &images))
		return;

	bool old_allocated[RADAR_IMAGES];
	time_t new_times[RADAR_IMAGES];
	int slot_from[RADAR_IMAGES];
	bool needs_upload[RADAR_IMAGES];
	for (size_t i = 0; i < RADAR_IMAGES; i++)
		old_allocated[i] = textures[i] != NULL;
	for (size_t i = 0; i < images.count; i++)
		new_times[i] = images.images[i].time;
	gfx_plan_slot_reuse(old_allocated, texture_valid, texture_times, RADAR_IMAGES, new_times, images.count,
		slot_from, needs_upload);

	GRRLIB_texImg *next_textures[RADAR_IMAGES] = { 0 };
	time_t next_times[RADAR_IMAGES] = { 0 };
	bool next_valid[RADAR_IMAGES] = { 0 };
	for (size_t i = 0; i < RADAR_IMAGES; i++) {
		if (slot_from[i] >= 0) {
			next_textures[i] = textures[slot_from[i]];
			if (i < images.count && !needs_upload[i]) {
				next_times[i] = texture_times[slot_from[i]];
				next_valid[i] = true;
			}
		}
	}

	view->count = 0;
	for (size_t i = 0; i < images.count; i++) {
		if (!next_textures[i]) {
			next_textures[i] = GRRLIB_CreateEmptyTexture(RADAR_WIDTH, TEXTURE_HEIGHT);
			if (!next_textures[i] || !next_textures[i]->data) {
				GRRLIB_FreeTexture(next_textures[i]);
				next_textures[i] = NULL;
				break;
			}
			// A zero handle, so DrawPart scales about the image's middle.
			GRRLIB_SetHandle(next_textures[i], RADAR_WIDTH / 2, TEXTURE_HEIGHT / 2);
		}
		if (needs_upload[i]) {
			const RadarImage *image = &images.images[i];
			gfx_swizzle_indexed_rgba8(next_textures[i]->data, &image->pixels[0][0], image->colors,
				RADAR_WIDTH, RADAR_HEIGHT, RADAR_WIDTH);
			GRRLIB_FlushTex(next_textures[i]);
			next_times[i] = image->time;
			next_valid[i] = true;
		}
		view->times[i] = images.images[i].time;
		view->count = i + 1;
	}
	for (size_t i = 0; i < RADAR_IMAGES; i++) {
		textures[i] = next_textures[i];
		texture_times[i] = next_times[i];
		texture_valid[i] = next_valid[i];
	}
}

bool radar_view_ready(const RadarView *view)
{
	return view->count > 0 && view->has_utc_offset;
}

static void header(const RadarView *view, size_t image)
{
	gfx_text(&title_style, 155, 26, ALIGN_LEFT, "Local");
	gfx_text(&title_style, 155, 61, ALIGN_LEFT, "Radar");

	gfx_text(&precip_style, SCALE_CENTER, 32, ALIGN_CENTER, "PRECIP");
	gfx_text(&precip_style, 317, 59, ALIGN_LEFT, "Light");
	gfx_text(&precip_style, 548, 59, ALIGN_LEFT, "Heavy");
	f32 step = SCALE_BOX_WIDTH + SCALE_BORDER;
	GRRLIB_Rectangle(SCALE_LEFT, SCALE_TOP, SCALE_BOXES * step + SCALE_BORDER, SCALE_BOX_HEIGHT + 2 * SCALE_BORDER,
		RGBA_BLACK, true);
	for (int i = 0; i < SCALE_BOXES; i++)
		GRRLIB_Rectangle(SCALE_LEFT + SCALE_BORDER + i * step, SCALE_TOP + SCALE_BORDER, SCALE_BOX_WIDTH,
			SCALE_BOX_HEIGHT, scale_colors[i], true);

	if (radar_view_ready(view)) {
		char label[12];
		radar_time_label(view->times[image] + view->utc_offset, label);
		gfx_text(&time_style, SCALE_CENTER, 78, ALIGN_CENTER, label);
	}
}

void radar_view_draw(const RadarView *view, size_t image)
{
	gfx_image(IMG_BACKGROUND_4, 0, 0);
	gfx_clip(0, MAIN_TOP, SCREEN_WIDTH, MAIN_HEIGHT);
	gfx_map(MAP_RADAR, view->map_x, view->map_y, 1, 0, MAIN_TOP, SCREEN_WIDTH, MAIN_HEIGHT);
	if (radar_view_ready(view)) {
		// Stretched over the main area without smoothing, like ws4kp's canvas.
		f32 sx = (f32)SCREEN_WIDTH / RADAR_WIDTH, sy = (f32)MAIN_HEIGHT / RADAR_HEIGHT;
		GRRLIB_DrawPart(RADAR_WIDTH * (sx - 1) / 2, MAIN_TOP + RADAR_HEIGHT * (sy - 1) / 2, 0, 0, RADAR_WIDTH,
			RADAR_HEIGHT, textures[image], 0, sx, sy, RGBA_WHITE);
	}
	gfx_map(MAP_RADAR_OVERLAY, view->map_x, view->map_y, 1, 0, MAIN_TOP, SCREEN_WIDTH, MAIN_HEIGHT);
	gfx_clip_reset();
	header(view, image);
	if (!radar_view_ready(view)) {
		char progress[64] = "Waiting for radar images.";
		if (view->retrying)
			snprintf(progress, sizeof progress, "Retrying shortly.");
		else if (view->downloading)
			snprintf(progress, sizeof progress, "Downloading image %zu of %zu.", view->downloading, view->total);
		GRRLIB_Rectangle(0, MAIN_TOP, SCREEN_WIDTH, MAIN_HEIGHT, 0x001040B0, true);
		status_message_draw(view->retrying ? "Radar unavailable" : "Loading Radar", progress);
	} else if (view->stale) {
		static const TextStyle warning = { FONT_STAR4000_24, RGBA_YELLOW, true, true, 0 };
		char message[64];
		snprintf(message, sizeof message, "Radar data is at least %d minutes old", RADAR_STALE_SECONDS / 60);
		GRRLIB_Rectangle(0, MAIN_TOP, SCREEN_WIDTH, 34, 0x001040E0, true);
		gfx_text(&warning, SCREEN_WIDTH / 2, MAIN_TOP + 2, ALIGN_CENTER, message);
	}
}
