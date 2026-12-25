#include "weather.h"

#include <math.h>
#include <network.h>
#include <ogc/lwp.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/mutex.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "net/ca_update.h"
#include "net/https.h"
#include "nws.h"
#include "products.h"
#include "radar_fetch.h"

#define RETRY_SECONDS 60
#define ALERTS_SECONDS 60 // ws4kp refreshes hazards every minute
#define CA_CHECK_SECONDS (24 * 60 * 60)
#define CA_RESCUE_SECONDS (60 * 60) // between unverified fetches after trust failures
#define STACK_SIZE (128 * 1024)

static lwp_t thread;
static mutex_t lock;
static WeatherSnapshot shared;
static uint32_t shared_dirty;
static bool expiry_checked;
static time_t last_expiry_check;
static WeatherProducts products;
static time_t spc_clock_offset;
static time_t forecast_utc, forecast_rtc;
static RadarImages shared_radar;
static u32 radar_generation; // increments whenever shared_radar changes
static char app_dir[256];
static bool has_location;
// Discard results from before a location change or settings reset.
static u32 location_version;

// Locks and returns true if `version` is still the current location;
// otherwise leaves the lock released.
static bool lock_current(u32 version)
{
	LWP_MutexLock(lock);
	if (location_version == version)
		return true;
	LWP_MutexUnlock(lock);
	return false;
}

static void set_status(u32 version, WeatherStatus status, const char *fmt, ...)
{
	if (!lock_current(version))
		return;
	// Keep showing old data while a refresh is in flight or fails.
	if (shared.status != WEATHER_READY)
		shared.status = status;
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(shared.message, sizeof shared.message, fmt, ap);
	va_end(ap);
	if (status == WEATHER_FAILED) {
		fetch_finish(&shared.reports.current, time(NULL), shared.message);
		shared.reports.current.next = time(NULL) + RETRY_SECONDS;
	}
	LWP_MutexUnlock(lock);
}

static u32 current_version(void)
{
	LWP_MutexLock(lock);
	u32 version = location_version;
	LWP_MutexUnlock(lock);
	return version;
}

static bool bring_up_network(void)
{
	char ip[16] = { 0 };
	set_status(current_version(), WEATHER_LOADING, "Connecting to network...");
	// if_config wraps net_init with DHCP and its own retries.
	s32 ret = if_config(ip, NULL, NULL, true, 20);
	if (ret < 0) {
		set_status(current_version(), WEATHER_FAILED, "Network unavailable (%d). Check Wii Internet settings.", ret);
		return false;
	}
	char err[128];
	set_status(current_version(), WEATHER_LOADING, "Loading certificates...");
	if (!https_init(err, sizeof err)) {
		set_status(current_version(), WEATHER_FAILED, "%s", err);
		return false;
	}
	ca_update_init(app_dir);
	LWP_MutexLock(lock);
	shared.ca_date = ca_update_date();
	LWP_MutexUnlock(lock);
	return true;
}

// Call with the lock held.
static void mark_dirty(uint32_t bits)
{
	shared_dirty |= bits;
	shared.generation++;
}

static void update_utc_offset(void)
{
	time_t utc, rtc;
	if (!https_last_date(&utc, &rtc))
		return;
	// Zones are offset in multiples of 15 minutes, so rounding absorbs request
	// latency and RTC drift.
	long offset = lround(difftime(rtc, utc) / 900) * 900;
	if (!shared.has_utc_offset || shared.utc_offset != offset) {
		shared.utc_offset = offset;
		shared.has_utc_offset = true;
		shared_dirty |= WEATHER_DIRTY_HOURLY | WEATHER_DIRTY_ALMANAC | WEATHER_DIRTY_RADAR;
	}
}

static bool radar_progress(size_t image, size_t total, void *context)
{
	if (!lock_current(*(u32 *)context))
		return false;
	bool enabled = products.radar.state != PRODUCT_DISABLED;
	shared.reports.radar_image = image;
	shared.reports.radar_total = total;
	LWP_MutexUnlock(lock);
	return enabled;
}

static void publish_radar(const RadarImages *cache, void *context)
{
	if (!lock_current(*(u32 *)context))
		return;
	time_t now = time(NULL);
	if (radar_publish(&shared_radar, cache, now - shared.utc_offset)) {
		radar_generation++;
		shared.reports.radar.succeeded = now;
	}
	LWP_MutexUnlock(lock);
}

