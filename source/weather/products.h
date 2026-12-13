#pragma once
#include "config.h"

typedef enum { PRODUCT_DISABLED, PRODUCT_PENDING, PRODUCT_ACTIVE } ProductState;

typedef struct {
	ProductState forecast, hourly, latest, spc, radar, travel, regional;
} WeatherProducts;

typedef struct {
	size_t index;
	uint64_t next_round;
} ProductRound;

void products_configure(WeatherProducts *products, const Config *config);
bool product_due(ProductState *state, bool refresh);
bool product_round_next(ProductState *state, ProductRound *round, size_t count, uint64_t now, uint64_t interval,
	size_t *index);
