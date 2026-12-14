#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
	STARTUP_OPENING_MS = 3000,
	STARTUP_WIPE_MS = 660,
	STARTUP_NOTICE_MS = STARTUP_OPENING_MS + STARTUP_WIPE_MS,
	STARTUP_FADE_MS = STARTUP_NOTICE_MS + 12000,
	STARTUP_HANDOFF_MS = STARTUP_FADE_MS + 240,
	STARTUP_END_MS = STARTUP_HANDOFF_MS + 240,
};

uint32_t startup_advance(uint32_t elapsed_ms, uint32_t delta_ms, bool continue_pressed);
float startup_ease(float value, float start, float end);
float startup_wipe(uint32_t elapsed_ms);
float startup_fade(uint32_t elapsed_ms);
