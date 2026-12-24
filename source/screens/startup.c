#include "startup.h"

#include <grrlib.h>
#include <math.h>

#include "render/gfx.h"
#include "startup_badge_png.h"
#include "startup_sky_png.h"
#include "util/startup_timing.h"

static GRRLIB_texImg *sky, *badge, *wipe_bg;

void startup_init(void)
{
	sky = GRRLIB_LoadTexturePNG(startup_sky_png);
	badge = GRRLIB_LoadTexturePNG(startup_badge_png);
	wipe_bg = GRRLIB_LoadTexturePNG(image_assets[IMG_BACKGROUND_1].png);
	if (wipe_bg && !wipe_bg->data) {
		GRRLIB_FreeTexture(wipe_bg);
		wipe_bg = NULL;
	}
}

void startup_free(void)
{
	GRRLIB_FreeTexture(sky);
	GRRLIB_FreeTexture(badge);
	GRRLIB_FreeTexture(wipe_bg);
	wipe_bg = NULL;
}

static void stripe(f32 left, f32 right, f32 top, f32 height, f32 slant, u32 color)
{
	guVector corners[] = { { left, top, 0 }, { right, top, 0 },
		{ right - slant, top + height, 0 }, { left - slant, top + height, 0 } };
	u32 colors[] = { color, color, color, color };
	GRRLIB_NGoneFilled(corners, colors, 4);
}

static void caption(FontId font, u32 color, f32 opacity, f32 y, const char *line)
{
	if (opacity <= 0)
		return;
	TextStyle style = { font, (color & 0xFFFFFF00) | (u8)(255 * opacity), true, false, 0 };
	gfx_text(&style, 320, y, ALIGN_CENTER, line);
}

static void opening_draw(u32 ms)
{
	if (sky)
		GRRLIB_DrawImg(0, 0, sky, 0, 1, 1, RGBA_WHITE);
	else
		gfx_image(IMG_BACKGROUND_1, 0, 0);
	for (int i = 0; i < 10; i++) {
		f32 z = fmodf(i + ms * 0.00086f, 10);
		f32 y = 330 + 150 * (expf(z * 0.34f) - 1) / (expf(3.4f) - 1);
		GRRLIB_Rectangle(0, y, SCREEN_WIDTH, 1.4f, 0xAAA3FF77, true);
	}
	static const u32 colors[] = { 0xFBC352FF, 0xFF9036FF, 0xE05A38FF, 0xAC3458FF };
	for (int i = 0; i < 4; i++) {
		f32 x = 740 * startup_ease(ms, 45 + 105 * i, 740 + 105 * i);
		stripe(0, x, 149 + 19 * i, 15, 14, colors[i]);
	}
	f32 rise = startup_ease(ms, 680, 1470);
	gfx_icon_faded(ICON_PARTLY_CLOUDY, 358 + 48 * rise, 140 - 86 * rise, 156, 103, ms, 255 * rise);
	caption(FONT_STAR4000_32, RGBA_YELLOW, startup_ease(ms, 1020, 1420), 347, "Your Local Forecast");
	caption(FONT_STAR4000_20, RGBA_WHITE, startup_ease(ms, 1450, 1900), 390, "by wolff.tech");
}

static void draw_wipe_quad(GRRLIB_texImg *tex, const f32 x[4], const f32 y[4])
{
	GXTexObj tex_obj;
	GX_InitTexObj(&tex_obj, tex->data, tex->w, tex->h, tex->format, GX_CLAMP, GX_CLAMP, GX_FALSE);
	if (!GRRLIB_GetAntiAliasing())
		GX_InitTexObjLOD(&tex_obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, 0, 0, 0);
	GX_LoadTexObj(&tex_obj, GX_TEXMAP0);
	GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
	GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);

	f32 inv_w = 1.0f / tex->w;
	f32 inv_h = 1.0f / tex->h;
	GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
	for (int i = 0; i < 4; i++) {
		GX_Position3f32(x[i], y[i], 0.0f);
		GX_Color1u32(RGBA_WHITE);
		GX_TexCoord2f32(x[i] * inv_w, y[i] * inv_h);
	}
	GX_End();

	GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
	GX_SetVtxDesc(GX_VA_TEX0, GX_NONE);
}

