// ZIP code entry with the Wii Remote's D-pad, in the WeatherStar style.
#pragma once
#include <gctypes.h>

#include "weather/location.h"

typedef struct {
	ZipEntry entry;
	bool cancelable; // false on first run, when there is no location to go back to
	char preview[96];
} LocationPicker;

typedef enum { PICKER_OPEN, PICKER_CHOSEN, PICKER_CANCELED } PickerResult;

// Starts at `current`'s ZIP, or with a blank entry when `current` is NULL.
LocationPicker location_picker_make(const Location *current);

// Applies this frame's button presses. On PICKER_CHOSEN, `chosen` receives the location.
PickerResult location_picker_update(LocationPicker *p, u32 pressed, Location *chosen);

void location_picker_draw(const LocationPicker *p);
