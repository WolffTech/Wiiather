// Host tests for the Local Radar's image times, crop, colors and timing: make test
#include <stdio.h>
#include <string.h>

#include "util/utc.h"
#include "weather/radar.h"

static int failures;

#define CHECK(cond)                                                          \
	do {                                                                 \
		if (!(cond)) {                                               \
			fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
			failures++;                                          \
		}                                                            \
	} while (0)

static time_t utc(int year, int month, int day, int hour, int minute)
{
	return (time_t)utc_days_from_civil(year, month, day) * 86400 + hour * 3600 + minute * 60;
}

static void test_url(void)
{
	char url[RADAR_URL_SIZE];
	radar_url(utc(2026, 12, 31, 23, 55), url);
	CHECK(!strcmp(url, "https://mesonet.agron.iastate.edu/archive/data/2026/12/31/GIS/uscomp/n0r_202612312355.png"));
	radar_url(utc(2027, 1, 1, 0, 0), url);
	CHECK(!strcmp(url, "https://mesonet.agron.iastate.edu/archive/data/2027/01/01/GIS/uscomp/n0r_202701010000.png"));
}

static void store(RadarImages *cache, time_t time)
{
	static RadarImage image;
	image.time = time;
	radar_store(cache, &image);
}

static void test_wanted_times(void)
{
	static RadarImages cache;
	time_t now = utc(2027, 1, 1, 0, 12) + 21;
	time_t newest = radar_newest(&cache, now);
	CHECK(newest == utc(2027, 1, 1, 0, 10));
	RadarTimes missing = radar_missing(&cache, newest);
	CHECK(missing.count == RADAR_IMAGES);
	CHECK(missing.times[0] == utc(2026, 12, 31, 23, 45));
	CHECK(missing.times[2] == utc(2026, 12, 31, 23, 55));
	CHECK(missing.times[3] == utc(2027, 1, 1, 0, 0));
	CHECK(missing.times[5] == newest);
	for (size_t i = 0; i < missing.count; i++)
		store(&cache, missing.times[i]);
	CHECK(!radar_missing(&cache, newest).count);

	missing = radar_missing(&cache, radar_newest(&cache, now + 600));
	CHECK(missing.count == 2);
	CHECK(missing.times[0] == utc(2027, 1, 1, 0, 15) && missing.times[1] == utc(2027, 1, 1, 0, 20));

	CHECK(radar_newest(&cache, now - 600) == newest);
	CHECK(!radar_missing(&cache, radar_newest(&cache, now - 600)).count);
}

static void test_unpublished_newest(void)
{
	static RadarImages cache;
	time_t now = utc(2026, 10, 16, 6, 0) + 5;
	time_t newest = radar_newest(&cache, now);
	CHECK(radar_skip_newest(&newest, now));
	CHECK(newest == utc(2026, 10, 16, 5, 55));
	RadarTimes missing = radar_missing(&cache, newest);
	CHECK(missing.count == RADAR_IMAGES);
	CHECK(missing.times[0] == utc(2026, 10, 16, 5, 30) && missing.times[5] == newest);
	for (size_t i = 0; i < missing.count; i++)
		store(&cache, missing.times[i]);

	newest = radar_newest(&cache, now);
	CHECK(radar_missing(&cache, newest).count == 1);
	CHECK(radar_skip_newest(&newest, now));
	CHECK(!radar_missing(&cache, newest).count);

	newest = radar_newest(&cache, now);
	size_t skips = 0;
	while (radar_skip_newest(&newest, now))
		skips++;
	CHECK(skips == 3 && now - newest < RADAR_STALE_SECONDS);
}

static void test_permanent_gap(void)
{
	static RadarImages cache;
	time_t gap = utc(2026, 10, 16, 6, 0);
	for (int i = -5; i <= 2; i++)
		if (i != 0)
			store(&cache, gap + i * RADAR_INTERVAL_SECONDS);
	RadarTimes missing = radar_missing(&cache, gap + 2 * RADAR_INTERVAL_SECONDS);
	CHECK(missing.count == 1 && missing.times[0] == gap);
	time_t newest = radar_newest(&cache, gap + 6 * RADAR_INTERVAL_SECONDS);
	missing = radar_missing(&cache, newest);
	CHECK(missing.count == 4 && missing.times[0] == gap + 3 * RADAR_INTERVAL_SECONDS);
}

static void test_progressive_loop(void)
{
	static RadarImages cache, loop;
	static RadarImage image;
	time_t now = utc(2026, 10, 16, 0, 10);
	RadarTimes times = radar_missing(&cache, now), missing = times;
	CHECK(missing.count == RADAR_IMAGES);
	CHECK(!radar_publish(&loop, &cache, now));
	for (size_t i = missing.count; i > 0; i--) {
		if (i == 3)
			continue;
		image.time = missing.times[i - 1];
		radar_store(&cache, &image);
		CHECK(radar_publish(&loop, &cache, now) == (i > 3));
		CHECK(loop.count == (i > 3 ? RADAR_IMAGES + 1 - i : 3));
		CHECK(loop.images[loop.count - 1].time == now);
	}
	missing = radar_missing(&cache, now);
	CHECK(missing.count == 1 && missing.times[0] == times.times[2]);
	image.time = missing.times[0];
	radar_store(&cache, &image);
	CHECK(radar_publish(&loop, &cache, now));
	CHECK(loop.count == RADAR_IMAGES);
	for (size_t i = 0; i < loop.count; i++)
		CHECK(loop.images[i].time == times.times[i]);
	CHECK(!radar_missing(&cache, now).count);
	CHECK(!radar_publish(&loop, &cache, now));

	image.time = now + 2 * RADAR_INTERVAL_SECONDS;
	radar_store(&cache, &image);
	CHECK(!radar_publish(&loop, &cache, image.time));
	CHECK(loop.count == RADAR_IMAGES && loop.images[5].time == now);
	image.time = now + RADAR_INTERVAL_SECONDS;
	radar_store(&cache, &image);
	CHECK(radar_publish(&loop, &cache, now + 600));
	CHECK(loop.count == RADAR_IMAGES && loop.images[0].time == times.times[2]);
	CHECK(loop.images[5].time == now + 600);

	image.time = now + 1500;
	radar_store(&cache, &image);
	CHECK(!radar_stale(&loop, now + 600 + RADAR_STALE_SECONDS - 1));
	CHECK(radar_stale(&loop, now + 600 + RADAR_STALE_SECONDS));
	CHECK(!radar_publish(&loop, &cache, now + 600 + RADAR_STALE_SECONDS - 1));
	CHECK(radar_publish(&loop, &cache, now + 600 + RADAR_STALE_SECONDS));
	CHECK(loop.count == 1 && loop.images[0].time == image.time);
}

