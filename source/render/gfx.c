#include "gfx.h"

#include <grrlib.h>
#include <math.h>
#include <ctype.h>
#include <png.h>
#include <stdlib.h>
#include <string.h>

#define ICON_CACHE_MAX 20
#define IMAGE_CACHE_MAX 8

typedef struct {
	GRRLIB_texImg *tex;
	u32 last_used;
} TexCacheSlot;

static GRRLIB_texImg *font_tex[FONT_COUNT];
static TexCacheSlot icon_cache[ICON_COUNT];
static TexCacheSlot image_cache[IMG_COUNT];
static size_t icon_loaded;
static size_t image_loaded;
static u32 map_frame; // frames presented, for texture caches

void gfx_init(void)
{
	// Layout is authored at 640x480 like ws4kp. PAL 50Hz modes have a taller
	// framebuffer, so map the layout onto whatever size the video mode uses.
	Mtx44 projection;
	guOrtho(projection, 0, SCREEN_HEIGHT, 0, SCREEN_WIDTH, 0, 1000.0f);
	GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);

	// Pixel fonts and GIF art are drawn 1:1, so nearest sampling keeps them crisp.
	GRRLIB_SetAntiAliasing(false);
	for (int i = 0; i < FONT_COUNT; i++)
		font_tex[i] = GRRLIB_LoadTexturePNG(font_assets[i].png);
}

void gfx_present(void)
{
	map_frame++;
	// GRRLIB enables the deflicker copy filter whenever it draws with
	// antialiasing on; keep pixel art sharp regardless of the last draw.
	GX_SetCopyFilter(GX_FALSE, rmode->sample_pattern, GX_FALSE, rmode->vfilter);
	GRRLIB_Render();
}

f32 gfx_line_height(FontId font)
{
	const FontAsset *f = &font_assets[font];
	return f->ascent + f->descent + f->line_gap;
}

static int advance(const FontAsset *f, char c)
{
	return f->glyphs[(u8)c].advance;
}

// A break is allowed after a hyphen between letters ("north-northwest").
static bool hyphen_break(const char *p)
{
	return p[0] == '-' && p[1] && isalpha((u8)p[1]);
}

size_t gfx_wrap(FontId font, const char *text, f32 width, char (*lines)[GFX_LINE_MAX], size_t max_lines)
{
	const FontAsset *f = &font_assets[font];
	size_t count = 0, len = 0;
	int line_width = 0;
	bool space_pending = false;
	const char *p = text;
	while (*p && count < max_lines) {
		if (*p == ' ') {
			space_pending = len > 0;
			p++;
			continue;
		}
		// The next unbreakable piece: up to a space or just past a hyphen break.
		const char *end = p;
		int piece_width = 0;
		while (*end && *end != ' ') {
			piece_width += advance(f, *end);
			if (hyphen_break(end++) && end > p + 1)
				break;
		}
		size_t piece_len = end - p;
		int space = space_pending ? advance(f, ' ') : 0;
		bool fits = len == 0 || line_width + space + piece_width <= width;
		if (!fits) {
			lines[count][len] = '\0';
			if (++count == max_lines)
				return count;
			len = 0;
			line_width = 0;
			space = 0;
		}
		if (space && len + 1 < GFX_LINE_MAX)
			lines[count][len++] = ' ';
		size_t copy = piece_len < GFX_LINE_MAX - 1 - len ? piece_len : GFX_LINE_MAX - 1 - len;
		memcpy(&lines[count][len], p, copy);
		len += copy;
		line_width += space + piece_width;
		space_pending = false;
		p = end;
	}
	if (len > 0 && count < max_lines) {
		lines[count][len] = '\0';
		count++;
	}
	return count;
}

f32 gfx_text_width(FontId font, const char *text)
{
	const FontAsset *f = &font_assets[font];
	int width = 0;
	for (const u8 *p = (const u8 *)text; *p; p++)
		width += f->glyphs[*p].advance;
	return width;
}

typedef struct {
	f32 dx, dy;
	u32 color;
} TextPass;