// The Local Radar is optional too. Its images are kept from an earlier
// refresh if a later one fails, and reused as they slide back in time.
static void refresh_radar(const Location *loc, u32 version)
{
	static RadarImages cache; // for `cache_version`'s location
	static u32 cache_version;
	if (cache_version != version) {
		cache_version = version;
		cache.count = 0;
	}
	time_t utc, rtc;
	RadarRequest request = { .progress = radar_progress, .publish = publish_radar, .context = &version };
	bool completed = false;
	if (https_last_date(&utc, &rtc))
		completed = radar_fetch(loc->lat, loc->lon, utc + (time(NULL) - rtc), &cache, &request);
	else
		snprintf(request.error, sizeof request.error, "No server time for radar.");
	publish_radar(&cache, &version);
	if (!lock_current(version))
		return;
	time_t now = time(NULL);
	FetchReport *report = &shared.reports.radar;
	bool ok = completed && !request.error[0];
	if (ok && cache.count && shared_radar.count &&
		cache.images[cache.count - 1].time > shared_radar.images[shared_radar.count - 1].time) {
		ok = false;
		snprintf(request.error, sizeof request.error, "Waiting for consecutive radar images.");
	}
	fetch_finish(report, now, ok ? NULL : request.error);
	if (!ok)
		shared.reports.radar_image = request.failed_image;
	unsigned delay = completed ? REFRESH_SECONDS : RETRY_SECONDS;
	products.radar.next = ticks_to_secs(gettime()) + delay;
	report->next = now + delay;
	LWP_MutexUnlock(lock);
}

static bool refresh_current(u32 version, HomeGrid *home)
{
	char err[128];
	if (!lock_current(version))
		return false;
	fetch_begin(&shared.reports.current, time(NULL), 0);
	LWP_MutexUnlock(lock);
	if (!home->has_point)
		set_status(version, WEATHER_LOADING, "Finding forecast office...");
	if (!home_resolve(home, err, sizeof err)) {
		set_status(version, WEATHER_FAILED, "%s", err);
		return false;
	}

	set_status(version, WEATHER_LOADING, "Loading current conditions...");
	static Observation obs;
	if (!home_observation(home, &obs, err, sizeof err)) {
		set_status(version, WEATHER_FAILED, "%s", err);
		return false;
	}
	if (!lock_current(version))
		return false;
	shared.status = WEATHER_READY;
	shared.message[0] = '\0';
	shared.point = home->point;
	shared.observation = obs;
	shared.updated = time(NULL);
	fetch_finish(&shared.reports.current, shared.updated, NULL);
	update_utc_offset();
	mark_dirty(WEATHER_DIRTY_CURRENT);
	LWP_MutexUnlock(lock);

	return true;
}

static bool fetch_due(u32 version, ScheduledProduct *product, FetchReport *report, bool refresh)
{
	if (!lock_current(version))
		return false;
	bool due = product_fetch_due(product, refresh, ticks_to_secs(gettime()));
	if (due) {
		time_t now = time(NULL);
		time_t next = shared.reports.current.next;
		fetch_begin(report, now, product->interval);
		if (!product->interval && next > now)
			report->next = next;
		if (product == &products.radar)
			shared.reports.radar_image = shared.reports.radar_total = 0;
	}
	LWP_MutexUnlock(lock);
	return due;
}

static bool lock_result(u32 version, FetchReport *report, bool success, const char *error)
{
	if (!lock_current(version))
		return false;
	fetch_finish(report, time(NULL), success ? NULL : error);
	if (!success)
		LWP_MutexUnlock(lock);
	return success;
}

