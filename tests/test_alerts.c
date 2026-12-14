// Host tests for alert selection and Hazards text and timing: make test
#include <stdio.h>
#include <string.h>

#include "weather/alerts.h"

static int failures;

#define CHECK(cond)                                                          \
	do {                                                                 \
		if (!(cond)) {                                               \
			fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
			failures++;                                          \
		}                                                            \
	} while (0)
#define CHECK_STR(a, b) CHECK(strcmp((a), (b)) == 0)

static Alert alert(const char *id, const char *event, const char *severity, bool immediate)
{
	Alert a = { .severity = alert_severity(severity), .immediate = immediate };
	snprintf(a.id, sizeof a.id, "%s", id);
	snprintf(a.event, sizeof a.event, "%s", event);
	return a;
}

static Alerts alerts;

static void add_alert(const char *id, const char *event, const char *severity, bool immediate)
{
	Alert a = alert(id, event, severity, immediate);
	alerts_consider(&alerts, &a, 100);
}

static void test_select(void)
{
	alerts.count = 0;
	add_alert("a", "Flood Advisory", "Minor", false);
	add_alert("b", "Flood Warning", "Severe", false);
	add_alert("c", "Air Quality Alert", "Unknown", false);
	add_alert("d", "Flood Watch", "Severe", false);
	add_alert("e", "Extreme Heat Warning", "Extreme", false);
	// Most severe first, ties in API order, "Unknown" dropped.
	CHECK(alerts.count == 4);
	CHECK_STR(alerts.alerts[0].id, "e");
	CHECK_STR(alerts.alerts[1].id, "b");
	CHECK_STR(alerts.alerts[2].id, "d");
	CHECK_STR(alerts.alerts[3].id, "a");

	// Specific warnings outrank their severity level.
	alerts.count = 0;
	add_alert("a", "Severe Thunderstorm Warning", "Severe", false);
	add_alert("b", "Tornado Warning", "Severe", false);
	add_alert("c", "Flood Warning", "Severe", false);
	CHECK_STR(alerts.alerts[0].id, "b");
	CHECK_STR(alerts.alerts[1].id, "a");
	CHECK_STR(alerts.alerts[2].id, "c");

	// Any immediate alert hides the rest.
	alerts.count = 0;
	add_alert("a", "Flood Watch", "Severe", false);
	add_alert("b", "Flash Flood Warning", "Severe", true);
	add_alert("c", "Special Weather Statement", "Moderate", true);
	CHECK(alerts.count == 2);
	CHECK_STR(alerts.alerts[0].id, "b");
	CHECK_STR(alerts.alerts[1].id, "c");

	// An immediate alert that is never shown doesn't hide the others.
	alerts.count = 0;
	add_alert("a", "Flood Watch", "Severe", false);
	add_alert("b", "Test Message", "Unknown", true);
	CHECK(alerts.count == 1);
	CHECK_STR(alerts.alerts[0].id, "a");
}

static void test_late_warnings(void)
{
	alerts.count = 0;
	add_alert("a", "Flood Warning", "Severe", false);
	add_alert("b", "Flood Warning", "Severe", false);
	add_alert("c", "Flood Warning", "Severe", false);
	add_alert("d", "Flood Warning", "Severe", false);
	add_alert("e", "Flood Warning", "Severe", false);
	add_alert("f", "Flood Warning", "Severe", false);
	CHECK(alerts.count == 5);
	CHECK_STR(alerts.alerts[4].id, "e");

	add_alert("g", "Severe Thunderstorm Warning", "Severe", false);
	add_alert("h", "Tornado Warning", "Severe", false);
	add_alert("i", "Hurricane Warning", "Severe", false);
	add_alert("j", "Extreme Heat Warning", "Extreme", false);
	CHECK(alerts.count == 5);
	CHECK_STR(alerts.alerts[0].id, "j");
	CHECK_STR(alerts.alerts[1].id, "h");
	CHECK_STR(alerts.alerts[2].id, "i");
	CHECK_STR(alerts.alerts[3].id, "g");
	CHECK_STR(alerts.alerts[4].id, "a");
}

static void test_late_immediate(void)
{
	alerts.count = 0;
	for (size_t i = 0; i < ALERTS_MAX; i++)
		add_alert("a", "Extreme Heat Warning", "Extreme", false);
	add_alert("b", "Test Message", "Unknown", true);
	Alert expired = alert("c", "Tornado Warning", "Extreme", true);
	expired.expires = 100;
	alerts_consider(&alerts, &expired, 100);
	CHECK(alerts.count == ALERTS_MAX);
	CHECK_STR(alerts.alerts[0].id, "a");

	add_alert("d", "Flood Advisory", "Minor", true);
	add_alert("e", "Tornado Warning", "Extreme", false);
	add_alert("f", "Flash Flood Warning", "Severe", true);
	CHECK(alerts.count == 2);
	CHECK_STR(alerts.alerts[0].id, "f");
	CHECK_STR(alerts.alerts[1].id, "d");
}

static void test_expired(void)
{
	alerts = (Alerts){ .count = 3 };
	alerts.alerts[0] = alert("a", "A", "Severe", false);
	alerts.alerts[1] = alert("b", "B", "Severe", false);
	alerts.alerts[2] = alert("c", "C", "Severe", false);
	alerts.alerts[0].expires = 100;
	alerts.alerts[1].expires = 200;
	CHECK(!alerts_drop_expired(&alerts, 50));
	CHECK(alerts_drop_expired(&alerts, 100));
	CHECK(alerts.count == 2);
	CHECK_STR(alerts.alerts[0].id, "b");
	CHECK_STR(alerts.alerts[1].id, "c"); // unknown expiry is kept
}

