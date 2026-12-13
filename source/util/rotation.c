#include "rotation.h"

static size_t visible_screen_count(DisplayId id, const Config *config, const RotationCallbacks *cb, const void *ctx)
{
	return config_display_shown(config, id) ? cb->screen_count(id, ctx) : 0;
}

void rotation_step(Rotation *r, const Config *config, uint32_t now_ms, const RotationCallbacks *cb, void *ctx)
{
	if (r->active) {
		size_t screens = visible_screen_count(r->display, config, cb, ctx);
		if (r->screen < screens && now_ms - r->started_ms < cb->screen_ms(r->display, r->screen, ctx))
			return;
		r->started_ms = now_ms;
		if (r->screen + 1 < screens) {
			r->screen++;
			return;
		}
		if (r->screen < screens && cb->on_finish)
			cb->on_finish(r->display, ctx);
	}

	r->screen = 0;
	r->started_ms = now_ms;
	size_t start = r->active ? (size_t)r->display + 1 : 0;
	for (size_t i = 0; i < DISPLAY_COUNT; i++) {
		DisplayId next = (DisplayId)((start + i) % DISPLAY_COUNT);
		if (visible_screen_count(next, config, cb, ctx) > 0) {
			r->display = next;
			r->active = true;
			return;
		}
	}
	r->active = false;
}

bool rotation_scroll_visible(const Rotation *r)
{
	if (!r->active)
		return true;
	return r->display != DISPLAY_HAZARDS && r->display != DISPLAY_RADAR;
}
