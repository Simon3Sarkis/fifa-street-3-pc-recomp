**FIFA Street 3 PC port 0.1.2**: smoother motion at any frame rate, and a new **Performance** page. By default it still looks and plays like the Xbox 360 version (16:9, 60 FPS).

You need your own copy of the game: no game files are included. Please report anything that doesn't match the Xbox 360 version (attach the newest file from `logs/`).

## Smoother

- **Late frames:** a frame that was slightly late waited a whole extra refresh. It is now shown at once.
- **Even motion:** the game's movement followed small timing wobbles of the CPU, so a steady 60 FPS could still look uneven. Each frame now moves the game by an even amount, also when the PC can't hold the frame rate. The game's speed is unchanged.
- **Windows timer:** on some PCs short waits took about 16 ms instead of 1-2, which cost a lot of frames. On the integrated GPU tested, 640 x 360 went from 35 to 59 FPS.
- On an RTX 4090, 120 FPS went from 100 to a steady 120, and 144 FPS from 109 to about 140.

## New: the Performance page (launcher and PC SETTINGS)

- **Frame rate** moved here. New: **Match display**, and rates that divide your display's refresh rate evenly (72 on 144 Hz).
- **Frame pacing:** Smooth, or as on the console.
- **Display type:** Fixed, or Variable refresh for G-Sync / FreeSync / VRR displays. This one hasn't been tested on such a display yet: reports are welcome.
- **New shaders:** built at once, or in the background.
- **Build shaders** (launcher): builds the game's shaders for your PC before you play. Also without a window: `fifastreet3.exe --build_shaders=true`.

**Still not smooth?** Pick a frame rate that divides your display's refresh rate evenly, or Match display. If the PC can't hold it, pick a lower rate or a smaller Resolution.

## How to play

- **Windows:** `fifastreet3-0.1.2-windows-x64.zip`. Unpack it and start `fifastreet3.exe`.
- **Linux / Steam Deck:** `fifastreet3-0.1.2-linux-x86_64.tar.gz`. Unpack it and start `./fifastreet3` (needs glibc 2.39 or newer; SteamOS has it).
- The first time, pick your disc image (`.iso`, read as it is) or extracted game folder.
- **Updating from 0.0.3 or newer (Windows):** PC SETTINGS > Updates (0.1.0 and newer), or the launcher's Updates tab: Update, then Restart now. From 0.0.2 or older: unpack this over the old folder once. Settings and saves are kept.
- **RecompLauncher:** the release carries a `recomplauncher.json`.

## Known issues

- 60 FPS can't divide 144 Hz or 165 Hz evenly; there, pick Match display (or 72 on 144 Hz).
- At 32:9 the edge of the stadium model can show at the far sides of some pitches.
- Wide pictures in the game's 1080p mode are capped at 1920 x 1080 worth of pixels; the larger sizes in the Resolution list are sharper.
- The Linux version was built but not run for this release. Steam Deck: not re-measured since 0.0.1; keep the resolution at 720p there.

FIFA Street 3 is (c) Electronic Arts. This project is not affiliated with or endorsed by EA or Microsoft.
