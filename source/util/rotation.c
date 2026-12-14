#include "rotation.h"

#define LOADING_SCREEN_MS 9000

static size_t visible_screen_count(DisplayId id, const Config *config, const RotationCallbacks *cb, const void *ctx)
{
	return config_display_shown(config, id) ? cb->screen_count(id, ctx) : 0;
}

static void start_display(Rotation *r, DisplayId display, uint32_t now_ms)
{
	r->active = true;
	r->display = display;
	r->screen = 0;
	r->started_ms = now_ms;
}

static bool select_display(Rotation *r, DisplayId id, const Config *config, uint32_t now_ms,
	uint32_t loading, const RotationCallbacks *cb, void *ctx)
{
	if (!config_display_shown(config, id))
		return false;
	bool ready = cb->screen_count(id, ctx) > 0;
	if (!ready && !(loading & (1u << id)))
		return false;
	r->selected = id;
	r->waiting = !ready;
	start_display(r, id, now_ms);
	return true;
}

static void move_display(Rotation *r, const Config *config, uint32_t now_ms, bool previous, uint32_t loading,
	const RotationCallbacks *cb, void *ctx)
{
	size_t step = previous ? DISPLAY_COUNT - 1 : 1;
	size_t start = r->active ? r->display + step : 0;
	for (size_t i = 0; i < DISPLAY_COUNT; i++) {
		DisplayId next = (DisplayId)((start + i * step) % DISPLAY_COUNT);
		if (select_display(r, next, config, now_ms, loading, cb, ctx))
			return;
	}
	r->active = false;
	r->waiting = false;
}

void rotation_step(Rotation *r, const Config *config, uint32_t now_ms, RotationInput input,
	const RotationCallbacks *cb, void *ctx)
{
	if (input.command == ROTATION_PLAY)
		r->paused = false;
	if (input.command == ROTATION_PAUSE && r->active)
		r->paused = true;

	if (input.new_alert && (r->paused || (r->active && r->display != r->selected))) {
		start_display(r, DISPLAY_HAZARDS, now_ms);
		return;
	}
	bool manual = input.command == ROTATION_PREVIOUS || input.command == ROTATION_NEXT;
	if (!r->active || manual) {
		move_display(r, config, now_ms, input.command == ROTATION_PREVIOUS,
			manual ? input.loading_displays : 0, cb, ctx);
		return;
	}

	size_t screens = visible_screen_count(r->display, config, cb, ctx);
	if (r->waiting && r->display == r->selected) {
		if (screens) {
			r->waiting = false;
			start_display(r, r->display, now_ms);
			return;
		}
		if (config_display_shown(config, r->display) && (input.loading_displays & (1u << r->display)) &&
			(r->paused || now_ms - r->started_ms < LOADING_SCREEN_MS))
			return;
	}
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
	if (r->display != r->selected && select_display(r, r->selected, config, now_ms,
		    r->waiting ? input.loading_displays : 0, cb, ctx))
		return;
	move_display(r, config, now_ms, false, 0, cb, ctx);
}

bool rotation_scroll_visible(const Rotation *r)
{
	if (!r->active)
		return true;
	return r->display != DISPLAY_HAZARDS && r->display != DISPLAY_RADAR;
}
