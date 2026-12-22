**FIFA Street 3 PC port 1.0.1**: play it with a mouse and keyboard, and with sharper menus.

You need your own copy of the game: no game files are included. Please report anything that doesn't match the Xbox 360 version (attach the newest file from `logs/`).

## New

- **Mouse:** the menus have a pointer in the game's style. What it is over is highlighted; click chooses, right click goes back, the wheel moves through lists. It goes away when you use a controller.
- **Keyboard, ready to use:** W A S D moves, K passes and chooses, L shoots and goes back, Shift sprints, Esc pauses. It works next to any controller. Without a controller connected at the start, the game shows the keys instead of the controller's buttons. All keys, and how to change them, are in `README.txt`.
- **Sharper menus and score:** player pictures, logos and other menu art stay crisp when they are enlarged for your resolution.

## Changed

- **FXAA and FXAA Extreme are gone** from Anti-aliasing: they blurred the menus and the score too. 4x MSAA (as on the Xbox 360), 2x, Off and the upscalers stay.

## How to play

- **Windows:** `fifastreet3-1.0.1-windows-x64.zip`. Unpack it and start `fifastreet3.exe`.
- **Linux / Steam Deck:** `fifastreet3-1.0.1-linux-x86_64.tar.gz`. Unpack it and start `./fifastreet3` (needs glibc 2.39 or newer; SteamOS has it), then pick your disc image or extracted game folder.
- **Updating from 0.0.3 or newer (Windows):** PC SETTINGS > Updates (0.1.0 and newer), or the launcher's Updates tab: Update, then Restart now. From 0.0.2 or older: unpack this over the old folder once. Settings and saves are kept.
- **RecompLauncher:** the release carries a `recomplauncher.json`.

## Not tested

- Mouse, keyboard and controllers were tested with simulated input, not by hand.
- The Linux version was built but not run for this release. The sharper menus cost the graphics card a little more in the menus (nothing measurable in a match on a GeForce RTX 4090); this was not measured on the Steam Deck.
- FSR 4: no supported AMD card here.

The upscaler files belong to NVIDIA, AMD and Intel and come under their own licences (`licenses/UPSCALERS-NOTICE.txt`), not this project's GPL-3.0. FIFA Street 3 is (c) Electronic Arts. This project is not affiliated with or endorsed by EA, Microsoft, NVIDIA, AMD or Intel.
