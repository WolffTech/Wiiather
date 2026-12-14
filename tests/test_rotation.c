#include <stdio.h>

#include "util/rotation.h"

static int failures;

#define CHECK(cond)                                                          \
	do {                                                                 \
		if (!(cond)) {                                               \
			fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
			failures++;                                          \
		}                                                            \
	} while (0)

typedef struct {
	size_t counts[DISPLAY_COUNT];
	uint32_t durations[DISPLAY_COUNT];
	int finished[DISPLAY_COUNT];
} StubDisplays;

static size_t stub_count(DisplayId id, const void *ctx)
{
	const StubDisplays *s = ctx;
	return s->counts[id];
}

static uint32_t stub_ms(DisplayId id, size_t screen, const void *ctx)
{
	(void)screen;
	const StubDisplays *s = ctx;
	return s->durations[id] ? s->durations[id] : 9000;
}

static void stub_finish(DisplayId id, void *ctx)
{
	StubDisplays *s = ctx;
	s->finished[id]++;
	if (id == DISPLAY_HAZARDS)
		s->counts[DISPLAY_HAZARDS] = 0;
}

static const RotationCallbacks stub_cb = {
	stub_count,
	stub_ms,
	stub_finish,
};

static const RotationInput idle = { ROTATION_NONE };
static const RotationInput previous = { .command = ROTATION_PREVIOUS };
static const RotationInput next = { .command = ROTATION_NEXT };
static const RotationInput pause_rotation = { .command = ROTATION_PAUSE };
static const RotationInput play = { .command = ROTATION_PLAY };
static const RotationInput new_alert = { .new_alert = true };

static Config config_only(DisplayId keep)
{
	Config c = { 0 };
	for (int i = DISPLAY_CURRENT; i < DISPLAY_COUNT; i++)
		if ((DisplayId)i != keep)
			config_set_display_shown(&c, (DisplayId)i, false);
	return c;
}

static void test_empty_startup_and_recovery(void)
{
	Config c = config_only(DISPLAY_SPC_OUTLOOK);
	StubDisplays s = { 0 };
	s.counts[DISPLAY_CURRENT] = 1;
	Rotation r = { 0 };

	rotation_step(&r, &c, 5000, idle, &stub_cb, &s);
	CHECK(!r.active);
	CHECK(rotation_scroll_visible(&r));

	s.counts[DISPLAY_SPC_OUTLOOK] = 1;
	rotation_step(&r, &c, 12000, idle, &stub_cb, &s);
	CHECK(r.active);
	CHECK(r.display == DISPLAY_SPC_OUTLOOK);
	CHECK(r.screen == 0);
	CHECK(r.started_ms == 12000);
	CHECK(rotation_scroll_visible(&r));

	s.counts[DISPLAY_SPC_OUTLOOK] = 0;
	rotation_step(&r, &c, 13000, idle, &stub_cb, &s);
	CHECK(!r.active);
	CHECK(rotation_scroll_visible(&r));
}

static void test_hide_active_display(void)
{
	Config c = config_only(DISPLAY_CURRENT);
	config_set_display_shown(&c, DISPLAY_SPC_OUTLOOK, true);
	StubDisplays s = { 0 };
	s.counts[DISPLAY_CURRENT] = 1;
	Rotation r = { 0 };

	rotation_step(&r, &c, 1000, idle, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_CURRENT);

	config_set_display_shown(&c, DISPLAY_CURRENT, false);
	rotation_step(&r, &c, 2000, idle, &stub_cb, &s);
	CHECK(!r.active);
	CHECK(rotation_scroll_visible(&r));

	config_set_display_shown(&c, DISPLAY_RADAR, true);
	s.counts[DISPLAY_RADAR] = 2;
	rotation_step(&r, &c, 3000, idle, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_RADAR);
	CHECK(!rotation_scroll_visible(&r));

	config_set_display_shown(&c, DISPLAY_RADAR, false);
	rotation_step(&r, &c, 3500, idle, &stub_cb, &s);
	CHECK(!r.active);
	CHECK(rotation_scroll_visible(&r));
}