static void test_text(void)
{
	char out[256];
	alert_copy_text(out, sizeof out, "caf\xC3\xA9 \xE2\x80\x9Cquoted\xE2\x80\x9D \xE2\x80\x94 \xF0\x9F\x8C\x80 \x80x");
	CHECK_STR(out, "caf\xE9 \"quoted\" - ? ?x");
	alert_copy_text(out, 5, "abcdefg");
	CHECK_STR(out, "abcd");

	static Alert a;
	a = alert("a", "Flood Warning", "Severe", false);
	snprintf(a.description, sizeof a.description,
		"* WHAT...Flooding caused by\nrain.\n\n* WHERE...Norman...Moore.\n\n\nA...B...C ...D");
	alert_hazard_text(&a, out, sizeof out);
	CHECK_STR(out, "Flood Warning\n\n* WHAT... Flooding caused by rain.\n\n* WHERE... Norman... Moore.\n\n A... B...C "
		       "...D\n\n\n\n");

	alert_scroll_text(&a, out, sizeof out);
	CHECK_STR(out, "Flood Warning * WHAT...Flooding caused by rain. * WHERE...Norman...Moore. A...B...C ...D");
}

static void test_viewed(void)
{
	static AlertsViewed v;
	alerts_viewed_update(&v, 1);
	alerts_viewed_add(&v, "a");
	alerts_viewed_add(&v, "a");
	CHECK(v.count == 1);
	alerts_viewed_update(&v, 10);
	CHECK(alerts_viewed_has(&v, "a"));
	alerts_viewed_update(&v, 11);
	CHECK(!alerts_viewed_has(&v, "a"));

	char id[8];
	for (int i = 0; i < ALERTS_VIEWED_MAX + 1; i++) {
		snprintf(id, sizeof id, "%d", i);
		alerts_viewed_add(&v, id);
	}
	CHECK(!alerts_viewed_has(&v, "0"));
	CHECK(alerts_viewed_has(&v, "1"));
	CHECK(alerts_viewed_has(&v, id));
}

static void test_advisory_returns_after_warning(void)
{
	AlertHistory history = { 0 };
	alerts.count = 1;
	alerts.alerts[0] = alert("advisory", "Flood Advisory", "Minor", false);
	CHECK(alert_history_update(&history, &alerts, 1));
	alerts_viewed_add(&history.viewed, "advisory");

	alerts.alerts[0] = alert("warning", "Tornado Warning", "Extreme", true);
	CHECK(alert_history_update(&history, &alerts, 2));
	CHECK(!alert_history_update(&history, &alerts, 11));
	CHECK(!alerts_viewed_has(&history.viewed, "advisory"));

	alerts.alerts[0] = alert("advisory", "Flood Advisory", "Minor", false);
	CHECK(!alert_history_update(&history, &alerts, 12));
}

static void test_active_alert_stays_known(void)
{
	AlertHistory history = { 0 };
	alerts.count = 2;
	alerts.alerts[0] = alert("advisory", "Flood Advisory", "Minor", false);
	for (int i = 1; i <= ALERTS_VIEWED_MAX; i++) {
		snprintf(alerts.alerts[1].id, ALERT_ID_MAX, "warning-%d", i);
		CHECK(alert_history_update(&history, &alerts, i));
	}
	CHECK(!alert_history_update(&history, &alerts, ALERTS_VIEWED_MAX));
}

static void test_timing(void)
{
	// Measured on ws4kp: 5583 px of hazards in a 480 px view ran 107.08 s.
	CHECK(scroll_timing_ms(HAZARDS_SCROLL_TIMING, 5583, 480) == 2677 * 40);
	CHECK(scroll_timing_ms(HAZARDS_SCROLL_TIMING, 300, 480) == 5000);
	CHECK(scroll_timing_offset(HAZARDS_SCROLL_TIMING, 5583, 480, 2999) == 0);
	CHECK(scroll_timing_offset(HAZARDS_SCROLL_TIMING, 5583, 480, 3040) == 2);
	CHECK(scroll_timing_offset(HAZARDS_SCROLL_TIMING, 5583, 480, 200000) == 5103);

	// ws4kp: scrollWidth 16680 in a 530 px bar gives "transform 161.5s linear".
	CHECK(alert_scroll_ms(16680, 530) == 163500);
	CHECK(alert_scroll_offset(16680, 530, 1000) == 0);
	CHECK(alert_scroll_offset(16680, 530, 2000) == 100);
	CHECK(alert_scroll_offset(16680, 530, 162500) == 16150);
	CHECK(alert_scroll_ms(400, 530) == 4000);
	CHECK(alert_scroll_offset(400, 530, 3000) == 0);
	CHECK(alert_scroll_ms(630, 530) == 4000); // 1 s of travel stretched to 2 s
	CHECK(alert_scroll_offset(630, 530, 2000) == 50);
}

int main(void)
{
	test_select();
	test_late_warnings();
	test_late_immediate();
	test_expired();
	test_text();
	test_viewed();
	test_advisory_returns_after_warning();
	test_active_alert_stays_known();
	test_timing();
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
