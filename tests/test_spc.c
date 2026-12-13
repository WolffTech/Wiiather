// Host tests for the SPC Outlook's risk labels and polygon test: make test
#include <stdio.h>
#include <string.h>

#include "util/utc.h"
#include "weather/spc.h"

static int failures;

#define CHECK(cond)                                                          \
	do {                                                                 \
		if (!(cond)) {                                               \
			fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
			failures++;                                          \
		}                                                            \
	} while (0)

static void test_risk(void)
{
	CHECK(spc_risk("TSTM") == SPC_TSTM);
	CHECK(spc_risk("MRGL") == SPC_MRGL);
	CHECK(spc_risk("SLGT") == SPC_SLGT);
	CHECK(spc_risk("ENH") == SPC_ENH);
	CHECK(spc_risk("MDT") == SPC_MDT);
	CHECK(spc_risk("HIGH") == SPC_HIGH);
	CHECK(spc_risk("SIGN") == SPC_NONE);
	CHECK(spc_risk(NULL) == SPC_NONE);
}

static void test_ring(void)
{
	// A closed GeoJSON ring shaped like a C, open to the east.
	static const double ring[][2] = { { -100, 30 }, { -90, 30 }, { -90, 33 }, { -97, 33 }, { -97, 37 },
		{ -90, 37 }, { -90, 40 }, { -100, 40 }, { -100, 30 } };
	size_t n = sizeof ring / sizeof ring[0];
	CHECK(spc_ring_contains(ring, n, -93, 31));
	CHECK(spc_ring_contains(ring, n, -98, 35));
	CHECK(!spc_ring_contains(ring, n, -93, 35)); // in the opening
	CHECK(!spc_ring_contains(ring, n, -101, 35));
	CHECK(!spc_ring_contains(ring, n, -95, 41));
}

static void test_expire(void)
{
	CHECK(spc_expire("202402291200") == (time_t)utc_days_from_civil(2024, 2, 29) * 86400 + 43200);
	CHECK(spc_expire("202612312359") == (time_t)utc_days_from_civil(2027, 1, 1) * 86400 - 60);
	CHECK(!spc_expire(NULL));
	CHECK(!spc_expire("202502291200"));
	CHECK(!spc_expire("202510322400"));
	CHECK(!spc_expire("202510162400"));
	CHECK(!spc_expire("202510161260"));
	CHECK(!spc_expire("20251016120"));
	CHECK(!spc_expire("202510161200Z"));
	CHECK(!spc_expire("20251016 200"));
}

static void test_schedule(void)
{
	static const struct {
		size_t day;
		const char *at;
	} checks[] = {
		{ 0, "202610160105" }, { 0, "202610160605" }, { 0, "202610161305" },
		{ 0, "202610161635" }, { 0, "202610162005" },
		{ 1, "202610160605" }, { 1, "202610160705" }, { 1, "202610161735" },
		{ 2, "202610160735" }, { 2, "202610160835" }, { 2, "202610161935" },
	};
	for (size_t i = 0; i < sizeof checks / sizeof checks[0]; i++) {
		time_t at = spc_expire(checks[i].at);
		CHECK(spc_poll_delay(checks[i].day, at - 61, true) == 61);
		CHECK(spc_poll_delay(checks[i].day, at, true) >= 3600);
	}
	time_t late = spc_expire("202610162350");
	CHECK(spc_poll_delay(0, late, true) == 3600);
	CHECK(spc_poll_delay(1, late, true) == 10800);
	CHECK(spc_poll_delay(2, late, true) == 10800);
	CHECK(spc_poll_delay(0, late, false) == 300);
	CHECK(spc_poll_delay(1, late, false) == 300);
	CHECK(spc_poll_delay(2, 0, false) == 300);
	CHECK(spc_poll_delay(2, spc_expire("202610160705"), true) == 1800);
}

static void test_partial_updates(void)
{
	SpcOutlook outlook = { 0 };
	SpcRow rows[SPC_DAYS];
	time_t expires = spc_expire("202501211200");
	time_t now = spc_expire("202501210105");
	SpcDay first = { SPC_MRGL, expires };
	SpcDay second = { SPC_NONE, expires + 86400 };
	CHECK(!spc_update(&outlook.days[0], first, 0));
	CHECK(!spc_outlook_rows(&outlook, rows));
	CHECK(spc_update(&outlook.days[0], first, now));
	CHECK(spc_update(&outlook.days[1], second, now));
	CHECK(!spc_update(&outlook.days[0], (SpcDay){ 0 }, now));
	CHECK(spc_outlook_rows(&outlook, rows));
	CHECK(rows[0].available && rows[0].risk == SPC_MRGL);
	CHECK(strcmp(rows[0].label, "Monday") == 0);
	CHECK(rows[1].available && rows[1].risk == SPC_NONE);
	CHECK(strcmp(rows[1].label, "Tuesday") == 0);
	CHECK(!rows[2].available);
	CHECK(!spc_drop_expired(&outlook, expires - 1));
	CHECK(spc_drop_expired(&outlook, expires));
	CHECK(!spc_update(&outlook.days[0], first, expires));
	CHECK(!spc_outlook_rows(&outlook, rows));
	CHECK(!rows[0].available && rows[1].available);
}

static void test_rollover(void)
{
	time_t now = spc_expire("202501210605");
	time_t expires = spc_expire("202501221200");
	SpcOutlook outlook = { .days = {
		{ SPC_NONE, expires }, { SPC_HIGH, expires }, { SPC_TSTM, expires + 86400 },
	} };
	SpcRow rows[SPC_DAYS];
	CHECK(spc_outlook_rows(&outlook, rows));
	CHECK(rows[0].available && rows[0].risk == SPC_NONE);
	CHECK(strcmp(rows[0].label, "Tuesday") == 0);
	CHECK(!rows[1].available && rows[2].risk == SPC_TSTM);
	CHECK(spc_update(&outlook.days[1], (SpcDay){ SPC_NONE, expires + 86400 }, now));
	CHECK(!spc_outlook_rows(&outlook, rows));
	CHECK(!rows[2].available);
	CHECK(!spc_update(&outlook.days[1], (SpcDay){ SPC_HIGH, expires }, now));
	CHECK(!spc_outlook_rows(&outlook, rows));
}

int main(void)
{
	test_risk();
	test_ring();
	test_expire();
	test_schedule();
	test_partial_updates();
	test_rollover();
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
