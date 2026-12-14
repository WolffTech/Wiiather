#include <stdio.h>

#include "weather/products.h"

static int failures;

#define CHECK(cond)                                                          \
	do {                                                                 \
		if (!(cond)) {                                               \
			fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
			failures++;                                          \
		}                                                            \
	} while (0)

static void test_display_dependencies(void)
{
	Config config = { 0 };
	WeatherProducts products = { 0 };
	products_configure(&products, &config);
	CHECK(products.forecast.state && products.hourly.state && products.latest.state && products.spc);
	CHECK(products.radar.state && products.travel && products.regional_observations && products.regional_forecasts);

	for (DisplayId only = DISPLAY_CURRENT; only < DISPLAY_COUNT; only++) {
		config = (Config){ 0 };
		for (DisplayId id = DISPLAY_CURRENT; id < DISPLAY_COUNT; id++)
			if (id != only)
				CHECK(config_set_display_shown(&config, id, false));
		products_configure(&products, &config);
		CHECK((products.forecast.state != PRODUCT_DISABLED) ==
			(only == DISPLAY_LOCAL || only == DISPLAY_EXTENDED));
		CHECK((products.hourly.state != PRODUCT_DISABLED) ==
			(only == DISPLAY_HOURLY || only == DISPLAY_HOURLY_GRAPH));
		CHECK((products.latest.state != PRODUCT_DISABLED) == (only == DISPLAY_LATEST_OBSERVATIONS));
		CHECK((products.spc != PRODUCT_DISABLED) == (only == DISPLAY_SPC_OUTLOOK));
		CHECK((products.radar.state != PRODUCT_DISABLED) == (only == DISPLAY_RADAR));
		CHECK((products.travel != PRODUCT_DISABLED) == (only == DISPLAY_TRAVEL));
		CHECK((products.regional_observations != PRODUCT_DISABLED) == (only == DISPLAY_REGIONAL));
		CHECK((products.regional_forecasts != PRODUCT_DISABLED) == (only == DISPLAY_REGIONAL));
	}
}

static void test_reenable(void)
{
	Config config = { 0 };
	WeatherProducts products = { 0 };
	products_configure(&products, &config);
	CHECK(product_fetch_due(&products.forecast, true, 0));
	CHECK(product_fetch_due(&products.hourly, true, 0));
	CHECK(product_fetch_due(&products.radar, true, 0));

	config_set_display_shown(&config, DISPLAY_LOCAL, false);
	config_set_display_shown(&config, DISPLAY_HOURLY, false);
	config_set_display_shown(&config, DISPLAY_RADAR, false);
	products_configure(&products, &config);
	CHECK(!product_fetch_due(&products.forecast, false, 0));
	CHECK(!product_fetch_due(&products.hourly, false, 0));
	CHECK(!product_fetch_due(&products.radar, true, 0));

	config_set_display_shown(&config, DISPLAY_EXTENDED, false);
	config_set_display_shown(&config, DISPLAY_HOURLY_GRAPH, false);
	products_configure(&products, &config);
	CHECK(!product_fetch_due(&products.forecast, true, 0));
	CHECK(!product_fetch_due(&products.hourly, true, 0));

	config_set_display_shown(&config, DISPLAY_EXTENDED, true);
	config_set_display_shown(&config, DISPLAY_HOURLY_GRAPH, true);
	config_set_display_shown(&config, DISPLAY_RADAR, true);
	products_configure(&products, &config);
	CHECK(product_fetch_due(&products.forecast, false, 0));
	CHECK(product_fetch_due(&products.hourly, false, 0));
	CHECK(product_fetch_due(&products.radar, false, 0));

	config_set_display_shown(&config, DISPLAY_LOCAL, true);
	config_set_display_shown(&config, DISPLAY_HOURLY, true);
	products_configure(&products, &config);
	CHECK(!product_fetch_due(&products.forecast, false, 0));
	CHECK(!product_fetch_due(&products.hourly, false, 0));
	CHECK(!product_fetch_due(&products.radar, false, 0));
	CHECK(!product_fetch_due(&products.radar, true, 0));
	CHECK(product_fetch_due(&products.radar, false, REFRESH_SECONDS));
}

