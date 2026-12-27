# Activity Log (Switch homebrew)

A play-time log for the Nintendo Switch in the style of the 3DS Activity Log: total play time, top games
(any day, week, month or year, and all time), play records by day/month/year, a calendar with a heatmap,
a year ring, a time-of-day chart and your streaks, a sheet per game with a Play button, its play history
and its photos and videos from the Album, and an About page.

Made by Jideeh. UI and UX inspired by iiSU. Play data approach informed by NX Activity Log by tallbl0nde.
Not affiliated with Nintendo.

Source: https://github.com/Jideeh1/NX-Activity-Log

## Build

1. Install devkitPro with **Switch Development** selected.
2. Open **MSYS2** from the devkitPro folder in the Start menu and install the libraries once:

   ```
   pacman -Syu
   pacman -S switch-dev switch-sdl2 switch-sdl2_ttf switch-sdl2_image switch-sdl2_mixer switch-curl switch-ffmpeg
   ```
   `switch-ffmpeg` is new in 2.1.0: it plays the Album's videos. Without it the build stops at `libavcodec/avcodec.h`.
3. In MSYS2, go to this folder and build:

   ```
   cd /c/Users/<you>/Documents/activity-log
   make
   ```
   This makes `activity-log.nro`.

   `make` can't handle spaces in the folder path. If your folder has spaces (for example `_Code Block`),
   copy the project to a path without spaces and build there.

## Sound effects

The app plays three short sounds from `romfs/sfx/`. They're from Pixabay and already in this repo. To use other
sounds, save them with these names before running `make`:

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
  previous / play / next, shuffle, loop (all songs, this song, off), volume, the song list, and Music and SFX on/off toggles.
- Mutes, volume, loop, shuffle, the last song and list/grid view are saved to `/switch/activity-log/settings.txt` on the SD card.

## Photos and videos

Open a game's sheet and press **Album** to see everything you captured in that game, newest first. Videos have a small
play tag with their length on the picture, and they play right in the app, with sound. The music fades out while a video
plays and comes back after. A video the app can't play says so, and still opens in Album on the HOME Menu.

The player has four views:

- **Player**: the picture in a card, and the ring around the card shows how far the video is.
- **Full screen**: just the picture. The controls go away after a moment and come back when you press or touch something.
- **Details**: the play session it comes from, with how long you played, when you captured it, your play time up to then,
  and what else you captured in that session.
- **Cut**: keep only the part you want. It saves as a new video, and the first one stays as it is.

| Button | Player, full screen, details | Cut |
| --- | --- | --- |
| A | Play or pause | Play or pause |
| L / R | Back or forward 5 seconds | Start here / End here |
| D-pad left / right | Previous or next photo or video | Half a second back or forward |
| Right stick | | Pull the film |
| X | Cut the video | Save |
| Y | Show or hide the details | |
| ZR | Full screen on and off | |
| − | Play them all | |
| ZL, twice | Delete a cut from the SD card (not in full screen) | |
| B | Back | Cancel |

With the touchscreen you can drag the ring to jump, swipe to the next one, tap the picture to pause, and pull the film
or its two ends while you cut. On a single Joy-Con held sideways, SL and SR work like L and R, and clicking the stick is
full screen.

### Where your cuts go

The app first asks the console to make the cut, so the new video ends up in the console's own Album. If the console
says no, the app makes it and saves it in `/switch/activity-log/clips/` on the SD card. You'll find that one in the
app's album, but not in Album on the HOME Menu, because the console only shows videos it saved itself. A cut always goes
to the SD card if you opened the app over a game, or if you cut a video that is already one of your cuts.

A cut is at least one second long, in steps of half a second. If cutting doesn't work, put an empty file named
`debug_log` in `/switch/activity-log/` and try again. The app then writes `cut-log.txt` next to it, which says how each
cut was made and what went wrong.

## Fonts

The app uses **M PLUS Rounded 1c** (free, SIL Open Font License), from
fonts.google.com/specimen/M+PLUS+Rounded+1c. These two files are in `romfs/fonts/`:

- `MPLUSRounded1c-Bold.ttf`
- `MPLUSRounded1c-ExtraBold.ttf`

Without them the app uses the console's own font.

## Resources

- Sound effects: [Pixabay](https://pixabay.com/sound-effects/) (links above)
- Music: [KHInsider](https://downloads.khinsider.com)
- Font: [M PLUS Rounded 1c on Google Fonts](https://fonts.google.com/specimen/M+PLUS+Rounded+1c)
- Reading videos: [FFmpeg](https://ffmpeg.org), from devkitPro's `switch-ffmpeg` package (GPL version 2 or later)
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
| L / R | Move between Overview, Top games, Records, Calendar and About |
| ZL | Read the play times again |
| ZR | Open or close the music player |
| D-pad / left stick | Move |
| Right stick | Scroll. In Top games, left and right go to earlier and later days, weeks, months or years. In the calendar it changes the month, year or week |
| A | Open / Play |
| B | Back. In Top games, back to today, this week, this month or this year |
| Y | List/grid, sort, days/months/years, calendar view, play history on a game's sheet |
| X | Export a CSV to `/switch/activity-log/` (every page except About) |
| − | Switch user |
| + | Exit |

The touchscreen works too, and dragging scrolls a long list. On a single Joy-Con held sideways, SL and SR change pages,
and clicking the stick goes one period back in Top games and switches user everywhere else.

## Streaks

A streak is how many days in a row you played something. From two days on, the flame next to your name shows the one
you're on. The flame is gray while you haven't played yet today, and the streak ends if you don't play before midnight.

Tap the flame, or press **Y** in the calendar until you're on **Streaks**, to see your longest streaks, the goals you
reached and when, and the games you played the most days in a row.

## Play times

All-time numbers come from the console's own totals. Everything with a date (today, weeks, months, years, the calendar
and play history) is rebuilt from the console's play log, because the console only keeps totals.

If a number looks wrong, put an empty file named `debug_log` in `/switch/activity-log/` and open the app once.
It writes `play-log.csv` next to it: the raw play log and the console's own totals. Users show up as `u1`, `u2` and so on,
without names, but it does list what was played and when. Delete `debug_log` again when you're done.

## If it crashes

If the app crashes or freezes, it writes down what it was doing and shows you that note the next time you open it. A photo
of that page is all you need to report the problem. The note is also in `/switch/activity-log/crash.txt`. It lists the
app's last steps, without names or play times.

## Folders

- `source/` the app (SDL2): `app.cpp` shell, data, input and page transitions, `views.cpp` Overview and Top games,
  `views2.cpp` Records, Calendar and About, `sheet.cpp` game sheet, user picker and launch, `hist.cpp` play history
  and album, `player.cpp` photo and video player, `clip.cpp` plays the videos, `cut.cpp` cuts them, `music.cpp` music
  player, `update_ui.cpp` and `update_switch.cpp` updates, `gfx.cpp` drawing, `playlog.cpp` turns the console's play
  log into sessions, `platform_switch.cpp` everything that talks to the console (play data, titles, album, sound),
  `crash_switch.cpp` writes the note when it crashes.
- `romfs/` icons, medals, logo, QR codes, fonts, sound effects and music packed into the NRO.
- `tools/make_qr.py` regenerates the About page QR codes (`python tools/make_qr.py` from this folder).
- `mockups/` HTML mockups used to decide UI placement (ignored by git).
- `desktop/` a test build for a PC with sample data (not needed for the Switch).
- `old/` the first text-only version (not built, ignored by git).
