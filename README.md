# Activity Log (Switch homebrew)

A play-time log for the Nintendo Switch in the style of the 3DS Activity Log: total play time, top games
(this week, month, year and all time), play records by day/month/year, a calendar with a heatmap,
a year ring and a time-of-day chart, a play sheet per game with a Play button, and an About page.

Made by Jideeh. UI and UX inspired by iiSU. Play data approach informed by NX Activity Log by tallbl0nde.
Not affiliated with Nintendo.

Source: https://github.com/Jideeh1/NX-Activity-Log

## Build

1. Install devkitPro with **Switch Development** selected.
2. Open **MSYS2** from the devkitPro folder in the Start menu and install the libraries once:

   ```
   pacman -Syu
   pacman -S switch-dev switch-sdl2 switch-sdl2_ttf switch-sdl2_image switch-sdl2_mixer switch-curl
   ```
3. In MSYS2, go to this folder and build:

   ```
   cd /c/Users/<you>/Documents/activity-log
   make
   ```
   This makes `activity-log.nro`.

   `make` can't handle spaces in the folder path. If your folder has spaces (for example `_Code Block`),
   copy the project to a path without spaces and build there.

## Sound effects

The app plays three short sounds from `romfs/sfx/`. They're from Pixabay; download them and save them
with these names before running `make`:

| File | Plays when | Source |
| --- | --- | --- |
| `romfs/sfx/hover.mp3` | the selection moves | https://pixabay.com/sound-effects/film-special-effects-ui-radio-select-518051/ |
| `romfs/sfx/select.mp3` | you open, confirm or toggle something | https://pixabay.com/sound-effects/film-special-effects-soft-interface-click-126517/ |
| `romfs/sfx/play.mp3` | you press Play on a game | https://pixabay.com/sound-effects/film-special-effects-video-game-bonus-323603/ |

`.wav` and `.ogg` work too (for example `romfs/sfx/hover.wav`). If a file is missing the app runs silently for that sound.

## Music

Background music plays from `romfs/music/`: every `.mp3` in that folder becomes a song in the list, sorted by name.
Name files `Source - Title.mp3` or `Title (Source).mp3` and the player shows the title and source separately.
The songs in this repo come from [KHInsider](https://downloads.khinsider.com). They add about 59 MB to the NRO.

- The very first launch plays **Activity Log - Software Library**. Later launches pick a different song from last time.
- A song only starts once it has loaded, and it fades in.
- A small now-playing pill sits next to the dock. Press **ZR** (or tap it) to open the player bar, which has
  previous / play / next, loop (all songs, this song, off), volume, the song list, and Music and SFX on/off toggles.
- Mutes, volume, loop, the last song and list/grid view are saved to `/switch/activity-log/settings.txt` on the SD card.

## Fonts

The app uses **M PLUS Rounded 1c** (free, SIL Open Font License), from
fonts.google.com/specimen/M+PLUS+Rounded+1c. These two files go in `romfs/fonts/`:

- `MPLUSRounded1c-Bold.ttf`
- `MPLUSRounded1c-ExtraBold.ttf`

Without them the app uses the console's own font.

## Resources

- Sound effects: [Pixabay](https://pixabay.com/sound-effects/) (links above)
- Music: [KHInsider](https://downloads.khinsider.com)
- Font: [M PLUS Rounded 1c on Google Fonts](https://fonts.google.com/specimen/M+PLUS+Rounded+1c)
- Compressed game titles on newer firmware: [NACP on Switchbrew](https://switchbrew.org/wiki/NACP)

## Run

1. Copy `activity-log.nro` to `/switch/` on the SD card.
2. Open the Homebrew Menu (from the Album is fine) and open Activity Log.
   The Play button starts games on firmware 11.0.0 or newer, wherever you opened the app from.

## Updates

On launch the app checks the latest release on GitHub. If there's a newer version with an `.nro` attached,
it asks whether to update. The new file downloads to `/switch/activity-log/update.nro` and replaces the app
when it closes. Releases need a tag like `v1.2.0` and the `.nro` attached as an asset. The version the app compares
against is `APP_VERSION` in the `Makefile`.

## Controls

| Button | Action |
| --- | --- |
| L / R | Move between Overview, Ranking, Records, Calendar and About |
| ZR | Open or close the music player |
| D-pad / left stick | Move |
| A | Open / Play |
| B | Back |
| Y | List/grid, sort, days/months/years, calendar view |
| X | Export a CSV to `/switch/activity-log/` |
| − | Switch user |
| + | Exit |

The touchscreen works too.

## Folders

- `source/` the app (SDL2): `app.cpp` shell, data, input and page transitions, `views.cpp` Overview and Ranking,
  `views2.cpp` Records, Calendar and About, `sheet.cpp` game sheet, user picker and launch,
  `music.cpp` music player, `gfx.cpp` drawing, `platform_switch.cpp` everything that talks to the console (play data, titles, sound).
- `romfs/` icons, medals, logo, QR codes, fonts, sound effects and music packed into the NRO.
- `tools/make_qr.py` regenerates the About page QR codes (`python tools/make_qr.py` from this folder).
- `mockups/` HTML mockups used to decide UI placement (ignored by git).
- `desktop/` a test build for a PC with sample data (not needed for the Switch).
- `old/` the first text-only version (not built).