static void draw_text_passes(const TextStyle *style, f32 x, f32 top, TextAlign align, const char *text,
	bool has_outline, f32 drop_x, f32 drop_y)
{
	GRRLIB_texImg *tex = font_tex[style->font];
	if (!tex || !tex->data)
		return;
	const FontAsset *f = &font_assets[style->font];
	size_t visible = 0;
	int width = 0;
	for (const u8 *p = (const u8 *)text; *p; p++) {
		const GlyphInfo *g = &f->glyphs[*p];
		if (g->w && g->h)
			visible++;
		width += g->advance;
	}
	if (!visible)
		return;

	f32 content = f->ascent + f->descent;
	f32 line_height = style->line_height > 0 ? style->line_height : gfx_line_height(style->font);
	f32 baseline = top + floorf((line_height - content) / 2) + f->ascent;
	if (align == ALIGN_CENTER)
		x -= width / 2.0f;
	else if (align == ALIGN_RIGHT)
		x -= width;

	TextPass passes[20];
	size_t pass_count = 0;
	if (has_outline) {
		const f32 outline[9][2] = {
			{ drop_x, drop_y }, { -1.5f, -1.5f }, { 0, -1.5f }, { 1.5f, -1.5f }, { 1.5f, 0 },
			{ 1.5f, 1.5f }, { 0, 1.5f }, { -1.5f, 1.5f }, { -1.5f, 0 },
		};
		u32 shadow_color = style->color & 0xFF;
		for (size_t i = 0; i < 9; i++) {
			passes[pass_count++] = (TextPass){ outline[i][0], outline[i][1], shadow_color };
			if (style->bold)
				passes[pass_count++] = (TextPass){ outline[i][0] + 1, outline[i][1], shadow_color };
		}
	}
	passes[pass_count++] = (TextPass){ 0, 0, style->color };
	if (style->bold)
		passes[pass_count++] = (TextPass){ 1, 0, style->color };

	GXTexObj tex_obj;
	GX_InitTexObj(&tex_obj, tex->data, tex->w, tex->h, tex->format, GX_CLAMP, GX_CLAMP, GX_FALSE);
	if (!GRRLIB_GetAntiAliasing())
		GX_InitTexObjLOD(&tex_obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, 0, 0, 0);
	GX_LoadTexObj(&tex_obj, GX_TEXMAP0);
	GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
	GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);

	f32 inv_w = 1.0f / tex->w;
	f32 inv_h = 1.0f / tex->h;
	f32 eps_s = 0.001f * inv_w;
	f32 eps_t = 0.001f * inv_h;
	size_t remaining = visible * pass_count;
	size_t batch = remaining < 16383 ? remaining : 16383;
	GX_Begin(GX_QUADS, GX_VTXFMT0, (u16)(batch * 4));
	size_t emitted = 0;
	for (size_t i = 0; i < pass_count; i++) {
		f32 pen = x + passes[i].dx;
		f32 py = baseline + passes[i].dy;
		u32 color = passes[i].color;
		for (const u8 *p = (const u8 *)text; *p; p++) {
			const GlyphInfo *g = &f->glyphs[*p];
			if (g->w && g->h) {
				if (emitted == batch) {
					GX_End();
					remaining -= batch;
					batch = remaining < 16383 ? remaining : 16383;
					GX_Begin(GX_QUADS, GX_VTXFMT0, (u16)(batch * 4));
					emitted = 0;
				}
				f32 x0 = floorf(pen + g->xoff + 0.5f);
				f32 y0 = floorf(py + g->yoff + 0.5f);
				f32 x1 = x0 + g->w;
				f32 y1 = y0 + g->h;
				f32 s1 = g->x * inv_w + eps_s;
				f32 s2 = (g->x + g->w) * inv_w - eps_s;
				f32 t1 = g->y * inv_h + eps_t;
				f32 t2 = (g->y + g->h) * inv_h - eps_t;
				GX_Position3f32(x0, y0, 0.0f);
				GX_Color1u32(color);
				GX_TexCoord2f32(s1, t1);
				GX_Position3f32(x1, y0, 0.0f);
				GX_Color1u32(color);
				GX_TexCoord2f32(s2, t1);
				GX_Position3f32(x1, y1, 0.0f);
				GX_Color1u32(color);
				GX_TexCoord2f32(s2, t2);
				GX_Position3f32(x0, y1, 0.0f);
				GX_Color1u32(color);
				GX_TexCoord2f32(s1, t2);
				emitted++;
			}
			pen += g->advance;
		}
	}
	GX_End();
	GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
	GX_SetVtxDesc(GX_VA_TEX0, GX_NONE);
}