static void refresh_products(const Location *loc, u32 version, Units units, HomeGrid *home, bool refresh)
{
	char err[128];
	WeatherReports *r = &shared.reports;
	// The forecast is optional: displays that need it are skipped without it.
	static Forecast forecast;
	if (fetch_due(version, &products.forecast, &r->forecast, refresh) &&
		lock_result(version, &r->forecast, home_forecast(home, units, &forecast, err, sizeof err), err)) {
		shared.point = home->point;
		shared.has_forecast = true;
		shared.forecast = forecast;
		https_last_date(&forecast_utc, &forecast_rtc);
		mark_dirty(WEATHER_DIRTY_FORECAST);
		LWP_MutexUnlock(lock);
	}

	// So is the hourly forecast.
	static HourlyForecast hourly;
	if (fetch_due(version, &products.hourly, &r->hourly, refresh) &&
		lock_result(version, &r->hourly, home_hourly(home, &hourly, err, sizeof err), err)) {
		shared.point = home->point;
		shared.has_hourly = true;
		shared.hourly = hourly;
		mark_dirty(WEATHER_DIRTY_HOURLY);
		LWP_MutexUnlock(lock);
	}

	// Latest Observations are optional too.
	static LatestObservations latest;
	if (fetch_due(version, &products.latest, &r->latest, refresh) &&
		lock_result(version, &r->latest, nws_get_latest_observations(loc->lat, loc->lon, &latest),
			"No nearby stations returned usable data.")) {
		shared.has_latest_observations = true;
		shared.latest_observations = latest;
		mark_dirty(WEATHER_DIRTY_LATEST);
		LWP_MutexUnlock(lock);
	}

	if (radar_supported(home->point.state) && fetch_due(version, &products.radar, &r->radar, refresh))
		refresh_radar(loc, version);
}

static void refresh_spc(const Location *loc, u32 version, bool location_changed)
{
	static u64 next[SPC_DAYS];
	if (!lock_current(version))
		return;
	if (product_due(&products.spc, false) || location_changed)
		memset(next, 0, sizeof next);
	for (size_t i = 0; i < SPC_DAYS && products.spc == PRODUCT_ACTIVE; i++) {
		u64 start = gettime();
		if (start < next[i])
			continue;
		if (https_host_pacing("www.spc.noaa.gov"))
			break;
		FetchReport *report = &shared.reports.spc[i];
		fetch_begin(report, time(NULL), 0);
		LWP_MutexUnlock(lock);
		char err[128] = { 0 };
		SpcDay fetched = nws_get_spc_day(loc->lat, loc->lon, i, err, sizeof err);
		time_t utc, rtc;
		bool timed = https_last_date(&utc, &rtc);
		if (!lock_current(version))
			return;
		if (products.spc != PRODUCT_ACTIVE) {
			report->loading = false;
			break;
		}
		if (timed)
			spc_clock_offset = rtc - utc;
		time_t now = timed ? time(NULL) - spc_clock_offset : 0;
		SpcDay *day = &shared.spc_outlook.days[i];
		SpcDay before = *day;
		bool success = spc_update(day, fetched, now);
		if (!success && !err[0])
			snprintf(err, sizeof err, "Invalid or expired outlook.");
		if (before.expires != day->expires || before.risk != day->risk)
			mark_dirty(WEATHER_DIRTY_SPC);
		u64 finish = gettime();
		u64 base = success ? start : finish;
		time_t checked_at = now - (time_t)ticks_to_secs(finish - base);
		unsigned delay = spc_poll_delay(i, checked_at, success);
		next[i] = base + secs_to_ticks(delay);
		fetch_finish(report, time(NULL), success ? NULL : err);
		report->next = time(NULL) + delay - (time_t)ticks_to_secs(finish - base);
	}
	LWP_MutexUnlock(lock);
}

// Alerts are optional and need only the location, so failures never block
// other data. A failed fetch keeps the old alerts until they expire, judged by
// the RTC's time since the last server clock reading.
static void refresh_alerts(const Location *loc, u32 version)
{
	static Alerts alerts;
	static time_t server_utc, local_at_server;
	char err[128];
	time_t now = 0;
	if (!lock_current(version))
		return;
	fetch_begin(&shared.reports.alerts, time(NULL), 0);
	LWP_MutexUnlock(lock);
	bool ok = nws_get_alerts(loc->lat, loc->lon, &alerts, &now, err, sizeof err);
	if (now) {
		server_utc = now;
		local_at_server = time(NULL);
	}
	if (!lock_current(version))
		return;
	fetch_finish(&shared.reports.alerts, time(NULL), ok ? NULL : err);
	shared.reports.alerts.next = time(NULL) + ALERTS_SECONDS;
	Alerts before = shared.alerts;
	if (ok)
		shared.alerts = alerts;
	else if (server_utc)
		alerts_drop_expired(&shared.alerts, server_utc + (time(NULL) - local_at_server));
	shared.alert_fetches++;
	if (memcmp(&before, &shared.alerts, sizeof before) != 0 || shared.alert_fetches % ALERTS_VIEWED_FETCHES == 1)
		mark_dirty(WEATHER_DIRTY_ALERTS);
	LWP_MutexUnlock(lock);
}

