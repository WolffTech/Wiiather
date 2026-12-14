#pragma once
#include <time.h>

#include "config.h"

#define REFRESH_SECONDS (10 * 60)
#define FORECAST_SECONDS (30 * 60)
#define CITY_FORECAST_SECONDS (60 * 60)

typedef enum { PRODUCT_DISABLED, PRODUCT_PENDING, PRODUCT_ACTIVE } ProductState;

typedef struct {
	ProductState state;
	unsigned interval;
	uint64_t next;
} ScheduledProduct;

typedef struct {
	ScheduledProduct forecast, hourly, latest, radar;
	ProductState spc, travel, regional_observations, regional_forecasts;
} WeatherProducts;

typedef struct {
	size_t index;
	uint64_t next_round;
} ProductRound;

void products_configure(WeatherProducts *products, const Config *config);
bool product_due(ProductState *state, bool refresh);
bool product_fetch_due(ScheduledProduct *product, bool refresh, uint64_t now);
bool product_round_next(ProductState *state, ProductRound *round, size_t count, uint64_t now, uint64_t interval,
	size_t *index);

typedef struct {
	time_t attempted, succeeded, next;
	bool loading;
	size_t received;
	char error[80];
} FetchReport;

void fetch_begin(FetchReport *report, time_t now, unsigned interval);
void fetch_finish(FetchReport *report, time_t now, const char *error);
void fetch_round_result(FetchReport *report, time_t now, bool ok, bool last);
