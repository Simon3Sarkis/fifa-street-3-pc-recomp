**FIFA Street 3 PC port 0.1.0**: the first full release. By default it plays exactly like the Xbox 360 version (16:9, 60 FPS); everything new is an option.

Please report anything that doesn't match the Xbox 360 version (attach the newest file from `logs/`). You need your own copy of the game: no game files are included.

## New since 0.0.5

- **PC SETTINGS in the game's own menus.** The last row of the main menu and a row of the pause menu open the game's own settings screen with the PC options: same panel, animations and sounds as the game. Pages: Display, Graphics, Audio, Controller, Updates. LT / RT turn the pages, left / right change a value, Y (twice) restores every default, B saves and goes back. The old overlay menu (F1 / Esc / Start + Back) is gone; the launcher before the game stays.
- **Controllers without Steam (Windows):** DualSense, DualShock 4, Switch Pro / Joy-Con and most others work directly (SDL), as Xbox pads did.
- **Button pictures follow your controller:** Xbox, PlayStation or Nintendo prompts in the menus and in matches (auto by the first controller, or pick one).
- **Controller page:** vibration strength, trigger effects (DualSense resistance, or triggers that vibrate with the game on DualSense and Xbox One / Series pads), light bar colour, stick deadzone, Nintendo button layout (by position or by label).
- **DualSense HD haptics** (Windows): put `renhdrum.dll` from [RenHDrum 0.7.2](https://github.com/trzz1214/RenHDrum/releases/tag/v0.7.2) next to `fifastreet3.exe` and turn Steam Input off for the game: the rumble plays on the voice coils.
- **Audio page:** volume (on top of the game's own music, effects and speech levels) and stereo or 5.1 surround.
- **One resolution list** from 640 x 360 (weak GPUs) through 720p (as on the console), 1080p, 1440p and 4K up to 8K, sized for the aspect ratio. The HUD and menus are drawn at that size too, so they are sharp all over.
- **No first-time shader stutter:** the game's shaders are prepared from your own game files at start, so the first match runs like every other one.

## How to play

- **Windows:** `fifastreet3-0.1.0-windows-x64.zip`. Unpack it and start `fifastreet3.exe`.
- **Linux / Steam Deck:** `fifastreet3-0.1.0-linux-x86_64.tar.gz`. Unpack it and start `./fifastreet3` (needs glibc 2.39 or newer; SteamOS has it).
- The first time, pick your disc image (`.iso`, read as it is) or extracted game folder.
- **Updating from 0.0.3 or newer:** the Updates tab (launcher or in-game options): Update, then Restart now. From 0.0.2 or older: unpack this over the old folder once. Settings and saves are kept.
- **RecompLauncher:** the release carries a `recomplauncher.json`.

## Known issues

- At 32:9 the edge of the stadium model can show at the far sides of some pitches.
- Wide pictures in the game's 1080p mode are capped at 1920 x 1080 worth of pixels; the larger sizes in the Resolution list are sharper.
- 60 FPS can't divide 144 Hz or 165 Hz evenly; there, pick the display's rate as the frame rate, or use exclusive fullscreen at 60 or 120 Hz.
- Steam Deck: not re-measured since 0.0.1 (60 FPS, 99.9% of frames on time at 15 W); keep the resolution at 720p there.

FIFA Street 3 is (c) Electronic Arts. This project is not affiliated with or endorsed by EA or Microsoft.
