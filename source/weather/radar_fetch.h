// Fetches the Local Radar's images from Iowa Environmental Mesonet's archive
// of national composites, like ws4kp's radar.mjs.
#pragma once
#include <stdbool.h>
#include <time.h>

#include "radar.h"

typedef struct {
	bool (*progress)(size_t image, size_t total, void *context);
	void (*publish)(const RadarImages *cache, void *context);
	void *context;
	size_t failed_image;
	char error[128];
} RadarRequest;

// Updates `images` to the newest composites cropped around the location,
// reusing images it already holds for the same location. `now` is UTC.
bool radar_fetch(double lat, double lon, time_t now, RadarImages *images, RadarRequest *request);
