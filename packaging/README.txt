FIFA Street 3 - PC port, version 1.0.0
======================================

A native PC and Steam Deck port of the Xbox 360 FIFA Street 3, made by static recompilation
(ReXGlue SDK). By default it plays exactly like the Xbox 360 version (16:9, 60 FPS); the PC
options are in PC SETTINGS in the game's menus.

Please report what doesn't work like the Xbox 360 version (crashes, picture or sound differences,
slowdowns).

You need your own copy of the game. No game files are included.

Starting it
-----------
- Windows: run fifastreet3.exe. Linux / Steam Deck: run ./fifastreet3
- Windows: the first time a small setup window asks for your FIFA Street 3 disc image (.iso) or an
  extracted game folder, and where to install. It copies the game, builds its shaders and makes the
  shortcuts. Later starts go straight into the game. An .iso put next to the program is found by
  itself and played without installing.
- Linux: pick the disc image with "Select ISO..." (it is read as it is) or a folder with "Folder...".
- Only the NTSC Xbox 360 version (title 4541083B) is tested. Other regions and versions are
  allowed, but they may not start or may not work correctly. Reports welcome (attach the newest
  file from logs\, it names the version).
- With RecompLauncher: it reads recomplauncher.json, asks for your disc image and starts the game
  straight in. Saves and the shader cache then go in the recompdata folder here.

