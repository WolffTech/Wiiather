#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "render/gfx.h"
#include "weather/radar.h"

static void reference_set_pixel(uint8_t *dst, uint32_t tex_w, uint32_t x, uint32_t y, uint32_t rgba)
{
	uint32_t offs = (((y & ~3u) << 2) * tex_w) + ((x & ~3u) << 4) + ((((y & 3u) << 2) + (x & 3u)) << 1);
	uint16_t ar = (uint16_t)((rgba << 8) | (rgba >> 24));
	uint16_t gb = (uint16_t)(rgba >> 8);
	dst[offs] = (uint8_t)(ar >> 8);
	dst[offs + 1] = (uint8_t)(ar & 0xFF);
	dst[offs + 32] = (uint8_t)(gb >> 8);
	dst[offs + 33] = (uint8_t)(gb & 0xFF);
}

static void test_swizzle_rgba8_bytes_full(void)
{
	const uint32_t w = 256, h = 256;
	const size_t size = (size_t)w * h * 4;
	uint8_t *src = malloc(size);
	uint8_t *actual = calloc(1, size);
	uint8_t *expected = calloc(1, size);
	assert(src && actual && expected);

	for (uint32_t y = 0; y < h; y++) {
		for (uint32_t x = 0; x < w; x++) {
			uint8_t r = (uint8_t)(x * 3 + y);
			uint8_t g = (uint8_t)(y * 5 + 17);
			uint8_t b = (uint8_t)((x ^ y) * 7);
			uint8_t a = (uint8_t)(x + y * 13);
			size_t idx = ((size_t)y * w + x) * 4;
			src[idx] = r;
			src[idx + 1] = g;
			src[idx + 2] = b;
			src[idx + 3] = a;
			uint32_t rgba = ((uint32_t)r << 24) | ((uint32_t)g << 16) | ((uint32_t)b << 8) | a;
			reference_set_pixel(expected, w, x, y, rgba);
		}
	}

	gfx_swizzle_rgba8_bytes(actual, src, w, h, w);
	assert(memcmp(actual, expected, size) == 0);

	free(src);
	free(actual);
	free(expected);
}

static void test_swizzle_indexed_radar(void)
{
	const uint32_t tex_h = (RADAR_HEIGHT + 3) / 4 * 4;
	const size_t tex_size = (size_t)RADAR_WIDTH * tex_h * 4;
	uint8_t pixels[RADAR_HEIGHT][RADAR_WIDTH];
	uint32_t palette[256];
	uint8_t *actual = calloc(1, tex_size);
	uint8_t *expected = calloc(1, tex_size);
	assert(actual && expected);

	for (uint32_t i = 0; i < 256; i++)
		palette[i] = ((i * 37u & 0xFFu) << 24) | ((i * 53u & 0xFFu) << 16) | ((i * 71u & 0xFFu) << 8) |
			     (i == 0 ? 0u : 0xFFu);
	for (uint32_t y = 0; y < RADAR_HEIGHT; y++) {
		for (uint32_t x = 0; x < RADAR_WIDTH; x++) {
			uint8_t idx = (uint8_t)((x * 11 + y * 17) & 0xFF);
			pixels[y][x] = idx;
			reference_set_pixel(expected, RADAR_WIDTH, x, y, palette[idx]);
		}
	}

	gfx_swizzle_indexed_rgba8(actual, &pixels[0][0], palette, RADAR_WIDTH, RADAR_HEIGHT, RADAR_WIDTH);
	assert(memcmp(actual, expected, tex_size) == 0);

	free(actual);
	free(expected);
}

static void test_slot_reuse_plan(void)
{
	bool alloc[RADAR_IMAGES] = { false };
	bool valid[RADAR_IMAGES] = { false };
	time_t old_t[RADAR_IMAGES] = { 0 };
	int slot_from[RADAR_IMAGES];
	bool upload[RADAR_IMAGES];

	time_t step1[1] = { 600 };
	gfx_plan_slot_reuse(alloc, valid, old_t, RADAR_IMAGES, step1, 1, slot_from, upload);
	assert(slot_from[0] == -1 && upload[0]);

	alloc[0] = true;
	valid[0] = true;
	old_t[0] = 600;
	time_t step2[2] = { 300, 600 };
	gfx_plan_slot_reuse(alloc, valid, old_t, RADAR_IMAGES, step2, 2, slot_from, upload);
	assert(slot_from[0] == -1 && upload[0]);
	assert(slot_from[1] == 0 && !upload[1]);

	for (size_t i = 0; i < RADAR_IMAGES; i++) {
		alloc[i] = true;
		valid[i] = true;
		old_t[i] = (time_t)(1000 + i * 300);
	}
	time_t rolled[RADAR_IMAGES] = { 1300, 1600, 1900, 2200, 2500, 2800 };
	gfx_plan_slot_reuse(alloc, valid, old_t, RADAR_IMAGES, rolled, RADAR_IMAGES, slot_from, upload);
	for (size_t i = 0; i < RADAR_IMAGES - 1; i++)
		assert(slot_from[i] == (int)(i + 1) && !upload[i]);
	assert(slot_from[RADAR_IMAGES - 1] == 0 && upload[RADAR_IMAGES - 1]);

	time_t stale_reset[1] = { 9000 };
	gfx_plan_slot_reuse(alloc, valid, old_t, RADAR_IMAGES, stale_reset, 1, slot_from, upload);
	assert(slot_from[0] == 0 && upload[0]);
	for (size_t i = 1; i < RADAR_IMAGES; i++)
		assert(slot_from[i] == (int)i && !upload[i]);

	for (size_t i = 0; i < RADAR_IMAGES; i++)
		valid[i] = false;
	gfx_plan_slot_reuse(alloc, valid, old_t, RADAR_IMAGES, old_t, RADAR_IMAGES, slot_from, upload);
	for (size_t i = 0; i < RADAR_IMAGES; i++)
		assert(slot_from[i] == (int)i && upload[i]);
}

static void assert_span(GfxSpan span, float start, float length)
{
	assert(span.start == start && span.length == length);
}

static void test_visible_span_stays_inside_view_and_map(void)
{
	assert_span(gfx_visible_span(22, 254, 6800, 5642, 640), 5642, 200);
	assert_span(gfx_visible_span(23, 254, 6800, 5642, 640), 5842, 254);
	assert_span(gfx_visible_span(24, 254, 6800, 5642, 640), 6096, 186);
	assert_span(gfx_visible_span(26, 254, 6800, 6160, 640), 6604, 196);
	assert_span(gfx_visible_span(3, 254, 6800, 122, 640), 762, 0);
	assert_span(gfx_visible_span(2, 254, 571, 400, 232.5f), 508, 63);
}

int main(void)
{
	test_swizzle_rgba8_bytes_full();
	test_swizzle_indexed_radar();
	test_slot_reuse_plan();
	test_visible_span_stays_inside_view_and_map();
	puts("all tests passed");
	return 0;
}
