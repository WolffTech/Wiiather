#include <assert.h>
#include <stdio.h>

#include "util/startup_timing.h"

static void opening_and_notice(void)
{
	uint32_t ms = startup_advance(0, 3000, true);
	assert(ms == 3000);
	assert(startup_wipe(ms) == 0);
	ms = startup_advance(ms, 330, true);
	assert(startup_wipe(ms) == 0.5f);
	ms = startup_advance(ms, 330, true);
	assert(ms == 3660);
	assert(startup_wipe(ms) == 1);

	ms = startup_advance(ms, 11999, false);
	assert(ms < STARTUP_FADE_MS);
	assert(startup_fade(ms) == 0);
	ms = startup_advance(ms, 1, false);
	assert(ms == STARTUP_FADE_MS);
}

static void continue_and_handoff(void)
{
	uint32_t ms = startup_advance(STARTUP_NOTICE_MS, 16, true);
	assert(ms == STARTUP_FADE_MS);
	ms = startup_advance(ms, 120, true);
	assert(startup_fade(ms) > 0 && startup_fade(ms) < 1);
	ms = startup_advance(ms, 120, false);
	assert(ms == STARTUP_HANDOFF_MS);
	assert(startup_fade(ms) == 1);
	ms = startup_advance(ms, 120, true);
	assert(startup_fade(ms) > 0 && startup_fade(ms) < 1);
	ms = startup_advance(ms, 135, false);
	assert(ms == STARTUP_END_MS);
	assert(startup_fade(ms) == 0);
}

int main(void)
{
	opening_and_notice();
	continue_and_handoff();
	puts("startup timing passed");
	return 0;
}
