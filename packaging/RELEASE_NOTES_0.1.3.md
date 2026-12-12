**FIFA Street 3 PC port 0.1.3**: the three known issues of 0.1.2 are fixed. At 16:9 on a 60, 120 or 240 Hz display it looks and plays as before.

You need your own copy of the game: no game files are included. Please report anything that doesn't match the Xbox 360 version (attach the newest file from `logs/`).

## Fixed

- **60 FPS on 144 Hz, 165 Hz and similar displays:** these can't show 60 FPS evenly, so motion stuttered slightly. Frame rate has a new default, **Automatic**: 60 as on the console, or the nearest rate above it that your display shows evenly (72 on 144 Hz, 82.5 on 165 Hz, 75 on 75 Hz). The game's speed is unchanged.
- **1080p on wide screens** is now full size: 2560 x 1080 at 21:9, where it was 2192 x 928. The same goes for 32:9 and 16:10.
- **Stadium edge in wide pictures:** in shapes wider than 16:9, the empty black area past the end of a stadium (at 32:9 in one corner of Samba, and in some goal replays) now has the colour of that stadium's sky.

**Updating:** if your frame rate was 60, it becomes Automatic. To keep exactly 60 on such a display, pick **60 FPS** under Performance. Any other rate you picked stays.

## How to play

- **Windows:** `fifastreet3-0.1.3-windows-x64.zip`. Unpack it and start `fifastreet3.exe`.
- **Linux / Steam Deck:** `fifastreet3-0.1.3-linux-x86_64.tar.gz`. Unpack it and start `./fifastreet3` (needs glibc 2.39 or newer; SteamOS has it).
- The first time, pick your disc image (`.iso`, read as it is) or extracted game folder.
- **Updating from 0.0.3 or newer (Windows):** PC SETTINGS > Updates (0.1.0 and newer), or the launcher's Updates tab: Update, then Restart now. From 0.0.2 or older: unpack this over the old folder once. Settings and saves are kept.
- **RecompLauncher:** the release carries a `recomplauncher.json`.

## Not tested

- Automatic was measured on a 144 Hz display only, not on a real 165 Hz one.
- The Linux version was built but not run for this release. Steam Deck: not re-measured since 0.0.1; keep the resolution at 720p there.

FIFA Street 3 is (c) Electronic Arts. This project is not affiliated with or endorsed by EA or Microsoft.
