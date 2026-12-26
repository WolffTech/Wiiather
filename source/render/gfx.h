#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#ifdef GEKKO
#include <gctypes.h>

#include "assets_gen.h"

#define SCREEN_WIDTH 640
#define SCREEN_HEIGHT 480

#define RGBA_WHITE 0xFFFFFFFF
#define RGBA_YELLOW 0xFFFF00FF
#define RGBA_BLACK 0x000000FF
#define RGBA_EXTENDED_LOW 0x8080FFFF

#define GFX_LINE_MAX 128 // bytes per wrapped line, including the NUL

typedef enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT } TextAlign;

typedef struct {
	FontId font;
	u32 color;
	bool shadow; // ws4kp's text-shadow: 3px drop shadow plus 1.5px outline
	bool bold;   // browser-style synthetic bold
	f32 line_height; // CSS line-height in px; 0 means "normal"
} TextStyle;

// Call after GRRLIB_Init().
void gfx_init(void);

// Finishes the frame. Use instead of GRRLIB_Render().
void gfx_present(void);

f32 gfx_text_width(FontId font, const char *text);

// Height of a CSS line-height: normal line box.
f32 gfx_line_height(FontId font);

// Wraps text like CSS white-space: normal at spaces and after hyphens.
// Words wider than `width` overflow on their own line. Returns the line count.
size_t gfx_wrap(FontId font, const char *text, f32 width, char (*lines)[GFX_LINE_MAX], size_t max_lines);

// Draws one line of Latin-1 text. `top` is the top of the CSS line box, so
// coordinates can be taken straight from ws4kp's layout. `x` is the left
// edge, center, or right edge depending on `align`.
void gfx_text(const TextStyle *style, f32 x, f32 top, TextAlign align, const char *text);

void gfx_image(ImageId id, f32 x, f32 y);

// Limits drawing to a rectangle in layout coordinates until gfx_clip_reset().
void gfx_clip(f32 x, f32 y, f32 w, f32 h);
void gfx_clip_reset(void);

// Draws the animation frame for `time_ms`, with (x, y) as the top-left corner.
void gfx_icon(IconId id, f32 x, f32 y, u32 time_ms);

// Same, resized to w x h with bilinear filtering.
void gfx_icon_scaled(IconId id, f32 x, f32 y, f32 w, f32 h, u32 time_ms);
void gfx_icon_faded(IconId id, f32 x, f32 y, f32 w, f32 h, u32 time_ms, u8 alpha);

// Draws the map scaled by `scale`, with map pixel (src_x, src_y) at (x, y),
// filling w x h with bilinear filtering. Tiles are decoded on first use, so
// the first frame of a new view can take a moment.
void gfx_map(MapId map, f32 src_x, f32 src_y, f32 scale, f32 x, f32 y, f32 w, f32 h);

void gfx_text_outline(const TextStyle *style, f32 x, f32 top, TextAlign align, const char *text);
#endif

static inline void gfx_swizzle_rgba8_bytes(
	uint8_t *dst, const uint8_t *src, uint32_t width, uint32_t height, uint32_t tex_w)
{
	uint32_t stride = width * 4;
	uint32_t tile_row_bytes = (tex_w >> 2) * 64;

	for (uint32_t y = 0; y < height; y += 4) {
		uint8_t *tile = dst + (y >> 2) * tile_row_bytes;
		const uint8_t *row0 = src + y * stride;
		for (uint32_t x = 0; x < width; x += 4) {
			const uint8_t *r = row0 + x * 4;
			uint8_t *ar = tile;
			uint8_t *gb = tile + 32;
			for (uint32_t ry = 0; ry < 4; ry++) {
				for (uint32_t rx = 0; rx < 4; rx++) {
					const uint8_t *p = r + rx * 4;
					ar[0] = p[3];
					ar[1] = p[0];
					gb[0] = p[1];
					gb[1] = p[2];
					ar += 2;
					gb += 2;
				}
				r += stride;
			}
			tile += 64;
		}
	}
}

