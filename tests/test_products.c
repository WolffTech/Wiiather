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
	CHECK(products.forecast && products.hourly && products.latest && products.spc);
	CHECK(products.radar && products.travel && products.regional);

	for (DisplayId only = DISPLAY_CURRENT; only < DISPLAY_COUNT; only++) {
		config = (Config){ 0 };
		for (DisplayId id = DISPLAY_CURRENT; id < DISPLAY_COUNT; id++)
			if (id != only)
				CHECK(config_set_display_shown(&config, id, false));
		products_configure(&products, &config);
		CHECK(product_due(&products.forecast, true) == (only == DISPLAY_LOCAL || only == DISPLAY_EXTENDED));
		CHECK(product_due(&products.hourly, true) == (only == DISPLAY_HOURLY || only == DISPLAY_HOURLY_GRAPH));
		CHECK(product_due(&products.latest, true) == (only == DISPLAY_LATEST_OBSERVATIONS));
		CHECK(product_due(&products.spc, true) == (only == DISPLAY_SPC_OUTLOOK));
		CHECK(product_due(&products.radar, true) == (only == DISPLAY_RADAR));
		CHECK((products.travel != PRODUCT_DISABLED) == (only == DISPLAY_TRAVEL));
		CHECK((products.regional != PRODUCT_DISABLED) == (only == DISPLAY_REGIONAL));
	}
}

static void test_reenable(void)
{
	Config config = { 0 };
	WeatherProducts products = { 0 };
	products_configure(&products, &config);
	CHECK(product_due(&products.forecast, true));
	CHECK(product_due(&products.hourly, true));
	CHECK(product_due(&products.radar, true));

	config_set_display_shown(&config, DISPLAY_LOCAL, false);
	config_set_display_shown(&config, DISPLAY_HOURLY, false);
	config_set_display_shown(&config, DISPLAY_RADAR, false);
	products_configure(&products, &config);
	CHECK(!product_due(&products.forecast, false));
	CHECK(!product_due(&products.hourly, false));
	CHECK(!product_due(&products.radar, true));

	config_set_display_shown(&config, DISPLAY_EXTENDED, false);
	config_set_display_shown(&config, DISPLAY_HOURLY_GRAPH, false);
	products_configure(&products, &config);
	CHECK(!product_due(&products.forecast, true));
	CHECK(!product_due(&products.hourly, true));

	config_set_display_shown(&config, DISPLAY_EXTENDED, true);
	config_set_display_shown(&config, DISPLAY_HOURLY_GRAPH, true);
	config_set_display_shown(&config, DISPLAY_RADAR, true);
	products_configure(&products, &config);
	CHECK(product_due(&products.forecast, false));
	CHECK(product_due(&products.hourly, false));
	CHECK(product_due(&products.radar, false));

	config_set_display_shown(&config, DISPLAY_LOCAL, true);
	config_set_display_shown(&config, DISPLAY_HOURLY, true);
	products_configure(&products, &config);
	CHECK(!product_due(&products.forecast, false));
	CHECK(!product_due(&products.hourly, false));
	CHECK(!product_due(&products.radar, false));
	CHECK(product_due(&products.radar, true));
}

static void test_round(DisplayId display)
{
	Config config = { 0 };
	WeatherProducts products = { 0 };
	ProductState *state = display == DISPLAY_TRAVEL ? &products.travel : &products.regional;
	ProductRound round = { 0 };
	size_t index;
	products_configure(&products, &config);
	CHECK(!product_round_next(state, &round, 0, 0, 600, &index));
	CHECK(product_round_next(state, &round, 2, 1, 600, &index) && index == 0);

	config_set_display_shown(&config, display, false);
	products_configure(&products, &config);
	CHECK(!product_round_next(state, &round, 2, 2, 600, &index));
	config_set_display_shown(&config, display, true);
	products_configure(&products, &config);
	CHECK(product_round_next(state, &round, 2, 3, 600, &index) && index == 0);
	products_configure(&products, &config);
	CHECK(product_round_next(state, &round, 2, 4, 600, &index) && index == 1);
	CHECK(!product_round_next(state, &round, 2, 602, 600, &index));
	CHECK(product_round_next(state, &round, 2, 603, 600, &index) && index == 0);
	CHECK(product_round_next(state, &round, 2, 604, 600, &index) && index == 1);

	config_set_display_shown(&config, display, false);
	products_configure(&products, &config);
	config_set_display_shown(&config, display, true);
	products_configure(&products, &config);
	CHECK(product_round_next(state, &round, 2, 605, 600, &index) && index == 0);
}

int main(void)
{
	test_display_dependencies();
	test_reenable();
	test_round(DISPLAY_TRAVEL);
	test_round(DISPLAY_REGIONAL);
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
