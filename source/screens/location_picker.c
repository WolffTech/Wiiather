#include "location_picker.h"

#include <grrlib.h>
#include <stdio.h>
#include <wiiuse/wpad.h>

#include "render/gfx.h"
#include "screens.h"

#define DIGIT_PITCH 48
#define DIGIT_CENTER_Y 194
#define DIGIT_INK_CENTER 12
#define ARROW_HALF 12
#define ARROW_HEIGHT 14
#define ARROW_OFFSET 26

static const TextStyle prompt_style = { FONT_STAR4000_32, RGBA_WHITE, true, false, 0 };
static const TextStyle digit_style = { FONT_STAR4000_LARGE_32, RGBA_WHITE, true, false, 0 };
static const TextStyle cursor_style = { FONT_STAR4000_LARGE_32, RGBA_YELLOW, true, false, 0 };
static const TextStyle preview_style = { FONT_STAR4000_LARGE_20, RGBA_YELLOW, true, true, 24 };

static void update_preview(LocationPicker *p)
{
	Location loc;
	if (location_from_zip(zip_entry_value(&p->entry), &loc)) {
		char city[64];
		location_nearest_city(&loc, city, sizeof city);
		snprintf(p->preview, sizeof p->preview, "Near %s", city);
	} else {
		snprintf(p->preview, sizeof p->preview, "ZIP code not found");
	}
}

LocationPicker location_picker_make(const Location *current)
{
	LocationPicker p = {
		.entry = zip_entry_make(current ? current->zip : 0),
		.cancelable = current != NULL,
	};
	update_preview(&p);
	return p;
}

PickerResult location_picker_update(LocationPicker *p, u32 pressed, Location *chosen)
{
	uint32_t before = zip_entry_value(&p->entry);
	if (pressed & WPAD_BUTTON_UP)
		zip_entry_step(&p->entry, 1);
	if (pressed & WPAD_BUTTON_DOWN)
		zip_entry_step(&p->entry, -1);
	if (pressed & WPAD_BUTTON_LEFT)
		zip_entry_move(&p->entry, -1);
	if (pressed & WPAD_BUTTON_RIGHT)
		zip_entry_move(&p->entry, 1);
	if (zip_entry_value(&p->entry) != before)
		update_preview(p);

	if ((pressed & WPAD_BUTTON_A) && location_from_zip(zip_entry_value(&p->entry), chosen))
		return PICKER_CHOSEN;
	if ((pressed & WPAD_BUTTON_B) && p->cancelable)
		return PICKER_CANCELED;
	return PICKER_OPEN;
}

static void arrow(f32 x, f32 tip_y, f32 base_y)
{
	guVector v[3] = { { x, tip_y, 0 }, { x + ARROW_HALF, base_y, 0 }, { x - ARROW_HALF, base_y, 0 } };
	u32 colors[3] = { RGBA_YELLOW, RGBA_YELLOW, RGBA_YELLOW };
	GRRLIB_NGoneFilled(v, colors, 3);
}

void location_picker_draw(const LocationPicker *p)
{
	gfx_image(IMG_BACKGROUND_1, 0, 0);
	header_draw("Location", NULL, false);
	gfx_text(&prompt_style, 320, 110, ALIGN_CENTER, "Enter your ZIP code");

	for (int i = 0; i < ZIP_DIGITS; i++) {
		f32 x = 320.5f + (i - ZIP_DIGITS / 2) * DIGIT_PITCH;
		char digit[2] = { (char)('0' + p->entry.digits[i]), '\0' };
		bool selected = i == p->entry.cursor;
		gfx_text(selected ? &cursor_style : &digit_style, x, DIGIT_CENTER_Y - DIGIT_INK_CENTER, ALIGN_CENTER, digit);
		if (selected) {
			const f32 upper = DIGIT_CENTER_Y - ARROW_OFFSET;
			const f32 lower = DIGIT_CENTER_Y + ARROW_OFFSET;
			arrow(x, upper - ARROW_HEIGHT, upper);
			arrow(x, lower + ARROW_HEIGHT, lower);
		}
	}

	gfx_text(&preview_style, 320, 285, ALIGN_CENTER, p->preview);

	scroll_draw(p->cancelable ? "D-Pad: Edit  A: Save  B: Back" : "D-Pad: Edit  A: Save");
	header_logo_draw();
}
