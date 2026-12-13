#include "spc.h"

#include <stdio.h>
#include <string.h>

#include "util/utc.h"

SpcRisk spc_risk(const char *label)
{
	static const char *const labels[] = {
		[SPC_TSTM] = "TSTM", [SPC_MRGL] = "MRGL", [SPC_SLGT] = "SLGT",
		[SPC_ENH] = "ENH", [SPC_MDT] = "MDT", [SPC_HIGH] = "HIGH",
	};
	for (SpcRisk r = SPC_TSTM; r <= SPC_HIGH; r++)
		if (label && strcmp(label, labels[r]) == 0)
			return r;
	return SPC_NONE;
}

// From https://github.com/substack/point-in-polygon, as ws4kp uses it.
bool spc_ring_contains(const double (*ring)[2], size_t count, double lon, double lat)
{
	bool inside = false;
	for (size_t i = 0, j = count - 1; i < count; j = i++) {
		double xi = ring[i][0], yi = ring[i][1], xj = ring[j][0], yj = ring[j][1];
		if ((yi > lat) != (yj > lat) && lon < (xj - xi) * (lat - yi) / (yj - yi) + xi)
			inside = !inside;
	}
	return inside;
}

time_t spc_expire(const char *stamp)
{
	int year, month, day, hour, minute;
	if (!stamp || strlen(stamp) != 12 || strspn(stamp, "0123456789") != 12 ||
		sscanf(stamp, "%4d%2d%2d%2d%2d", &year, &month, &day, &hour, &minute) != 5 ||
		year < 1970 || month < 1 || month > 12 || day < 1 || hour > 23 || minute > 59)
		return 0;
	long date = utc_days_from_civil(year, month, day);
	if (date >= utc_days_from_civil(year + (month == 12), month % 12 + 1, 1))
		return 0;
	return (time_t)date * 86400 + hour * 3600 + minute * 60;
}

unsigned spc_poll_delay(size_t day, time_t utc, bool success)
{
	static const unsigned checks[][5] = {
		{ 1 * 60 + 5, 6 * 60 + 5, 13 * 60 + 5, 16 * 60 + 35, 20 * 60 + 5 },
		{ 6 * 60 + 5, 7 * 60 + 5, 17 * 60 + 35 },
		{ 7 * 60 + 35, 8 * 60 + 35, 19 * 60 + 35 },
	};
	if (!utc)
		return 5 * 60;
	unsigned delay = success ? (day == 0 ? 3600 : 3 * 3600) : 5 * 60;
	unsigned now = utc % 86400;
	for (size_t i = 0; i < sizeof checks[day] / sizeof checks[day][0] && checks[day][i]; i++) {
		unsigned next = checks[day][i] * 60;
		if (next <= now)
			next += 86400;
		if (next - now < delay)
			delay = next - now;
	}
	return delay;
}

bool spc_update(SpcDay *day, SpcDay fetched, time_t utc)
{
	if (!utc || fetched.expires <= utc || fetched.expires < day->expires)
		return false;
	*day = fetched;
	return true;
}

bool spc_drop_expired(SpcOutlook *outlook, time_t utc)
{
	bool changed = false;
	for (size_t i = 0; i < SPC_DAYS; i++) {
		SpcDay *day = &outlook->days[i];
		if (day->expires && day->expires <= utc) {
			*day = (SpcDay){ 0 };
			changed = true;
		}
	}
	return changed;
}

bool spc_outlook_rows(const SpcOutlook *outlook, SpcRow rows[SPC_DAYS])
{
	bool has_risk = false;
	time_t last = 0;
	for (size_t i = 0; i < SPC_DAYS; i++) {
		SpcDay day = outlook->days[i];
		SpcRow *row = &rows[i];
		*row = (SpcRow){ 0 };
		if (day.expires <= last) {
			snprintf(row->label, sizeof row->label, "Day %zu", i + 1);
			continue;
		}
		last = day.expires;
		time_t date = day.expires - 86400;
		struct tm tm;
		gmtime_r(&date, &tm);
		strftime(row->label, sizeof row->label, "%A", &tm);
		row->available = true;
		row->risk = day.risk;
		has_risk |= day.risk != SPC_NONE;
	}
	return has_risk;
}
