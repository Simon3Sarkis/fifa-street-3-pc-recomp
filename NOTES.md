# FIFA Street 3 PC port (ReXGlue recompilation): notes

Plan and rules: [PLAN.md](PLAN.md). Stage A (1:1) is in progress.

## The disc

| | |
|---|---|
| Image | `FIFA Street 3/FIFA Street 3.iso` (7.84 GB), extracted to `game/` (71 files, 2.18 GiB) |
| Title ID / media ID | 4541083B / 1B770E2C, disc 1 of 1, NTSC (`fifastreet_ntsc.pe`) |
| Version | 0.0.0.3 (base 0.0.0.3); no title update in use |
| `default.xex` SHA-1 | 3BD3F52E4091CB1FD3A900E5D249FDA6B0682970 |
| XDK | 2.0.6274 (D3D9, XAUD, XMP, XONLINE, XHV, XNET, ...) |
| Image | 0x82000000, size 0x8A0000, entry 0x825194C8; encrypted, LZX-compressed |
| .text | 82110000-825F7408 (4.9 MB, a third of Skate 1's) |
| .pdata | 14,375 entries |
| Data | 27 `.big` (+ `.bh` headers), 9 VP6 movies (`data/movies/*.vp6`) |
| Code libraries | EASTL (241 refs), Lua (`lua` 53), RenderWare (4 strings) |

Decrypted image: `rexgluerd dump-xex game\default.xex work\xexdump` -> `work/xexdump/default_82000000_008A0000.bin`.

## Imports

277 kernel/XAM imports. Xenia Canary flags 27 as unimplemented: Xbox Live networking and UI
(`NetDll_XNet*`, `XamShow*UI`, `XNetLogonGetTitleID`), `RtlUnwind` / `__C_specific_handler` (SEH: codegen
needs `generate_exception_handlers`), STFS device calls, `XeKeysConsoleSignatureVerification`, and the
`Io*Share*` / `IoDismountVolume*` group. Still to check against the SDK's table.

## Codegen

`config/fifastreet3_functions.toml`. Codegen takes ~3 s (Skate 1: ~9 min).

| Pass | Functions | Problems | Fix |
|---|---|---|---|
| 1 | 16,925 | 3 unresolved calls, 1 function that could not seal | see below |
| 2 | 16,928 | 0x8218AD68 still unsealed | switch table |
| 3 | 16,928 | **none, 0 fatal stubs** | |

- setjmp 0x82580FD0 (size 0x2CC, no .pdata) / longjmp 0x82580CB0 (size 0x314): found by their
  f14-f31 save/restore; same layout and sizes as PGR4's CRT routines.
- 0x8229EF98 and 0x823F0080: leaf functions without .pdata, reached by tail branches.
- 0x824DB6F0: `addi r3,r3,4 ; b` this-adjust thunk.
- 0x8218AD68: byte-offset jump table at 0x820D6B08 without its own bounds check. The analyzer guessed 33
  entries and pulled the next function's code in. The callers bound the index to 0-9
  (0x82181D58 `cmplwi r25,9`), so it is pinned as a 10-entry `[[switch_tables]]`.
  **Watch for more of these**: a byte table with no bounds check in the function itself.

## Reference

Xenia Canary (`Xenia Canary/`, build canary_experimental@445ce5406, 2026-11-23) runs the game. Its
settings for the reference: vsync on, resolution scale 1, `readback_resolve = none`,
`clear_memory_page_state = false`, `depth_float24_* = false`.

Missed functions: `tools/scan_data_ptrs.py` + `tools/scan_code_ptrs.py` (code range set to this game's
.text), then `tools/pick_missed.py` writes `config/fifastreet3_scanned.toml` (112 functions: C++ static
initializers from the CRT table at 0x826012CC, vtable and callback targets with no .pdata). Rules: data
pointers marked START with a valid opcode; lis/addi pointers whose first instruction touches no r14-r31;
never inside a .pdata function. A second scan after adding them found nothing new.

## SDK changes (local branch `fifastreet3` in third_party/rexglue-sdk, on top of a667bdb)

1. `298eacc` codegen: the generated PCH includes `rex/platform/exceptions.h`. `SEH_TRY` moved there in
   e4bd1b7 and nothing included it, so any title with SEH funclets failed to compile.
2. `caed883` platform: `<excpt.h>` at file scope for `GetExceptionCode` / `GetExceptionInformation`.
   (Including it inside `namespace rex` breaks winnt.h.)
3. `4b379a5` gpu: `PM4_CONTEXT_UPDATE` logged at debug, not info. This game sends ~5,000 a second; the log
   rotated every few seconds and lost everything else. Logging only.
4. `70cb34f` input: **test input scripts** (`input_script` setting, `include/rex/input/input_script.h` has
   the format). Timed pad events merged into the guest pad after the window-focus gate (runs work in the
   background); the XInput packet number advances on every scripted change. Off by default.
6. `d6d5bdb` audio: the XMA next-buffer boundary logged at debug (was a false error).
7. `3c5ccf5` input: `snap <name>` in input scripts, saving the presenter's guest output as a BMP
   (`input_script_snap_dir`); a same-tick `quit` runs after the snaps.
5. input: `set <setting> <value>` in input scripts (changes a setting at a time, e.g. turn on
   `vulkan_debug_log_frame_summaries_remaining` for match frames; see `tests/input/match_gpu_log.txt`).

## Boot log

1. Exe built (30 MB). Crashed at once: unregistered call to 0x825ED818 from the CRT initializer loop
   (lr 0x8251F560), a static initializer with no .pdata.
2. After the scanned functions: runs. Log seemed to show nothing but a flood of "GPU context update"
   (SDK change 3).
3. **2026-11-23: boots to the title screen (FIFA STREET 3 logo, three players, (c) 2008 EA) and the
   attract movie ("DEMO / PRESS START", VP6 video, clean picture, no green blocks).** D3D12 on the RTX 4090,
   audio endpoint opened, log clean apart from two `IoDismountVolumeByFileHandle - stub` warnings.
   Screenshots: `work/snaps/boot5_6s.png`, `boot5_60s.png`.

4. **2026-11-23, scripted input: front end and a full match start.** `tests/input/play_now.txt` on a fresh
   profile: legal screen -> title -> PRESS START -> create profile -> enable autosave -> save-icon notice
   -> lead-profile notice -> autosave-on notice -> **main menu** (~54 s) -> PLAY NOW -> Select Teams
   (Brazil v England) -> Line-ups -> Match Settings (Samba, first to 5 goals) -> arena fly-in ->
   **live match**, AI playing for 50 s, HUD and player names right. No crash, no new log warnings. EA Trax
   song cards show (menu music plays). Profile saves land in the run's user-data folder.
   Sheet: `work/snaps/play1_sheet.png`; main menu flow: `work/snaps/menu4_sheet.png`.

5. **2026-11-23, picture vs Xbox 360 footage** (IGN "Gamebreaker Action",
   youtube.com/watch?v=2hWaR0zAdfk, 720p, same Samba court). Route: `tests/input/match_quick.txt`, compare the
   88-106 s screenshots (`work/snaps/ab_*`, side-by-side `work/snaps/shadows_compare.png`).

   | Config | Player/fence/ball shadows | Player shading |
   |---|---|---|
   | D3D12, host render targets (old default) | missing | washed out, flat |
   | D3D12 + float24 depth options | missing (+3 pipeline errors) | washed out |
   | D3D12, ROV | missing | washed out |
   | Vulkan, host render targets | missing | correct |
   | **Vulkan, FSI** (`render_target_path_vulkan = 'fsi'`) | **present, as on 360** | **correct** |

   Now the default in `config/fifastreet3.runtime.toml`. A match frame has 60-85 draws and 9 resolves: 8
   screen tiles (1280x368 / 1280x336, predicated tiling) + the 1280x720 frontbuffer, no shadow-map
   texture, so the shadows are drawn in the main pass (stencil/EDRAM-dependent), which only the exact
   EDRAM path gets right. Xenia's own reports agree: Canary #259 (D3D12 players too bright, fine on
   Vulkan; no long shadows in its screenshots), Xenia #2154 (picture a bit brighter than hardware).
   Still to check: FSI cost on weaker GPUs (fine on the RTX 4090), overall brightness vs hardware, the
   Gamebreaker greyscale effect, other arenas.

   Also from those reports, for later: the game renders **native 1080p** when the console is set to 1080p
   (Xenia: `internal_display_resolution`); ours renders 1280x720 like a 720p console. Audio crackles in
   the first minutes are fixed in Xenia by `xma_decoder = "old"`; our log shows
   `XmaContext N old: input offset 16416 exceeds buffer size 16384` in match runs - to check by ear.

