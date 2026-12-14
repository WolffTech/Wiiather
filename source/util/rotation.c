#include "rotation.h"

static size_t visible_screen_count(DisplayId id, const Config *config, const RotationCallbacks *cb, const void *ctx)
{
	return config_display_shown(config, id) ? cb->screen_count(id, ctx) : 0;
}

static void start_display(Rotation *r, DisplayId display, uint32_t now_ms)
{
	r->display = display;
	r->screen = 0;
	r->started_ms = now_ms;
}

static void move_display(Rotation *r, const Config *config, uint32_t now_ms, bool previous,
	const RotationCallbacks *cb, void *ctx)
{
	size_t step = previous ? DISPLAY_COUNT - 1 : 1;
	size_t start = r->active ? r->display + step : 0;
	for (size_t i = 0; i < DISPLAY_COUNT; i++) {
		DisplayId next = (DisplayId)((start + i * step) % DISPLAY_COUNT);
		if (visible_screen_count(next, config, cb, ctx)) {
			r->active = true;
			r->selected = next;
			start_display(r, next, now_ms);
			return;
		}
	}
	r->active = false;
	r->paused = false;
}

void rotation_step(Rotation *r, const Config *config, uint32_t now_ms, RotationInput input,
	const RotationCallbacks *cb, void *ctx)
{
	if (input.command == ROTATION_PLAY)
		r->paused = false;
	if (input.command == ROTATION_PAUSE && r->active)
		r->paused = true;

	if (!r->active || input.command == ROTATION_PREVIOUS || input.command == ROTATION_NEXT)
		move_display(r, config, now_ms, input.command == ROTATION_PREVIOUS, cb, ctx);
	if (!r->active)
		return;
	if (input.new_alert && (r->paused || r->display == DISPLAY_HAZARDS)) {
		start_display(r, DISPLAY_HAZARDS, now_ms);
		return;
	}

	size_t screens = visible_screen_count(r->display, config, cb, ctx);
	if (r->screen < screens && now_ms - r->started_ms < cb->screen_ms(r->display, r->screen, ctx))
		return;
	if (r->screen + 1 < screens) {
		r->screen++;
		r->started_ms = now_ms;
		return;
	}
	if (screens && r->paused && r->display == r->selected) {
		start_display(r, r->display, now_ms);
		return;
	}
	if (r->screen < screens && cb->on_finish)
		cb->on_finish(r->display, ctx);
	if (r->display != r->selected && visible_screen_count(r->selected, config, cb, ctx)) {
		start_display(r, r->selected, now_ms);
		return;
	}
	move_display(r, config, now_ms, false, cb, ctx);
}

bool rotation_scroll_visible(const Rotation *r)
{
	if (!r->active)
		return true;
	return r->display != DISPLAY_HAZARDS && r->display != DISPLAY_RADAR;
}
