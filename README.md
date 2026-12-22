# FIFA Street 3 PC port

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

A static recompilation of the Xbox 360 version of FIFA Street 3 (NTSC, title 4541083B) to native
Windows and Linux / Steam Deck builds, with the [ReXGlue SDK](https://github.com/Simon3Sarkis/fifa-street-3-rexglue-sdk).

It plays like the Xbox 360 version (1:1) at a stable 60 FPS by default, with PC options on top:
resolutions up to 8K, wide screens, higher frame rates, PlayStation and Switch controllers, and
the settings in the game's own menus. Please report anything that doesn't match the Xbox 360
version: crashes, picture or sound differences, slowdowns.

**No game files are in this repository or its releases.** You need your own copy of the game; everything
derived from it (`game/`, `generated/`, `work/`, `out/`) stays local.

## Playing (release 1.0.0)

1. Download the [latest release](https://github.com/Simon3Sarkis/fifa-street-3-pc-recomp/releases):
   `windows-x64.zip` for Windows, `linux-x86_64.tar.gz` for Linux and the Steam Deck. Unpack it anywhere.
2. Start `fifastreet3.exe` (Windows) or `./fifastreet3` (Linux / Steam Deck).
3. On Windows a small setup window opens the first time: pick your FIFA Street 3 disc image (.iso) or
   an extracted game folder, and where to install. It copies the game, builds its shaders and makes
   the shortcuts, with the icon from your own disc; then press **Play**. Later starts go straight into
   the game. On Linux, pick the disc image with **Select ISO...** and press **Play**.

**Game versions:** only the NTSC Xbox 360 version (title 4541083B) is tested. Other regions and
versions are allowed: the launcher says they're untested, and they may not start or may not work
correctly. If you try one, please report how it went with the newest file from `logs/` (it names
the version).

Or with **RecompLauncher**: every release carries a `recomplauncher.json`. RecompLauncher asks for your
disc image (it checks it's FIFA Street 3), shows the display settings on the game's page and starts
the game straight in. Your saves and shader cache then live in the game's `recompdata` folder, which
the launcher backs up (saves only).

**PC SETTINGS** in the game: a row of the main menu and of the pause menu, built
into the game's own settings screen like a native PC version (same panel, sounds and animations).
Pages turn with **LT / RT**, left / right change a value, **Y** (twice) restores every default,
**B** saves and goes back. The first start fits the resolution and picture shape to your display;
everything else starts as on the Xbox 360. The help line says
which ones take effect the next time the game starts. **EXIT GAME**, the last row of both menus,
closes the game after the game's own Yes / No question.
- **General:** language (English, French, German, Spanish, Italian; automatic follows your
  system), graphics quality (Original, Fast, Fastest), performance overlay (frame rate; or also
  frame time, CPU, GPU, memory, temperatures and power), updates (see Updating below).
- **Display:** screen mode (windowed / borderless / exclusive), display, refresh rate, vsync,
  aspect ratio (auto, 16:9, 16:10, 21:9, 32:9).
- **Graphics:** anti-aliasing (4x MSAA as on the console, 2x, off), resolution (640 x 360 for weak
  GPUs, 720p as on the console, 1080p, 1440p, 4K up to 8K, sized for the aspect ratio),
  texture filtering (up to 16x anisotropic).
- **Upscaling:** NVIDIA DLSS, AMD FSR 3, AMD FSR 4 or Intel XeSS (Windows; what your graphics card
  can't run is greyed out), their quality (native, quality, balanced, performance, ultra
  performance), and how the picture is fitted to the screen (bilinear, AMD FSR 1, AMD CAS) with
  sharpening.
- **Effects:** player shadows (full, simple, off), bloom, depth of field, dark corners.
- **Performance:** frame rate (automatic: 60 as on the console, or the nearest rate your display
  shows evenly; up to 240, or matched to your display), frame pacing, display type (fixed, or
  variable refresh: G-Sync / FreeSync / VRR), how new shaders are built. The launcher can
  also build the game's shaders before you play.
- **Audio:** volume (on top of the game's own music, effects and speech levels in its GAME
  SETTINGS), stereo or 5.1 surround, DualSense HD haptics.
- **Controller:** vibration strength, trigger effects (DualSense resistance, or triggers that
  vibrate with the game on DualSense and Xbox One / Series pads), light bar colour, stick deadzone,
  button pictures (auto, Xbox, PlayStation, Nintendo, keyboard), Nintendo button layout (by position or by
  label).

Left / right change a value, A opens its list.

**Mouse and keyboard:** in the menus the pointer highlights the option under it. Click to choose,
right click to go back, wheel to move. The pointer goes away when you use a controller. The keyboard
works next to any controller, and without a controller the game shows the keys instead of buttons:

| Key | In a match | In the menus |
|---|---|---|
| W A S D | Move | Move |
| Arrow keys | Right stick (drags) | Move |
| K, Space or Enter | A: pass, tackle | Choose |
| L or Backspace | B: shoot | Back |
| J / I | X: lob / Y: flick, juggle | X / Y |
| Q / E or Shift | LT: face up / RT: sprint | Turn the pages |
| U / O | LB: switch player / RB: gamebreaker | |
| R or Tab | Back: instant replay | |
| Esc | Pause | Back |

F / V press the sticks and 1 2 3 4 are the D-pad. To change a key, put its line from
`fifastreet3.toml` (`keybind_a = "K,Space,Return"`) into `fifastreet3.user.toml`.

**Wide screens:** with 16:10, 21:9 or 32:9 you see more of the pitch, and every screen fills the
display with the game's own art: menus, pause, replays, goal celebrations, loading screens and
movies. In a match the score bar and clock stay at the top in the middle; what the
game puts at a side moves out to the edge of the screen.

**DLSS, FSR and XeSS:** the match is drawn smaller and rebuilt at full size from several frames, with
motion vectors made for the camera, every player and the ball; menus and score stay at full size.
They replace MSAA. Quality draws 67% of the width and height (4K from 2560 x 1440), Balanced 58%,
Performance 50%, Ultra performance 33%; Native draws 100% and only smooths the edges. DLSS needs an
NVIDIA GeForce RTX, FSR 4 an AMD Radeon RX 6000 or newer; FSR 3 and XeSS run on all makers' cards.
The Windows download includes the makers' files (`nvngx_dlss.dll`; `amd_fidelityfx_loader_vk.dll` and
`amd_fidelityfx_upscaler_vk.dll`; `libxess.dll`), under their own licences
([notice](packaging/licenses/UPSCALERS-NOTICE.txt)), not this project's GPL-3.0. They help where the graphics card is the limit: a
fast card already draws this game's scene in about a millisecond, and there they only cost time.

**Frame rate:** **Automatic** by default: 60 as on the console, and on displays that can't show 60
evenly the nearest rate above it that they can (72 on 144 Hz, 82.5 on 165 Hz, 75 on 75 Hz). The game
keeps its normal speed at any rate. For more frames pick **Match display** or a rate that divides
your display's refresh rate (60 or 120 on 120 Hz, 72 or 144 on 144 Hz). With a G-Sync, FreeSync
or VRR display, set Display type to Variable refresh and any rate is even. When the PC can't hold
the rate, the frame rate drops and the motion stays even; a smaller Resolution or a lower rate
gets it back.

**Resolution:** the HUD and menus are drawn at the size picked too, so 1440p and 4K are sharp
all over.

**Controllers:** Xbox, DualSense, DualShock 4, Switch Pro / Joy-Con and most others work directly
(SDL), Steam not needed. The game shows the buttons of your
controller (Xbox, PlayStation or Switch; PC SETTINGS > Controller > Button pictures). **DualSense HD
haptics** (Windows): put `renhdrum.dll` from [RenHDrum 0.7.2](https://github.com/trzz1214/RenHDrum/releases/tag/v0.7.2)
next to `fifastreet3.exe` and turn Steam Input off for the game: the rumble plays on the voice
coils.

**Language:** English, French, German, Spanish or Italian, menus and PC SETTINGS included.
Automatic takes your system's language, and English if the game doesn't have it.

**Weak GPUs:** pick **Graphics quality** on the GENERAL page. On a small integrated GPU (2-core
Radeon) at 1280 x 720, a match runs at 42 FPS on Original, 68 on **Fast** (no anti-aliasing,
everything else as on the console) and 80 on **Fastest** (also simple shadows and no picture
effects). If that isn't enough, 960 x 540 or 640 x 360 under Resolution draws fewer pixels.

**Steam Deck:** the native Linux build runs at 60 FPS at 720p, with 99.9% of frames on time at a 15 W
TDP (a short hitch about 3 times a match in the heaviest scenes) and 99.6% at 10 W. Keep render scale at 1x. Measurements: [docs/STEAM_DECK.md in the SDK](https://github.com/Simon3Sarkis/fifa-street-3-rexglue-sdk/blob/fifastreet3/docs/STEAM_DECK.md).

Your settings (`fifastreet3.user.toml`), saves (`userdata/`) and logs (`logs/`) stay next to the
program; unpacking a new version over the old folder keeps them.

**Updating:** with RecompLauncher, it updates the game itself. Otherwise use **Updates** (the
launcher's tab, or the GENERAL page of PC SETTINGS): the game checks GitHub once at start ("Check at start",
or **Check now**), and nothing is downloaded until you pick **Update** / **Install**, which
installs the new version over the program and offers **Restart now** (Windows; on Linux the
launcher links to the release page). Settings, saves, shader cache and logs are kept. Coming from 0.0.2 or older: unzip
the new version over the old folder once.

FIFA Street 3 is (c) Electronic Arts. This project is not affiliated with or endorsed by EA or Microsoft.

## Development

Plan and rules: [PLAN.md](PLAN.md). Progress, findings and the test loop: [NOTES.md](NOTES.md).

## Build (Windows)

Needs Visual Studio 2022 Build Tools (C++), LLVM/Clang 20+ in `C:\Program Files\LLVM`, CMake 3.25+,
Ninja (the VS Build Tools ones work), Python 3 with `capstone` and `pillow` for the tools.

```powershell
git clone --recursive https://github.com/Simon3Sarkis/fifa-street-3-pc-recomp
cd fifa-street-3-pc-recomp

# 1. Extract your ISO into game/
powershell -ExecutionPolicy Bypass -File tools\extract_iso.ps1 -Iso "<path>\FIFA Street 3.iso" -Out game

# 2. Configure (SDK only on a fresh clone), build the recompiler, generate the code
.\devenv.bat cmake --preset win-amd64-relwithdebinfo
.\devenv.bat cmake --build out/build/win-amd64-relwithdebinfo --target rexglue
third_party\rexglue-sdk\out\win-amd64\rexgluerd.exe --force codegen fifastreet3_manifest.toml

# 3. Reconfigure with the generated sources and build
.\devenv.bat cmake --preset win-amd64-relwithdebinfo
.\devenv.bat cmake --build out/build/win-amd64-relwithdebinfo

# 4. Run (copies DLLs and config next to the exe, links game/)
& .\tools\iterate.ps1 -SkipCodegen -SkipBuild -RunSeconds 60
```

## Steam Deck (native Linux)

The baseline target is the Steam Deck at 1280x720, 60 FPS, and the Deck runs the **native Linux
build** (no Proton): faster than the Windows build under Proton (59.9 vs 52.2 FPS in full matches,
measured interleaved). It's built on the PC in WSL (Ubuntu 24.04, Clang 20, preset
`linux-amd64-relwithdebinfo`), from the same sources. `config/fifastreet3.runtime.toml` carries the Deck
settings, each with what it fixes and how it was measured.

```bash
# In WSL, in the Linux build tree (sources synced from this checkout): build and package the release
cmake --build out/build/linux-amd64-relwithdebinfo
bash tools/make_release_linux.sh 1.0.0      # dist/fifastreet3-1.0.0-linux-x86_64.tar.gz
```
```bash
# From Git Bash on the PC: run a test script on the Deck over SSH (DECK=deck@<host> or tools/deck/deck.local)
RUN=run_native.sh DEST=fifastreet3-native SAVE=1 bash tools/deck/remote_run.sh m1 tests/input/perf_match.txt
# Benchmarks: interleaved A/B with paired differences
SCRIPT=tests/input/perf_match_frames.txt A_ENV="RUN=run_native.sh DEST=fifastreet3-native"   B_ENV="RUN=run_native.sh DEST=fifastreet3-native" bash tools/deck/bench_ab.sh ab 3 "" "--some_option=true"
```

The Windows build also still runs on the Deck under Proton (`tools/make_deck_package.ps1`,
`tools/deck/push.sh`); settings that only help there apply only under Wine / Proton.

Status and findings: NOTES.md entries 15 (Proton), 16 (native build), 17-18 (10 W, audio).

The SDK (`third_party/rexglue-sdk`) is the public repo `Simon3Sarkis/fifa-street-3-rexglue-sdk`, branch
`fifastreet3`: the rexglue-skate3 fork (v0.10.0) plus this port's changes, listed in NOTES.md.

## License

GPL-3.0 (see LICENSE), as the Skate1Recompiled files this project started from. The SDK keeps its own
license. FIFA Street 3 is a trademark of Electronic Arts; this is an unofficial, non-commercial project.
