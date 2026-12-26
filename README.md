<!-- SPDX-FileCopyrightText: 2026 Nick Wolff <nick@wolff.tech> -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

<p align="center">
  <img src="branding/wiiather-icon.png" width="160" alt="Wiiather logo">
</p>

<h1 align="center">Wiiather</h1>

<p align="center">
  A WeatherStar 4000 for the Nintendo Wii.
</p>

Wiiather is a homebrew port of [ws4kp](https://github.com/netbymatt/ws4kp)
that fetches live National Weather Service (NWS) data over HTTPS and presents
it in the style of The Weather Channel's 1990s local forecast. Supports US
locations only.

> [!WARNING]
> Do not rely on Wiiather in life-threatening weather situations. Its data can
> be incomplete or out of date. Use NOAA Weather Radio or official NWS
> channels for alerts.

## Features

- **12 classic displays:** Current Conditions, Latest Observations, Hourly
  Forecast, Hourly Graph, Travel, Regional, Local, and Extended Forecasts,
  Almanac, Storm Prediction Center outlook, Local Radar, and Hazards (shown
  automatically during active alerts)
- **Scrolling bottom bar** with current conditions and active NWS alerts
- **ZIP code lookup** with nearby city preview, plus exact coordinates via
  `settings.ini`
- **Background music** played from your own MP3 files
- **Settings and diagnostics** for active displays, US or metric units,
  rotation speed, 12- or 24-hour clock, music playback, and display status
- **Signed CA bundle updates** so HTTPS keeps working after release

## Install

Requires a Wii with the
[Homebrew Channel](https://wiibrew.org/wiki/Homebrew_Channel) and an internet
connection configured in Wii System Settings.

1. Download `Wiiather-X.Y.Z.zip` from
   [GitHub Releases](https://github.com/WolffTech/Wiiather/releases), or
   [build from source](#build-from-source).
2. Extract the archive and copy its `apps/` folder to the root of your SD
   card.
3. Launch Wiiather from the Homebrew Channel.

### Background music

Copy `.mp3` files into `apps/wiiather/music/` on your SD card. Tracks shuffle
by default, and the Wii Remote's **B** button toggles playback. You can adjust
volume, playback order, and enabled tracks in the settings menu. ws4kp's
royalty-free tracks in
[`server/music/default`](https://github.com/netbymatt/ws4kp/tree/main/server/music/default)
work well.

## Getting started

On first launch (or after resetting settings), enter a US ZIP code using the
Wii Remote's D-pad: press up or down to change a digit, left or right to move
between digits, check the nearby city shown below, and press **A** to save.

### Controls

| Button | Action |
| --- | --- |
| D-pad left / right | Go to the previous or next display |
| D-pad down | Pause automatic rotation on the current display |
| D-pad up | Resume automatic rotation |
| A | Skip startup notice or open settings |
| B | Toggle background music |
| HOME | Exit to the Homebrew Channel |

While paused, weather data, forecasts, and radar continue updating in the
background, and left/right lets you step through enabled displays (including
ones still loading, which automatic rotation skips until ready). New weather
alerts temporarily switch to the Hazards display before returning to the
screen you were viewing.

### Settings

In the settings menu, use the D-pad to navigate, **A** to select, and **B** to
go back. Changes are saved to `apps/wiiather/settings.ini` when the menu
closes.

- **Location** — Re-enter your ZIP code.
- **Displays** — Enable or disable individual displays (at least one must stay
  on; Hazards always appears for active alerts).
- **Music** — Toggle music, switch between shuffle and file name order, set
  volume, and enable or disable tracks (**1** plays the selected track
  immediately).
- **General** — Choose US or metric units, rotation speed (Very Fast to Very
  Slow), 12- or 24-hour clock, and whether the bottom bar shows current
  conditions (alerts always show).
- **Diagnostics** — Check the status of all 12 displays (ready, loading,
  skipped, off, or error) and press **A** on any display for source and update
  details.
- **About** — View the version, coordinates, active CA bundle date, last
  weather update, [data sources](#data-sources), and **Reset Settings**.

To use exact coordinates instead of a ZIP code, edit
`apps/wiiather/settings.ini`:

```ini
lat=38.8951
lon=-77.0364
```

### Certificate updates

Wiiather verifies HTTPS servers against a built-in certificate authority (CA)
bundle and checks this repository's
[`ca-bundle`](https://github.com/WolffTech/Wiiather/tree/ca-bundle) branch
once a day for a newer signed bundle. Verified updates are saved to
`apps/wiiather/cacert.pem` for future launches.

If a long-unused Wii can no longer verify weather servers because root
authorities changed, Wiiather fetches the signed bundle directly (relying on
the project's signature) and resumes once it installs.

> [!IMPORTANT]
> Automatic certificate updates depend on this repository continuing to
> publish signed bundles publicly. Certificate verification also requires the
> Wii's system clock to be set accurately.

## Build from source

Install Python 3 and [devkitPro](https://devkitpro.org/wiki/Getting_Started)
with `wii-dev` and the PowerPC portlibs for jansson, FreeType, libpng,
libjpeg-turbo, bzip2, brotli, and zlib, then run:

```sh
git clone https://github.com/WolffTech/Wiiather.git
cd Wiiather
scripts/build-deps.sh
make dist
```

`scripts/build-deps.sh` builds GRRLIB and a Wii-configured mbedTLS.
`make dist` outputs the Homebrew Channel package to `dist/apps/wiiather/`.

### Test a branch on your Wii

If your branch predates **Build for Wii**, merge or rebase it onto the latest
`main` first. GitHub uses both workflow files from the selected branch.

1. In GitHub, open **Actions → Build for Wii → Run workflow**, select the
   branch to test, and run the workflow.
2. Once the build and tests pass, download `wiiather-<commit SHA>` from
   **Artifacts** on the run summary.
3. Extract the ZIP and merge its `apps/` folder into the root of your SD card.
   Launch Wiiather from the Homebrew Channel.

### Development targets

```sh
make                                # Build wiiather.dol (also runs in Dolphin)
make test                           # Run host-side unit tests (C compiler + Python 3)
make run                            # Send wiiather.dol to a Wii via wiiload
make validate-grids WS4KP=../ws4kp  # Validate bundled Travel/Regional grids against NWS
```

- **Releases:** Publishing a GitHub release with a `vX.Y.Z` tag builds with
  `make clean dist VERSION=X.Y.Z` and attaches the Homebrew Channel zip, the
  matching libogc source (for libmad's GPL), and `SHA256SUMS`. Local builds
  report version `dev`.
- **Forks:** If distributing your own builds, replace `CA_BASE_URL` and
  `public_key` in `source/net/ca_update.c` so builds do not depend on this
  repository's certificate bundle updates.

## Data sources

- **[National Weather Service](https://www.weather.gov/) (NWS)** —
  Observations, forecasts, and weather alerts
- **[NOAA Storm Prediction Center](https://www.spc.noaa.gov/)** — Severe
  weather outlooks
- **[Iowa Environmental Mesonet](https://mesonet.agron.iastate.edu/)**
  (Iowa State University) — Radar imagery
- **[U.S. Census Bureau](https://www.census.gov/geographies/reference-files/time-series/geo/gazetteer-files.html)**
  — ZIP Code Tabulation Area (ZCTA) coordinates for ZIP code lookup

NWS, Storm Prediction Center, and Census Bureau data are in the public domain
in the United States. Wiiather's presentation of this data is unofficial.

## Disclaimer

The WeatherStar 4000 name and design belong to The Weather Channel. Wiiather
is a free, non-commercial fan project and is not affiliated with The Weather
Channel, the NWS, or Nintendo.

## License

Wiiather is free software licensed under the
[GNU General Public License, version 3 or later](LICENSE). Third-party
attributions are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