static void test_hazards_finish_to_empty_and_return(void)
{
	Config c = config_only(DISPLAY_RADAR);
	StubDisplays s = { 0 };
	s.counts[DISPLAY_HAZARDS] = 1;
	s.durations[DISPLAY_HAZARDS] = 4000;
	Rotation r = { 0 };

	rotation_step(&r, &c, 1000, idle, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_HAZARDS);
	CHECK(!rotation_scroll_visible(&r));

	rotation_step(&r, &c, 4999, new_alert, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_HAZARDS);
	CHECK(s.finished[DISPLAY_HAZARDS] == 0);

	rotation_step(&r, &c, 5000, idle, &stub_cb, &s);
	CHECK(s.finished[DISPLAY_HAZARDS] == 1);
	CHECK(!r.active);
	CHECK(rotation_scroll_visible(&r));

	s.counts[DISPLAY_HAZARDS] = 1;
	s.counts[DISPLAY_RADAR] = 1;
	rotation_step(&r, &c, 6000, idle, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_HAZARDS);
	CHECK(!rotation_scroll_visible(&r));
}

static void test_multiscreen_advance_and_round_robin(void)
{
	Config c = { 0 };
	StubDisplays s = { 0 };
	s.counts[DISPLAY_CURRENT] = 1;
	s.counts[DISPLAY_LOCAL] = 2;
	s.durations[DISPLAY_CURRENT] = 1000;
	s.durations[DISPLAY_LOCAL] = 1000;
	Rotation r = { 0 };

	rotation_step(&r, &c, 0, idle, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_CURRENT && r.screen == 0);

	rotation_step(&r, &c, 1000, idle, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_LOCAL && r.screen == 0);

	rotation_step(&r, &c, 2000, idle, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_LOCAL && r.screen == 1);

	s.counts[DISPLAY_LOCAL] = 1;
	rotation_step(&r, &c, 2500, idle, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_CURRENT && r.screen == 0);
}

static void test_manual_navigation(void)
{
	Config c = { 0 };
	config_set_display_shown(&c, DISPLAY_HOURLY, false);
	StubDisplays s = { 0 };
	s.counts[DISPLAY_CURRENT] = 1;
	s.counts[DISPLAY_HOURLY] = 1;
	s.counts[DISPLAY_LOCAL] = 3;
	s.counts[DISPLAY_RADAR] = 19;
	Rotation r = { 0 };

	rotation_step(&r, &c, 0, idle, &stub_cb, &s);
	rotation_step(&r, &c, 9000, next, &stub_cb, &s);
	CHECK(r.display == DISPLAY_LOCAL && r.screen == 0 && r.started_ms == 9000);
	rotation_step(&r, &c, 18000, idle, &stub_cb, &s);
	CHECK(r.display == DISPLAY_LOCAL && r.screen == 1);
	rotation_step(&r, &c, 18500, previous, &stub_cb, &s);
	CHECK(r.display == DISPLAY_CURRENT && r.started_ms == 18500);
	rotation_step(&r, &c, 19000, previous, &stub_cb, &s);
	CHECK(r.display == DISPLAY_RADAR && r.screen == 0);
	rotation_step(&r, &c, 19500, next, &stub_cb, &s);
	CHECK(r.display == DISPLAY_CURRENT && !r.paused);
	rotation_step(&r, &c, 28499, idle, &stub_cb, &s);
	CHECK(r.display == DISPLAY_CURRENT);
	rotation_step(&r, &c, 28500, idle, &stub_cb, &s);
	CHECK(r.display == DISPLAY_LOCAL);
}