void gfx_text(const TextStyle *style, f32 x, f32 top, TextAlign align, const char *text)
{
	draw_text_passes(style, x, top, align, text, style->shadow, 3, 3);
}

static int cache_pick_victim(const TexCacheSlot *slots, size_t count, u32 frame)
{
	int victim = -1;
	u32 oldest_age = 0;
	for (size_t i = 0; i < count; i++) {
		if (!slots[i].tex || slots[i].last_used == frame)
			continue;
		u32 age = frame - slots[i].last_used;
		if (victim < 0 || age > oldest_age) {
			victim = (int)i;
			oldest_age = age;
		}
	}
	return victim;
}

static GRRLIB_texImg *cache_get(TexCacheSlot *slots, size_t count, size_t *loaded, size_t limit, size_t id,
	const u8 *png, bool center_handle)
{
	TexCacheSlot *slot = &slots[id];
	if (slot->tex) {
		slot->last_used = map_frame;
		return slot->tex;
	}
	while (*loaded >= limit) {
		int victim = cache_pick_victim(slots, count, map_frame);
		if (victim < 0)
			break;
		GRRLIB_FreeTexture(slots[victim].tex);
		slots[victim].tex = NULL;
		(*loaded)--;
	}
	GRRLIB_texImg *tex = GRRLIB_LoadTexturePNG(png);
	if (!tex || !tex->data) {
		if (tex)
			GRRLIB_FreeTexture(tex);
		return NULL;
	}
	if (center_handle)
		GRRLIB_SetHandle(tex, tex->w / 2, tex->h / 2);
	slot->tex = tex;
	slot->last_used = map_frame;
	(*loaded)++;
	return tex;
}

void gfx_image(ImageId id, f32 x, f32 y)
{
	if ((size_t)id >= IMG_COUNT)
		return;
	GRRLIB_texImg *tex = cache_get(image_cache, IMG_COUNT, &image_loaded, IMAGE_CACHE_MAX, id, image_assets[id].png,
		false);
	if (tex)
		GRRLIB_DrawImg(x, y, tex, 0, 1, 1, RGBA_WHITE);
}

void gfx_clip(f32 x, f32 y, f32 w, f32 h)
{
	// The scissor works in framebuffer pixels, and the framebuffer may be taller than 480.
	f32 sx = rmode->fbWidth / (f32)SCREEN_WIDTH, sy = rmode->efbHeight / (f32)SCREEN_HEIGHT;
	GRRLIB_ClipDrawing(x * sx, y * sy, w * sx, h * sy);
}

void gfx_clip_reset(void)
{
	GRRLIB_ClipReset();
}

void gfx_icon_scaled(IconId id, f32 x, f32 y, f32 w, f32 h, u32 time_ms)
{
	gfx_icon_faded(id, x, y, w, h, time_ms, 255);
}

void gfx_icon_faded(IconId id, f32 x, f32 y, f32 w, f32 h, u32 time_ms, u8 alpha)
{
	if ((size_t)id >= ICON_COUNT)
		return;
	const IconAsset *icon = &icon_assets[id];
	GRRLIB_texImg *tex = cache_get(icon_cache, ICON_COUNT, &icon_loaded, ICON_CACHE_MAX, id, icon->png, true);
	if (!tex)
		return;
	u32 frame = icon->delay_ms ? (time_ms / icon->delay_ms) % icon->frames : 0;
	bool scaled = w != icon->w || h != icon->h;
	// GRRLIB scales about the middle of the part.
	f32 left = x + (w - icon->w) / 2, top = y + (h - icon->h) / 2;
	GRRLIB_SetAntiAliasing(scaled);
	GRRLIB_DrawPart(left, top, (frame % icon->cols) * icon->cell_w, (frame / icon->cols) * icon->cell_h, icon->w,
		icon->h, tex, 0, w / icon->w, h / icon->h, 0xFFFFFF00 | alpha);
	GRRLIB_SetAntiAliasing(false);
}

void gfx_icon(IconId id, f32 x, f32 y, u32 time_ms)
{
	const IconAsset *icon = &icon_assets[id];
	gfx_icon_scaled(id, x, y, icon->w, icon->h, time_ms);
}