6. **2026-11-23, follow-up checks** (all Vulkan + FSI):
   - **Brightness**: matches the IGN footage in two views of the Samba court. Fence-side view: luminance
     91 vs 91-96 (wall 68 vs 59-66); goal-end view (IGN Brazil v USA): 49-51 vs 51-53. Green a few %
     lower in ours in both, within YouTube's colour-conversion error. No "brighter than hardware" problem
     (Xenia's remark was likely about its D3D12 path).
   - **All 7 arenas** (`tests/input/arenas/arena_N.txt`, RIGHT N times on Match Settings): Samba, Beach,
     Riverside, Mediterranean, Shipyard, Oil Rig, Rooftop. All load and play; the day arenas all have the
     long sun shadows; Rooftop matches IGN's Mexico v England / Juggling goal clips (teal floodlit court,
     soft shadows). Sheet: `work/snaps/arena1c_snaps.png`. Only Samba and Rooftop have hardware footage.
   - **Gamebreaker** (`tests/input/gamebreaker_try.txt`, run with `-Save work\saves\fresh_profile`):
     England filled theirs from our trick spam; greyscale arena, players in colour, foot glow, goal light
     beams, instant replay, red score bar: same as IGN's Gamebreaker clip
     (`work/snaps/gamebreaker_compare.png`). Goals 0-1, 0-2, replays, tricks all worked.
   - **Audio**: the `XmaContext N old: input offset 16416 exceeds buffer size 16384` errors were a
     legitimate buffer boundary (offset = buffer end + the next packet's 32-bit header); the decoder
     already handles it like every other buffer switch. Now logged at debug (SDK `d6d5bdb`). Crackle in
     the first minutes (Xenia's report) still needs a listen.
   - Reference footage (real hardware, IGN 2008, 720p): 2hWaR0zAdfk (Gamebreaker Action, Samba),
     0D8-gIXXK_A (Brazil v USA, Samba goal end), Bsa9VGKAhc8 (Mexico v England, Rooftop), eKe51Xp9Bzc
     (Juggling goal, Rooftop). 4K/60 uploads are emulator footage: don't use them.

7. **2026-11-23, 1080p + iGPU baseline** (owner's decision: 1080p is the 1:1 resolution; 60 FPS is
   measured on the integrated AMD GPU first, then the Steam Deck). Config: `resolution = '1080p'` (the
   video mode the game reads; it renders a native 1920x1080 frontbuffer), `vulkan_device = 1`,
   `log_frame_stats = true` (new SDK line, `[frame stats]` every 2 s, measured at guest swaps; perf
   counters stay off, they cost ~6% CPU). Picture at 1080p checked: shadows and shading intact
   (`work/snaps/gputrace1/traced.png`).

   The iGPU is the **Ryzen 9 9950X3D's 2-CU RDNA 2 Radeon** (about a third of a Steam Deck's 8 CUs), with
   no display attached, so every frame is also copied to the 4090's screen.

   `tests/input/perf_match.txt` with `-Save work\saves\fresh_profile`, summarised by
   `python tools/frame_stats.py work/runs/<run>.log`:

   | iGPU run | main menu | match | match windows at 60 |
   |---|---|---|---|
   | **1080p, FSI (current, 1:1)** | 39.3 | **37.9** | 0% |
   | 720p, FSI | 38.7 | 59.2 | 93% |
   | 1080p, host render targets | 31.2 | 17.4 | 0% |
   | 1080p, FSI, vsync off | 35.5 | 5.4 | 0% |

   - The match is **GPU pixel-bound**: 720p holds 60, 1080p (2.25x the pixels) takes ~26.6 ms a frame.
     Needed: ~40% less GPU time per frame at 1080p.
   - FSI is the fast path here: host render targets are 2x slower (EDRAM ownership copies around the
     game's predicated tiling).
   - vsync off is not a measurement: the 1000 Hz vblank breaks the game's pacing (5 FPS).
   - The **main menu is 39 FPS at both resolutions**: a fixed cost, separate from the match.
   - GPU timestamp trace (`tests/input/perf_gputrace.txt`, `vulkan_gpu_timestamp_trace_frames`): per-draw
     queries inflate a frame to ~155 ms, so only shares count: nearly all time is "Main" (FSI colour/depth
     draws); one interval is ~1/3 of the frame. The pause menu adds full-size resolves (CopyResolveFull32).

8. **2026-11-23, where the frame time goes** (1080p FSI unless noted; `vulkan_gpu_timestamp_buckets` gives a
   120-frame average with few queries, so it barely disturbs the GPU; per-draw tracing does).

   | Run | match FPS | GPU frame span | biggest parts |
   |---|---|---|---|
   | AMD iGPU 1080p | 39 | 24.9 ms | FSI draws (Main), Copy, resolves, SMUpload ~8 ms; ResolveGap only 4.9 ms |
   | RTX 4090 1080p | 28 | 28.3 ms | **ResolveGap 14.9 ms**, Main 10.1 ms |
   | RTX 4090 1080p host RTs | 29 | 28.3 ms | Main 12 ms (+ gaps) |
   | RTX 4090 720p | 31 | 26.8 ms | **ResolveGap 17.7 ms**, Main 6.2 ms |

   - **iGPU: really GPU-bound** (~20 ms of the 25 are work). 60 FPS needs a third less GPU time.
   - **4090: idle, not busy.** After resolves the GPU waits ~15-18 ms a frame for the next commands, at any
     resolution and on both render-target paths: a CPU/GPU round trip somewhere in the resolve handling. It
     would hit every NVIDIA player, and probably part of the iGPU's time too. Top suspect to fix first.
   - CPU (`tools/sample_threads.py`, IP sampling + llvm-symbolizer on the PDB): the GPU command thread is ~5%
     busy. A guest thread sits at 100% in the game's D3D "wait for GPU fence" spin loop (sub_82505678,
     `mr r31,r31` spin hints) - it waits, it doesn't work. The game logic thread is the other 100% thread.
   - Dead ends (iGPU): `native_2x_msaa=false` (5 FPS), `occlusion_query_enable=false` (4.5 FPS),
     `vsync=false` (5 FPS) - all three push the game into some very heavy path; not 1:1 anyway.
   - Per-draw trace (`vulkan_gpu_timestamp_per_draw`, `tools/gpu_trace.py`): the arena (vs 997005999EE7A298,
     4 pixel shaders, ~680 draws across the screen tiles) is ~75% of the draw time; shares only, because
     per-draw timestamps overlap.

9. **2026-11-23, CORRECTION + the idle gap.** Four earlier "match" baselines never reached the match: the
   route's single Start at 20 s missed the title (PRESS START shows at 19-25 s) and they measured the
   title screen. Invalid: `perf_amd_1080_fsi` (the "38 FPS" iGPU baseline), `perf_amd_720_fsi`,
   `gpuspan_amd`, `perf_4090_1080_fsi`, `pq_4090_fs`. The "random 5 FPS mode" was simply the real match.
   Now: `perf_match.txt` presses Start three times, and `python tools/check_match.py <run>` checks the
   snaps for the match scoreboard - **run it for every perf number**.

   Verified (all snaps in a match), 1080p:

   | Run | match FPS | GPU frame span |
   |---|---|---|
   | RTX 4090, window | 29.4 | 27.6 ms; CP blocked 21.7 ms/frame in submits |
   | **RTX 4090, fullscreen** | **60.0 (100% of windows at 60)** | 15.4 ms |
   | AMD iGPU, fullscreen, FSI | 5.2 | 164 ms (Main 160) |
   | AMD iGPU, fullscreen, host render targets | 19.5 | 49.8 ms |

   **Idle gap (fixed):** CP waits instrumented into `[frame stats]` (wait_reg_mem / no commands / gpu fence /
   swap / submit [replay, queue lock, vkQueueSubmit]). In a window, the presenter's vkQueuePresentKHR
   blocks one display refresh (~6 ms at 165 Hz, compositor) and presents every refresh; the CP waited
   ~20 ms/frame for the queue lock (then, with a separate present queue, inside vkQueueSubmit - NVIDIA
   serialises across queues during present). Exclusive fullscreen: present 0.08 ms, submit 0.2 ms, 60 FPS.
   **`fullscreen = true` is now the default.** SDK keeps: present from a separate queue
   (`vulkan_present_separate_queue`, a 2nd graphics queue or another present family), WAIT_REG_MEM polls
   for `wait_reg_mem_spin_us` (2 ms) before sleeping. Windowed is still slow on NVIDIA (to do: present only
   new guest frames, not every display refresh).

   **AMD:** FSI is unusable on RDNA 2 (5 FPS; the driver emulates fragment-shader interlock - the Steam Deck
   is RDNA 2 too). The 1:1 shadows must work on the host-render-target path, which then needs ~3x (49.8 ->
   16.7 ms GPU). Next.

10. **2026-11-23, how the player shadows are drawn** (`tools/draw_states.py` on a `debug_log_draws_ps=*` log,
    `tests/input/draw_state_log.txt`). Per player, at the start of the frame: clear a small 1x target
    (pitch 320, 8888 + D24FS8) by drawing a quad on a **4x MSAA alias of the same EDRAM at pitch 160**
    (ps 2E372EA2, stencil replace), draw the player into it (ps 8DF5463F, ~10 draws), resolve it to a
    256x256 texture (the 14 x 0x40000 resolves). Later the court draws project those textures. Suspect for
    the host-render-target path losing the shadows: the 4x-over-1x alias clear needs an ownership transfer
    between two host render targets with different sample counts. Resolve dumps of both paths for checking
    this are in `work/dumps/fsi` and `work/dumps/host` (tiled 256x256 8888; to untile and compare).
    Skipping 457C0FC6 = untextured players (player shader); F2768D26/4B43E140/A51BF2F8 no visible change.
    **Parked:** the owner moved the baseline to the Steam Deck; whether FSI is slow there (RADV) decides
    whether this is needed.

11. **2026-11-23, baseline is now the Steam Deck, 1280x720, locked 60 FPS** (owner; the PC iGPU was a poor
    stand-in). Config: `resolution = '720p'`, GPU automatic. Deck route (as in Super Odyssey): the Windows
    build under Proton. `tools/make_deck_package.ps1` -> `dist/fifastreet3-deck` (exe, DLLs, app-local VC++
    runtime, config, portable.txt, tools/deck, tests/input); `tools/deck/push.sh [--with-game]` copies it
    over SSH; on the Deck `tools/deck/run.sh <name> [script]` runs it under Proton Experimental with
    per-run userdata/snaps/logs. Not tested yet: the Deck (as in Super Odyssey) did not
    answer SSH on 2026-11-23.

12. **2026-11-23, Steam Deck running + first verified baseline.** Deck OLED (Galileo, RADV VANGOGH),
    SteamOS 3.9.5, Gaming Mode, stock power settings (perf level auto, 15 W cap, GPU up to 1600 MHz),
    Windows build under Proton Experimental (11.0-100), docked to a 1080p screen (1920x1080 swapchain).
    - Tools: `tools/deck/remote_run.sh <name> <script> [flags]` (SAVE=1 for the saved profile) runs a
      script as a `systemd-run --user` unit (plain `setsid nohup` over SSH got killed) and fetches the log
      and snaps. Copying the package + game took 27 s.
    - Route fixes: the Deck's load is slower, so fixed-time Start presses missed the title. New script
      commands (SDK): `waitpixel X Y R G B tol ms` and `pressuntil BUTTON period X Y R G B tol ms`
      (pixel of the game's own output, 1280x720 coordinates). Title marker (410,446)=231,231,231 (FIFA
      logo), main-menu marker (296,104)=230,230,230 ("MAIN MENU" heading). PC: title 13.7 s, menu 19.8 s.
    - `portable.txt` used to override `--user_data_root`, so Deck runs ignored the test save; fixed in
      `src/fifastreet3_app.h` (portable is only the default now).

    | Deck, 720p, verified match | match FPS | GPU frame span | notes |
    |---|---|---|---|
    | FSI (1:1 picture) | **34.4** | 30.9 ms | Main (FSI draws) ~26 ms, ResolveGap 2.3 |
    | host render targets (no shadows) | 37.4 | 31.8 ms | Main 11.4, ResolveGap 12.5, RtTransfer 3.8, CopyDump 3.1 |

    During the host-path match: **GPU 99% busy at 1040-1100 MHz** (not 1600): the 15 W budget is shared,
    and the CPU used ~3.3 cores (a guest thread "STREET:..." 92% - likely the D3D fence spin loop seen on
    the PC; "Main XThread" 63%; GPU command processor 57%; UI/presenter 39%; audio 22%). As in Super
    Odyssey: CPU time saved = GPU clock on the Deck. Next: cut the spinning (guest D3D spin loop, the new
    WAIT_REG_MEM spin), then GPU work per frame (FSI draw cost; host path's transfers/copies).

13. **2026-11-23, fence-wait hook (CPU -> GPU power on the Deck).** `src/fifastreet3_hooks.cpp` overrides
    sub_82505678 (one step of D3D's BlockOnFence spin, 4 x 8 `or r31,r31,r31` db8cyc hints that are no-ops
    when recompiled). The original still runs every step (fence compare, hang check, return value
    unchanged); after `fs3_fence_wait_spin_us` (200) of waiting it sleeps `fs3_fence_wait_sleep_us` (250)
    via NtDelayExecution (Win32 Sleep and the SDK's Sleep round to 1 ms / yield). Deck results (720p,
    verified matches, `tools/deck/sample.sh` mid-match):

    | Deck run | match FPS | GPU clock / busy | spinning "STREET" thread |
    |---|---|---|---|
    | FSI, before | 34.4 | (not sampled) | 92% (host run) |
    | FSI + hook | 34.3 | 1600 MHz, 99-100% | 29% |
    | host RTs, before | 37.4 | 1040 MHz, 99% | 92% |
    | **host RTs + hook** | **44.9** | 1040 MHz, 84-100% (15-18 W) | 25% |
    | host RTs + hook, `wait_reg_mem_spin_us=0` | 42.5 | 1040 MHz | 30% |

    FSI is purely GPU-bound on the Deck (~29 ms GPU at full clock): it can't reach 60. The host path can
    get much closer but needs the shadows fixed (entry 10) and ~25% more. Its GPU profile:
    Main 9.6 ms, ResolveGap 10.4, PassEntry 4.2, RtTransfer 3.1, CopyDump 2.8, SMUpload 2.3 (per frame,
    overlapping). Remaining CPU: Main XThread 65%, GPU CP 50%, UI/presenter 39%, 2 XThreads ~30%, audio 20%.
    WAIT_REG_MEM spin stays on (slightly faster).

14. **2026-11-23, CORRECTION: Vulkan host render targets do draw the shadows.** Entry 5's table said
    "Vulkan, host render targets: shadows missing" - wrong: those frames had the players in shade. With
    `tests/input/shadow_probe.txt` (snaps later in the match, players in the sun), host and FSI both show
    the long player, ball and fence shadows (`work/snaps/sh_detail.png`); the Deck's host run too.
    How they're drawn (draw-state log): per-player shadow textures (entry 10), then the court is re-drawn
    with **depth EQUAL** and a multiply blend sampling them - so the shadows depend on depth matching
    exactly between passes. Resolved shadow textures (`tools/untile.py`, `work/dumps`) match on both paths.
    All 7 arenas host vs FSI (PC, `tests/input/arenas`, sheet `work/snaps/arenas_fsi_vs_host.png`):
    visually equivalent. Pixel diffs need the same frame (camera moved between captures) - a deterministic
    frame capture is a to-do. **Default renderer is now `render_target_path_vulkan = 'host'`.**
    (The D3D12 washed-out players is real and separate; D3D12 isn't used.)

15. **2026-11-23/24, Steam Deck to ~60 FPS: what actually limited it.** Method first, because the early
    numbers misled:
    - **Benchmark:** `tests/input/perf_pause.txt` pauses a match and measures the frozen scene (the game
      keeps rendering it). The frozen scene still differs per run (camera and AI depend on load timing;
      no stick input doesn't help), from 33 to 148 draws, so `tools/deck/bench.sh` prints each run's
      draw / render-pass count next to its FPS. Full matches (`perf_match.txt`) for final checks.
    - **1:1 check for GPU options:** freeze the frame under the pause menu, snap, switch the option on
      with `set`, snap again, `tools/imgdiff.py` (`tests/input/pause_ab*.txt`). 0 px differ for barrier
      elision and the three resolve/descriptor options.
    - **Thread monitor** (`tools/deck/monitor.sh`, started by run.sh): per-thread CPU and core, CPU MHz,
      GPU clock, APU W every 4 s. **winsampler** (`tools/winsampler`, `tools/deck/winsample.sh
      phase:pause`) samples thread IPs inside Proton; Wine's ntdll by export (`ZwDelayExecution` etc. are
      blocked threads, the rest is real work).

    Findings, in the order they mattered:
    - **Render-pass churn:** every shared-memory barrier ends the render pass, and the game's GPU
      skinning (one vertex-shader memexport draw per character part, interleaved with normal draws)
      made ~200 such pass ends a frame. SDK `vulkan_memexport_barrier_elision` tracks exact read/write
      ranges and barriers only on a real hazard: passes per frame 182 -> 82, pixel-identical. The other
      ~60 pass ends are resolves and RT transfers (inherent).
    - **Controller polling:** every guest input call re-enumerated XInput devices; under Proton each is a
      blocking device I/O round trip. Main game thread 65% blocked in `NtDeviceIoControlFile`.
      `input_device_refresh_ms = 1000`.
    - **The game's spin-wait:** with input fast, the main loop's frame wait called SwitchToThread
      ~500,000 times a second (`debug_log_guest_yields`, `fs3_log_yield_sites`: one call site,
      0x8220BD58). Hook on the helper `sub_824765D0` adds a short sleep after 100 us (hooks file).
    - **CPU clock trap (the 30 FPS runs):** the Deck CPU (amd-pstate-epp, balance_performance) clocks
      each core by its own activity. Once a frame slips to 30 FPS every thread idles half the time, the
      CPU drops to ~2.35 GHz and stays there - half of the runs locked at exactly 30.0. Letting the CP
      thread poll through its per-frame wait (`wait_reg_mem_spin_us = 50000`) keeps the clock at 3.3 GHz:
      6/6 runs 57-60 FPS. (Lesson: on the Deck, removing a spin can make it slower.)
    - **UI tick thread:** Proton emulates `WaitForVBlank` by polling (~40% of a core);
      `dxgi_ui_tick_timer` ticks from a waitable timer instead (~5%).
    - Smaller: vectorised `vrsqrtefp` (exhaustively bit-exact, ~2x), job-worker idle backoff, fence-wait
      hook (entry 13), resolve/descriptor options.

    Paused-scene benchmark, 6 runs each: 49.5 +- 15 FPS (bimodal 30/60) -> 59.6 +- 0.6, CPU 3.3 GHz,
    APU 13-14 W. Scenes above ~130 draws still dip to ~58.

    Full matches (`perf_match.txt`, ~60 s of play): 58.7 +- 0.3 in the first batch of 5, but the same
    build gave 56.2 +- 1.4 an hour later. **Batch-to-batch drift (2-3 FPS) is bigger than the spread
    inside a batch**, so separate batches can't decide an A/B: `tools/deck/bench_ab.sh` alternates A and
    B run by run and reports the paired difference. The dips are single missed frames (33 ms) while the
    GPU is 100% busy at ~850-1040 MHz (power-limited: APU 13-15 W) - a per-draw GPU trace of a paused
    frame (`tests/input/perf_pause_trace.txt`) shows no idle gaps; the game's own drawing dominates
    (one skinned-character vertex shader ~1M vertices a frame over ~290 draws). What's left is GPU clock,
    i.e. CPU power.

    Interleaved A/B results (4 pairs of full matches each, paired difference B - A):
    | B (vs the defaults)                                        | B - A          | kept? |
    |------------------------------------------------------------|----------------|-------|
    | `wait_reg_mem_spin_pause` (pause-hint spin instead of yield) | -4.3 +- 1.2 FPS | no (GPU clock lower) |
    | `vblank_wine_precise_sleep` (precise vblank sleep, 250 us margin) | +1.3 +- 3.2 | no (noise) |
    | `vulkan_skip_inert_no_pixel_draws` + `vulkan_reuse_unchanged_draw_bindings` | -0.7 +- 1.2 | no |

    **The frozen-frame pixel test is blind to memexport.** `vulkan_skip_inert_no_pixel_draws` passed it
    (0 px) while skipping the GPU-skinning draws (no pixel shader, depth off): a paused pose never
    changes, so stale skinned vertices look identical. Fixed in the SDK (memexport draws are never
    inert); check the memexport draw count too (`debug_log_memexport_remaining`) - 96 a frame before and
    after. Barrier elision was checked by construction and counters (one read-after-write barrier per
    skinning draw remains) plus live-play snaps.

    **PC check:** the long CP spin made the 4090 PC drop to 40 FPS (`vkQueueSubmit` blocking ~12 ms a
    frame on NVIDIA); it now applies under Proton only (`wait_reg_mem_spin_wine_us`), PC locked at 60
    over a whole match again. Known issue: an occasional hang at quit under Proton (one in ~40 runs
    tonight, also seen before these changes): the process stays until killed.
    `wait_reg_mem_spin_wine_adaptive` (long spin only after a slow frame): +0.5 +- 3.4, not kept.

    **All arenas on the Deck** (final config, 2026-11-24 03:10, `tests/input/arenas`, ~20 s of play each;
    Samba from `perf_match`):

    | Arena (RIGHT x N from Samba) | match FPS | 60 held |
    |---|---|---|
    | Samba (0) | 55-59 | 45-79% |
    | 1 | 58.7 | 33% |
    | 2 | 56.9 | 44% |
    | 3 | **31.2** | 0% |
    | 4 | **45.5** | 22% |
    | 5 | 55.2 | 44% |
    | 6 | 59.3 | 80% |

    Arena 3 is GPU-bound, not a clock trap: CPU at 3.35 GHz, the GPU at its usual ~1040 MHz while busy
    (the 4 s samples alternate idle 200 MHz / busy 1040 MHz), and the game's own drawing alone takes
    11.2 ms a frame there (6.8 on Samba) before the emulation overheads (transfers, pass entries,
    skinning drains, uploads: ~2-3 ms each). A locked 60 there needs ~20%+ less GPU work or more GPU
    clock (the 15 W budget; the owner's TDP / GPU clock settings) - next steps: GPU-side profiling
    (RADV thread trace) of the resolve -> texture reload path and RT transfers.

16. **2026-11-24, native Linux build for the Steam Deck (no Proton).** Built in WSL2 Ubuntu 24.04 (Clang
    20.1.8, preset `linux-amd64-relwithdebinfo` with `-march=x86-64-v3`), sources synced to `/root/fs3`;
    `tools/make_deck_package_linux.sh` -> `dist/fifastreet3-deck-linux`, on the Deck in
    `~/fifastreet3-native` (uses the Proton package's `game/` and saves). Run with
    `RUN=run_native.sh DEST=fifastreet3-native tools/deck/remote_run.sh ...`; `bench_ab.sh` takes
    `B_ENV=...` to compare against Proton. Runs on SteamOS 3.9 as is (glibc 2.43, all libraries present);
    codegen on Linux gives byte-identical C++; boots, menus, matches, quits cleanly.

    Native-only problems found and fixed in the SDK:
    - **UI paints unthrottled** (no vblank tick source off Windows): UI drawers re-request a paint after
      every paint, the UI thread re-presented flat out (~52% of a core). `ui_tick_rate_hz` (60).
    - **POSIX multi-object waits spun:** the poll sleep was truncated to whole milliseconds, so in the
      1 ms alertable slices it was always `sleep_for(0)` - the audio worker sat at ~70% of a core. Fixed
      (sub-ms sleep, alertable slice rounded up). Audio still exactly real time (187.5 frames/s).
    - **CPU clock trap** natively too: the long CP spin now applies on Linux as under Proton.
    - Packaging took a stale GPU plugin (staged copy only refreshed when the binary relinks): the
      package now takes the SDK's own `out/linux-amd64` libraries.

    - **The big one - write-watch faults parsed `/proc/self/maps`:** natively the game ran at ~28-30
      FPS (interleaved full matches: 27.6 vs Proton 55.1). Ruled out on the way: shaders (SPIR-V
      identical apart from constant order), device features, memory types, Mesa environment, present
      mode, the compositor (a Steam launch didn't help), per-draw GPU cost (main menu identical). The
      GPU timeline showed ~10 ms "stalls inside draws" - really GPU idle across a submission gap.
      Stack samples (`tools/deck/stacksample.sh`, eu-stack; the game opts in to being traced with
      `FS3_ALLOW_PTRACE=1` because SteamOS has `ptrace_scope = 1`) showed the render thread a third
      of the time in `MMIOHandler::ExceptionCallback -> QueryProtect -> FindEntryForAddress ->
      getline(/proc/self/maps)`: every guest write to a GPU-watched page parsed the whole maps file.
      Fixed in the SDK with an interval map of the protections the memory layer sets. Native paused
      scene 30 -> 59.8 FPS, match 60 held 100%, main draws 17.7 -> 7.1 ms (= Proton).

    **Result (interleaved, full matches with play, 3 pairs):** native 59.9 FPS (60 held 97-100% of
    2 s windows) vs Proton 52.2 - paired +7.7 +- 0.6. Heavy arenas natively: arena 3 59.2 FPS (Proton
    31.2), arena 4 59.8 (Proton 45.5). **CORRECTION to entry 15:** arena 3 was not simply GPU-bound -
    the frame-time difference was host overhead around write-watch faults (Wine's exception path under
    Proton); natively it holds ~60. The native build is now the faster way to run on the Deck.

    **Steam launch:** the native build is in the Deck's Steam library as a non-Steam game
    (`tools/deck/steam_launch.sh`, added via `steam://addnonsteamgame`, app id 3747935355); launched
    from Steam it starts the game, gamescope enables its WSI layer (1280x720 mailbox swapchain). For a
    scripted run through Steam, write `steam_next_run` (see the script) and open
    `steam://rungameid/16097259777280704512`. Launched outside Steam, `ENABLE_GAMESCOPE_WSI=1` hangs.

17. **2026-11-24, Steam Deck at 10 W and an audio check (native build).** TDP set to 10 W by the owner
    (`power1_cap` 10 W). Interleaved full matches: **59.6 FPS** (60 held 62-83% of windows) at ~9.2 W
    APU; the long CP spin still helps there (off: 59.1, paired -0.47 +- 0.12, no watts saved).

    **Audio, measured** (`tools/deck/audiorecord.sh` records the output sink's *monitor* during the
    match + PipeWire's `pw-top`; `tools/audio_check.py` finds gaps >= 4 ms inside audible sound, clicks,
    clipping, level, balance, spectrum, and plots; self-tested on a synthetic signal). The native build
    had two problems the Proton build didn't:
    - **Downmix:** a docked Deck's stereo HDMI sink reports 6 ch to SDL, so the SDK passed 5.1 through
      and PipeWire folded it (LFE in, not normalised): ~5 dB hotter, clipping, bass-heavy. New
      `audio_force_stereo` (config: true) folds with the standard weights; levels now match Proton.
    - **~100 empty 5 ms frames a minute** (audible crackle): PipeWire ran the native stream at a 1024
      quantum, so each callback drained four guest frames at once and the XMA decoder (polling every
      2 ms) fell behind inside the burst - the *game* produced silent frames (new `audio_stats` counter
      `guest_zero_frames`, 0 for Proton). `audio_device_sample_frames = 256` (one guest frame): 0 empty
      frames, 0 gaps, quantum 256 with 0 xruns; also 0 on the PC (Windows), still 60 FPS on both.
    Final native recording (60 s of play, shipped config only): 0 gaps, 0 clipping, the 2 click
    candidates are kick-sound onsets (checked up close), audio exactly real time.

18. **2026-11-24, toward 100% at 10 W (native).** Per-frame timing (`debug_log_frame_timing`,
    `tests/input/perf_match_frames.txt`, `tools/frame_timing.py`): at 10 W **98.9-99.7% of frames are
    on time**, 11-38 single 33 ms frames a minute. First reading "the GPU command thread is saturated
    (16.3 ms CPU per 16.7 ms frame)" was **wrong**: its CPU time includes the frame-boundary spin, and
    stays at 16.3 ms whatever its workload. Two cuts to its per-draw work changed nothing (interleaved,
    3 pairs each): inert no-PS draw skip + binding reuse -0.03 FPS; new
    `gpu_skip_unchanged_fetch_constant_writes` (the game writes ~21k fetch-constant dwords a frame,
    ~60% unchanged; pixel-identical, off by default) -0.03 FPS. Kept: a known-register bitset instead
    of `GetRegisterInfo`'s big switch on every register write (bookkeeping only). The misses most
    likely come from the GPU at 10 W clocks (~700-850 MHz); next: measure GPU busy per frame
    (per-submission timestamps, excluding idle between submissions) before cutting GPU work.
    Follow-up: GPU busy per frame is the same in missed and on-time frames; the missed ones are the
    command thread's own work taking twice as long (preempted or sharing its core). New
    `gpu_command_thread_cpu` (Linux) gives it a core: missed frames per match 10/11/9 -> 5/2/2, config
    CPU 0. CPU 0 vs CPU 6 (another core, in case CPU 0's housekeeping/interrupts were the cause),
    interleaved, 3 pairs: 5/9/4 vs 7/5/12 missed per ~3600 frames, no difference; interrupts per CPU
    are even. The rest still come every ~5 s (multiples of 299 frames) with the thread off-CPU ~20 ms.
19. **2026-11-24, launcher and playing from the ISO.** Before the game starts, a launcher
    (`rex::ui::LauncherDialog` in the SDK, wired in `src/fifastreet3_app.h`) asks for the disc image
    once and offers dropdowns: display, screen mode (windowed / borderless / exclusive), refresh
    rate (exclusive only), vsync, internal resolution, frame rate (60 only). Mouse, keyboard and
    controller. The ISO is read in place (SDK `DiscImageDevice` mounted where the game folder was),
    and checked against the recompiled `default.xex` (size + FNV-1a). Choices go to
    `fifastreet3.user.toml` next to the exe, which releases never ship, so updates keep them.
    Scripted runs (`input_script`) skip the launcher and the user file. Checked on the PC: ISO and
    extracted folder run the same (title screen, same conditions 54 vs 48 FPS); 1080p mode gives a
    1920x1080 frontbuffer and a locked 60 focused (owner's run). Not checked yet: exclusive
    fullscreen at another refresh rate, vsync on, the Linux / Deck build of the launcher.

20. **2026-11-24, render scale 2x-4x.** At 2x the owner saw "horizontal lines": a one-host-pixel dark
    seam at the last row/column of the first predicated-tiling tile (row 767, column 1279 of
    2560x1440; row 1087 at 1080p x2). Cause: the SDK's `draw_resolution_scaled_half_pixel_offset`
    (half a HOST pixel, written for games whose full-screen quads start on whole pixels) leaves the
    last host row/column of each tile uncovered when the quads start on half pixels, as here. With it
    off (half a guest pixel, plus the SDK's resolve edge fill) no seam at 720p x2/x3/x4 or 1080p x2
    (`tests/input/shadow_probe.txt`, row/column line scan; x4 keeps two duplicated middle columns from
    the edge fill, not visible). Set in the config; no effect at 1x. RTX 4090: 60 FPS at all of them.
    **Wrong first reading:** "2x drops the player shadows" - those frames had the players in shade
    (entry 14's mistake again); shadow_probe frames at 2x/3x/4x have them. Launcher: "Game
    resolution" (720p / 1080p) and "Render scale" (1x-4x). Steam Deck: stay at 1x.

21. **2026-11-25, the PC "locked at 30".** From ~22:23 on the 24th until ~10:00 on the 25th every PC
    match ran at a locked 30 (some windows 20). Per-frame log: `vkQueueSubmit` blocked ~35.7 ms a frame
    (median; 0.9 ms in the 60 FPS runs), swap 7.3 ms (0.5); the game's work the same (~1,200-1,400
    draws), GPU at full clock 12% busy, CPU 4.3 GHz. The game's double-buffered vsync (as on the 360)
    turns any frame over 16.7 ms into a wait for the next vblank: 30. **Not the code:** the build from
    the 24th (before the display lock and menus) did the same; the same build ran 60 again at ~10:00
    with no change. Ruled out: CPU/GPU clocks, FPS counter overlay, audio device / buffer / pacing /
    WASAPI vs DirectSound, RTSS limiter (off), display mode. Switching off the implicit Vulkan layers
    (12 installed: RTSS, OBS, CapFrameX, RenderDoc, Steam overlay + Fossilize, SCSKiller x4, Galaxy,
    EOS) restored 60 once, but by then the plain run was back to 60 too, so the trigger was outside
    the game and went away by itself (another program using the GPU or holding the driver). The SDK
    now logs a plain warning when submissions block > 8 ms a frame (every bad run trips it in 48-53
    of 53 windows, good runs never).

22. **2026-11-26, Stage B starts: 0.1.0 "PC options" (branches `pc-options-0.1` here and in the SDK).**
    Plan and per-option recipe in PLAN.md section 7. What went in and what was measured (PC, RTX 4090,
    2560x1440 120 Hz display, borderless):
    - (The in-game overlay below was replaced by the game's own screen on 2026-12-11, NOTES 30.)
    - **The in-game menu holds the game** (`pause_in_options_menu`, default on; SDK
      `Runtime::SetGuestPaused`): guest audio callbacks stop, every guest thread parks at its next
      kernel wait / delay / yield (the kernel's existing title-termination safe point, plus
      `NtYieldExecution` and `SignalAndWait`), the guest clock (mftb, KeQuerySystemTime) stops, and
      the vblank thread fires nothing while held. No thread is suspended from outside, so none is
      stopped holding a host lock. `tests/input/options_pause.txt`, mid-match, menu open 8 s:
      guest tick identical at pause and resume (2951600400), 4-5 guest threads parked, guest frames
      presented 236 at open and 236 at close; control run (`--pause_in_options_menu=false`)
      265 -> 497. The match continues where it was; closing the window while held exits in 0.4 s
      (`options_close.txt`). While held the guest polls no input, so a scripted Start + Back can't
      close the menu: scripts open it with `set options_menu_open true` (testing cvar) and close it
      with `launcher_autoplay_ms`; a real pad closes it through the menu's own SDL polling.
    - **Tabs** Display / Graphics / Audio / Controls (LB / RB, PgUp / PgDn; `options_menu_tab`
      remembers the last); in the game each row is tagged NOW or RESTART. The pre-game launcher
      keeps its disc section above the tabs.
    - **Video options**, all NOW: upscaling filter (`present_effect` bilinear / fsr / cas), five
      sharpening levels per filter, texture filtering (`anisotropic_override` -1 / 2x-16x), FXAA
      (`swap_post_effect`), FPS counter (`show_fps_counter` + new `show_fps_counter_detail`). The
      SDK had FSR 1 / CAS compiled out unless the AMD FidelityFX SDK (and so the Vulkan SDK) was
      found, though their shaders are prebuilt in the tree; they are now always built (the define
      is PUBLIC, since it changes `presenter.h` class layouts), only fsr2 / fsr3 still need the
      AMD runtime. Change callbacks apply effect / sharpness / FXAA while the game runs.
    - **Off = unchanged** (`tests/input/options_ab.txt`, game paused, `tools/imgdiff.py`): the
      noise floor is a blinking pause-menu element (3,207 px in box 297,136-528,166); outside it
      a0 vs a1 0 px; aniso 16x 411,372 px differ, back to -1: 0 px; FXAA 64,892 px, back to none:
      0 px. FSR 1 / CAS act when presenting, so they are checked on the presented frame (new
      `present_capture_interval_ms`, a swapchain readback that works with the screen locked):
      2560x1440 frames from 720p, FSR 1 2.67 M px differ from bilinear, CAS 2.20 M, back to
      bilinear 0 px. Game output snaps are unchanged by FSR / CAS (0 px), as expected.
    - **RecompLauncher**: the same rows (FPS counter, upscaling filter, FSR 1 sharpening, CAS
      sharpening, texture filtering, anti-aliasing); the two sharpening rows are separate keys with
      `when` on the filter, because the launcher shows "the first choice whose keys all match" and a
      combined row would match nothing on a fresh install. Valid against the schema (0 errors);
      every row's `defaults` matches a choice. Open: the game writes 0.2 as
      `0.20000000000000001` (toml++ precision); whether the launcher compares as text is unknown.
    - **60 FPS full match: not confirmed tonight.** `perf_match_frames.txt` ran locked at 30 for
      this branch and equally for the main build from 2026-11-25 (copied, same run, same
      settings), with `vkQueueSubmit` blocking 12-17 ms a frame - entry 21's outside condition
      again; `VK_LOADER_LAYERS_DISABLE=~implicit~` didn't help this time. Rerun when the PC is back
      to 60.
    - Seen once: a run exited silently 4 s after boot, before any menu use, no crash record; the
      same script then ran clean. Not reproduced.
    - **Input fixes** (SDK `InputSystem::FilterGuestButtons`, guest `GetState` only):
      the menu chord's buttons never reach the game: a chord button pressed alone reaches it
      `menu_chord_hold_ms` (80) late in case the other joins; once the chord completes its buttons
      stay hidden until both are released; a tap shorter than the hold is still delivered (for
      ~2 frames). And every button held when a host menu closes (`IgnoreButtonsHeldNow`, called by
      the app; also when the input gate reopens) is ignored until released, per button
      (`input_ignore_held_after_menu`). Packet numbers advance when the filter changes what the
      guest sees. Scripted tests: `input_chord.txt` - Start + Back in a match opens only our menu
      (c1 = play), plain Start pauses and resumes, a 40 ms tap pauses; control
      `--menu_chord_hold_ms=0`: c1 = GAME PAUSED (the old bug). `input_held_close.txt` - A held
      across the menu closing at the main menu: stays on the main menu, a fresh A then opens
      PLAY NOW; control `--input_ignore_held_after_menu=false`: A opens PLAY NOW at the close.
      Not covered: a real pad (human chord timing, closing with B / A through the menu's own SDL
      polling), the keystroke API (one call site in the game, unfiltered), analog sticks and
      triggers held across a close (only buttons are filtered).
    - **"New version available"** (owner's request; `src/fifastreet3_update.cpp`): launcher screen
      only, one GET of `api.github.com/repos/.../releases/latest` (full releases only) on a detached
      thread, 5 s timeout, user agent `fifastreet3-update-check`; compared with the VERSION file
      the release scripts write; if newer, a line with the version and a button that opens the
      release page (`SDL_OpenURL`). Never downloads anything. Off with `update_check = false`
      ("Check for updates", Display tab), and never runs with `RECOMPLAUNCHER=1` (row hidden too)
      or in scripted runs. Checked in the launcher: test version 0.0.0 + pre-releases -> "Version
      0.0.1 is available"; full releases only -> GitHub 404 (none yet), no notice; no VERSION file
      -> skipped; RECOMPLAUNCHER=1 and update_check=false -> no request. The button's click (opens
      the browser) wasn't pressed in tests. Testing switches: `update_check_test_version`,
      `update_check_test_prereleases`.

23. **2026-11-27, the options menu in the game's style, and the open issues (night run).**
    - **Look**: the in-game menu and the launcher (same `LauncherDialog`) now follow FIFA Street 3's
      menus, drawn with ImGui shapes only (no game art or fonts): a parchment panel with ragged paint
      edges, splatter and drips, a big outlined upper-case title over the top-left edge, dark ink
      text, dark tab pills with the selected one red, the hovered / focused row in a red pill with
      an (A) glyph (as the game's "RESUME MATCH"), red BACK TO GAME / PLAY and dark QUIT pills. It
      slides and fades in (0.20 s) and out (0.14 s; Play / Back / Quit act after the slide-out).
      Every row, tab and behaviour is unchanged. Screenshots: in a match at 2560x1440 and in a
      1280x720 window, and the launcher, with `options_menu_focus_row` (new testing cvar) to show
      the pill. Fixed on the way: in the tab body the field column was placed from the panel's
      padding, so a focused row scrolled the body sideways. **Font**: Anton (SIL OFL 1.1, from
      google/fonts ofl/anton, SHA-256 a4ba3a92...; downloaded with the owner's approval) is in
      `packaging/fonts/` with its OFL.txt, copied next to the exe at build time (`fonts/`) and
      shipped by both release scripts (font in `fonts/`, licence as
      `licenses/Anton-font-OFL-1.1.txt`). The menu loads it through the new
      `ImGuiDrawer::LoadFontFile` and uses it, upper case, for the title, tabs, row labels, tags
      and buttons; values stay in the UI font. Without the file it falls back to the built-in
      fonts. Pause test with it: guest frames 237 -> 237, tick unchanged. Seen once: one 1440p capture run showed the menu over a black frame (the
      game's picture black from just before the menu opened); the rerun was normal.
    - **a. 60 FPS full match**: main (build of 2026-11-25) and this branch back to back,
      `perf_match_frames`: 29.9 and 29.9 FPS, `vkQueueSubmit` 18.1 and 17.9 ms a frame, with
      Super Odyssey PC Recomp running on the same GPU. Both held up the same way (entry 21's
      condition), so not chased.
    - **b. 120 Hz pacing (`vblank_from_display` vs timer)**: not measured - with every run locked at
      30 by the condition above, PresentMon's display-change intervals would compare two 30 FPS
      lockings, not the pacing. `vblank_from_display` stays off.
    - **c. Sharpening written as 0.20000000000000001**: toml++ turned `std::to_chars` off for Clang
      (an old limitation) and printed doubles with 17 digits. `TOML_FLOAT_CHARCONV=1` on the
      header-only target (SDK `thirdparty/CMakeLists.txt`): shortest exact text, the file now has
      `present_fsr_sharpness_reduction = 0.2`, matching the RecompLauncher choice.
    - **d. Silent exit after boot (2026-11-26 23:26:46)**: no crash dump, no WER report, no
      Application / System event, and no exit line in the log (every exit path of the app logs,
      and the crash handler would). Consistent with the process being terminated from outside
      (`TerminateProcess` skips all of it); nothing in the game to fix.
    - **e. Windowed below 60, first-run shader stutter**: not changed tonight. Windowed: on Windows
      the Vulkan swapchain goes through the desktop compositor unless the driver presents it as a
      flip-model DXGI swapchain (NVIDIA: "Vulkan/OpenGL present method: Prefer layered on DXGI
      swapchain"); options are to tell players that, or to make borderless the default (it is
      already). Shader stutter: pipelines are kept (`work/cache` / `userdata/cache`) and are
      created at boot the next time ("Created 205 graphics pipelines from Vulkan storage"); a
      pre-made list can't ship, as it is derived from the game's shaders. Option: build pipelines
      off the render thread with a skip-draw fallback (a larger SDK change, and a 1:1 risk:
      skipped draws).

Next: Phase 4 list in PLAN.md: a whole match to the final whistle, goals and replays, the other modes,
audio check by ear, saves reloaded, 2-player.

25. **2026-11-27, the PC "30 FPS lock" found: borderless presentation, not an outside program.**
    Entries 21 and 22 blamed an outside condition. It was the screen mode: borderless (the launcher's
    default since 2026-11-24, when the lock started) goes through the desktop compositor, and with
    immediate or mailbox presentation the NVIDIA driver blocks `vkQueueSubmit` ~16 ms a frame, so the
    game's double-buffered vsync drops to 30-40. Same build, same match (`options_pause.txt`), GPU
    otherwise idle: exclusive 60 / 0.06 ms, borderless immediate 38.5 / 16.0 ms, exclusive 60 /
    0.04 ms; borderless mailbox 39.2 / 15.2 ms, borderless FIFO 60 / 0.03 ms. 0.0.1 did the same
    (35.9 FPS borderless). **Fix (SDK):** `vulkan_composited_present_fifo` (default on): on Windows,
    not under Wine, borderless and windowed present with FIFO; exclusive keeps immediate. After it:
    borderless, exclusive, windowed and borderless again all 60 (0.03-0.04 ms); full match
    (`perf_match_frames`, borderless): 30 of 30 play windows at 60, worst frame 19.2 ms, no frame over
    33 ms, no driver warning. The other non-60 windows in these runs are the boot logo video (30, the
    game's own) and the paused menu.

26. **2026-11-27, 0.0.3: smooth 60 on high-refresh displays, Updates tab, hidden pointer.** The owner
    found the game smoother with a RivaTuner 60 FPS limit. Cause: the guest vblank ran on its own
    timer, so on a 120 Hz desktop frames landed on varying refreshes (1 / 2 / 3 refreshes each).
    `present_cadence_log` (presenter: refreshes per guest frame, FIFO) on the same match: timer
    33-90% of frames up exactly 2 refreshes (depends on the start phase), `vblank_from_display`
    92-98%, display lock + `present_frame_pacing` (a new frame replaces the shown one only after its
    share of the DWM refresh period) 99.8-100%. Config: `vblank_from_display = true`. Counting
    presents to measure the refresh period was wrong (the presenter presents more often than the
    display refreshes in timer mode); DWM's period is used. Found while testing: reading settings
    through the registry in the paint path could deadlock with a setting's change callback (FPS
    counter set mid-game hung the game); the swapchain now reports its mode and the window settings
    are read directly. Updates tab (launcher and in-game): newest release of any kind, Update
    downloads the Windows zip, checks GitHub's SHA-256, unpacks with tar.exe, renames files in use
    to .old (removed at the next start) and restarts; tested by a copy posing as 0.0.1 installing
    the published 0.0.2. Menu: one row highlight (focus or hover, by the input in use), left / right
    change values, placeholder tabs removed. The pointer is hidden in game, shown in the menus.

27. **2026-12-11, first-start shaders, known issues re-checked.** A new player's empty shader cache
    built every shader and pipeline the first time a scene drew it. With `async_shader_compilation`
    (on by default) a draw with an unbuilt pipeline used a placeholder and the whole frame was held
    back (`vulkan_async_skip_incomplete_frames`), even when the build took 2-5 ms: 22 held frames in
    the first minute (wide_timed, RTX 4090, driver cache off with `__GL_SHADER_DISK_CACHE=0`), 20 on
    the 2-CU iGPU, plus 53/66/51 ms frames at team select, match start and the first help card
    (33 ms with a warm cache). Built on the spot instead (`async_shader_compilation = false`): 0 held,
    no extra late frames. Then `src/fifastreet3_shader_prep.cpp` fills the cache before the first
    frame (OnPreLaunchModule): `tools/make_shader_prep.py` matches the test caches' shaders to the
    game's `data/shaders/shaders.big` and `data/lynx/lynxshaders.big` (RefPack entries, .vso/.pso);
    pixel shaders are byte-identical, vertex shaders differ only in vertex fetch words the game sets
    from each model's layout, so the .inc ships those words, the hashes and the pipeline descriptions
    (no microcode). At start the game rebuilds 119 of 124 shaders from the player's files (XXH3
    checked) and 175 of 207 pipelines (fbo; fsi 81 of 96): 13 ms + 145 ms building. First session:
    0 held frames, frame times as a warm run. The other 5 shaders are made by the game while it runs
    (not in any file); their ~19 pipelines build on the spot. Regenerate the .inc after big test
    sessions: `python tools/make_shader_prep.py game work`.
    2560 x 1080 from the 1080p mode: the game carves its two displayed frames from a GPU area it
    budgets for 1080p; the second gets no memory (VdSwap front buffer 0, garbage packets, crash).
    Growing its physical pool (0xE3028C8 bytes) by 16-64 MB did not help: the area is fixed inside it.
    The 1920 x 1080-pixel cap stays; 720p x render scale 2 gives 3408 x 1440 at 21:9.
    (Entry 32: full-size 1080p by drawing 540 or 720 lines at a higher scale.)
    Soak bursts (PARITY Stability) were outside the game: a driver stall in vkQueueSubmit and a
    swapchain made outdated by Windows. 32:9: the stadium model's edge shows in ~1 frame in 24 when
    the camera is near a corner (the console never showed that far); fixed in entry 32.

28. **2026-12-11, resolution list, controllers, Controls tab (Odyssey's methods).** The menu's
    "game resolution" + "render scale" pair read as "capped at 1080p"; it is one Resolution list
    now (720p / 1080p mode x 1-4, sized for the aspect ratio as the aspect hook computes it, 21:9 =
    64:27, duplicates merged, the size in use kept). At 1080p x 2 (4K) the HUD is drawn at 4K
    (rumble_4k_a hud_1: sharp bar outlines and text), so no separate HUD layer is needed.
    Windows read pads through XInput (SDK default): DualSense / DS4 / Switch Pro only via Steam
    Input or DS4Windows. `input_backend = "sdl"` now, as Linux. The game calls XamInputSetState
    only when the value changes (a hit: 0xFFFF decaying x0.885 per frame to 0, both motors equal,
    ~0.4 s); the SDK pulsed each value 100 ms, so a held value died: it is renewed from
    GetDeviceState now (stops when the game stops polling). New SDK settings (Controls tab):
    hid_rumble_strength, hid_trigger_effect (DualSense effect report: 0x01 resistance, 0x06
    vibration with the rumble; Xbox One impulse triggers at half), hid_light_bar, hid_nintendo_
    button_labels (swap A/B X/Y when the bottom button's label is B; the menu follows), hid_stick_
    deadzone, hid_test_rumble (command; Test button), hid_dualsense_hd_haptics (RenHDrum 0.7.2
    bridge from Super Odyssey PC Recomp, MIT, optional renhdrum.dll; SDL is static here, so
    `RH_SDL_STATIC` hands it SDL's functions by name). The menu's confirm glyph follows the pad
    (cross on PlayStation, B / A on Nintendo by setting).
    Test method (as Odyssey's in-process virtual pads): `--hid_virtual_pad=xbox360 | xboxone |
    dualsense | dualshock4 | switchpro` attaches an SDL virtual gamepad of that kind; the input
    script's user 0 presses it on its own 4 ms clock (so scripts go on while the options menu holds
    the game), and it logs `[vpad]` rumble / trigger rumble / light bar / effect bytes. Scripts:
    tests/input/vpad_menu, vpad_controls (Controls tab + match), vpad_rumble_test (100% / 50% /
    triggers / off), vpad_ab (Switch Pro by position vs by label: team select vs main menu),
    vpad_haptics (`--hid_haptics_test_virtual=true`: bridge loads, no DLL -> standard rumble),
    vpad_resolution. `--hid_log_rumble=true` logs the game's own requests (`[rumble]`). Not
    testable here: real pads (no controller on this PC), HD haptics with the DLL (download needs
    the owner's OK).

29. **2026-12-11, button pictures (PlayStation / Nintendo).** The game's prompts are 52 small ARGB
    images in `data/fe/icons.big` (an entry of fe.big: RefPack > BIGF > "\x07WxH" + DDS; grey 102 /
    light 230, a plain and a lit version each), the gamebreaker prompt in overlay_1.big (DXT5; EA's
    PlayStation R1 sits next to the RB) and the team select pad in stdController.big (EA's
    PlayStation pad next to the Xbox one). `src/fifastreet3_button_art.cpp` unpacks them from the
    player's data, clears the letters, draws symbols as strokes (no game art in the repo) and packs
    them again; `fifastreet3_button_pictures.cpp` hands the result to the game while it reads the
    file (SDK: `Entry::SetReadFilter`, folder or disc image, nothing written to disk). Cvar
    `button_pictures` = auto (first controller) / xbox / playstation / nintendo; the Nintendo
    letters follow hid_nintendo_button_labels.
    Trap: the repacked entry must fill its old size to the byte. The game's unpacker stops at the
    end of the output; bytes left behind it crash the menus (call to 0, lr 0x82339A24). The packer
    is better than EA's (icons 107.6 of 112.3 KB) and wastes the rest by writing matches as longer
    commands.
    EA's menu scripts also have a platform switch (gPlatform XENON / PS3, gAdvanceIsCross): not
    used, it changes more than pictures. The online-only menus (stdHelpPopup, A, B, LBRB...) keep
    their art: the servers are gone.
    Tests: tests/button_art_test.cpp (round trip, exact size), tests/input/button_tour.txt with
    each `--hid_virtual_pad` (folder and disc image), vpad_buttons (the menu row). Not seen in
    play yet: the gamebreaker prompt (it never showed in a 6.7 min match with the meter full).
30. **2026-12-11, PC SETTINGS in the game's own menus (native screen).** The owner asked for the
    settings in the game as a native port has them, with the game's own look and animations; the
    in-game ImGui overlay (F1 / Esc / Start + Back, `options_menu_open`, `pause_in_options_menu`)
    is gone, the pre-game launcher stays. The menus are EA Apt movies in fe.big: movie data
    (timeline, SWF-numbered bytecode, arrays) + a constant file (8-byte {type, value} table;
    1 string, 3 undefined, 4 register, 5 bool, 6 float, 7 int, 8 pool string).
    `src/fifastreet3_menu_script.cpp` reads a script into a list, drops the debug traces (room for
    new code), inserts code and writes it back; the exact-fit repack and read filter are the
    button pictures' (NOTES 29, `fifastreet3_menu_data.cpp`). Four movies: MainMenu, 67_pauseMenu,
    30_gameSettings (from the main menu) and 69_gameSettings (in game).
    - **Entries.** Main menu: a last row `{PC_SETTINGS, ltxt(PC_SETTINGS_HELP), ltxt,
      PC_SETTINGS_MODE}` whose screen is the GAME SETTINGS one. Pause menu: btn6 = PC SETTINGS,
      QUIT becomes btn7 at its old place, the other rows move up 30 px; btn6 calls a new root
      function `openPcSettings` (ltxt(PC_SETTINGS_MODE), the select sound, then
      `gSM.changeMainScreen(SCREEN.PLAYNOW.GAME_SETTINGS, true)`). The screen change must be the
      last thing a button's function does: a wrapper that called the game's own handler after
      it read freed data ("bad(" at guest 0x62616428).
    - **The screen.** GAME SETTINGS is data-driven (SETTING_ENUMS / LABELS / HELPTEXT /
      TOGGLE_STRINGS / TOGGLE_VALUES / PAGETOGGLE_LABELS). New root code: PC_MODE =
      ltxt("PCS_OPEN") != "" (non-empty only after PC_SETTINGS_MODE was looked up); in PC mode
      the title key, page names (PCS_PAGES), page starts (PCS_PAGE_START), labels and help
      (PCS_LABELS / PCS_HELPS, "|"-joined) and each row's choices (PCS_CHOICES<i>) come from the
      port, enums are 1000 + i. changePage takes its range from PAGE_START (the console's has two
      pages hard-wired), in game sets CONTROLS_SPACING 64 (six rows fit the shorter panel;
      m_bInGameVersion is only known once the screen starts), Y = restore defaults (help bar
      item, ticker asks first, second press within 4 s restores), onScreenExit saves
      (ltxt(PCS_CLOSE)). Values: the game's GetSetting / SetSetting natives (impls sub_821CB2A0 /
      sub_821CB308) are hooked, ids >= 1000 go to `fifastreet3_pc_settings.cpp`, which talks to
      the SDK's SettingsModel (the launcher's rows and Choose()) on the UI thread. ltxt is
      FS3_Localization.LocalizeString (sub_821C8900), hooked for the PC_SETTINGS* / PCS_* keys.
    - **Constant ids must stay 0..N-1 in walk order.** On load the game (sub_8232E198) turns each
      Push / ConstantPool id list into value pointers; on unload it writes the ids back with a
      running counter in the same walk (root frames, then sprite characters). Every original
      movie has exactly one table entry per slot in that order. A patch that shares or reorders
      ids works the first time and reads the wrong constants after the menu is loaded again: the
      pause menu's GAME SETTINGS crashed (call to 0x0) leaving it after a page change. Fix:
      `Movie::Renumber()` walks all code after patching and writes a fresh table in walk order.
    - **EXIT GAME** (after 0.1.0, asked for by the owner): main menu row arrData[8] `{EXIT_GAME,
      ltxt(EXIT_GAME_HELP), callback exitGameAsk}` (no screenID: doNext only calls the callback,
      as the ladder row does); pause menu btn8 one line below QUIT (placement depth 43, the
      button loop counts 9). exitGameAsk shows the game's popup as QUIT does
      (`_global.gStdPopup.showByObj({message, nButtons 2, defaultBtn 1 = NO, btnLabel0 "Yes",
      btnLabel1 "No", callbackFunction0 exitGameYes})`; the popup runs the message through ltxt,
      B doesn't close it, as with QUIT); exitGameYes looks up EXIT_GAME_NOW and the port closes the
      window (RequestClose, the normal shutdown). Trap: functions emitted at the script's end must
      be one Emit, else the first one's end label (= the End op) takes in the later ones. A script
      that grows moves whole into the GrowEntry(0) room: the pause menu needs 16384.
      Tests: exit_game.txt, exit_game_pause.txt (the run ends by itself, log "EXIT GAME: closing").
    - Pretend pad: SDL's virtual trigger axis is -32768..32767; the SDK sent 0..32767, so a
      trigger at rest read half pressed and LT / RT never fired (`virtual_pad.cpp` fixed).
    - Sizes (packed, must equal the original): 30_gameSettings 28532 of 28615 (tight),
      69_gameSettings 194092 of 208585, pause 202800 of 216084, main 29788 of 31532.
    - Tests: tests/input/pc_settings.txt (main menu entry, a value, every page, Y twice, B, open
      again, then the pause entry in a match, a page, back, the match goes on; --hid_virtual_pad),
      vpad_controls / vpad_buttons / vpad_haptics (CONTROLLER / AUDIO pages with a pretend
      DualSense; the light bar follows at once), button_art_test (all four movies patch and fit).
      The pause menu's GAME SETTINGS opened, paged and left 4 times without a crash after
      Renumber (it crashed nearly every time before). `pc_settings_entry = false` gives the
      console's menus. The game's own GAME SETTINGS keeps its music / effects / speech levels.
31. **2026-12-12, smooth motion at any frame rate (issue 10: "capped at 60 it shows 47 and feels
    like 30").** Four separate causes, each measured with `fs3_debug_motion_trace=<file>` (R lines:
    the render clock, once per drawn frame; S: swaps; T: main ticks).
    - **How the game keeps time.** One thread simulates in fixed steps of 59.94/s (0x82663038),
      another draws between two of them. The render clock sub_8229BDF0 (object in r3: +8 position
      as u32 step + float part, +0 the position expected next frame, which tells the simulation
      when to step, +16 measured seconds) moves once per drawn frame.
    - **1. Late frames waited a whole vblank.** D3D's swap interrupt (sub_8250A518, r3 = page |
      interval << 8 | "present immediate threshold" %) has a setting for how late a frame may
      still be flipped at once; the game leaves it at 0. A frame 0.1 ms late doubled its time:
      144 came out as 14 / 7 / 7 ms. `fs3_present_late_frames` passes 100.
    - **2. Motion followed CPU jitter.** The clock added the CPU time between two calls (the
      stopwatch read at 0x8229BE24 through sub_8247F238), which varies by ms while frames are
      shown evenly. `fs3_even_motion` (FrameClock): one exact period per frame while the average
      is within 4% of it, else a 24-frame average; the difference is worked off at 5% a frame
      (3% of a step at most), at once after a hitch of 1.5 steps. No time is lost or gained: game
      speed 100.2% before and after (the guest timebase is 50 MHz, the console's 49.875).
      `smooth_frame_pacing` (Frame pacing) switches 1 and 2 together.
    - **3. Windows: short sleeps of 16 ms.** The 0.5 ms timer request made at start gets cancelled
      by something in the process (SDL's timer hint is the suspect, not proven). On the AMD iGPU
      a 1 ms sleep then took 16 ms and every wait in the game became a multiple of that; on the
      RTX 4090 it stayed at 2 ms. SDK `keep_timer_resolution`: the vblank thread renews it every
      second and logs "[timer] a 1 ms sleep takes up to X ms".
    - **4. 60 FPS doesn't divide 144 Hz.** Frames alternate 2 and 3 refreshes whatever the game
      does. The frame rate list now has the display's whole fractions (72 at 144 Hz) and Match
      display (`frame_rate_match_display`, resolved at start). `present_variable_refresh`
      (Display type) is for G-Sync / FreeSync: borderless re-presented the picture every refresh
      for the UI, which pins a VRR display at its top rate; now each guest frame is presented once.
      Not seen on a VRR screen, only counted: 600 of 600 frames presented once at 60 and 100.
    - **Shaders were not the cause.** All 175 pipelines build in 0.15 s from nothing on the PC
      (10 ms from the new `cache/shaders/4541083B.<fbo|fsi>.vkpc`, the driver's compiled pipelines,
      `vulkan_pipeline_cache_file`). Asked for anyway: `--build_shaders=true` (no window, builds,
      exit code 0), which the launcher's Build now runs as a second process (stdio must be set to
      null: a program started from the desktop has no handles to inherit and SDL_CreateProcess
      fails). Background building (`async_shader_compilation`) used to wait for the queue at
      each submission's end; `vulkan_async_in_background` doesn't, and leaves the draw out until
      its pipeline is ready. Cold test (fs3_prepare_shaders=false, no caches): both modes held 60.
    - **Results** (perf_match.txt, ~60 s of play; motion = how much the game's movement per frame
      changes from one frame to the next):
      | run | before | after |
      |---|---|---|
      | iGPU 640x360, 60 | 35.3 FPS, worst 62 ms, motion 53% | 58.6 FPS, worst 22 ms, 0.7% |
      | iGPU 720p, 60 (GPU-bound) | 32.1 FPS, motion 53% | 32.0 FPS, 1.7% |
      | RTX 4090, 60 | 60.0 FPS, motion 7.2% | 60.0 FPS, 0.8% |
      | RTX 4090, 120 | 99.6 FPS | 120.0 FPS, 1.3% |
      | RTX 4090, 144 | 109 FPS, motion 44% | 137-142 FPS, 0.9-2.4% |
      | RTX 4090, 72 on 144 Hz | not offered | 71.9 FPS, 1.1%, 597 of 600 frames on 2 refreshes |
    - 21:9 (short match): 60 FPS with motion 1.8%; 144 asked, 123 FPS, 1.4%.
    - At 144 in busy scenes the GPU command thread has no idle time left (130-143 FPS): that is
      load, not pacing. Measure with tests/input/perf_match.txt; one run in six read 121 for no
      reason found, so repeat before believing a drop.

32. **2026-12-12, three known issues fixed: even 60 on 144 / 165 Hz, full-size wide 1080p, the stadium
    edge at 32:9.**
    - **Automatic frame rate** (SDK cvar `frame_rate_even`, on in the runtime toml; the new default in
      the Frame rate lists): with 60 asked on a display that isn't a multiple of 60 Hz, the rate is
      the display's lowest whole fraction above 60 (72 on 144 Hz, 82.5 on 165, 75 on 75, 70 on 280).
      Not with Variable refresh (60 is even there) nor under gamescope. A saved 60 from 0.1.2 and
      earlier becomes Automatic (no `frame_rate_even` key); any other saved rate stays.
      144 Hz: 597-599 of 600 frames on 2 refreshes (60 before: 361 on 2, 239 on 3); game speed 100.2%.
    - **Tried and dropped: switching the display to 120 Hz.** On a G-Sync compatible 144 Hz display
      Windows 11 only pretends: EnumDisplaySettings and DWM say 120, the vblank events stay at 144/s
      (QueryDisplayConfig with QDC_VIRTUAL_REFRESH_RATE_AWARE says 144 too).
    - **Wide 1080p** (`fs3::PlanRenderSize`): shapes whose 1080-line picture has more pixels than
      1920 x 1080 are drawn at 540 or 720 lines with the GPU scale raised to match
      (`draw_resolution_scale_override`): 21:9 1080p = 1280 x 540 x 2 = 2560 x 1080, 2160 lines =
      720 x 3. The old cap stays in the aspect hook as a safety net.
    - **Stadium edge** (`fs3_fill_empty_sky`): the arenas' skies have no lower half and (but for Oil
      Rig) no side behind the camera, and the scene target is cleared to black (sub_821F16A8). At
      32:9 play shows that black only at Samba's right end (bearing 48-60 degrees); goal replays in
      five more arenas. In shapes wider than 16:9 the clear colour is the arena's sky colour near the
      horizon (arena name at 0x8269D538). 16:9 is untouched. Only while an arena was drawn in the
      last frame (3D view set and 60+ constant uploads), so menus and the black moments around a goal
      replay stay black; at a cut, one frame can show the sky colour instead of black.
    - The frame's view: sub_82277268 (r3 +0x3B0 position, +0x3C0 direction, +0x3E0 field of view /
      near / far). **Place the camera** with `set fs3_debug_view x,y,z,yaw,pitch` in a script: the way
      to check corners without playing there (play: x -15.6..14, y 6, z 15..24, yaw +-25, pitch -15).
      `fs3_debug_motion_trace` writes the view (V) and target clears (K).

33. **2026-12-21, language, quality options, weak GPUs.**
    - **Language.** The game asks the console (`ExGetXConfigSetting(3, 9)` = `user_language`), which
      was always 1 = English: nothing set it. New game cvar `language` (auto, en, fr, de, es, it);
      `fs3::ResolveLanguage` turns it into `user_language` before the runtime starts (auto = the
      Windows display language, or LC_ALL / LC_MESSAGES / LANG). A `user_language` set by hand wins
      while `language` is auto. No Italian announcer on the disc.
    - **PC SETTINGS in five languages** (`fifastreet3_translate.cpp`: English text -> four others,
      "{}" for a changing part). The menu font has the capitals with accents these languages need
      except A E I U with circumflex and E I with diaeresis (shown as "?"), so those are written
      plain, as the game does (TETE-A-TETE).
    - **Game options in the SDK's settings model** (`SettingsModel::GameOption`): rows bound to the
      game's cvars, and presets (no cvar, `sets` other options, "Custom" when nothing matches).
      `fs3::GameOptions()` lists them. In the game the pages are GENERAL, DISPLAY, GRAPHICS, EFFECTS,
      PERFORMANCE, AUDIO, CONTROLLER (6 rows fit). The screen reads its values only when a page
      opens and 30_gameSettings has 83 bytes left for code, so the quality preset must not share a
      page with the rows it sets: it is on GENERAL.
    - **`scene_msaa`** (4 = original, 2, 0; next start): the console draws the scene in four parts
      with 4x MSAA; the game itself supports none and 2x (0x8269E7B8), and then draws it once / twice.
    - **`fs3_plain_clears`** (on): the game's Direct3D clears through a 4x MSAA view of the same
      EDRAM (0x82625D04) or clears color through a depth view (0x825082E8, mid-function hook: rerun
      codegen). Each cost copies of whole targets here: about 44 a frame, now 6. Same pixels (0
      different outside the pause menu's hint line).
    - **Effects** (live): `player_shadows` 2 / 1 (only under the feet) / 0, `effect_bloom`,
      `effect_depth_of_field`, `effect_vignette`: values in the post-effect object right before the
      final pass (sub_82251A00, sub_822523C8). Vignette: start / end distances, both moved far out
      (0 as start makes it darker, not off).
    - **Ryzen 2-core iGPU, 1280 x 720 window, alternating runs:** 0.1.3's rendering 34.0 / 32.4 FPS in a
      match, Original 41.9, Fast 68.1, Fastest 80.5. The same settings gave up to 30% different
      numbers at other times of the day: compare only runs taken in turn.
    - **Trap: a pretend pad did nothing on the title screen** when another program had the focus: SDL
      drops controller input without a focused window. The pretend pad now allows background input;
      real pads are unchanged.
    - Both releases need a CPU with AVX2 (`-march=x86-64-v3`; the Linux preset says v2, the release
      build tree overrides it with v3). Not changed: v2 has no fused multiply-add instruction (5,943
      vector ones in the game's code), so speed and results have to be checked first.
    - Built on Linux (WSL), not run there; not measured on the Steam Deck.
    - Tests: `tests/input/pc_settings_pages.txt` (every page, the preset and Custom; any language,
      needs --hid_virtual_pad), `effects_ab.txt` (paused match: clears and effects toggled).
34. **2026-12-21, a PC game from the first start: setup window, display resolution, wide art, upscalers.**
    - **Setup** (`fifastreet3_install.cpp`, SDK `native_setup`): the first start asks for the disc image
      and a folder, copies game and port, builds the shaders, makes shortcuts; then no window before the
      game. Icon from the player's TITLEIMAGE.PNG, window title "FIFA Street 3". Proof:
      `tools/setup_proof.ps1` (shortcuts go to a work folder).
    - **First start at the display's size** (`fifastreet3_display.cpp`): 720p or 1080p mode x render scale,
      the smallest that covers the display; aspect ratio now Auto by default. A resolution the player
      picked is never touched.
    - **Every screen fills 21:9, 32:9 and 16:10** with the game's own art: the menus' background movie
      shows more of its strips (PatchBackground), title and movies are enlarged, replay haze and goal
      screens cover the screen, the HUD sits at the edges.
    - **DLSS, FSR 3 / 4, XeSS** (SDK `command_processor_upscaler.cpp`, `upscaler_sdk.cpp`). The game has
      no motion vectors, so they are made: depth + the cameras of two frames (camera matrix in vertex
      constants c0-c3), and the players and the ball drawn once more with their vertices of now and a
      frame ago. The players are skinned by the GPU into two alternating buffers, so the old ones are
      still there; the ball's matrix is in c4-c7. Camera-only vectors smeared fast players.
      The scene is drawn into the top left part of its own render targets and the result written back
      over them, so bloom, final pass and HUD run at full size unchanged.
    - **Trap: pictures bigger than the EDRAM are drawn in parts** (sub_82248F18: 1920 x 1080 and
      2560 x 720 in a left and a right half, each resolved before the next is drawn). The upscalers
      silently never ran there, and the pictures looked fine, as nothing had changed: look for the
      log line "Upscaler: ... part(s)". Now the parts are collected in the input image, their resolves
      held back (register snapshot), then the whole is upscaled and each part put back and resolved.
      Paused picture against no upscaler: 0.3-0.7 of 255 on average, no step at the seam. Tested with
      DLSS, FSR 3 and XeSS at 1080p, 21:9 (up to 5112 x 2160) and 32:9, goals and replays included.
    - Needs MSAA off (more than one sample per pixel can't be upscaled): off at start while an upscaler is set;
      switching one on in a game started with MSAA works from the next start (the help says so).
    - What this PC can't use is greyed out with the reason (`GameOption::Value::unavailable`). In the
      game's menu the colour is set in its text maker (sub_82524328, params +0x24 colour, +0x44 text).
    - **Cost, RTX 4090 at 4K, paused match, GPU time of a frame:** no anti-aliasing 6.3 ms, 4x MSAA 7.2,
      FSR 3 quality 7.2, DLSS / XeSS quality 7.8. The scene itself is only 1.3 ms there, so upscaling
      gains nothing on such a card; it buys smooth edges for about the price of MSAA. A gain on weak
      cards is expected, not measured (no test on the PC's small iGPU: the owner's rule).
    - **Trap: `vkCmdCopyBufferToImage` is slow on NVIDIA** (over 1 ms for a 4K depth image). Writing the
      result back with a full-screen draw halved the upscalers' cost (2.5 -> 1.2 ms). The game's own
      copies of render targets at 3x scale take the same path: 2.9 of the 6.3 ms.
      `vulkan_storage_image_texture_loads=true` made the frame 8% shorter (7.4 -> 6.8 ms); not switched
      on: other makers' cards not measured.
    - Not tested: FSR 4 (no supported AMD card here), Vulkan validation layer (not installed), Linux has
      no upscalers (the makers' files are for Windows).

35. **2026-12-21, mouse and keyboard, sharper menu art, FXAA gone.**
    - **Pointer.** `fifastreet3_mouse.cpp` draws it (a red brush arrow, no game art) as a hardware cursor
      of 1/18 of the picture's height, sees the window's mouse events and adds presses to user 0's pad
      (SDK `InputSystem::SetGuestPadHook`). Any controller input hides it; in a match it goes after 1.5 s.
    - **What is under it** only the menus know, so a script does it: `fifastreet3_mouse_script.h`,
      ActionScript-like, compiled at start (`fifastreet3_menu_compiler.cpp`) and added to the end of the
      first frame of `data/fe/main.big`, which stays loaded all the time. It reads the screen's own lists
      (`_global.gMainScreen`, `gFM`, `gStdPopup`, `gTicker`) and moves them with the game's own Up / Down /
      Left / Right events. It talks to the port through `ltxt('@..')` (see the top of that file).
    - `_global.gSM.m_file` is `blank.swf` on the title screen AND in a match; the script tells them apart by
      whether `loading.swf` came since the main menu. `gBackground._visible` is true in both.
    - The game's extension objects (`FS3_Audio`) can't be overridden from a script; the extra sounds of a
      move by several steps are dropped natively (`sub_821D0138`).
    - **Keyboard** on by default (`mnk_mode`, keys in the runtime toml). In the menus Esc = B, arrow keys =
      D-pad, Enter = START on the title; what Esc does is settled when it goes down, or the Esc that pauses
      a match would leave the pause menu at once. icons.big is read once per run, so the pictures (keys or
      buttons) are chosen at start: keys if no controller is connected then.
    - RefPack padding: simple pictures pack 87 KB too small; the entry must keep its size, so matches are
      written out in full until it fits (`RefPackCompress`, `unpacked`).
    - **Sharper menus:** the two UI pixel shaders magnify their textures along edges instead of bilinear
      (`texture_sharp_magnification_ps`, FSR 1's method, in the shader translator). Only art that is enlarged changes. GPU
      cost on an RTX 4090 (`vulkan_gpu_timestamp_trace_frames`): line-ups at 1440p 0.24 -> 1.07 ms, at 720p
      0.19 -> 0.27 ms; in a match nothing measurable. Not measured on the Steam Deck. Off:
      `texture_sharp_magnification_ps = "none"`.
    - **FXAA removed:** it ran on the finished picture, so it blurred menus and HUD too. A saved
      `swap_post_effect` no longer has a setting.
    - Tests: `set fs3_debug_mouse x,y` (menu units), `@x,y` (window pixels), `click`, `right`, `up`, `down`;
      `set mnk_debug_keys W,Shift` holds keys without the window's focus, `none` releases them.
      button_art_test needs `fifastreet3_menu_compiler.cpp` and a stub for `WideSide()`.

## Test loop

- `tools/iterate.ps1 [-RunSeconds N] [-SkipCodegen] [-SkipBuild]`: codegen, build, copy DLLs + config,
  junction `game`, run, print the log tail.
- **Scripted runs**: `& .\tools\run_script.ps1 -Script tests\input\<x>.txt -At 10,20,30 [-Name n]
  [-Save work\saves\<folder>]`. Launches with `--input_script`, captures the window at those seconds
  (`work/snaps/<n>_<t>s.png`), waits for the script's `quit`, copies the log to `work/runs/<n>.log`.
  Each run gets a fresh user-data folder `work/userdata/<n>` (or a copy of `-Save`), so runs repeat and
  your Documents\fifastreet3 save is not touched; shader cache shared in `work/cache`.
  `python tools/sheet.py <n>` makes a contact sheet of a run's screenshots.
- Scripts: `tests/input/press_start.txt`, `to_main_menu.txt`, `play_now.txt`. Starting saves:
  `work/saves/fresh_profile` (profile created, autosave on).
- **Timing is wall-clock ms.** About 1 run in 5 of the fresh-profile route ended back on PRESS START:
  the legal screen lasts to ~16 s and PRESS START appears at ~19 s, so the old first Start (13 s) always
  lands on the legal screen and everything depends on later presses. **Prefer `-Save
  work\saves\fresh_profile` and one Start at 20 s** (title -> main menu, no profile dialogs; see
  `gamebreaker_try.txt`). Leave ~5-6 s between menu presses.
- **Frames: use `snap <name>` in scripts** (SDK `3c5ccf5`): saves the game's own output to
  `work/snaps/<run>/<name>.png`. Screen copies (`-At`) break whenever another window covers the game.
  `python tools/snapsheet.py <run> [<run>...]` makes a sheet.
- Help cards pause the match until A; to turn them off: B, UP (to DISABLE), A.
- Screenshots of an already running game: `& .\tools\snap.ps1 -NoLaunch -At 5,20`.
- **Presented frames** (after the upscaling filter, with menus and overlays): add
  `-GameArgs @('--present_capture_interval_ms=2000')`; `present_<ms>.bmp` land in the run's snap
  folder. Works when screen copies fail (locked screen: "CopyFromScreen ... handle is invalid").
- Pretend controller: `-GameArgs @('--hid_virtual_pad=dualsense')` (or xbox360, xboxone,
  dualshock4, switchpro): scripts press it like a real pad (menus too), `[vpad]` lines show what it
  is sent. Commands work with `set` (e.g. `set hid_test_rumble 1`).
- PC SETTINGS in scripts: from the main menu `press UP` (its last row) and `press A`; pages with
  `trigger R 1.0 150` / `trigger L 1.0 150` (needs --hid_virtual_pad); `press B` saves and leaves.

## Tried and wrong

- Naming a tool script `dis.py`: it shadows Python's `dis` module and breaks capstone's import. It's
  `tools/ppcdis.py`.
- Capturing the game window with `PrintWindow` or `SetForegroundWindow`: both block (they wait on the
  game's window thread). Use an async `SetWindowPos` + screen copy, DPI-aware.
- `snap.ps1` launching the game itself with `Start-Process -PassThru` and polling it: the script stalls
  before its first capture. Launching separately and capturing with `-NoLaunch` works.
- `TaskStop` on a task that launched the game also kills the game.
- Passing `--input_script=<path>` through `Start-Process -ArgumentList` without quotes: the path splits at
  the space in "Fifa Street 3".
