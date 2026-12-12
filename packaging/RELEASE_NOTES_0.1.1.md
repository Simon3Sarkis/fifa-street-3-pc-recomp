**FIFA Street 3 PC port 0.1.1**: an **EXIT GAME** option in the game's menus. By default it still plays exactly like the Xbox 360 version (16:9, 60 FPS).

You need your own copy of the game: no game files are included. Please report anything that doesn't match the Xbox 360 version (attach the newest file from `logs/`).

## New

- **EXIT GAME** is the last row of the main menu and a new button below QUIT in the pause menu. It asks with the game's own Yes / No popup (No is selected first; from a match it says the match will be lost), and Yes closes the game cleanly.
- PC SETTINGS is now the row above EXIT GAME in both menus.

Everything from [0.1.0](https://github.com/Simon3Sarkis/fifa-street-3-pc-recomp/releases/tag/v0.1.0) is in here: PC SETTINGS in the game's own settings screen, PlayStation and Switch controllers without Steam, button pictures for your controller, DualSense HD haptics, resolutions up to 8K, no first-time shader stutter.

## How to play

- **Windows:** `fifastreet3-0.1.1-windows-x64.zip`. Unpack it and start `fifastreet3.exe`.
- **Linux / Steam Deck:** `fifastreet3-0.1.1-linux-x86_64.tar.gz`. Unpack it and start `./fifastreet3` (needs glibc 2.39 or newer; SteamOS has it).
- The first time, pick your disc image (`.iso`, read as it is) or extracted game folder.
- **Updating from 0.0.3 or newer (Windows):** PC SETTINGS > Updates (0.1.0), or the Updates tab of the launcher or in-game options (older versions): Update, then Restart now. From 0.0.2 or older: unpack this over the old folder once. Settings and saves are kept.
- **RecompLauncher:** the release carries a `recomplauncher.json`.

## Known issues

- At 32:9 the edge of the stadium model can show at the far sides of some pitches.
- Wide pictures in the game's 1080p mode are capped at 1920 x 1080 worth of pixels; the larger sizes in the Resolution list are sharper.
- 60 FPS can't divide 144 Hz or 165 Hz evenly; there, pick the display's rate as the frame rate, or use exclusive fullscreen at 60 or 120 Hz.
- Steam Deck: not re-measured since 0.0.1 (60 FPS, 99.9% of frames on time at 15 W); keep the resolution at 720p there.

FIFA Street 3 is (c) Electronic Arts. This project is not affiliated with or endorsed by EA or Microsoft.