Options
-------
PC SETTINGS, a row of the main menu and of the pause menu, in the game's own settings screen. LT / RT turn the pages, left / right change a
value, Y (twice) restores every default, B saves and goes back. The first start fits the resolution
and picture shape to your display; everything else starts as on the Xbox 360. EXIT GAME, the last row of both menus, closes the game (it asks first).
- General: language (automatic = your system's, English, French, German, Spanish, Italian),
  graphics quality (Original, Fast, Fastest: see Weak PCs), performance overlay (off, basic =
  frame rate, advanced = also frame time, CPU, GPU, memory, temperatures and power), updates (see Updating below).
- Display: screen mode, display, refresh rate, vsync, aspect ratio.
- Graphics: anti-aliasing (4x MSAA as on the console, 2x, off), resolution (from 640 x 360 for weak
  GPUs through 720p as on the console, 1080p, 1440p and 4K up to 8K; the sizes follow the aspect
  ratio), texture filtering (game default, 2x-16x anisotropic).
- Upscaling: NVIDIA DLSS, AMD FSR 3, AMD FSR 4, Intel XeSS (Windows; greyed out if your graphics card
  can't run it or its file isn't next to the program), their quality (67% of the width and height
  down to 33%, or 100% for smooth edges only), and how the picture is fitted to the screen (bilinear,
  AMD FSR 1, AMD CAS) with sharpening.
- Effects: player shadows (full, simple = only under the feet, off), bloom, depth of field, dark
  corners.
- Performance: frame rate (automatic: 60 as on the console, or the nearest rate your display shows
  evenly; up to 240, or matched to your display; the game keeps its normal speed), frame pacing
  (smooth, or as on the console), display type (fixed, or variable refresh: G-Sync / FreeSync /
  VRR), new shaders (built at once, or in the background).
- Audio: volume (on top of the game's own music, effects and speech levels in its GAME
  SETTINGS), stereo or 5.1 surround, DualSense HD haptics.
- Controller: vibration (off, 25-200%), trigger effects (DualSense resistance, or the triggers
  vibrate with the game: DualSense and Xbox One / Series), light bar colour (DualSense,
  DualShock 4), stick deadzone (for drifting sticks), button pictures (auto, Xbox, PlayStation,
  Nintendo, keyboard), Nintendo buttons (by position as on an Xbox pad, or by label: A confirms).
Language, anti-aliasing, resolution, vsync, aspect ratio, frame rate, new shaders, speakers, button pictures and HD
haptics take effect the next time the game starts (the help line says so); the rest at once.

Mouse and keyboard
------------------
Mouse, in the menus: the option under the pointer is highlighted; click chooses, right click goes
back, the wheel moves. The pointer goes away when a controller is used.
Keyboard, next to any controller (without one, the game shows these keys instead of the buttons):
- W A S D: move. Arrow keys: right stick (drags); in the menus they move too.
- K, Space or Enter: A (pass, tackle; choose). L or Backspace: B (shoot; back).
- J: X (lob). I: Y (flick, juggle). Q: LT (face up). E or Shift: RT (sprint).
- U: LB (switch player). O: RB (gamebreaker). R or Tab: Back (instant replay).
- Esc: Start (pause); in the menus, back. F / V: press the sticks. 1 2 3 4: D-pad.
To change a key, put its line from fifastreet3.toml, for example keybind_a = "K,Space,Return", into
fifastreet3.user.toml.

Aspect ratio: Auto (your display), 16:9 (original), 16:10, 21:9 or 32:9. Wider shapes show more
of the pitch, and every screen fills the display with the game's own art. In a match the score
bar and clock stay at the top in the middle; what the game puts at a side moves out to the edge.

Resolution: everything is drawn at the size picked, the HUD and menus too, so 1440p and 4K are
sharp all over (the game's 720p or 1080p mode drawn 2x-4x larger).

Weak PCs (integrated graphics): Graphics quality on the GENERAL page. Fast turns anti-aliasing off,
by far the biggest gain; Fastest also has simple shadows and no picture effects. On a small
integrated GPU at 1280 x 720 a match ran at 42 / 68 / 80 FPS (Original / Fast / Fastest). If that
isn't enough, 960 x 540 or 640 x 360 draws fewer pixels and scales the picture up.

Controllers: Xbox, PlayStation (DualSense, DualShock 4), Switch Pro / Joy-Con and most others
work directly (SDL), also without Steam. The game shows the buttons of the
first controller connected when it starts: Xbox, PlayStation or Switch (PC SETTINGS > Controller >
Button pictures picks one).
DualSense HD haptics (Windows): put renhdrum.dll from RenHDrum 0.7.2
(https://github.com/trzz1214/RenHDrum/releases/tag/v0.7.2) next to fifastreet3.exe and turn Steam
Input off for this game; the rumble then plays on the DualSense's voice coils (a low thump on the
left, a fast buzz on the right). Without the file, standard rumble.

Steam Deck: keep render scale at 1x. Measured on the Deck: 60 FPS with 99.9% of frames on time at a
15 W TDP (a short hitch about 3 times a match in the heaviest scenes); 99.6% at 10 W.

Frame rate: Automatic is 60, as on the console. On displays that can't show 60 evenly it is the
nearest rate above it that they can: 72 at 144 Hz, 82.5 at 165 Hz, 75 at 75 Hz.

Not smooth? Set Frame rate to Automatic or Match display (Performance), or to a rate that divides
your display's refresh rate evenly: 60 or 120 at 120 Hz, 72 or 144 at 144 Hz. With a G-Sync,
FreeSync or VRR display choose Variable refresh, and have it switched on in the graphics driver
(for borderless windows
too, or use exclusive fullscreen). If the PC can't hold the rate, pick a lower rate or a smaller
resolution.

Shaders: at start the game prepares its shaders from your game files (usually under a second), so
even the first match doesn't stutter while they are built. They are kept in userdata\cache. The
launcher's Build now (Performance) does it before you play, and so does, without opening a window:
  fifastreet3.exe --build_shaders=true

Your settings are in fifastreet3.user.toml, your saves in userdata\, logs in logs\. Unpacking a
new version over this folder keeps all three.

Updating
--------
With RecompLauncher, it updates the game itself. Otherwise: Updates (the launcher screen's tab, or
the GENERAL page of PC SETTINGS). At start the game asks GitHub once whether a newer version is out ("Check
at start", on by default; or Check now). Nothing is downloaded until you pick Update / Install:
it downloads the new version, checks it, installs it over this folder and offers Restart now.
Windows only; on Linux the launcher links to the release page. Your settings, saves, shader cache and
logs are kept. By hand: unzip the new version over this folder.

Source and reports: https://github.com/Simon3Sarkis/fifa-street-3-pc-recomp
Licences: licenses\ (this port is GPL-3.0; the ReXGlue SDK is BSD-3-Clause).
FIFA Street 3 is (c) Electronic Arts. This project is not affiliated with or endorsed by EA or
Microsoft.
