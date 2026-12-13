// Storm Prediction Center categorical outlook, ported from ws4kp's
// spc-outlook.mjs and utils/polygon.mjs. Pure logic with no I/O, so it can be
// tested on the host.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#define SPC_DAYS 3

// Categorical risk levels, least to most severe.
typedef enum { SPC_NONE, SPC_TSTM, SPC_MRGL, SPC_SLGT, SPC_ENH, SPC_MDT, SPC_HIGH } SpcRisk;

typedef struct {
	SpcRisk risk;
	time_t expires;
} SpcDay;

typedef struct {
	SpcDay days[SPC_DAYS];
} SpcOutlook;

typedef struct {
	char label[10];
	bool available;
	SpcRisk risk;
} SpcRow;

// A categorical feature's LABEL property, or SPC_NONE if unknown.
SpcRisk spc_risk(const char *label);

// Ray casting test of a GeoJSON ring of lon, lat pairs.
bool spc_ring_contains(const double (*ring)[2], size_t count, double lon, double lat);

time_t spc_expire(const char *stamp);
unsigned spc_poll_delay(size_t day, time_t utc, bool success);
bool spc_update(SpcDay *day, SpcDay fetched, time_t utc);
bool spc_drop_expired(SpcOutlook *outlook, time_t utc);

// Whether any day has a risk; ws4kp skips the display otherwise.
bool spc_outlook_rows(const SpcOutlook *outlook, SpcRow rows[SPC_DAYS]);