static void test_crop(void)
{
	RadarCrop crop;
	// Detroit: the crop starts at canvas (1704, 395) of the 6000x2600 composite.
	radar_crop(42.33, -83.05, 6000, 2600, &crop);
	CHECK(crop.src_x[0] == 4010);
	CHECK(crop.src_x[RADAR_WIDTH - 1] == 4572); // canvas 1943
	CHECK(crop.src_y[0] == 642);
	CHECK(crop.src_y[RADAR_HEIGHT - 1] == 905); // canvas 557

	// Key West runs off the bottom of ws4kp's canvas; the rest is transparent.
	radar_crop(24.55, -81.78, 6000, 2600, &crop);
	CHECK(crop.src_y[112] == 2599);
	CHECK(crop.src_y[113] == -1);
	CHECK(crop.src_y[RADAR_HEIGHT - 1] == -1);
}

static void test_colors(void)
{
	CHECK(radar_color(0, 0, 0) == 0);
	CHECK(radar_color(1, 160, 246) == 0);
	CHECK(radar_color(0, 255, 0) == 0x31D216FF);
	CHECK(radar_color(255, 0, 0) == radar_color(214, 0, 0));
	CHECK(radar_color(255, 0, 255) == 0x731F04FF);
	CHECK(radar_color(12, 34, 56) == 0x0C2238FF); // passed through

	static const uint8_t palette[][3] = { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 236, 236 }, { 0, 255, 0 },
		{ 255, 0, 0 }, { 214, 0, 0 }, { 192, 0, 0 } };
	static RadarImage image;
	uint8_t remap[256];
	CHECK(radar_palette(palette, sizeof palette / sizeof palette[0], &image, remap));
	CHECK(remap[0] == 0 && remap[1] == 0 && remap[2] == 0);
	CHECK(image.colors[0] == 0);
	CHECK(image.colors[remap[3]] == 0x31D216FF);
	CHECK(remap[4] == remap[5] && remap[4] != remap[3]);
	CHECK(image.colors[remap[6]] == 0x731F04FF);
	CHECK(remap[200] == 0); // past the palette

	// 256 distinct colors plus transparency don't fit.
	static uint8_t gray[256][3];
	for (int i = 0; i < 256; i++)
		gray[i][0] = gray[i][1] = gray[i][2] = (uint8_t)i;
	CHECK(radar_palette(gray, 256, &image, remap)); // black is transparent
	gray[0][2] = 7;
	CHECK(!radar_palette(gray, 256, &image, remap));
}

static void test_map_origin(void)
{
	int x, y;
	radar_map_origin(42.33, -83.05, &x, &y);
	CHECK(x == 4632 && y == 1014);
	// Clamped to the map.
	radar_map_origin(10, -60, &x, &y);
	CHECK(x == 6800 - 680 && y == 4255 - 387);
}

static void test_steps(void)
{
	uint32_t total = 0;
	for (size_t i = 0; i < RADAR_STEPS; i++)
		total += radar_step_ms(i);
	CHECK(total == 39 * 350);
	CHECK(radar_step_ms(0) == 1400);
	CHECK(radar_step_image(0, 6) == 5);
	CHECK(radar_step_image(1, 6) == 0);
	CHECK(radar_step_image(RADAR_STEPS - 1, 6) == 5);
	// Missing images drop off the old end.
	CHECK(radar_step_image(0, 4) == 3);
	CHECK(radar_step_image(1, 4) == 0);
	CHECK(radar_step_image(3, 4) == 0);
	CHECK(radar_step_image(4, 4) == 1);
	CHECK(radar_step_image(0, 1) == 0);
}

static void test_time_label(void)
{
	char label[12];
	radar_time_label(utc(2026, 10, 16, 15, 5), label);
	CHECK(strcmp(label, "\xa0" "3:05 PM") == 0);
	radar_time_label(utc(2026, 10, 16, 0, 30), label);
	CHECK(strcmp(label, "12:30 AM") == 0);
	radar_time_label(utc(2026, 10, 16, 12, 0), label);
	CHECK(strcmp(label, "12:00 PM") == 0);
	radar_time_label(utc(2026, 10, 16, 10, 45), label);
	CHECK(strcmp(label, "10:45 AM") == 0);
}

int main(void)
{
	test_url();
	test_wanted_times();
	test_unpublished_newest();
	test_permanent_gap();
	test_progressive_loop();
	test_crop();
	test_colors();
	test_map_origin();
	test_steps();
	test_time_label();
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
