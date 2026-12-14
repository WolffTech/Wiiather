#include <fat.h>
#include <gccore.h>
#include <grrlib.h>
#include <ogc/lwp_watchdog.h>
#include <stdio.h>
#include <wiiuse/wpad.h>

#include "audio/music.h"
#include "config.h"
#include "render/gfx.h"
#include "screens/displays.h"
#include "screens/location_picker.h"
#include "screens/screens.h"
#include "screens/settings_menu.h"
#include "screens/startup.h"
#include "util/startup_timing.h"
#include "weather/weather.h"

static volatile bool quit, power_off;

static void on_reset(u32 irq, void *ctx)
{
	quit = true;
}

static void on_power(void)
{
	quit = power_off = true;
}

static RotationCommand rotation_command(u32 pressed)
{
	if (pressed & WPAD_BUTTON_LEFT)
		return ROTATION_PREVIOUS;
	if (pressed & WPAD_BUTTON_RIGHT)
		return ROTATION_NEXT;
	if (pressed & WPAD_BUTTON_UP)
		return ROTATION_PLAY;
	if (pressed & WPAD_BUTTON_DOWN)
		return ROTATION_PAUSE;
	return ROTATION_NONE;
}

int main(int argc, char **argv)
{
	GRRLIB_Init();
	WPAD_Init();
	SYS_SetResetCallback(on_reset);
	SYS_SetPowerCallback(on_power);
	fatInitDefault();
	gfx_init();

	Config config;
	config_load(argc > 0 ? argv[0] : NULL, &config);
	weather_start(&config);
	char music_dir[sizeof config.dir + 8];
	snprintf(music_dir, sizeof music_dir, "%s/music", config.dir);
	header_set_clock_24h(config.clock_24h);
	startup_init();
	music_init(music_dir, &config);

	u64 start = gettime();
	u32 startup_ms = 0;
	static WeatherSnapshot snap;
	static DisplayData data;
	Rotation rotation = { 0 };
	bool show_indicator = false;
	u32 indicator_started_ms = 0;
	ScrollBar scroll_bar = { 0 };
	u32 shown_generation = 0;
	bool picking = !config.has_location;
	LocationPicker picker = location_picker_make(NULL);
	bool in_menu = false;
	SettingsMenu menu;
	unsigned menu_changes = 0;
	// The rotation runs on its own clock, which runs at the Speed setting's
	// rate and stops while the menu is open. `scaled_ms` carries the remainder.
	u32 rotation_ms = 0, last_ms = 0;
	u64 scaled_ms = 0;
	while (!quit) {
		WPAD_ScanPads();
		u32 pressed = WPAD_ButtonsDown(0);
		if (pressed & WPAD_BUTTON_HOME)
			break;
		u32 now_ms = ticks_to_millisecs(gettime() - start);
		if (startup_ms < STARTUP_END_MS) {
			bool showing_startup = startup_ms < STARTUP_HANDOFF_MS;
			startup_ms = startup_advance(startup_ms, now_ms - last_ms, pressed & WPAD_BUTTON_A);
			pressed = 0;
			last_ms = now_ms;
			if (startup_ms < STARTUP_HANDOFF_MS) {
				startup_draw(startup_ms);
				startup_draw_fade(startup_ms);
				gfx_present();
				continue;
			}
			if (showing_startup) {
				startup_free();
				music_configure(&config);
			}
		}
		music_update();

		if (!in_menu) {
			scaled_ms += (u64)(now_ms - last_ms) * 100;
			unsigned percent = config_speed_percent(config.speed);
			rotation_ms += (u32)(scaled_ms / percent);
			scaled_ms %= percent;
		}
		last_ms = now_ms;
		weather_snapshot(&snap);
		if (snap.generation != shown_generation) {
			displays_prepare(&snap, &data);
			shown_generation = snap.generation;
		}
		displays_tick(&snap, &data);

		if (picking) {
			Location chosen;
			PickerResult result = location_picker_update(&picker, pressed, &chosen);
			if (result == PICKER_CHOSEN) {
				config.location = chosen;
				config.has_location = true;
				// A failed save, such as on a locked SD card, still applies
				// the location until the app exits.
				config_save(&config);
				weather_set_location(&chosen);
				rotation = (Rotation){ 0 };
				scroll_bar = (ScrollBar){ 0 };
			}
			picking = result == PICKER_OPEN;
			// Also hold the picker on screen for the frame a ZIP is chosen,
			// while `data` still holds the old location.
			location_picker_draw(&picker);
			startup_draw_fade(startup_ms);
			gfx_present();
			continue;
		}

		if (in_menu) {
			SettingsResult result = settings_menu_update(&menu, pressed, &config);
			menu_changes |= result.changed;
			if (result.changed & SETTINGS_LOCATION) {
				weather_set_location(&config.location);
				rotation = (Rotation){ 0 };
				scroll_bar = (ScrollBar){ 0 };
			}
			if (result.closed) {
				in_menu = false;
				header_set_clock_24h(config.clock_24h);
				weather_configure(&config);
				// Don't let the B that closed the menu toggle the music.
				pressed = 0;
				if (menu_changes & SETTINGS_RESET) {
					// config_reset removed settings.ini; the next location
					// chosen saves a new one.
					picker = location_picker_make(NULL);
					picking = true;
					music_configure(&config);
				} else if (menu_changes) {
					config_save(&config);
				}
			} else {
				settings_menu_draw(&menu, &config, &snap, &data);
				gfx_present();
				continue;
			}
		} else if ((pressed & WPAD_BUTTON_A) && config.has_location) {
			menu = settings_menu_make();
			menu_changes = 0;
			in_menu = true;
			settings_menu_draw(&menu, &config, &snap, &data);
			gfx_present();
			continue;
		}

		if (pressed & WPAD_BUTTON_B) {
			config.music = !config.music;
			music_configure(&config);
			config_save(&config);
		}

		if (data.has_current) {
			bool was_paused = rotation.paused;
			rotation_update(&rotation, &data, &config, rotation_ms, rotation_command(pressed));
			if (rotation.paused != was_paused) {
				show_indicator = true;
				indicator_started_ms = now_ms;
			}
			if (now_ms - indicator_started_ms >= 1500)
				show_indicator = false;
			displays_draw(&rotation, &data, &config, rotation_ms, now_ms);
			scroll_bar_draw(&scroll_bar, &data, displays_scroll_visible(&rotation), config.bottom_bar, rotation_ms);
			if (show_indicator && rotation.active)
				rotation_indicator_draw(rotation.paused);
		} else {
			gfx_image(IMG_BACKGROUND_1, 0, 0);
			header_draw("Current", "Conditions", true);
			status_draw(&snap);
			header_logo_draw();
		}
		startup_draw_fade(startup_ms);
		gfx_present();
	}

	if (startup_ms < STARTUP_HANDOFF_MS)
		startup_free();
	music_shutdown();
	GRRLIB_Exit();
	if (power_off)
		SYS_ResetSystem(SYS_POWEROFF, 0, 0);
	return 0;
}