static bool next_in_round(u32 version, ProductState *state, ProductRound *round, FetchReport *report,
	size_t count, unsigned seconds, size_t *index)
{
	if (https_host_cooling_down("api.weather.gov") || !lock_current(version))
		return false;
	bool due = product_round_next(state, round, count, gettime(), secs_to_ticks(seconds), index);
	if (due && !*index)
		fetch_begin(report, time(NULL), seconds);
	LWP_MutexUnlock(lock);
	return due;
}

static void refresh_travel_city(size_t i)
{
	TravelDay day;
	bool ok = nws_get_travel_day(&travel_cities[i], &day);
	LWP_MutexLock(lock);
	fetch_round_result(&shared.reports.travel, time(NULL), ok, i + 1 == TRAVEL_CITY_COUNT);
	if (!ok) {
		LWP_MutexUnlock(lock);
		return;
	}
	https_last_date(&forecast_utc, &forecast_rtc);
	TravelForecast *t = &shared.travel;
	if (!t->has_day[i] || memcmp(&t->days[i], &day, sizeof day) != 0) {
		t->has_day[i] = true;
		t->days[i] = day;
		mark_dirty(WEATHER_DIRTY_TRAVEL);
	}
	LWP_MutexUnlock(lock);
}

// The worker's copies of the Regional Forecast sites, with cached lookups.
static RegionalSource regional_sources[REGIONAL_MAX_SITES];

// Picks the sites once the location's state is known. Returns the count.
static size_t select_regional(const Location *loc, const NwsPoint *point, u32 version)
{
	RegionalFrame frame = regional_frame(loc->lat, loc->lon, point->state);
	static RegionalSite sites[REGIONAL_MAX_SITES];
	size_t count = regional_select_sites(loc->lat, loc->lon, &frame, sites);
	for (size_t i = 0; i < count; i++)
		regional_sources[i] = (RegionalSource){ .site = sites[i] };
	if (!lock_current(version))
		return 0;
	RegionalForecast *r = &shared.regional;
	memset(r, 0, sizeof *r);
	r->frame = frame;
	r->count = count;
	memcpy(r->sites, sites, count * sizeof sites[0]);
	mark_dirty(WEATHER_DIRTY_REGIONAL);
	LWP_MutexUnlock(lock);
	return count;
}

static void refresh_regional_observation(u32 version, size_t i)
{
	RegionalPeriod observation;
	bool ok = nws_get_regional_observation(&regional_sources[i], &observation);
	if (!lock_current(version))
		return;
	fetch_round_result(&shared.reports.regional_observations, time(NULL), ok, i + 1 == shared.regional.count);
	if (!ok) {
		LWP_MutexUnlock(lock);
		return;
	}
	RegionalData *data = &shared.regional.data[i];
	if (!data->has_observation || memcmp(&data->observation, &observation, sizeof observation) != 0) {
		data->has_observation = true;
		data->observation = observation;
		mark_dirty(WEATHER_DIRTY_REGIONAL);
	}
	LWP_MutexUnlock(lock);
}

static void refresh_regional_forecast(u32 version, size_t i)
{
	RegionalPeriods forecast;
	bool ok = nws_get_regional_forecast(&regional_sources[i], &forecast);
	if (!lock_current(version))
		return;
	fetch_round_result(&shared.reports.regional_forecasts, time(NULL), ok, i + 1 == shared.regional.count);
	if (!ok) {
		LWP_MutexUnlock(lock);
		return;
	}
	https_last_date(&forecast_utc, &forecast_rtc);
	RegionalPeriods *stored = &shared.regional.data[i].forecast;
	if (memcmp(stored, &forecast, sizeof forecast) != 0) {
		*stored = forecast;
		mark_dirty(WEATHER_DIRTY_REGIONAL);
	}
	LWP_MutexUnlock(lock);
}

