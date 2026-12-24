// The settings menu: one WeatherStar-style page per section, driven by the
// Wii Remote's D-pad, A and B.
#pragma once
#include <gctypes.h>

#include "config.h"
#include "displays.h"
#include "location_picker.h"
#include "weather/weather.h"

typedef enum {
	PAGE_MAIN,
	PAGE_LOCATION,
	PAGE_DISPLAYS,
	PAGE_MUSIC,
	PAGE_TRACKS,
	PAGE_GENERAL,
	PAGE_DIAGNOSTICS,
	PAGE_DIAGNOSTIC_DETAIL,
	PAGE_ABOUT,
	PAGE_DATA_SOURCES,
	PAGE_RESET,
} SettingsPage;

typedef struct {
	SettingsPage page;
	size_t main_row;
	DisplayId display_row, diagnostic_row;
	size_t music_row;
	size_t track_row, track_scroll; // track_scroll is the first track shown
	size_t general_row;
	bool reset_selected;
	char location_label[48];
	LocationPicker picker; // while on PAGE_LOCATION
} SettingsMenu;

// Settings changed by one update, for the caller to apply.
typedef enum {
	SETTINGS_LOCATION = 1 << 0,
	SETTINGS_DISPLAYS = 1 << 1,
	SETTINGS_MUSIC = 1 << 2, // already applied with music_configure
	SETTINGS_RESET = 1 << 3, // the config holds the defaults and no location
	SETTINGS_GENERAL = 1 << 4,
} SettingsChange;

typedef struct {
	unsigned changed; // SettingsChange flags
	bool closed;
} SettingsResult;

SettingsMenu settings_menu_make(const Location *location);

// Applies this frame's button presses to the menu and `config`.
SettingsResult settings_menu_update(SettingsMenu *m, u32 pressed, Config *config);

void settings_menu_draw(const SettingsMenu *m, const Config *config, const WeatherSnapshot *snap,
	const DisplayData *data);
