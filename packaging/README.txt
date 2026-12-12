FIFA Street 3 - PC port, version 0.1.2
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
- The first time, pick your FIFA Street 3 disc image (.iso) with "Select ISO...". It is read as it
  is; nothing is extracted. Or pick an extracted game folder with "Folder...", or put the .iso
  next to the program, and it is found by itself.
- Only the NTSC Xbox 360 version (title 4541083B) is tested. Other regions and versions are
  allowed, but they may not start or may not work correctly. Reports welcome (attach the newest
  file from logs\, it names the version).
- With RecompLauncher: it reads recomplauncher.json, asks for your disc image and starts the game
  straight in. Saves and the shader cache then go in the recompdata folder here.

Options
-------
Before the game: the launcher screen. In the game: PC SETTINGS, a row of the main menu and of
the pause menu, in the game's own settings screen. LT / RT turn the pages, left / right change a
value, Y (twice) restores every default, B saves and goes back. Every option's default is the
Xbox 360 picture. EXIT GAME, the last row of both menus, closes the game (it asks first).
- Display: display, screen mode, refresh rate, vsync, aspect ratio, FPS counter (off / FPS /
  FPS + frame time / detailed).
- Graphics: resolution (from 640 x 360 for weak GPUs through 720p as on the console, 1080p, 1440p
  and 4K up to 8K; the sizes follow the aspect ratio), upscaling filter (bilinear, AMD FSR 1,
  AMD CAS) with sharpening, texture filtering
  (game default, 2x-16x anisotropic), anti-aliasing (off, FXAA, FXAA extreme).
- Performance: frame rate (60 as on the console, up to 240, or matched to your display; the game
  keeps its normal speed), frame pacing (smooth, or as on the console), display type (fixed, or
  variable refresh: G-Sync / FreeSync / VRR), new shaders (built at once, or in the background).
- Audio: volume (on top of the game's own music, effects and speech levels in its GAME
  SETTINGS), stereo or 5.1 surround, DualSense HD haptics.
- Controller: vibration (off, 25-200%), trigger effects (DualSense resistance, or the triggers
  vibrate with the game: DualSense and Xbox One / Series), light bar colour (DualSense,
  DualShock 4), stick deadzone (for drifting sticks), button pictures (auto, Xbox, PlayStation,
  Nintendo), Nintendo buttons (by position as on an Xbox pad, or by label: A confirms).
- Updates: see Updating below.
Resolution, vsync, aspect ratio, frame rate, new shaders, speakers, button pictures and HD
haptics take effect the next time the game starts (the help line says so); the rest at once.

Aspect ratio: 16:9 (original), Auto (your display), 16:10, 21:9 or 32:9. Wider shapes show more
of the pitch. In a match the score bar, clock and replay box sit at the screen edges; the menus
stay 16:9 in the middle.

Resolution: everything is drawn at the size picked, the HUD and menus too, so 1440p and 4K are
sharp all over (the game's 720p or 1080p mode drawn 2x-4x larger). Weak GPUs (integrated
graphics): 960 x 540 or 640 x 360 draws fewer pixels and scales the picture up.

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

Not smooth? Pick a frame rate that divides your display's refresh rate evenly (Performance): 60
or 120 at 120 Hz, 72 or 144 at 144 Hz, or Match display. With a G-Sync, FreeSync or VRR display
choose Variable refresh, and have it switched on in the graphics driver (for borderless windows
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
the PC SETTINGS page). At start the game asks GitHub once whether a newer version is out ("Check
at start", on by default; or Check now). Nothing is downloaded until you pick Update / Install:
it downloads the new version, checks it, installs it over this folder and offers Restart now.
Windows only; on Linux the launcher links to the release page. Your settings, saves, shader cache and
logs are kept. By hand: unzip the new version over this folder.

Known issues
------------
- At 60 Hz, 120 Hz, 180 Hz or 240 Hz every frame stays on screen equally long (smooth 60). Other
  rates (144 Hz, 165 Hz) can't divide 60 evenly: see "Not smooth?" above.
- At 32:9 the edge of the stadium model can show at the far side when the camera is near a corner.
- In wide shapes the game's 1080p mode is capped at 1920 x 1080 worth of pixels (21:9: 2192 x 928);
  the larger sizes in the Resolution list (e.g. 3408 x 1440 at 21:9) are sharper.

Source and reports: https://github.com/Simon3Sarkis/fifa-street-3-pc-recomp
Licences: licenses\ (this port is GPL-3.0; the ReXGlue SDK is BSD-3-Clause).
FIFA Street 3 is (c) Electronic Arts. This project is not affiliated with or endorsed by EA or
Microsoft.
