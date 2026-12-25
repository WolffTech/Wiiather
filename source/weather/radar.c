#include "radar.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

bool radar_supported(const char *state)
{
	return strcmp(state, "AK") && strcmp(state, "HI");
}

void radar_url(time_t time, char out[RADAR_URL_SIZE])
{
	struct tm tm;
	gmtime_r(&time, &tm);
	strftime(out, RADAR_URL_SIZE,
		"https://mesonet.agron.iastate.edu/archive/data/%Y/%m/%d/GIS/uscomp/n0r_%Y%m%d%H%M.png", &tm);
}

time_t radar_newest(const RadarImages *cache, time_t now)
{
	time_t newest = now - now % RADAR_INTERVAL_SECONDS;
	time_t cached = cache->count ? cache->images[cache->count - 1].time : 0;
	return cached > newest ? cached : newest;
}

RadarTimes radar_missing(const RadarImages *cache, time_t newest)
{
	RadarTimes missing = { 0 };
	for (size_t i = RADAR_IMAGES; i > 0; i--) {
		time_t t = newest - (time_t)(i - 1) * RADAR_INTERVAL_SECONDS;
		size_t j = 0;
		while (j < cache->count && cache->images[j].time != t)
			j++;
		if (j == cache->count)
			missing.times[missing.count++] = t;
	}
	return missing;
}

bool radar_skip_newest(time_t *newest, time_t now)
{
	time_t previous = *newest - RADAR_INTERVAL_SECONDS;
	if (now - previous >= RADAR_STALE_SECONDS)
		return false;
	*newest = previous;
	return true;
}

void radar_store(RadarImages *cache, const RadarImage *image)
{
	size_t i = cache->count;
	while (i && cache->images[i - 1].time > image->time)
		i--;
	if (i && cache->images[i - 1].time == image->time)
		return;
	if (cache->count == RADAR_IMAGES) {
		if (!i)
			return;
		memmove(cache->images, cache->images + 1, (i - 1) * sizeof *image);
		cache->images[i - 1] = *image;
	} else {
		memmove(cache->images + i + 1, cache->images + i, (cache->count - i) * sizeof *image);
		cache->images[i] = *image;
		cache->count++;
	}
}

bool radar_stale(const RadarImages *loop, time_t now)
{
	return loop->count && now - loop->images[loop->count - 1].time >= RADAR_STALE_SECONDS;
}

bool radar_publish(RadarImages *loop, const RadarImages *cache, time_t now)
{
	if (!cache->count)
		return false;
	size_t start = cache->count - 1;
	while (start && cache->images[start].time - cache->images[start - 1].time == RADAR_INTERVAL_SECONDS)
		start--;
	size_t count = cache->count - start;
	if (loop->count) {
		time_t previous = loop->images[loop->count - 1].time;
		time_t newest = cache->images[cache->count - 1].time;
		if (newest < previous || (newest == previous && count <= loop->count))
			return false;
		if (count < loop->count && !radar_stale(loop, now))
			return false;
	}
	memcpy(loop->images, &cache->images[start], count * sizeof loop->images[0]);
	loop->count = count;
	return true;
}

static double coerce(double low, double value, double high)
{
	return fmax(fmin(value, high), low);
}

// Nearest neighbor scaling of `size` pixels to `canvas` pixels, as the
// browser draws with image smoothing off.
static int32_t nearest(int32_t canvas_pixel, uint32_t size, uint32_t canvas)
{
	return (int32_t)((canvas_pixel + 0.5) * size / canvas);
}

void radar_crop(double lat, double lon, uint32_t src_w, uint32_t src_h, RadarCrop *out)
{
	// getXYFromLatitudeLongitudeDoppler doubles its result and the processor
	// halves it again, then rounds like Math.round.
	double x = coerce(0, ((-129.138 - lon) * 42.1768) * -1 - 240, 2800);
	double y = coerce(0, (51 - lat) * 61.4481 - 138, 6000);
	int32_t left = (int32_t)floor(x + 0.5), top = (int32_t)floor(y + 0.5);
	for (int32_t i = 0; i < RADAR_WIDTH; i++) {
		int32_t cx = left + i;
		out->src_x[i] = cx < RADAR_CANVAS_WIDTH ? nearest(cx, src_w, RADAR_CANVAS_WIDTH) : -1;
	}
	for (int32_t j = 0; j < RADAR_HEIGHT; j++) {
		int32_t cy = top + j;
		out->src_y[j] = cy < RADAR_CANVAS_HEIGHT ? nearest(cy, src_h, RADAR_CANVAS_HEIGHT) : -1;
	}
}

