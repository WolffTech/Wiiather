#include <stdio.h>
#include <string.h>

#include "weather/format.h"

static int failures;

#define CHECK_STR(a, b)                                                                        \
	do {                                                                                   \
		if (strcmp((a), (b)) != 0) {                                                   \
			fprintf(stderr, "%s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, a, b); \
			failures++;                                                            \
		}                                                                              \
	} while (0)

IconId nws_large_icon(const char *icon_url)
{
	(void)icon_url;
	return (IconId)0;
}

static void check_wind(Measure speed, Measure gust, const char *wind, const char *scroll)
{
	Observation obs = {
		.temperature = { true, -1 },
		.wind_direction = { true, 270 },
		.wind_speed = speed,
		.wind_gust = gust,
	};
	CurrentConditionsText text;
	format_current_conditions(&obs, UNITS_US, &text);
	CHECK_STR(text.wind, wind);
	CHECK_STR(text.scroll[4], scroll);
}

int main(void)
{
	const Measure missing = { false, 0 }, calm = { true, 0 }, breeze = { true, 32 }, gust = { true, 58 };
	check_wind(missing, gust, "-", "Wind: - Gusts to 36");
	check_wind(missing, missing, "-", "Wind: -");
	check_wind(calm, missing, "Calm", "Wind: Calm");
	check_wind(breeze, gust, "W 20", "Wind: W 20 MPH Gusts to 36");
	if (!failures)
		puts("all tests passed");
	return failures != 0;
}