static void *worker(void *arg)
{
	while (!bring_up_network())
		sleep(RETRY_SECONDS);

	HomeGrid home = { 0 };
	u32 seen_version = 0;
	LWP_MutexLock(lock);
	Units seen_units = shared.units;
	LWP_MutexUnlock(lock);
	u64 next_alerts = 0, next_refresh = 0, next_ca_rescue = 0;
	ProductRound travel = { 0 }, regional = { 0 }, regional_obs = { 0 };
	// Regional sites for `regional_version`, fetched in rounds like the travel cities.
	u32 regional_version = 0;
	size_t regional_count = 0;
	// Let the weather load before the first CA check.
	u64 next_ca_check = gettime() + secs_to_ticks(RETRY_SECONDS);
	// Poll every second so a new location loads promptly.
	for (;; sleep(1)) {
		u64 now = gettime();
		if (https_take_trust_failure() && now >= next_ca_rescue) {
			// The CA list may be too old to verify the servers. Fetch the
			// signed list without TLS verification, and retry right away if
			// it was newer.
			next_ca_rescue = now + secs_to_ticks(CA_RESCUE_SECONDS);
			if (ca_update_check(true)) {
				next_alerts = next_refresh = now;
				products.forecast.next = products.hourly.next = products.radar.next = 0;
			}
		} else if (now >= next_ca_check) {
			ca_update_check(false);
			next_ca_check = gettime() + secs_to_ticks(CA_CHECK_SECONDS);
		}
		LWP_MutexLock(lock);
		shared.ca_date = ca_update_date();
		u32 version = location_version;
		Location loc = shared.location;
		Units units = shared.units;
		bool located = has_location;
		bool ready = shared.status == WEATHER_READY;
		bool regional_enabled = products.regional_observations != PRODUCT_DISABLED;
		LWP_MutexUnlock(lock);
		if (!located)
			continue;
		if (units != seen_units) {
			seen_units = units;
			products.forecast.next = 0;
		}
		bool location_changed = version != seen_version;
		if (location_changed) {
			seen_version = version;
			home = (HomeGrid){ .location = loc };
			next_alerts = next_refresh = gettime();
			products.forecast.next = products.hourly.next = products.radar.next = 0;
		}
		// Alerts first so the Hazards display can lead the first rotation.
		if (gettime() >= next_alerts) {
			refresh_alerts(&loc, version);
			next_alerts = gettime() + secs_to_ticks(ALERTS_SECONDS);
		}
		if (current_version() != version)
			continue;
		home_begin_pass(&home, ticks_to_secs(gettime()));
		bool refresh = gettime() >= next_refresh;
		if (refresh)
			ready = refresh_current(version, &home);
		if (ready)
			refresh_products(&loc, version, units, &home, refresh);
		refresh_spc(&loc, version, location_changed);
		if (refresh) {
			unsigned delay = ready ? REFRESH_SECONDS : RETRY_SECONDS;
			next_refresh = gettime() + secs_to_ticks(delay);
			if (!lock_current(version))
				continue;
			time_t next = time(NULL) + delay;
			shared.reports.current.next = next;
			shared.reports.latest.next = next;
			LWP_MutexUnlock(lock);
		}

		size_t index;
		if (next_in_round(version, &products.travel, &travel, &shared.reports.travel,
			    TRAVEL_CITY_COUNT, CITY_FORECAST_SECONDS, &index))
			refresh_travel_city(index);

		// Regional sites likewise, once the point gives the location's state.
		if (!home.has_point || !regional_enabled)
			continue;
		if (regional_version != version) {
			regional_version = version;
			regional_count = select_regional(&loc, &home.point, version);
			regional = (ProductRound){ 0 };
			regional_obs = (ProductRound){ 0 };
		}
		if (next_in_round(version, &products.regional_observations, &regional_obs,
			    &shared.reports.regional_observations, regional_count, REFRESH_SECONDS, &index))
			refresh_regional_observation(version, index);
		if (next_in_round(version, &products.regional_forecasts, &regional,
			    &shared.reports.regional_forecasts, regional_count, CITY_FORECAST_SECONDS, &index))
			refresh_regional_forecast(version, index);
	}
	return NULL;
}

void weather_start(const Config *config)
{
	snprintf(app_dir, sizeof app_dir, "%s", config->dir);
	LWP_MutexInit(&lock, false);
	shared.units = config->units;
	products_configure(&products, config);
	shared.hidden_displays = config->hidden_displays;
	shared.status = WEATHER_LOADING;
	snprintf(shared.message, sizeof shared.message, "Starting...");
	has_location = config->has_location;
	if (has_location) {
		shared.location = config->location;
		location_version = 1;
	}
	mark_dirty(WEATHER_DIRTY_ALL);
	LWP_CreateThread(&thread, worker, NULL, NULL, STACK_SIZE, 48);
}