static void test_loading_display(void)
{
	Config c = { 0 };
	StubDisplays s = { 0 };
	s.counts[DISPLAY_CURRENT] = 1;
	Rotation r = { 0 };
	RotationInput input = { .loading_displays = 1u << DISPLAY_RADAR };
	rotation_step(&r, &c, 0, input, &stub_cb, &s);
	rotation_step(&r, &c, 9000, input, &stub_cb, &s);
	CHECK(r.display == DISPLAY_CURRENT && !r.waiting);
	input.command = ROTATION_PREVIOUS;
	rotation_step(&r, &c, 9100, input, &stub_cb, &s);
	CHECK(r.display == DISPLAY_RADAR && r.waiting && !rotation_scroll_visible(&r));
	input.command = ROTATION_NONE;
	rotation_step(&r, &c, 18099, input, &stub_cb, &s);
	CHECK(r.display == DISPLAY_RADAR && r.waiting);
	rotation_step(&r, &c, 18100, input, &stub_cb, &s);
	CHECK(r.display == DISPLAY_CURRENT && !r.waiting);

	input.command = ROTATION_NEXT;
	rotation_step(&r, &c, 18200, input, &stub_cb, &s);
	input.command = ROTATION_PAUSE;
	rotation_step(&r, &c, 18300, input, &stub_cb, &s);
	CHECK(r.display == DISPLAY_RADAR && r.waiting && r.paused);
	s.counts[DISPLAY_HAZARDS] = 1;
	rotation_step(&r, &c, 18400, new_alert, &stub_cb, &s);
	CHECK(r.display == DISPLAY_HAZARDS);
	input.command = ROTATION_NONE;
	rotation_step(&r, &c, 27400, input, &stub_cb, &s);
	CHECK(r.display == DISPLAY_RADAR && r.waiting && r.paused);
	rotation_step(&r, &c, 40000, input, &stub_cb, &s);
	CHECK(r.display == DISPLAY_RADAR && r.waiting);
	s.counts[DISPLAY_RADAR] = 19;
	rotation_step(&r, &c, 40100, input, &stub_cb, &s);
	CHECK(r.display == DISPLAY_RADAR && !r.waiting && r.paused && !r.screen && r.started_ms == 40100);

	config_set_display_shown(&c, DISPLAY_RADAR, false);
	input.command = ROTATION_PREVIOUS;
	rotation_step(&r, &c, 40200, input, &stub_cb, &s);
	CHECK(r.display == DISPLAY_CURRENT && !r.waiting);
}

static void test_live_pause_and_resume(void)
{
	Config c = { 0 };
	StubDisplays s = { 0 };
	s.counts[DISPLAY_HOURLY] = 1;
	s.counts[DISPLAY_LOCAL] = 2;
	s.counts[DISPLAY_RADAR] = 3;
	s.durations[DISPLAY_RADAR] = 250;
	Rotation r = { 0 };

	rotation_step(&r, &c, 0, idle, &stub_cb, &s);
	rotation_step(&r, &c, 3000, pause_rotation, &stub_cb, &s);
	CHECK(r.paused && r.started_ms == 0);
	rotation_step(&r, &c, 9000, idle, &stub_cb, &s);
	CHECK(r.display == DISPLAY_HOURLY && r.started_ms == 9000);
	rotation_step(&r, &c, 9100, next, &stub_cb, &s);
	rotation_step(&r, &c, 18100, idle, &stub_cb, &s);
	CHECK(r.paused && r.display == DISPLAY_LOCAL && r.screen == 1);
	rotation_step(&r, &c, 27100, idle, &stub_cb, &s);
	CHECK(r.display == DISPLAY_LOCAL && r.screen == 0);
	rotation_step(&r, &c, 27200, next, &stub_cb, &s);
	for (size_t i = 1; i <= 6; i++) {
		rotation_step(&r, &c, 27200 + i * 250, idle, &stub_cb, &s);
		CHECK(r.paused && r.display == DISPLAY_RADAR && r.screen == i % 3);
	}
	rotation_step(&r, &c, 28800, previous, &stub_cb, &s);
	CHECK(r.paused && r.display == DISPLAY_LOCAL);
	rotation_step(&r, &c, 37800, idle, &stub_cb, &s);
	s.counts[DISPLAY_LOCAL] = 1;
	rotation_step(&r, &c, 37801, idle, &stub_cb, &s);
	CHECK(r.paused && r.display == DISPLAY_LOCAL && r.screen == 0);
	rotation_step(&r, &c, 38000, play, &stub_cb, &s);
	CHECK(!r.paused && r.started_ms == 37801);
	rotation_step(&r, &c, 46801, idle, &stub_cb, &s);
	CHECK(r.display == DISPLAY_RADAR);
}

