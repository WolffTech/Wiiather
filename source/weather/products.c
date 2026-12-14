#include "products.h"

#include <stdio.h>

static void set_enabled(ProductState *state, bool enabled)
{
	if (!enabled)
		*state = PRODUCT_DISABLED;
	else if (*state == PRODUCT_DISABLED)
		*state = PRODUCT_PENDING;
}

void products_configure(WeatherProducts *products, const Config *config)
{
	products->forecast.interval = FORECAST_SECONDS;
	products->hourly.interval = FORECAST_SECONDS;
	products->radar.interval = REFRESH_SECONDS;
	set_enabled(&products->forecast.state, config_display_shown(config, DISPLAY_LOCAL) ||
		config_display_shown(config, DISPLAY_EXTENDED));
	set_enabled(&products->hourly.state, config_display_shown(config, DISPLAY_HOURLY) ||
		config_display_shown(config, DISPLAY_HOURLY_GRAPH));
	set_enabled(&products->latest.state, config_display_shown(config, DISPLAY_LATEST_OBSERVATIONS));
	set_enabled(&products->spc, config_display_shown(config, DISPLAY_SPC_OUTLOOK));
	set_enabled(&products->radar.state, config_display_shown(config, DISPLAY_RADAR));
	set_enabled(&products->travel, config_display_shown(config, DISPLAY_TRAVEL));
	bool regional = config_display_shown(config, DISPLAY_REGIONAL);
	set_enabled(&products->regional_observations, regional);
	set_enabled(&products->regional_forecasts, regional);
}

bool product_due(ProductState *state, bool refresh)
{
	if (*state == PRODUCT_DISABLED || (*state == PRODUCT_ACTIVE && !refresh))
		return false;
	*state = PRODUCT_ACTIVE;
	return true;
}

bool product_fetch_due(ScheduledProduct *product, bool refresh, uint64_t now)
{
	if (!product->interval)
		return product_due(&product->state, refresh);
	if (!product_due(&product->state, now >= product->next))
		return false;
	product->next = now + product->interval;
	return true;
}

bool product_round_next(ProductState *state, ProductRound *round, size_t count, uint64_t now, uint64_t interval,
	size_t *index)
{
	if (*state == PRODUCT_PENDING)
		*round = (ProductRound){ 0 };
	if (!count || !product_due(state, round->index > 0 || now >= round->next_round))
		return false;
	if (round->index == 0)
		round->next_round = now + interval;
	*index = round->index++;
	if (round->index == count)
		round->index = 0;
	return true;
}

void fetch_begin(FetchReport *report, time_t now, unsigned interval)
{
	*report = (FetchReport){
		.attempted = now,
		.succeeded = report->succeeded,
		.next = interval ? now + interval : 0,
		.loading = true,
	};
}

void fetch_finish(FetchReport *report, time_t now, const char *error)
{
	report->loading = false;
	if (error)
		snprintf(report->error, sizeof report->error, "%s", error);
	else
		report->succeeded = now;
}

void fetch_round_result(FetchReport *report, time_t now, bool ok, bool last)
{
	if (ok) {
		report->received++;
		report->succeeded = now;
	}
	if (last) {
		report->loading = false;
		if (!report->received)
			snprintf(report->error, sizeof report->error, "No sites returned usable data.");
	}
}
