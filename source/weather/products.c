#include "products.h"

static void set_enabled(ProductState *state, bool enabled)
{
	if (!enabled)
		*state = PRODUCT_DISABLED;
	else if (*state == PRODUCT_DISABLED)
		*state = PRODUCT_PENDING;
}

void products_configure(WeatherProducts *products, const Config *config)
{
	set_enabled(&products->forecast, config_display_shown(config, DISPLAY_LOCAL) ||
		config_display_shown(config, DISPLAY_EXTENDED));
	set_enabled(&products->hourly, config_display_shown(config, DISPLAY_HOURLY) ||
		config_display_shown(config, DISPLAY_HOURLY_GRAPH));
	set_enabled(&products->latest, config_display_shown(config, DISPLAY_LATEST_OBSERVATIONS));
	set_enabled(&products->spc, config_display_shown(config, DISPLAY_SPC_OUTLOOK));
	set_enabled(&products->radar, config_display_shown(config, DISPLAY_RADAR));
	set_enabled(&products->travel, config_display_shown(config, DISPLAY_TRAVEL));
	set_enabled(&products->regional, config_display_shown(config, DISPLAY_REGIONAL));
}

bool product_due(ProductState *state, bool refresh)
{
	if (*state == PRODUCT_DISABLED || (*state == PRODUCT_ACTIVE && !refresh))
		return false;
	*state = PRODUCT_ACTIVE;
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