static void test_alert_interrupts_paused_display(void)
{
	Config c = { 0 };
	StubDisplays s = { 0 };
	s.counts[DISPLAY_CURRENT] = 1;
	s.counts[DISPLAY_RADAR] = 2;
	Rotation r = { 0 };

	rotation_step(&r, &c, 0, idle, &stub_cb, &s);
	rotation_step(&r, &c, 100, previous, &stub_cb, &s);
	rotation_step(&r, &c, 200, pause_rotation, &stub_cb, &s);
	s.counts[DISPLAY_HAZARDS] = 1;
	rotation_step(&r, &c, 300, new_alert, &stub_cb, &s);
	CHECK(r.display == DISPLAY_HAZARDS && r.paused);
	rotation_step(&r, &c, 9200, new_alert, &stub_cb, &s);
	rotation_step(&r, &c, 9300, idle, &stub_cb, &s);
	CHECK(r.display == DISPLAY_HAZARDS && r.started_ms == 9200);
	rotation_step(&r, &c, 18200, idle, &stub_cb, &s);
	CHECK(r.display == DISPLAY_RADAR && r.paused);
	CHECK(s.finished[DISPLAY_HAZARDS] == 1);

	s.counts[DISPLAY_HAZARDS] = 1;
	rotation_step(&r, &c, 27200, idle, &stub_cb, &s);
	CHECK(r.display == DISPLAY_RADAR && r.screen == 1);
	rotation_step(&r, &c, 27300, new_alert, &stub_cb, &s);
	s.counts[DISPLAY_HAZARDS] = 0;
	rotation_step(&r, &c, 27400, idle, &stub_cb, &s);
	CHECK(r.display == DISPLAY_RADAR && r.paused);
	CHECK(s.finished[DISPLAY_HAZARDS] == 1);
}

static void test_paused_display_unavailable(void)
{
	Config c = { 0 };
	StubDisplays s = { 0 };
	s.counts[DISPLAY_CURRENT] = 1;
	s.counts[DISPLAY_LOCAL] = 2;
	Rotation r = { 0 };

	rotation_step(&r, &c, 0, idle, &stub_cb, &s);
	rotation_step(&r, &c, 100, pause_rotation, &stub_cb, &s);
	config_set_display_shown(&c, DISPLAY_CURRENT, false);
	rotation_step(&r, &c, 200, idle, &stub_cb, &s);
	CHECK(r.paused && r.display == DISPLAY_LOCAL);
	s.counts[DISPLAY_HAZARDS] = 1;
	rotation_step(&r, &c, 300, new_alert, &stub_cb, &s);
	s.counts[DISPLAY_LOCAL] = 0;
	rotation_step(&r, &c, 9300, idle, &stub_cb, &s);
	CHECK(!r.active && r.paused);
	s.counts[DISPLAY_HAZARDS] = 1;
	rotation_step(&r, &c, 9400, new_alert, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_HAZARDS);
	s.counts[DISPLAY_LOCAL] = 1;
	rotation_step(&r, &c, 18400, idle, &stub_cb, &s);
	CHECK(r.active && r.paused && r.display == DISPLAY_LOCAL);
}

int main(void)
{
	test_empty_startup_and_recovery();
	test_hide_active_display();
	test_hazards_finish_to_empty_and_return();
	test_multiscreen_advance_and_round_robin();
	test_manual_navigation();
	test_loading_display();
	test_live_pause_and_resume();
	test_alert_interrupts_paused_display();
	test_paused_display_unavailable();
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
