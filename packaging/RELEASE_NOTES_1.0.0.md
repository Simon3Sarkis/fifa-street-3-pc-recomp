**FIFA Street 3 PC port 1.0.0**: it installs, starts and looks like a PC game now, on any display shape.

You need your own copy of the game: no game files are included. Please report anything that doesn't match the Xbox 360 version (attach the newest file from `logs/`).

## New

- **Setup (Windows):** the first start opens a small setup window. Pick your disc image and a folder; it installs the game, builds the shaders and makes the shortcuts, with the icon from your own disc. After that the game starts directly, with no window before it.
- **Wide screens:** menus, pause, goal celebrations, replays, loading screens and movies fill 21:9, 32:9 and 16:10 with the game's own art. In a match the score bar sits at the screen edges.
- **Your display's resolution and shape** are picked at the first start. A resolution you chose before stays. On a weak PC, pick a smaller one or Graphics quality Fast.
- **NVIDIA DLSS, AMD FSR 3, AMD FSR 4 and Intel XeSS** (Windows), on the new UPSCALING page of PC SETTINGS: Native, Quality (67%), Balanced (58%), Performance (50%) or Ultra performance (33%). What your graphics card can't run is greyed out. They replace MSAA.
- **Languages:** the game and PC SETTINGS in English, French, German, Spanish or Italian. Automatic follows your system.
- **Weak graphics cards:** Graphics quality **Fast** and **Fastest**, and settings for anti-aliasing, player shadows, bloom, depth of field and dark corners. On a small 2-core Radeon at 1280 x 720 a match ran at 42 FPS on Original, 68 on Fast and 80 on Fastest.
- **Performance overlay:** Basic shows the frame rate; Advanced also frame time, CPU, GPU, memory, temperatures and power.

**About upscalers:** they help where the graphics card is the limit. This game is light: on a GeForce RTX 4090 at 4K they gave smooth edges for about the cost of MSAA, and no extra speed.

## How to play

- **Windows:** `fifastreet3-1.0.0-windows-x64.zip`. Unpack it and start `fifastreet3.exe`. It is much bigger than before because the NVIDIA, AMD and Intel upscaler files are included.
- **Linux / Steam Deck:** `fifastreet3-1.0.0-linux-x86_64.tar.gz`. Unpack it and start `./fifastreet3` (needs glibc 2.39 or newer; SteamOS has it), then pick your disc image or extracted game folder.
- **Updating from 0.0.3 or newer (Windows):** PC SETTINGS > Updates (0.1.0 and newer), or the launcher's Updates tab: Update, then Restart now. From 0.0.2 or older: unpack this over the old folder once. Settings and saves are kept.
- **RecompLauncher:** the release carries a `recomplauncher.json`.

## Not tested

- FSR 4: no supported AMD card here. The upscalers were tested on one NVIDIA card only (DLSS, FSR 3 and XeSS), and their gain on weak cards is not measured.
- The Linux version was built but not run for this release. The Steam Deck was not re-measured: it now starts at 1280 x 800. If it doesn't hold 60 FPS, set Aspect ratio to 16:9.

The upscaler files belong to NVIDIA, AMD and Intel and come under their own licences (`licenses/UPSCALERS-NOTICE.txt`), not this project's GPL-3.0. FIFA Street 3 is (c) Electronic Arts. This project is not affiliated with or endorsed by EA, Microsoft, NVIDIA, AMD or Intel.
