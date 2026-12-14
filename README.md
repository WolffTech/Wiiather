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
that fetches live National Weather Service (NWS) data over HTTPS and shows it
in the style of The Weather Channel's 1990s local forecast.

> [!WARNING]
> Do not rely on Wiiather in life-threatening weather situations. Its data can
> be incomplete or out of date. Use NOAA Weather Radio or official NWS
> channels for alerts.

## Features

- Current conditions, latest observations, hourly, travel, regional, local and
  extended forecasts, an hourly graph, an almanac, the Storm Prediction
  Center's severe weather outlook and the local radar, rotating like the
  original
- A scrolling bottom bar with conditions and active NWS hazard alerts
- ZIP code lookup with a preview of the nearest city
- Optional background music from your own MP3s
- A settings menu for the location, which displays rotate, the music,
  US or metric units, the rotation speed, the clock and more, with an About
  page and a reset option
- Signed certificate authority updates, so HTTPS keeps working after release

Wiiather supports US locations only.

## Data Sources

- The [National Weather Service](https://www.weather.gov/) (NWS) provides
  observations, forecasts and weather alerts.
- The [NOAA Storm Prediction Center](https://www.spc.noaa.gov/) provides
  severe weather outlooks.
- The [Iowa Environmental Mesonet](https://mesonet.agron.iastate.edu/) at
  Iowa State University provides the radar images.
- The [U.S. Census Bureau](https://www.census.gov/geographies/reference-files/time-series/geo/gazetteer-files.html)
  provides ZIP Code Tabulation Area (ZCTA) coordinates for ZIP code lookup.

In the United States, weather products created by the NWS and the Storm
Prediction Center are in the public domain, as are the Census Bureau's ZCTA
coordinates. Wiiather's presentation of the data is unofficial.

## Install

Wiiather requires a Wii with the
[Homebrew Channel](https://wiibrew.org/wiki/Homebrew_Channel) and a working
internet connection set up in the Wii's system settings.

1. Download `Wiiather-X.Y.Z.zip` from
   [GitHub Releases](https://github.com/WolffTech/Wiiather/releases), or
   [build from source](#build-from-source).
2. Extract the zip and copy its `apps/` folder to the root of the SD card.
3. Launch Wiiather from the Homebrew Channel.

### Music

To add background music, copy `.mp3` files to `apps/wiiather/music/` on the
SD card. They play in random order, and the Wii Remote's B button turns music
on and off. The settings menu's Music page sets the order and volume and
picks which tracks play. ws4kp's royalty-free tracks in
[`server/music/default`](https://github.com/netbymatt/ws4kp/tree/main/server/music/default)
work well.

## Getting started

Wiiather opens with a three-second animation and a chime, then shows a
weather safety notice. Press A to continue or wait 12 seconds. If you
have a saved location, weather data starts loading during the animation.
The chime uses your music volume and stays silent when music is off.
Your MP3s start after the notice.

On first launch and after a settings reset, enter your ZIP code with the
Wii Remote's D-pad. Press up or down to change a digit and left or right to
move between digits. Check the nearby city shown below the ZIP code, then
press A to save.

### Controls

| Button | Action |
| --- | --- |
| D-pad left / right | Go to the previous or next display |
| D-pad down | Pause automatic rotation on this display |
| D-pad up | Resume automatic rotation |
| A | Continue past the startup notice or open settings during the forecast |
| B | Turn music on or off |
| HOME | Exit to the Homebrew Channel |

While rotation is paused, weather data keeps updating, radar keeps looping,
and forecasts still scroll or cycle through their pages. Left and right
keep rotation paused and let you visit enabled displays that are still
downloading observations or forecasts. Automatic rotation skips them
until they have data.
New alerts temporarily show the Hazards display, then Wiiather returns to
the display you were watching. Rotation starts automatically each time
you launch Wiiather.

Use left or right to visit **Local Radar** while it loads, then press down
to stay on the map. The newest image loads first and enters rotation as a
still image. As earlier images arrive, Wiiather animates up to six
consecutive images in time order. During updates, the previous loop stays
visible while new images download. Wiiather keeps successful downloads
and schedules a retry after one minute if an image fails. A warning on
the map indicates that the newest visible image is at least 20 minutes old.

In the settings menu, use the D-pad to move, A to select and B to go back.
The displays pause while the menu is open, and changes are saved when it
closes.

- **Location** opens the ZIP code entry.
- **Displays** turns displays on and off. Hazards always shows when there are
  active alerts, and at least one other display has to stay on.
- **Music** turns music on and off, switches between shuffle and file name
  order, and sets the volume. Its **Tracks** list turns tracks on and off
  with A, and 1 plays the selected track now. Tracks are turned off by file
  name, so new files play by default.
- **General** switches between US and metric units and sets ws4kp's
  rotation speed, from Very Fast (half the time on each screen) to Very
  Slow, a 12- or 24-hour clock and whether the bottom bar shows current
  conditions (alerts still show when it's off).
- **Diagnostics** shows all 12 displays in the same order as **Displays**.
  Move the D-pad to see why a display appears or gets skipped. A green
  square means ready, a dash means off, a circle means skipped, a tilde
  means waiting or updating, and an exclamation mark flags missing data,
  an older reading or a failed update.
  Press A for details, including the source, the last attempt and success,
  and the next scheduled check when available. Left and right switch
  between displays. B returns to the grid. Weather updates continue while
  the menu is open.
- **About** shows the version, the location's coordinates, the date of the
  certificate bundle in use and when the weather last updated. **Data
  Sources** lists the [data providers](#data-sources) and shows the severe
  weather warning. **Reset Settings** asks for confirmation before deleting
  `settings.ini` and asking for a location again.

The location is saved in `apps/wiiather/settings.ini`. To use exact
coordinates instead, for example for a place without a ZIP code, edit the
file:

```ini
lat=38.8951
lon=-77.0364
```

### Certificate updates

Wiiather checks each server's HTTPS certificate against a bundle of trusted
certificate authorities (CAs) built into the app. Authorities change over
time, so once a day Wiiather also checks this repository's
[`ca-bundle`](https://github.com/WolffTech/Wiiather/tree/ca-bundle) branch on
raw.githubusercontent.com for a newer bundle. It installs one only if the
project's signature verifies and the bundle is newer than the one it has,
and saves it to `apps/wiiather/cacert.pem` for the next launch.

If a Wii sits unused long enough that the weather servers move to an
authority its bundle doesn't know, Wiiather can no longer verify them. It
then fetches the signed bundle without checking GitHub's certificate, since
the signature alone proves where the bundle came from, and resumes once a
newer bundle installs. Until then it shows "Wiiather may need updating."

> [!IMPORTANT]
> Certificate updates depend on this project continuing to publish signed
> bundles from a public GitHub repository. If publishing stops, the repository
> goes private or the signing key is lost, Wiiather will eventually be unable
> to verify the weather servers, and only a new release will fix it.
> Certificate checks also fail if the Wii's clock is wrong, so keep its date
> and time set correctly.

## Build from source

Install Python 3 and [devkitPro](https://devkitpro.org/wiki/Getting_Started)
with `wii-dev` and the PowerPC portlibs for jansson, FreeType, libpng,
libjpeg-turbo, bzip2, brotli and zlib, then run:

```sh
git clone https://github.com/WolffTech/Wiiather.git
cd Wiiather
scripts/build-deps.sh
make dist
```

`scripts/build-deps.sh` builds GRRLIB and a Wii-configured mbedTLS. `make dist`
writes the Homebrew Channel app to `dist/apps/wiiather/` and uses `cmp` to
verify that `boot.dol` matches `wiiather.dol` byte for byte.

For development:

```sh
make        # wiiather.dol
make test   # host-side unit tests (needs a native C compiler and Python 3)
make run    # send to a Wii running the Homebrew Channel with wiiload
```

Dolphin can also run `wiiather.dol` directly. The build pads the file with
zeros to a 32-byte boundary and checks that Dolphin can read each section
with its size rounded up to 32 bytes.

To check the bundled Travel and Regional grids against live NWS data, run
`make validate-grids WS4KP=/path/to/ws4kp` with a local ws4kp checkout
(default `../ws4kp`). The Python 3 script reads the original Travel coordinates
from `datagenerators/output/travelcities.json` and checks each distinct location
once, waiting a second between requests. It takes several minutes and exits
with a nonzero status on mismatches or failed lookups. It leaves the bundled
data unchanged.

To publish a release, create a GitHub release with a new `vX.Y.Z` tag. The
release workflow builds it with `make clean dist VERSION=X.Y.Z` and attaches
the Homebrew Channel zip, the libogc source (for libmad's GPL) and
`SHA256SUMS`. Local builds report their version as `dev`.

Forks that distribute their own builds should replace `CA_BASE_URL` and the
public key in `source/net/ca_update.c` with their own bundle location and
signing key. Otherwise, those builds will depend on this repository's
certificate bundles.

## Disclaimer

The WeatherSTAR 4000 name and design belong to The Weather Channel. Wiiather
is a free, non-commercial fan project and is not affiliated with The Weather
Channel, the NWS or Nintendo.

## License

Wiiather is free software licensed under the
[GNU General Public License, version 3 or later](LICENSE). Third-party
attributions are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