static void test_round(DisplayId display)
{
	Config config = { 0 };
	WeatherProducts products = { 0 };
	ProductState *state = display == DISPLAY_TRAVEL ? &products.travel : &products.regional_observations;
	unsigned interval = display == DISPLAY_TRAVEL ? CITY_FORECAST_SECONDS : REFRESH_SECONDS;
	ProductRound round = { 0 };
	size_t index;
	products_configure(&products, &config);
	CHECK(!product_round_next(state, &round, 0, 0, interval, &index));
	CHECK(product_round_next(state, &round, 2, 1, interval, &index) && index == 0);

	config_set_display_shown(&config, display, false);
	products_configure(&products, &config);
	CHECK(!product_round_next(state, &round, 2, 2, interval, &index));
	config_set_display_shown(&config, display, true);
	products_configure(&products, &config);
	CHECK(product_round_next(state, &round, 2, 3, interval, &index) && index == 0);
	products_configure(&products, &config);
	CHECK(product_round_next(state, &round, 2, 4, interval, &index) && index == 1);
	CHECK(!product_round_next(state, &round, 2, interval + 2, interval, &index));
	CHECK(product_round_next(state, &round, 2, interval + 3, interval, &index) && index == 0);
	CHECK(product_round_next(state, &round, 2, interval + 4, interval, &index) && index == 1);

	config_set_display_shown(&config, display, false);
	products_configure(&products, &config);
	config_set_display_shown(&config, display, true);
	products_configure(&products, &config);
	CHECK(product_round_next(state, &round, 2, interval + 5, interval, &index) && index == 0);
}

static void test_forecast_timers(void)
{
	Config config = { 0 };
	WeatherProducts products = { 0 };
	products_configure(&products, &config);
	CHECK(product_fetch_due(&products.forecast, false, 0));
	CHECK(product_fetch_due(&products.hourly, false, 0));
	CHECK(!product_fetch_due(&products.forecast, true, REFRESH_SECONDS));
	CHECK(!product_fetch_due(&products.hourly, true, REFRESH_SECONDS));

	config_set_display_shown(&config, DISPLAY_HOURLY, false);
	config_set_display_shown(&config, DISPLAY_HOURLY_GRAPH, false);
	products_configure(&products, &config);
	CHECK(!product_fetch_due(&products.hourly, false, 900));
	config_set_display_shown(&config, DISPLAY_HOURLY_GRAPH, true);
	products_configure(&products, &config);
	CHECK(product_fetch_due(&products.hourly, false, 900));
	CHECK(!product_fetch_due(&products.forecast, false, 1799));
	CHECK(product_fetch_due(&products.forecast, false, 1800));
	CHECK(!product_fetch_due(&products.hourly, false, 1800));
	CHECK(product_fetch_due(&products.hourly, false, 2700));
}

static void test_regional_rounds(void)
{
	Config config = { 0 };
	WeatherProducts products = { 0 };
	ProductRound obs = { 0 }, forecasts = { 0 };
	size_t index;
	products_configure(&products, &config);
	CHECK(product_round_next(&products.regional_observations, &obs, 1, 0, REFRESH_SECONDS, &index));
	CHECK(product_round_next(&products.regional_forecasts, &forecasts, 1, 0, CITY_FORECAST_SECONDS, &index));
	CHECK(!product_round_next(&products.regional_observations, &obs, 1, 599, REFRESH_SECONDS, &index));
	CHECK(product_round_next(&products.regional_observations, &obs, 1, 600, REFRESH_SECONDS, &index));
	CHECK(!product_round_next(&products.regional_forecasts, &forecasts, 1, 3599, CITY_FORECAST_SECONDS, &index));
	CHECK(product_round_next(&products.regional_forecasts, &forecasts, 1, 3600, CITY_FORECAST_SECONDS, &index));
	CHECK(product_round_next(&products.regional_observations, &obs, 1, 3600, REFRESH_SECONDS, &index));

	config_set_display_shown(&config, DISPLAY_REGIONAL, false);
	products_configure(&products, &config);
	config_set_display_shown(&config, DISPLAY_REGIONAL, true);
	products_configure(&products, &config);
	CHECK(product_round_next(&products.regional_observations, &obs, 1, 3601, REFRESH_SECONDS, &index));
	CHECK(product_round_next(&products.regional_forecasts, &forecasts, 1, 3601, CITY_FORECAST_SECONDS, &index));
}

int main(void)
{
	test_display_dependencies();
	test_reenable();
	test_forecast_timers();
	test_regional_rounds();
	test_round(DISPLAY_TRAVEL);
	test_round(DISPLAY_REGIONAL);
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
