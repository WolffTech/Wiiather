#include "startup_timing.h"

uint32_t startup_advance(uint32_t elapsed_ms, uint32_t delta_ms, bool continue_pressed)
{
	if (elapsed_ms >= STARTUP_END_MS || delta_ms >= STARTUP_END_MS - elapsed_ms)
		return STARTUP_END_MS;
	if (continue_pressed && elapsed_ms >= STARTUP_NOTICE_MS && elapsed_ms < STARTUP_FADE_MS)
		return STARTUP_FADE_MS;
	return elapsed_ms + delta_ms;
}

float startup_ease(float value, float start, float end)
{
	if (value <= start)
		return 0;
	if (value >= end)
		return 1;
	float x = (value - start) / (end - start);
	return x * x * (3 - 2 * x);
}

float startup_wipe(uint32_t elapsed_ms)
{
	return startup_ease(elapsed_ms, STARTUP_OPENING_MS, STARTUP_NOTICE_MS);
}

float startup_fade(uint32_t elapsed_ms)
{
	float progress = startup_ease(elapsed_ms, STARTUP_FADE_MS, STARTUP_END_MS);
	return 2 * (progress < 0.5f ? progress : 1 - progress);
}