#define RGB(r, g, b) (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))
#define RGBA(r, g, b) ((RGB(r, g, b) << 8) | 0xFF)

uint32_t radar_color(uint8_t r, uint8_t g, uint8_t b)
{
	switch (RGB(r, g, b)) {
	case RGB(0, 0, 0):
	case RGB(0, 236, 236):
	case RGB(1, 160, 246):
	case RGB(0, 0, 246):
		return 0;
	case RGB(0, 255, 0):
		return RGBA(49, 210, 22);
	case RGB(0, 200, 0):
		return RGBA(0, 142, 0);
	case RGB(0, 144, 0):
		return RGBA(20, 90, 15);
	case RGB(255, 255, 0):
		return RGBA(10, 40, 10);
	case RGB(231, 192, 0):
		return RGBA(196, 179, 70);
	case RGB(255, 144, 0):
		return RGBA(190, 72, 19);
	case RGB(214, 0, 0):
	case RGB(255, 0, 0):
		return RGBA(171, 14, 14);
	case RGB(192, 0, 0):
	case RGB(255, 0, 255):
		return RGBA(115, 31, 4);
	default:
		return RGBA(r, g, b);
	}
}

bool radar_palette(const uint8_t (*rgb)[3], size_t count, RadarImage *image, uint8_t remap[256])
{
	memset(remap, 0, 256);
	memset(image->colors, 0, sizeof image->colors);
	size_t used = 1;
	for (size_t i = 0; i < count && i < 256; i++) {
		uint32_t color = radar_color(rgb[i][0], rgb[i][1], rgb[i][2]);
		size_t j = 0;
		while (j < used && image->colors[j] != color)
			j++;
		if (j == used) {
			if (used == 256)
				return false;
			image->colors[used++] = color;
		}
		remap[i] = (uint8_t)j;
	}
	return true;
}

void radar_map_origin(double lat, double lon, int *x, int *y)
{
	// getXYFromLatitudeLongitudeMap for the 680x387 view ws4kp centers on,
	// within its 6800x4255 map; radar-tiles.mjs then floors it.
	*x = (int)floor(coerce(0, (111.407 * lon + 14220.972) + 4 - 680 / 2.0, 6800 - 680));
	*y = (int)floor(coerce(0, (-145.095 * lat + 7377.117) - 27 - 387 / 2.0, 4255 - 387));
}

#define RADAR_BASE_MS 350

static const struct {
	uint8_t time; // in RADAR_BASE_MS units
	uint8_t image; // with RADAR_IMAGES images
} steps[RADAR_STEPS] = {
	{ 4, 5 }, { 1, 0 }, { 1, 1 }, { 1, 2 }, { 1, 3 }, { 1, 4 },
	{ 4, 5 }, { 1, 0 }, { 1, 1 }, { 1, 2 }, { 1, 3 }, { 1, 4 },
	{ 4, 5 }, { 1, 0 }, { 1, 1 }, { 1, 2 }, { 1, 3 }, { 1, 4 },
	{ 12, 5 },
};

uint32_t radar_step_ms(size_t step)
{
	return steps[step].time * RADAR_BASE_MS;
}

size_t radar_step_image(size_t step, size_t count)
{
	size_t missing = RADAR_IMAGES - count;
	return steps[step].image > missing ? steps[step].image - missing : 0;
}

void radar_time_label(time_t local, char out[12])
{
	struct tm tm;
	gmtime_r(&local, &tm);
	int hour = tm.tm_hour % 12 ? tm.tm_hour % 12 : 12;
	snprintf(out, 12, "%s%d:%02d %s", hour < 10 ? "\xa0" : "", hour, tm.tm_min, tm.tm_hour < 12 ? "AM" : "PM");
}