static inline void gfx_swizzle_indexed_rgba8(
	uint8_t *dst, const uint8_t *pixels, const uint32_t *palette, uint32_t width, uint32_t height, uint32_t tex_w)
{
	uint32_t full_y = height & ~3u;
	uint32_t full_x = width & ~3u;
	uint32_t tile_row_bytes = (tex_w >> 2) * 64;

	for (uint32_t y = 0; y < full_y; y += 4) {
		uint8_t *tile = dst + (y >> 2) * tile_row_bytes;
		const uint8_t *row0 = pixels + y * width;
		for (uint32_t x = 0; x < full_x; x += 4) {
			const uint8_t *r = row0 + x;
			uint8_t *ar = tile;
			uint8_t *gb = tile + 32;
			for (uint32_t ry = 0; ry < 4; ry++) {
				for (uint32_t rx = 0; rx < 4; rx++) {
					uint32_t c = palette[r[rx]];
					ar[0] = (uint8_t)c;
					ar[1] = (uint8_t)(c >> 24);
					gb[0] = (uint8_t)(c >> 16);
					gb[1] = (uint8_t)(c >> 8);
					ar += 2;
					gb += 2;
				}
				r += width;
			}
			tile += 64;
		}
	}
	if (full_x < width || full_y < height) {
		uint32_t tiles_x = tex_w >> 2;
		for (uint32_t y = 0; y < height; y++) {
			uint32_t x0 = y < full_y ? full_x : 0;
			const uint8_t *row = pixels + y * width;
			for (uint32_t x = x0; x < width; x++) {
				uint32_t c = palette[row[x]];
				uint32_t off = ((y >> 2) * tiles_x + (x >> 2)) * 64 + (((y & 3) << 2) + (x & 3)) * 2;
				dst[off] = (uint8_t)c;
				dst[off + 1] = (uint8_t)(c >> 24);
				dst[off + 32] = (uint8_t)(c >> 16);
				dst[off + 33] = (uint8_t)(c >> 8);
			}
		}
	}
}

typedef struct {
	float start, length;
} GfxSpan;

static inline GfxSpan gfx_visible_span(int tile, int stride, int map_size, float view_start, float view_length)
{
	float tile_start = tile * stride;
	float tile_end = tile_start + stride < map_size ? tile_start + stride : map_size;
	float view_end = view_start + view_length;
	float start = tile_start > view_start ? tile_start : view_start;
	float end = tile_end < view_end ? tile_end : view_end;
	return (GfxSpan){ start, end > start ? end - start : 0 };
}

static inline void gfx_plan_slot_reuse(const bool *old_allocated, const bool *old_valid, const time_t *old_times,
	size_t capacity, const time_t *new_times, size_t new_count, int *slot_from, bool *needs_upload)
{
	if (!capacity)
		return;
	bool claimed[capacity];
	memset(claimed, 0, capacity * sizeof *claimed);
	for (size_t i = 0; i < capacity; i++) {
		slot_from[i] = -1;
		needs_upload[i] = false;
	}
	for (size_t i = 0; i < new_count; i++) {
		for (size_t j = 0; j < capacity; j++) {
			if (!claimed[j] && old_allocated[j] && old_valid[j] && old_times[j] == new_times[i]) {
				claimed[j] = true;
				slot_from[i] = (int)j;
				break;
			}
		}
		if (slot_from[i] < 0)
			needs_upload[i] = true;
	}
	size_t free_cursor = 0;
	for (size_t i = 0; i < new_count; i++) {
		if (slot_from[i] >= 0)
			continue;
		while (free_cursor < capacity && (claimed[free_cursor] || !old_allocated[free_cursor]))
			free_cursor++;
		if (free_cursor < capacity) {
			claimed[free_cursor] = true;
			slot_from[i] = (int)free_cursor++;
		}
	}
	size_t tail = new_count;
	for (size_t j = 0; j < capacity && tail < capacity; j++) {
		if (!claimed[j] && old_allocated[j])
			slot_from[tail++] = (int)j;
	}
}
