#pragma once
#include "weather/weather.h"

typedef enum {
	DIAG_OFF, DIAG_WAITING, DIAG_LOADING, DIAG_READY, DIAG_SKIPPED, DIAG_PARTIAL, DIAG_OLDER, DIAG_FAILED
} DiagnosticState;

typedef struct {
	DiagnosticState state;
	bool in_rotation;
	const char *source;
	const char *label;
	char summary[64];
	char detail[112];
	time_t attempted, succeeded, next;
} DisplayDiagnostic;

uint32_t loading_displays(const WeatherSnapshot *snap);

DisplayDiagnostic display_diagnostic(const Config *config, const WeatherSnapshot *snap, DisplayId id,
	size_t screens, size_t items);
