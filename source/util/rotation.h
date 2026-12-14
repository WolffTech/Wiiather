#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config.h"

typedef enum { ROTATION_NONE, ROTATION_PREVIOUS, ROTATION_NEXT, ROTATION_PAUSE, ROTATION_PLAY } RotationCommand;

typedef struct {
	RotationCommand command;
	bool new_alert;
	uint32_t loading_displays;
} RotationInput;

typedef struct {
	DisplayId display;
	DisplayId selected;
	size_t screen;
	uint32_t started_ms;
	bool active;
	bool waiting;
	bool paused;
} Rotation;

typedef struct {
	size_t (*screen_count)(DisplayId id, const void *ctx);
	uint32_t (*screen_ms)(DisplayId id, size_t screen, const void *ctx);
	void (*on_finish)(DisplayId id, void *ctx);
} RotationCallbacks;

void rotation_step(Rotation *r, const Config *config, uint32_t now_ms, RotationInput input,
	const RotationCallbacks *cb, void *ctx);
bool rotation_scroll_visible(const Rotation *r);