void weather_set_location(const Location *location)
{
	LWP_MutexLock(lock);
	has_location = true;
	location_version++;
	// The units, clock reading and travel cities don't depend on the location.
	WeatherSnapshot *s = &shared;
	Units units = s->units;
	u32 hidden_displays = s->hidden_displays;
	bool has_utc_offset = s->has_utc_offset;
	long utc_offset = s->utc_offset;
	u32 generation = s->generation;
	u64 ca_date = s->ca_date;
	TravelForecast travel = s->travel;
	FetchReport travel_report = s->reports.travel;
	memset(s, 0, sizeof *s);
	s->status = WEATHER_LOADING;
	snprintf(s->message, sizeof s->message, "Loading...");
	s->location = *location;
	s->units = units;
	s->hidden_displays = hidden_displays;
	s->has_utc_offset = has_utc_offset;
	s->utc_offset = utc_offset;
	s->ca_date = ca_date;
	s->travel = travel;
	s->reports.travel = travel_report;
	s->generation = generation;
	mark_dirty(WEATHER_DIRTY_ALL);
	shared_radar.count = 0;
	radar_generation++;
	LWP_MutexUnlock(lock);
}

void weather_configure(const Config *config)
{
	LWP_MutexLock(lock);
	products_configure(&products, config);
	shared.hidden_displays = config->hidden_displays;
	if (!config->has_location && has_location) {
		has_location = false;
		location_version++;
	}
	if (shared.units != config->units) {
		shared.units = config->units;
		mark_dirty(WEATHER_DIRTY_ALL);
	}
	LWP_MutexUnlock(lock);
}

static uint32_t drop_expired_forecasts(time_t now)
{
	uint32_t dirty = 0;
	if (forecast_drop_expired(&shared.forecast, now))
		dirty |= WEATHER_DIRTY_FORECAST;
	shared.has_forecast = shared.forecast.count > 0;
	TravelForecast *travel = &shared.travel;
	for (size_t i = 0; i < TRAVEL_CITY_COUNT; i++) {
		if (travel->has_day[i] && travel->days[i].end <= now) {
			travel->has_day[i] = false;
			dirty |= WEATHER_DIRTY_TRAVEL;
		}
	}
	for (size_t i = 0; i < shared.regional.count; i++) {
		if (regional_drop_expired(&shared.regional.data[i].forecast, now))
			dirty |= WEATHER_DIRTY_REGIONAL;
	}
	return dirty;
}

bool weather_snapshot_update(WeatherSnapshot *out, uint32_t *dirty)
{
	LWP_MutexLock(lock);
	time_t rtc = time(NULL);
	if (!expiry_checked || rtc != last_expiry_check) {
		expiry_checked = true;
		last_expiry_check = rtc;
		uint32_t expired = 0;
		if (forecast_utc)
			expired |= drop_expired_forecasts(forecast_utc + (rtc - forecast_rtc));
		if (spc_drop_expired(&shared.spc_outlook, rtc - spc_clock_offset))
			expired |= WEATHER_DIRTY_SPC;
		if (expired)
			mark_dirty(expired);
	}
	bool changed = shared.generation != out->generation;
	if (changed) {
		uint32_t mask = out->generation == 0 ? WEATHER_DIRTY_ALL : shared_dirty;
		*out = shared;
		shared_dirty = 0;
		if (dirty)
			*dirty = mask;
	} else {
		out->reports = shared.reports;
		out->hidden_displays = shared.hidden_displays;
		out->status = shared.status;
		memcpy(out->message, shared.message, sizeof out->message);
		out->updated = shared.updated;
		out->ca_date = shared.ca_date;
		if (dirty)
			*dirty = 0;
	}
	out->reports.radar_stale = out->has_utc_offset && radar_stale(&shared_radar, rtc - out->utc_offset);
	LWP_MutexUnlock(lock);
	return changed;
}

bool weather_radar(u32 *generation, RadarImages *out)
{
	LWP_MutexLock(lock);
	bool changed = *generation != radar_generation;
	if (changed) {
		*out = shared_radar;
		*generation = radar_generation;
	}
	LWP_MutexUnlock(lock);
	return changed;
}