static void wipe_draw(f32 progress)
{
	const f32 slant = 220;
	f32 edge = (SCREEN_WIDTH + slant) * progress;
	if (edge > 0 && wipe_bg) {
		f32 qx[4], qy[4];
		if (edge <= slant) {
			f32 y_hit = edge * SCREEN_HEIGHT / slant;
			qx[0] = 0;
			qy[0] = 0;
			qx[1] = edge;
			qy[1] = 0;
			qx[2] = 0;
			qy[2] = y_hit;
			qx[3] = 0;
			qy[3] = y_hit;
		} else {
			qx[0] = 0;
			qy[0] = 0;
			qx[1] = edge;
			qy[1] = 0;
			qx[2] = edge - slant;
			qy[2] = SCREEN_HEIGHT;
			qx[3] = 0;
			qy[3] = SCREEN_HEIGHT;
		}
		draw_wipe_quad(wipe_bg, qx, qy);
	}
	stripe(edge - 4, edge + 4, 0, SCREEN_HEIGHT, slant, 0xFFBC52FF);
}

static void notice_draw(f32 progress)
{
	if (progress < 1)
		wipe_draw(progress);
	else if (wipe_bg)
		GRRLIB_DrawImg(0, 0, wipe_bg, 0, 1, 1, RGBA_WHITE);
	else
		gfx_image(IMG_BACKGROUND_1, 0, 0);
	if (progress <= 0.76f)
		return;
	u8 alpha = 255 * startup_ease(progress, 0.81f, 0.985f);
	TextStyle title = { FONT_STAR4000_32, 0xFFFF0000 | alpha, true, false, 0 };
	gfx_text(&title, 165, 40, ALIGN_LEFT, "Weather Safety");
	f32 opacity = startup_ease(progress, 0.76f, 0.98f);
	const u32 red = 0xFF6565FF;
	caption(FONT_STAR4000_24, red, opacity, 122, "Do not rely on Wiiather in");
	caption(FONT_STAR4000_24, red, opacity, 156, "life-threatening weather situations.");
	caption(FONT_STAR4000_24, RGBA_WHITE, opacity, 224, "Its data can be incomplete or out of date.");
	caption(FONT_STAR4000_24, RGBA_WHITE, opacity, 293, "Use NOAA Weather Radio or");
	caption(FONT_STAR4000_24, RGBA_WHITE, opacity, 327, "official NWS channels for alerts.");
	caption(FONT_STAR4000_24, RGBA_WHITE, opacity, 415, "A: Continue");
}

void startup_draw(u32 elapsed_ms)
{
	f32 wipe = startup_wipe(elapsed_ms);
	if (wipe < 1)
		opening_draw(elapsed_ms);
	if (wipe > 0)
		notice_draw(wipe);
	if (!badge)
		return;
	f32 enter = startup_ease(elapsed_ms, 120, 1080);
	f32 scale = (350 + 28 * enter - 266 * wipe) / 384;
	f32 x = 320 - 222 * wipe, y = 194 + 25 * (1 - enter) - 134 * wipe;
	f32 w = badge->w * scale / 2, h = badge->h * scale / 2;
	guVector corners[] = { { x - w, y - h, 0 }, { x + w, y - h, 0 },
		{ x + w, y + h, 0 }, { x - w, y + h, 0 } };
	GRRLIB_SetAntiAliasing(true);
	GRRLIB_DrawImgQuad(corners, badge, 0xFFFFFF00 | (u8)(255 * enter));
	GRRLIB_SetAntiAliasing(false);
}

void startup_draw_fade(u32 elapsed_ms)
{
	u8 alpha = 255 * startup_fade(elapsed_ms);
	if (alpha)
		GRRLIB_Rectangle(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0x090E2300 | alpha, true);
}