// Decoded map tiles; enough for every tile a 640x480 view can touch in both
// of the radar's layers, so a steady view never reloads one.
#define MAP_CACHE_SLOTS 24

typedef struct {
	GRRLIB_texImg *tex; // NULL when empty
	MapId map;
	int tile;
	u32 last_used; // frame number
} MapTile;

static MapTile map_cache[MAP_CACHE_SLOTS];

// GRRLIB's PNG loader can't read palette images, which the radar maps are.
static GRRLIB_texImg *load_png(const MapTileAsset *asset)
{
	png_image image = { .version = PNG_IMAGE_VERSION };
	if (!png_image_begin_read_from_memory(&image, asset->png, asset->size))
		return NULL;
	image.format = PNG_FORMAT_RGBA;
	u8 *pixels = malloc(PNG_IMAGE_SIZE(image));
	GRRLIB_texImg *tex = NULL;
	if (pixels && png_image_finish_read(&image, NULL, pixels, 0, NULL))
		tex = GRRLIB_CreateEmptyTexture(image.width, image.height);
	png_image_free(&image);
	if (tex && !tex->data) {
		GRRLIB_FreeTexture(tex);
		tex = NULL;
	}
	if (tex) {
		gfx_swizzle_rgba8_bytes(tex->data, pixels, image.width, image.height, tex->w);
		GRRLIB_FlushTex(tex);
	}
	free(pixels);
	return tex;
}

static GRRLIB_texImg *map_tile(MapId map, int tile)
{
	MapTile *slot = &map_cache[0];
	for (int i = 0; i < MAP_CACHE_SLOTS; i++) {
		MapTile *t = &map_cache[i];
		if (t->tex && t->map == map && t->tile == tile) {
			t->last_used = map_frame;
			return t->tex;
		}
		if (!t->tex || (slot->tex && t->last_used < slot->last_used))
			slot = t;
	}
	// The evicted tile was last drawn in an earlier frame, which the GPU has
	// finished with.
	if (slot->tex)
		GRRLIB_FreeTexture(slot->tex);
	*slot = (MapTile){ load_png(&map_assets[map].tiles[tile]), map, tile, map_frame };
	if (slot->tex)
		GRRLIB_SetHandle(slot->tex, slot->tex->w / 2, slot->tex->h / 2); // see gfx_init
	return slot->tex;
}

void gfx_map(MapId map, f32 src_x, f32 src_y, f32 scale, f32 x, f32 y, f32 w, f32 h)
{
	const MapAsset *m = &map_assets[map];
	int first_col = floorf(src_x / MAP_TILE_STRIDE), last_col = floorf((src_x + w / scale) / MAP_TILE_STRIDE);
	int first_row = floorf(src_y / MAP_TILE_STRIDE), last_row = floorf((src_y + h / scale) / MAP_TILE_STRIDE);
	GRRLIB_SetAntiAliasing(true);
	for (int row = first_row < 0 ? 0 : first_row; row <= last_row && row < m->rows; row++) {
		for (int col = first_col < 0 ? 0 : first_col; col <= last_col && col < m->cols; col++) {
			GRRLIB_texImg *tex = map_tile(map, row * m->cols + col);
			if (!tex)
				continue;
			// The tile's inner pixels, skipping its apron and any padding past the map.
			int part_w = m->w - col * MAP_TILE_STRIDE, part_h = m->h - row * MAP_TILE_STRIDE;
			part_w = part_w < MAP_TILE_STRIDE ? part_w : MAP_TILE_STRIDE;
			part_h = part_h < MAP_TILE_STRIDE ? part_h : MAP_TILE_STRIDE;
			f32 left = x + (col * MAP_TILE_STRIDE - src_x) * scale;
			f32 top = y + (row * MAP_TILE_STRIDE - src_y) * scale;
			// GRRLIB scales about the middle of the part.
			GRRLIB_DrawPart(left + part_w * (scale - 1) / 2, top + part_h * (scale - 1) / 2, 1, 1, part_w, part_h, tex,
				0, scale, scale, RGBA_WHITE);
		}
	}
	GRRLIB_SetAntiAliasing(false);
}

void gfx_text_outline(const TextStyle *style, f32 x, f32 top, TextAlign align, const char *text)
{
	draw_text_passes(style, x, top, align, text, true, 0, 0);
}
