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

	rotation_step(&r, &c, 5000, &stub_cb, &s);
	CHECK(!r.active);
	CHECK(rotation_scroll_visible(&r));

	s.counts[DISPLAY_SPC_OUTLOOK] = 1;
	rotation_step(&r, &c, 12000, &stub_cb, &s);
	CHECK(r.active);
	CHECK(r.display == DISPLAY_SPC_OUTLOOK);
	CHECK(r.screen == 0);
	CHECK(r.started_ms == 12000);
	CHECK(rotation_scroll_visible(&r));

	s.counts[DISPLAY_SPC_OUTLOOK] = 0;
	rotation_step(&r, &c, 13000, &stub_cb, &s);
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

	rotation_step(&r, &c, 1000, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_CURRENT);

	config_set_display_shown(&c, DISPLAY_CURRENT, false);
	rotation_step(&r, &c, 2000, &stub_cb, &s);
	CHECK(!r.active);
	CHECK(rotation_scroll_visible(&r));

	config_set_display_shown(&c, DISPLAY_RADAR, true);
	s.counts[DISPLAY_RADAR] = 2;
	rotation_step(&r, &c, 3000, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_RADAR);
	CHECK(!rotation_scroll_visible(&r));

	config_set_display_shown(&c, DISPLAY_RADAR, false);
	rotation_step(&r, &c, 3500, &stub_cb, &s);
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

	rotation_step(&r, &c, 1000, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_HAZARDS);
	CHECK(!rotation_scroll_visible(&r));

	rotation_step(&r, &c, 4999, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_HAZARDS);
	CHECK(s.finished[DISPLAY_HAZARDS] == 0);

	rotation_step(&r, &c, 5000, &stub_cb, &s);
	CHECK(s.finished[DISPLAY_HAZARDS] == 1);
	CHECK(!r.active);
	CHECK(rotation_scroll_visible(&r));

	s.counts[DISPLAY_HAZARDS] = 1;
	s.counts[DISPLAY_RADAR] = 1;
	rotation_step(&r, &c, 6000, &stub_cb, &s);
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

	rotation_step(&r, &c, 0, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_CURRENT && r.screen == 0);

	rotation_step(&r, &c, 1000, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_LOCAL && r.screen == 0);

	rotation_step(&r, &c, 2000, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_LOCAL && r.screen == 1);

	s.counts[DISPLAY_LOCAL] = 1;
	rotation_step(&r, &c, 2500, &stub_cb, &s);
	CHECK(r.active && r.display == DISPLAY_CURRENT && r.screen == 0);
}

int main(void)
{
	test_empty_startup_and_recovery();
	test_hide_active_display();
	test_hazards_finish_to_empty_and_return();
	test_multiscreen_advance_and_round_robin();
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
