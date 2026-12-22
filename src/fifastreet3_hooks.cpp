// fifastreet3 - game-specific hooks on recompiled functions.
//
// Rule for this file (Stage A, 1:1): a hook may change how the host spends time, never what the game
// computes. Each hook says what it replaces, why, and how it was measured.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <numbers>
#include <string>
#include <thread>
#include <set>
#include <tuple>
#include <vector>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cctype>
#include <algorithm>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/graphics/video_mode_util.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/thread.h>
#include <rex/ui/vulkan/upscaler_sdk.h>
#include <rex/ui/window.h>

// Generated declarations and the REX_LOAD/STORE and indirect-call macros used by hooks that
// reproduce recompiled code.
#include "generated/default/fifastreet3_init.h"

#include "fifastreet3_display.h"
#include "fifastreet3_menu_script.h"
#include "fifastreet3_mouse.h"
#include "fifastreet3_options.h"
#include "fifastreet3_pc_settings.h"

#if defined(_WIN32)
#include <windows.h>
#endif

#if defined(__linux__)
#include <sys/prctl.h>
#include <cstdlib>
namespace {
// Profiling aid for the native Linux build: with FS3_ALLOW_PTRACE=1 the process lets any process of
// the same user attach (SteamOS has kernel.yama.ptrace_scope = 1, which otherwise allows only an
// ancestor), so eu-stack / gdb can sample a running game. Off unless the variable is set.
struct AllowPtraceIfRequested {
  AllowPtraceIfRequested() {
    const char* value = std::getenv("FS3_ALLOW_PTRACE");
    if (value && value[0] == '1') {
      prctl(PR_SET_PTRACER, PR_SET_PTRACER_ANY, 0, 0, 0);
    }
  }
} allow_ptrace_if_requested;
}  // namespace
#endif

REXCVAR_DECLARE(double, video_mode_refresh_rate);

REXCVAR_DEFINE_INT32(fs3_worker_idle_spin_us, 50, "FIFA Street 3",
                     "Job worker threads: keep polling an empty job list this long before sleeping");
REXCVAR_DEFINE_INT32(fs3_worker_idle_sleep_us, 100, "FIFA Street 3",
                     "Job worker threads: sleep between polls of an empty job list after the spin "
                     "(0 = always spin, the unhooked behaviour)");
REXCVAR_DEFINE_INT32(fs3_yield_spin_us, 100, "FIFA Street 3",
                     "Game spin-wait helper (SwitchToThread path): yield this long before sleeping");
REXCVAR_DEFINE_INT32(fs3_yield_sleep_us, 100, "FIFA Street 3",
                     "Game spin-wait helper: sleep before each further yield once a wait lasted "
                     "fs3_yield_spin_us (0 = always just yield, the unhooked behaviour)");
REXCVAR_DEFINE_BOOL(fs3_log_yield_sites, false, "FIFA Street 3",
                    "Every 2 s, log how often each call site used the game's spin-wait helper");
REXCVAR_DEFINE_INT32(fs3_fence_wait_spin_us, 200, "FIFA Street 3",
                     "D3D fence wait: spin this long before sleeping between fence checks");
REXCVAR_DEFINE_INT32(fs3_fence_wait_sleep_us, 250, "FIFA Street 3",
                     "D3D fence wait: sleep between fence checks after the spin (0 = always spin, "
                     "the unhooked behaviour)");

namespace {

// Sub-millisecond sleep. Win32 Sleep() has 1 ms granularity (and the SDK's Sleep turns < 1 ms into
// Sleep(0), a yield that keeps the core busy); NtDelayExecution takes 100 ns units and Wine/Proton
// honours fine values.
void SleepMicroseconds(int64_t us) {
#if defined(_WIN32)
  using NtDelayExecutionFn = LONG(NTAPI*)(BOOLEAN, PLARGE_INTEGER);
  static const auto nt_delay = reinterpret_cast<NtDelayExecutionFn>(
      GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtDelayExecution"));
  if (nt_delay) {
    LARGE_INTEGER interval;
    interval.QuadPart = -us * 10;  // relative, 100 ns units
    nt_delay(FALSE, &interval);
    return;
  }
#endif
  rex::thread::Sleep(std::chrono::microseconds(us));
}

}  // namespace

// Each hooked function is a weak alias in the generated code; the originals stay callable as
// __imp__<name> (declared by the generated headers included above).

// sub_82505678: one step of the D3D runtime's BlockOnFence loop (called from sub_824FEBC0 until the
// GPU-written fence at [device+0x2A90] passes the target). It burns time with 4 x 8 `or r31,r31,r31`
// (db8cyc) hints - on Xenon those hand the core to the other hardware thread - then re-reads the fence
// and runs a 5000-tick hang check. Recompiled, the hints do nothing and the wait spins a host core at
// 100% (PC sampling: 89% of a thread in this function and its callees; Steam Deck: the "STREET" guest
// thread at 92% while the 15 W budget held the GPU at ~1040 MHz).
//
// The hook keeps the step exactly as the game wrote it (the original runs every time, so the fence
// compare, hang check and return value are untouched) and only adds a host sleep between steps once a
// wait has lasted fs3_fence_wait_spin_us: short waits keep their latency, long ones stop burning power.
REX_HOOK_RAW(sub_82505678) {
  thread_local std::chrono::steady_clock::time_point wait_start;
  thread_local std::chrono::steady_clock::time_point last_step;
  const auto now = std::chrono::steady_clock::now();
  // A gap of more than 2 ms since the previous step means this is a new wait.
  if (now - last_step > std::chrono::milliseconds(2)) {
    wait_start = now;
  }
  last_step = now;
  const int32_t sleep_us = REXCVAR_GET(fs3_fence_wait_sleep_us);
  if (sleep_us > 0 &&
      now - wait_start > std::chrono::microseconds(REXCVAR_GET(fs3_fence_wait_spin_us))) {
    SleepMicroseconds(sleep_us);
    last_step = std::chrono::steady_clock::now();
  }
  __imp__sub_82505678(ctx, base);
}

// sub_824765D0: the game's "pause briefly" helper, used by its spin-waits (dozens of call sites that
// loop on a flag): with a zero delay value it tail-calls SwitchToThread (sub_8251CDE0 ->
// NtYieldExecution), otherwise SleepEx(delay, TRUE). The main game thread spends its idle time in such
// a loop: ~500,000 yields a second, paused or playing (debug_log_guest_yields). On Xenon a yield hands
// the hardware thread over; on the host it is a sched_yield that returns at once with a free core, so
// the loop burns a core at full speed - on the Steam Deck, power the GPU lacks under the 15 W cap.
//
// The original still runs on every call (same yield, same return value); a long run of zero-delay
// calls on one thread (a gap under 2 ms counts as the same wait) just gets a host sleep before each
// further yield once it has lasted fs3_yield_spin_us.
REX_HOOK_RAW(sub_824765D0) {
  if (REX_LOAD_U32(ctx.r3.u32) == 0) {
    thread_local std::chrono::steady_clock::time_point wait_start;
    thread_local std::chrono::steady_clock::time_point last_call;
    const auto now = std::chrono::steady_clock::now();
    if (now - last_call > std::chrono::milliseconds(2)) {
      wait_start = now;
    }
    last_call = now;
    const int32_t sleep_us = REXCVAR_GET(fs3_yield_sleep_us);
    if (sleep_us > 0 &&
        now - wait_start > std::chrono::microseconds(REXCVAR_GET(fs3_yield_spin_us))) {
      SleepMicroseconds(sleep_us);
      last_call = std::chrono::steady_clock::now();
    }
  }
  if (REXCVAR_GET(fs3_log_yield_sites)) {
    static std::mutex mutex;
    static std::map<uint32_t, uint64_t> counts;
    static auto last = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lock(mutex);
    counts[ctx.lr]++;
    const auto now = std::chrono::steady_clock::now();
    if (now - last >= std::chrono::seconds(2)) {
      std::string line;
      for (const auto& [lr, n] : counts) {
        line += fmt::format(" {:08X}:{}", lr, n);
      }
      REXLOG_INFO("[fs3 yield sites / 2 s]{}", line);
      counts.clear();
      last = now;
    }
  }
  __imp__sub_824765D0(ctx, base);
}

// sub_821A2A10: main loop of the game's job worker threads (two of them). It pops a job off a lock-free
// list with InterlockedPopEntrySList and, when the list is empty, retries at once with no pause, so each
// worker burns a host core whenever there's no work (PC sampling: ~20% of a core each, 81% of it inside
// InterlockedPopEntrySList; Steam Deck: ~25-30% each, power the GPU then lacks under the 15 W cap).
//
// This is the recompiled loop verbatim (same pop, same loads of the job's function and five arguments,
// same indirect call, same clear of the job's busy byte); the only addition is a backoff while the list
// stays empty: poll for fs3_worker_idle_spin_us, then sleep fs3_worker_idle_sleep_us between polls.
// The thread never returns, like the original.
REX_HOOK_RAW(sub_821A2A10) {
  REX_FUNC_PROLOGUE();
  uint32_t ea{};
  ctx.r12.u64 = ctx.lr;
  REX_STORE_U32(ctx.r1.u32 + -8, ctx.r12.u32);
  REX_STORE_U64(ctx.r1.u32 + -24, ctx.r30.u64);
  REX_STORE_U64(ctx.r1.u32 + -16, ctx.r31.u64);
  ea = -112 + ctx.r1.u32;
  REX_STORE_U32(ea, ctx.r1.u32);
  ctx.r1.u32 = ea;
  ctx.r30.u64 = ctx.r3.u64;
  std::chrono::steady_clock::time_point empty_since{};
  bool idle = false;
  for (;;) {
    ctx.r3.u64 = ctx.r30.u64;
    ctx.lr = 0x821A2A30;
    __imp__InterlockedPopEntrySList(ctx, base);
    ctx.r31.u64 = ctx.r3.u64;
    if (ctx.r31.u32 == 0) {
      const auto now = std::chrono::steady_clock::now();
      if (!idle) {
        idle = true;
        empty_since = now;
      }
      const int32_t sleep_us = REXCVAR_GET(fs3_worker_idle_sleep_us);
      if (sleep_us > 0 &&
          now - empty_since > std::chrono::microseconds(REXCVAR_GET(fs3_worker_idle_spin_us))) {
        SleepMicroseconds(sleep_us);
      }
      continue;
    }
    idle = false;
    std::atomic_thread_fence(std::memory_order_seq_cst);
    ctx.r7.u64 = REX_LOAD_U32(ctx.r31.u32 + 20);
    ctx.r6.u64 = REX_LOAD_U32(ctx.r31.u32 + 24);
    ctx.r5.u64 = REX_LOAD_U32(ctx.r31.u32 + 36);
    ctx.r4.u64 = REX_LOAD_U32(ctx.r31.u32 + 32);
    ctx.r3.u64 = REX_LOAD_U32(ctx.r31.u32 + 28);
    ctx.r11.u64 = REX_LOAD_U32(ctx.r31.u32 + 40);
    ctx.ctr.u64 = ctx.r11.u64;
    ctx.lr = 0x821A2A5C;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    ctx.r11.s64 = 0;
    REX_STORE_U8(ctx.r31.u32 + 4, ctx.r11.u8);
  }
}

#if defined(_WIN32)
// Testing: fs3_debug_scan_float_ms > 0 scans committed guest memory that many ms after the
// device is created for floats near fs3_debug_scan_float (big-endian) and logs their addresses.
REXCVAR_DEFINE_INT32(fs3_debug_scan_float_ms, 0, "FIFA Street 3", "Testing: guest memory float scan delay");
REXCVAR_DEFINE_DOUBLE(fs3_debug_scan_float, 1.7777778, "FIFA Street 3", "Testing: float to scan for");
namespace {
void StartFloatScan(uint8_t* membase) {
  const int32_t delay = REXCVAR_GET(fs3_debug_scan_float_ms);
  if (delay <= 0) return;
  std::thread([membase, delay]() {
    for (int pass = 0; pass < 3; ++pass) {
      std::this_thread::sleep_for(std::chrono::milliseconds(pass == 0 ? delay : 5000));
      const float want = float(REXCVAR_GET(fs3_debug_scan_float));
      int hits = 0;
      std::string line;
      for (uint64_t a = 0x40000000; a < 0xA0000000ull;) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(membase + a, &mbi, sizeof(mbi))) break;
        const uint64_t region_end = uint64_t(static_cast<uint8_t*>(mbi.BaseAddress) - membase) + mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && (mbi.Protect & (PAGE_READWRITE | PAGE_READONLY | PAGE_EXECUTE_READWRITE)) &&
            !(mbi.Protect & PAGE_GUARD)) {
          for (uint64_t p = std::max<uint64_t>(a, uint64_t(static_cast<uint8_t*>(mbi.BaseAddress) - membase)) & ~3ull;
               p + 4 <= region_end && p < 0xA0000000ull; p += 4) {
            uint32_t be;
            std::memcpy(&be, membase + p, 4);
            const uint32_t v = _byteswap_ulong(be);
            float f;
            std::memcpy(&f, &v, 4);
            if (std::abs(f - want) < 0.0005f) {
              if (hits < 300) line += fmt::format(" {:08X}={:.6f}", uint32_t(p), f);
              ++hits;
            }
          }
        }
        a = region_end;
      }
      REXLOG_INFO("fs3 scan pass {}: {} hits of {:.6f}:{}", pass, hits, want, line);
    }
  }).detach();
}
}  // namespace
#endif


#if defined(_WIN32)
#include <dbghelp.h>
// Testing: fs3_debug_watch_addr (guest address, hex) makes its host page read-only once the device
// exists; the first writes to that page log the recompiled function that wrote (then the page is
// writable again and re-armed 1 s later, up to 20 times).
REXCVAR_DEFINE_STRING(fs3_debug_watch_addr, "", "FIFA Street 3", "Testing: guest address to watch");
namespace {
uint8_t* g_watch_page = nullptr;
std::atomic<int> g_watch_hits{0};
uint32_t g_watch_offset = 0;
LONG CALLBACK WatchHandler(EXCEPTION_POINTERS* info) {
  if (!g_watch_page) {
    return EXCEPTION_CONTINUE_SEARCH;
  }
  if (info->ExceptionRecord->ExceptionCode == EXCEPTION_SINGLE_STEP) {
    DWORD o;
    VirtualProtect(g_watch_page, 4096, PAGE_READONLY, &o);
    return EXCEPTION_CONTINUE_EXECUTION;
  }
  if (info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) {
    return EXCEPTION_CONTINUE_SEARCH;
  }
  auto* addr = reinterpret_cast<uint8_t*>(info->ExceptionRecord->ExceptionInformation[1]);
  if (addr < g_watch_page || addr >= g_watch_page + 4096) {
    return EXCEPTION_CONTINUE_SEARCH;
  }
  DWORD old;
  VirtualProtect(g_watch_page, 4096, PAGE_READWRITE, &old);
  const uint32_t offset = uint32_t(addr - g_watch_page);
  if (offset + 0x40 >= g_watch_offset && offset < g_watch_offset + 0x40 && g_watch_hits < 40) {
    ++g_watch_hits;
    char buffer[sizeof(SYMBOL_INFO) + 256] = {};
    auto* sym = reinterpret_cast<SYMBOL_INFO*>(buffer);
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 255;
    DWORD64 disp = 0;
    const char* name =
        SymFromAddr(GetCurrentProcess(), info->ContextRecord->Rip, &disp, sym) ? sym->Name : "?";
    std::string first = std::string(name) + fmt::format("+{:X}", uint64_t(disp));
    void* frames[10] = {};
    const USHORT n = RtlCaptureStackBackTrace(0, 10, frames, nullptr);
    std::string chain;
    for (USHORT i = 5; i < n; ++i) {
      DWORD64 d2 = 0;
      if (SymFromAddr(GetCurrentProcess(), DWORD64(frames[i]), &d2, sym)) {
        chain += std::string(" < ") + sym->Name;
      }
    }
    REXLOG_INFO("fs3 watch: write at page offset {:03X} by {}{}", offset, first, chain);
  }
  info->ContextRecord->EFlags |= 0x100;  // trap after the write, then re-protect
  return EXCEPTION_CONTINUE_EXECUTION;
}
void StartWatch(uint8_t* membase) {
  const std::string text = REXCVAR_GET(fs3_debug_watch_addr);
  if (text.empty()) return;
  const uint32_t guest = uint32_t(std::stoul(text, nullptr, 16));
  SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
  SymInitialize(GetCurrentProcess(), nullptr, TRUE);
  g_watch_page = reinterpret_cast<uint8_t*>(uintptr_t(membase + guest) & ~uintptr_t(4095));
  g_watch_offset = guest & 4095;
  AddVectoredExceptionHandler(1, WatchHandler);
  DWORD o;
  VirtualProtect(g_watch_page, 4096, PAGE_READONLY, &o);
  REXLOG_INFO("fs3 watch: armed");
}
}  // namespace
#endif

// ---- Aspect ratio: 16:10, 21:9, 32:9 --------------------------------------------------------
//
// Stage B option (off = the original 16:9). The game picks its render size once at start in
// sub_82249600 from the console's video mode (1920 x 1080 for an exact 1080p mode, 1280 x 720 for
// other widescreen modes, 1024 x 768 for 4:3) and keeps it in globals that everything else reads:
//   0x8269E7A4 / 0x8269E7A8  render width / height (int)
//   0x8269E7AC / 0x8269E7B0  the same as floats (GetScreenWidth / GetScreenHeight for the UI scripts,
//                            post effects)
//   0x8269E7B4               aspect, 16/9 (the 3D cameras' projections read it)
// Setting all five makes the game render a wider frame with a wider 3D view (Hor+: same height,
// more to the sides) or, below 16:9, a taller frame. Checked 2026-12-11: 1680 x 720 (21:9) and
// 2560 x 720 (32:9) in a match at a locked 60 FPS on the PC (RTX 5070 Ti).
//
// The UI (EA's APT player) draws its 1280 x 720 stage with an orthographic matrix in vertex
// constants c0-c3 (x' = x * 2/1280 - 1, y' = y * -2/720 + 1), uploaded through
// SetVertexShaderConstantF (sub_82506F88) from one call site (0x824BBADC). That matrix is scaled so
// the stage keeps its shape, centred: 16:9 menus and HUD, art past the stage edges still drawn.
REXCVAR_DEFINE_STRING(aspect_ratio, "auto", "FIFA Street 3",
                      "Picture shape: auto (the display's), 16:9 (original), 16:10, 21:9, 32:9, or "
                      "any W:H. Wider screens see more to the sides; the menus and HUD keep 16:9")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
// Low-end GPUs: draw the game below its 720p (the picture is scaled up to the window). 0 = the
// game's own height (720, or 1080 in a 1080p video mode).
REXCVAR_DEFINE_INT32(render_height, 0, "FIFA Street 3",
                     "Height the game draws at: 0 = the game's (720 / 1080), or 360-720 for weak "
                     "GPUs (the picture is scaled up to the window)")
    .range(0, 1080)
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

// Anti-aliasing of the 3D scene. The console draws it with 4x MSAA, which doesn't fit its 10 MB of
// EDRAM: the whole scene is drawn once per screen part, four times at 1280 x 720. Without MSAA it
// fits in one. The game supports all three itself (0x8269E7B8: 0 none, 1 2x, 2 4x; the number of
// parts follows, sub_82248F18, and the final post-effect pass has a shader for each case).
REXCVAR_DEFINE_INT32(scene_msaa, 4, "FIFA Street 3",
                     "MSAA of the 3D scene: 4 (original), 2, or 0 (off), much faster on weak GPUs")
    .range(0, 4)
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

// The game's Direct3D clears faster on the console by drawing the clear on a view of the same EDRAM
// with 4x MSAA (four samples per pixel written). Here that costs two copies of the whole target per
// clear and gains nothing: about 45 copies per frame, a third of the GPU time on weak hardware.
REXCVAR_DEFINE_BOOL(fs3_plain_clears, true, "FIFA Street 3",
                    "Clear render targets directly instead of through the console's MSAA view");

// Direct3D's clear of the bound targets. 0x82625D04 is its own switch for the 4x MSAA view (read in
// sub_82507F10), 1 in the game's data. The other trick, clearing color through a depth view, is
// skipped by the mid-function hook at 0x825082E8 (config/fifastreet3_functions.toml).
REX_HOOK_RAW(sub_82508170) {
  constexpr uint32_t kClearThroughMsaaAddress = 0x82625D04;
  REX_STORE_U32(kClearThroughMsaaAddress, REXCVAR_GET(fs3_plain_clears) ? 0 : 1);
  __imp__sub_82508170(ctx, base);
}

bool Fs3PlainColorClear() {
  return REXCVAR_GET(fs3_plain_clears);
}

namespace {
constexpr uint32_t kMsaaTypeAddress = 0x8269E7B8;
constexpr float kStageAspect = 16.0f / 9.0f;
constexpr float kStageW = 1280.0f, kStageH = 720.0f;  // the UI (APT) stage
std::atomic<float> g_hud_shift_x{0.0f};  // stage units added on each side (0 = 16:9)
std::atomic<float> g_hud_shift_y{0.0f};
std::atomic<bool> g_apt_in_match{false};  // the score bar was drawn in the last UI walk
// The APT layer (root child level) and the movie inside it (its child's level) being drawn now.
thread_local uint32_t g_apt_layer = 0;
thread_local uint32_t g_apt_movie = 0;
thread_local uint32_t g_apt_path[8] = {};  // debug: the object at each depth
// The goal screen's full-screen art (see sub_8233A638) is being drawn: scaled to cover the screen.
thread_local bool g_apt_cover_now = false;
constexpr uint32_t kLevelMatchOverlays = 0x404B;  // in-match overlays (score bar, replay box, goals)
constexpr uint32_t kLevelTitle = 0x404A;          // title, legal and loading art
constexpr uint32_t kMovieTitle = 0x000B;          // inside it, the title screen
constexpr uint32_t kMovieScoreBar = 0x4015;        // inside it, only drawn during a match
constexpr uint32_t kMovieGoalScreen = 0x401F;      // inside it, the goal scorer screen
// The 2D vertex buffer (sub_821C6860 reserves, sub_821C6750 adds batches): vertices from this
// index on were written by the game and not moved yet. Callers can add the same vertices in more
// than one batch; each is moved once.
thread_local uint32_t g_2d_buffer = 0;
thread_local uint32_t g_2d_fresh_from = 0;
std::atomic<bool> g_aspect_active{false};

// The aspect asked for, or 0 for the original.
double RequestedAspect() {
  std::string text = REXCVAR_GET(aspect_ratio);
  for (auto& c : text) {
    c = char(std::tolower(static_cast<unsigned char>(c)));
  }
  if (text.empty() || text == "16:9" || text == "original") {
    return 0.0;
  }
  if (text == "auto") {
    int width = 0, height = 0;
    return fs3::DisplaySize(width, height) ? double(width) / double(height) : 0.0;
  }
  // "21:9" is the marketing name of 64:27 (2560 x 1080) displays.
  if (text == "21:9") {
    return 64.0 / 27.0;
  }
  const size_t colon = text.find(':');
  if (colon == std::string::npos) {
    return 0.0;
  }
  try {
    const double w = std::stod(text.substr(0, colon));
    const double h = std::stod(text.substr(colon + 1));
    return w > 0.0 && h > 0.0 ? w / h : 0.0;
  } catch (...) {
    return 0.0;
  }
}

void StoreFloat(uint8_t* base, uint32_t address, float value) {
  uint32_t bits;
  std::memcpy(&bits, &value, 4);
  REX_STORE_U32(address, bits);
}
}  // namespace

REXCVAR_DEFINE_BOOL(wide_menu_art, true, "FIFA Street 3",
                    "Wide screens: continue the menus' artwork to the sides instead of black bars")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace fs3 {
float WideSide() {
  const double aspect = REXCVAR_GET(wide_menu_art) ? std::min(RequestedAspect(), 4.0) : 0.0;
  return aspect > double(kStageAspect) + 0.01 ? float((kStageH * aspect - kStageW) * 0.5) : 0.0f;
}
StageView CurrentStageView() {
  return {g_hud_shift_x.load(std::memory_order_relaxed), g_hud_shift_y.load(std::memory_order_relaxed),
          g_apt_in_match.load(std::memory_order_relaxed)};
}
}  // namespace fs3

REXCVAR_DEFINE_BOOL(fs3_debug_no_pixel_cap, false, "FIFA Street 3/Debug",
                    "Testing: no 1920 x 1080 pixel cap on wide render sizes");

// A 1080p frame of a wider or taller shape has more pixels than the game has memory for (see the
// cap below): the game then draws 720 or 540 lines and the GPU emulation that many times more
// (2560 x 1080 = 1280 x 540 x 2), so the picture has the full size. Before the GPU starts.
namespace {
uint32_t g_planned_height = 0;
}  // namespace
namespace fs3 {
void PlanRenderSize() {
  g_planned_height = 0;
  rex::cvar::SetFlagByName("draw_resolution_scale_override", "0");
  const double aspect = RequestedAspect();
  int32_t width = 0, height = 0;
  if (aspect <= 0.0 || std::abs(aspect - kStageAspect) < 0.01 || REXCVAR_GET(render_height) >= 360 ||
      !rex::graphics::video_mode_util::TryGetResolutionPresetFromCVar(width, height) ||
      height != 1080) {
    return;
  }
  const double a = std::clamp(aspect, 1.2, 4.0);
  const double pixels = a > kStageAspect ? 1080.0 * 1080.0 * a : 1920.0 * 1920.0 / a;
  if (pixels <= 1920.0 * 1080.0) {
    return;
  }
  const uint32_t scale = uint32_t(std::clamp(rex::cvar::Query<int32_t>("draw_resolution_scale_x"), 1, 4));
  const uint32_t lines = 1080 * scale;
  g_planned_height = lines % 720 == 0 ? 720 : 540;
  rex::cvar::SetFlagByName("draw_resolution_scale_override", std::to_string(lines / g_planned_height));
  REXLOG_INFO("fs3: {} lines in this shape drawn as {} x {}", lines, g_planned_height,
              lines / g_planned_height);
}
}  // namespace fs3

// Picture effects, each the console's by default. The game copies its values for them into the post
// effect object every frame (sub_8224D738) right before the final pass below, so changing the copies
// is enough and can be done at any time.
REXCVAR_DEFINE_BOOL(effect_bloom, true, "FIFA Street 3", "Glow around bright parts of the picture");
REXCVAR_DEFINE_BOOL(effect_depth_of_field, true, "FIFA Street 3",
                    "Blur what is out of the camera's focus");
REXCVAR_DEFINE_BOOL(effect_vignette, true, "FIFA Street 3", "Dark corners of the picture");
REXCVAR_DEFINE_INT32(player_shadows, 2, "FIFA Street 3",
                     "Player shadows: 2 (original), 1 (only under the feet), 0 (off)")
    .range(0, 2);

namespace {
void ApplyPictureEffects(uint8_t* base, uint32_t fx) {
  if (!REXCVAR_GET(effect_bloom)) {
    StoreFloat(base, fx + 0xE20, 0.0f);  // brightness
  }
  if (!REXCVAR_GET(effect_depth_of_field)) {
    // The game's own values for a camera without depth of field (sub_8224D738).
    StoreFloat(base, fx + 0x638, 0.0f);
    StoreFloat(base, fx + 0x63C, 90.0f);
    StoreFloat(base, fx + 0x640, 0.011f);
    StoreFloat(base, fx + 0x644, 0.99f);
  }
  if (!REXCVAR_GET(effect_vignette)) {
    // The darkening goes from the first distance to the second (0.43 and 0.77 in a match, from the
    // middle of the picture): move both far outside.
    StoreFloat(base, fx + 0xDD4, 100.0f);
    StoreFloat(base, fx + 0xDD8, 200.0f);
  }
}
}  // namespace

// The final pass over the 3D picture (depth of field, bloom, vignette, color): in a match, and the
// variant for cut scenes.
REX_HOOK_RAW(sub_82251A00) {
  ApplyPictureEffects(base, ctx.r3.u32);
  __imp__sub_82251A00(ctx, base);
}
REX_HOOK_RAW(sub_822523C8) {
  ApplyPictureEffects(base, ctx.r3.u32);
  __imp__sub_822523C8(ctx, base);
}

// Player shadows. The game draws each of the eight players into a shadow map of its own
// (sub_82239B40), blurs it (sub_82239410) and lays it over the court (sub_82239938); the ball has
// its own small one (sub_82238CD8). The soft dark spots under the feet (sub_8223A218) are separate
// and cost next to nothing, so "simple" keeps those.
REX_HOOK_RAW(sub_82239B40) {
  if (REXCVAR_GET(player_shadows) >= 2) {
    __imp__sub_82239B40(ctx, base);
  }
}
REX_HOOK_RAW(sub_82239410) {
  if (REXCVAR_GET(player_shadows) >= 2) {
    __imp__sub_82239410(ctx, base);
  }
}
REX_HOOK_RAW(sub_82239938) {
  if (REXCVAR_GET(player_shadows) >= 2) {
    __imp__sub_82239938(ctx, base);
  }
}
REX_HOOK_RAW(sub_82238CD8) {
  if (REXCVAR_GET(player_shadows) >= 2) {
    __imp__sub_82238CD8(ctx, base);
  }
}
REX_HOOK_RAW(sub_8223A218) {
  if (REXCVAR_GET(player_shadows) >= 1) {
    __imp__sub_8223A218(ctx, base);
  }
}

namespace {
std::atomic<bool> g_msaa_running{false};
}
bool fs3::MsaaRunning() {
  return g_msaa_running;
}

REX_HOOK_RAW(sub_82249600) {
  __imp__sub_82249600(ctx, base);
#if defined(_WIN32)
  static bool debug_started = false;
  if (!debug_started) {
    debug_started = true;
    StartFloatScan(base);
    StartWatch(base);
  }
#endif
  // The upscalers smooth the edges themselves and need the scene without MSAA.
  const auto upscaler = rex::ui::vulkan::upscaler_sdk::ParseKind(rex::cvar::GetFlagByName("upscaler"));
  const bool upscaled = upscaler != rex::ui::vulkan::upscaler_sdk::Kind::kOff &&
                        rex::ui::vulkan::upscaler_sdk::HasRuntime(upscaler);
  const int32_t msaa = upscaled ? 0 : REXCVAR_GET(scene_msaa);
  if (msaa < 4) {
    REX_STORE_U32(kMsaaTypeAddress, msaa >= 2 ? 1 : 0);
    REXLOG_INFO("fs3: scene MSAA {}", msaa >= 2 ? "2x" : "off");
  }
  g_msaa_running = msaa >= 2;
  const uint32_t width = REX_LOAD_U32(0x8269E7A4);
  const uint32_t height = REX_LOAD_U32(0x8269E7A8);
  double aspect = RequestedAspect();
  const int32_t wanted_height =
      g_planned_height ? int32_t(g_planned_height) : REXCVAR_GET(render_height);
  const bool lower = wanted_height >= 360 && uint32_t(wanted_height) < height;
  const bool reshape = aspect > 0.0 && std::abs(aspect - kStageAspect) >= 0.01;
  // Only from the widescreen sizes (not the 4:3 1024 x 768 one), and only a real change.
  if (width * 9 != height * 16 || (!lower && !reshape)) {
    REXLOG_INFO("fs3: render size {} x {} (aspect 16:9)", width, height);
    return;
  }
  if (!reshape) {
    aspect = kStageAspect;
  }
  // Clamp to what the GPU emulation handles well (EDRAM tiling): 1.2 (6:5) to 4 (36:9).
  const double a = std::clamp(aspect, 1.2, 4.0);
  const uint32_t base_height = lower ? uint32_t(wanted_height) & ~3u : height;
  const uint32_t base_width = uint32_t(std::lround(double(base_height) * 16.0 / 9.0 / 4.0)) * 4;
  uint32_t new_width = base_width;
  uint32_t new_height = base_height;
  if (a > kStageAspect + 0.005) {
    new_width = uint32_t(std::lround(double(base_height) * a / 8.0)) * 8;
  } else if (a < kStageAspect - 0.005) {
    new_height = uint32_t(std::lround(double(base_width) / a / 8.0)) * 8;
  }
  // No more pixels than the game's own 1920 x 1080. The game carves its two displayed frames out
  // of a GPU memory area it budgets for 1080p: at 2560 x 1080 the second one gets no memory
  // (VdSwap with front buffer 0, then garbage GPU packets and a crash on the way into the menus,
  // 2026-12-11). Growing the game's physical memory pool does not help (the area is a fixed part
  // of it). PlanRenderSize keeps 1080p sizes below it; this is the safety net.
  constexpr double kMaxPixels = 1920.0 * 1080.0;
  if (!REXCVAR_GET(fs3_debug_no_pixel_cap) && double(new_width) * double(new_height) > kMaxPixels) {
    new_height = uint32_t(std::sqrt(kMaxPixels / a) / 8.0) * 8;
    new_width = uint32_t(double(new_height) * a / 8.0) * 8;
  }
  REX_STORE_U32(0x8269E7A4, new_width);
  REX_STORE_U32(0x8269E7A8, new_height);
  StoreFloat(base, 0x8269E7AC, float(new_width));
  StoreFloat(base, 0x8269E7B0, float(new_height));
  StoreFloat(base, 0x8269E7B4, float(new_width) / float(new_height));
  g_aspect_active = reshape;
  if (reshape) {
    const float screen_aspect = float(new_width) / float(new_height);
    if (screen_aspect > kStageAspect) {
      g_hud_shift_x = (kStageH * screen_aspect - kStageW) * 0.5f;
    } else {
      g_hud_shift_y = (kStageW / screen_aspect - kStageH) * 0.5f;
    }
  }
  rex::cvar::SetFlagByName("present_frontbuffer_aspect", "true");
  REXLOG_INFO("fs3: render size {} x {} for aspect {:.4f} (game picked {} x {})", new_width,
              new_height, float(new_width) / float(new_height), width, height);
}

REXCVAR_DEFINE_INT32(fs3_debug_log_ui_constants, 0, "FIFA Street 3/Debug",
                     "Log this many UI (APT) vertex-constant uploads")
    .range(0, 100000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload)
    .debug_only();

REXCVAR_DEFINE_INT32(fs3_debug_log_2d, 0, "FIFA Street 3/Debug",
                     "Log this many 2D overlay batches and text items (HUD, pause menu)")
    .range(0, 100000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload)
    .debug_only();

namespace {
float LoadFloat(uint8_t* base, uint32_t address) {
  const uint32_t bits = REX_LOAD_U32(address);
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}
std::string GuestChain(PPCContext& ctx, uint8_t* base, int depth_max) {
  std::string chain = fmt::format(" {:08X}", uint32_t(ctx.lr));
#if defined(_WIN32)
  auto readable = [&](uint32_t address) {
    MEMORY_BASIC_INFORMATION info{};
    return VirtualQuery(base + address, &info, sizeof(info)) == sizeof(info) &&
           info.State == MEM_COMMIT && (info.Protect & (PAGE_READONLY | PAGE_READWRITE)) &&
           address + 4 <= uint32_t(uintptr_t(info.BaseAddress) - uintptr_t(base)) +
                              uint32_t(info.RegionSize);
  };
  uint32_t sp = uint32_t(ctx.r1.u32);
  for (int depth = 0; depth < depth_max && readable(sp); ++depth) {
    sp = REX_LOAD_U32(sp);
    if (sp < 0x70000000 || sp >= 0x80000000 || !readable(sp - 8)) {
      break;
    }
    chain += fmt::format(" {:08X}", uint32_t(REX_LOAD_U32(sp - 8)));
  }
#endif
  return chain;
}
}  // namespace

// 2D overlay interface (the manager object + 0x88), used by the HUD and in-game menus:
//   sub_821C6860(iface, n): reserve n vertices (24 bytes each) in the locked dynamic buffer
//                           (iface + 0x70 = locked pointer, + 0x74 = vertices used)
//   sub_821C6750(iface, type, first, count, texture, a, b): add a draw batch of `count`
//                           vertices (type 1 = triangle list, 0 = line list), at most 800 a frame
//   sub_821C67E0(iface, ...): add a text item
// sub_821C6860(iface, n): reserve n vertices (24 bytes: x y z colour u v) in the 2D vertex
// buffer (iface + 0x70, locked on first use each frame; iface + 0x74 = vertices used).
REX_HOOK_RAW(sub_821C6860) {
  const uint32_t iface = ctx.r3.u32;
  const uint32_t used = REX_LOAD_U32(iface + 0x70) ? uint32_t(REX_LOAD_U32(iface + 0x74)) : 0u;
  __imp__sub_821C6860(ctx, base);
  const uint32_t buffer = REX_LOAD_U32(iface + 0x70);
  if (buffer != g_2d_buffer || used < g_2d_fresh_from) {
    g_2d_buffer = buffer;
    g_2d_fresh_from = used;
  }
}

REXCVAR_DEFINE_BOOL(fs3_debug_log_big_2d, false, "FIFA Street 3/Debug",
                    "Log each new 2D batch at least 800 units wide (once per texture and size)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(fs3_debug_log_hud_anchor, false, "FIFA Street 3/Debug",
                    "Log each HUD element placed at the screen edges (wide screens)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// The menus' artwork on wide screens, if its script couldn't be changed to show more of it
// (PatchBackground in fifastreet3_menu_script.cpp; normally it is). The game draws a 16:9 stage in
// tiles that end exactly at the stage's edges. Past the edges the same tiles are drawn again as a
// reflection at the edge, so every line and colour joins up. The pieces themselves are cut at the
// edge (some splashes reach past it), so the reflection is all that is out there.
namespace {
constexpr uint32_t kLevelBackground = 0x4009;
constexpr uint32_t kMaxBatches = 800;  // sub_821C6750 drops the rest

struct Vertex2D {
  float x, y, z, u, v;
  uint32_t color;
};
Vertex2D LoadVertex2D(uint8_t* base, uint32_t address) {
  return {LoadFloat(base, address),      LoadFloat(base, address + 4),
          LoadFloat(base, address + 8),  LoadFloat(base, address + 16),
          LoadFloat(base, address + 20), uint32_t(REX_LOAD_U32(address + 12))};
}
void StoreVertex2D(uint8_t* base, uint32_t address, const Vertex2D& p) {
  StoreFloat(base, address, p.x);
  StoreFloat(base, address + 4, p.y);
  StoreFloat(base, address + 8, p.z);
  REX_STORE_U32(address + 12, p.color);
  StoreFloat(base, address + 16, p.u);
  StoreFloat(base, address + 20, p.v);
}
Vertex2D Mix(const Vertex2D& a, const Vertex2D& b, float t) {
  Vertex2D r{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
             a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t, 0};
  for (int shift = 0; shift < 32; shift += 8) {
    const float ca = float((a.color >> shift) & 0xFF), cb = float((b.color >> shift) & 0xFF);
    r.color |= uint32_t(std::lround(ca + (cb - ca) * t)) << shift;
  }
  return r;
}
// Keeps the part of the polygon where the coordinate is at least (sign 1) or at most (-1) limit.
void Clip(std::vector<Vertex2D>& polygon, float Vertex2D::*axis, float limit, float sign) {
  std::vector<Vertex2D> out;
  for (size_t i = 0; i < polygon.size(); ++i) {
    const Vertex2D &a = polygon[i], &b = polygon[(i + 1) % polygon.size()];
    const float da = (a.*axis - limit) * sign, db = (b.*axis - limit) * sign;
    if (da >= 0.0f) {
      out.push_back(a);
    }
    if ((da > 0.0f && db < 0.0f) || (da < 0.0f && db > 0.0f)) {
      out.push_back(Mix(a, b, da / (da - db)));
      out.back().*axis = limit;
    }
  }
  polygon.swap(out);
}
// The 2D vertex buffer's size in vertices (the size field of the locked D3D buffer's fetch
// constant), or 0 if it doesn't look like one.
uint32_t Capacity2D(uint8_t* base, uint32_t iface) {
  const uint32_t which = REX_LOAD_U32(iface + 0x78 + 20) & 1;
  const uint32_t size = REX_LOAD_U32(iface + 0x78 + which * 32 + 36 + 0x1C) & 0x03FFFFFC;
  return size / 24;
}
}  // namespace

REX_EXTERN(__imp__sub_821C6860);
REX_EXTERN(__imp__sub_821C6750);

namespace {
void ContinueArt(PPCContext& ctx, uint8_t* base, float shift) {
  const uint32_t iface = ctx.r3.u32, first = ctx.r5.u32, count = ctx.r6.u32;
  const uint32_t buffer = REX_LOAD_U32(iface + 0x70);
  thread_local std::vector<Vertex2D> middle, sides, polygon;
  middle.clear();
  sides.clear();
  auto emit = [](std::vector<Vertex2D>& out, const std::vector<Vertex2D>& p) {
    for (size_t i = 2; i < p.size(); ++i) {
      out.push_back(p[0]);
      out.push_back(p[i - 1]);
      out.push_back(p[i]);
    }
  };
  float Vertex2D::*axis = &Vertex2D::x;
  const float size = kStageW;
  for (uint32_t i = 0; i + 3 <= count; i += 3) {
    const Vertex2D t[3] = {LoadVertex2D(base, buffer + (first + i) * 24),
                           LoadVertex2D(base, buffer + (first + i + 1) * 24),
                           LoadVertex2D(base, buffer + (first + i + 2) * 24)};
    const float low = std::min({t[0].*axis, t[1].*axis, t[2].*axis});
    const float high = std::max({t[0].*axis, t[1].*axis, t[2].*axis});
    if (low <= 1.0f - shift && high >= size + shift - 1.0f) {
      middle.insert(middle.end(), t, t + 3);  // a fade over the whole screen
      continue;
    }
    polygon.assign(t, t + 3);
    if (low < 0.0f) {
      Clip(polygon, axis, 0.0f, 1.0f);
    }
    if (high > size) {
      Clip(polygon, axis, size, -1.0f);
    }
    emit(middle, polygon);
    for (int side = 0; side < 2; ++side) {
      if (side == 0 ? (low >= shift || high <= 0.0f) : (high <= size - shift || low >= size)) {
        continue;
      }
      polygon.assign(t, t + 3);
      Clip(polygon, axis, side == 0 ? 0.0f : size, side == 0 ? 1.0f : -1.0f);
      Clip(polygon, axis, side == 0 ? shift : size - shift, side == 0 ? -1.0f : 1.0f);
      for (auto& p : polygon) {
        p.*axis = (side == 0 ? 0.0f : 2.0f * size) - p.*axis;
      }
      emit(sides, polygon);
    }
  }
  middle.insert(middle.end(), sides.begin(), sides.end());
  const uint32_t used = REX_LOAD_U32(iface + 0x74), capacity = Capacity2D(base, iface);
  static std::atomic<uint32_t> most_used{0};
  if (used + middle.size() > most_used.load(std::memory_order_relaxed) + 2000) {
    most_used = used + uint32_t(middle.size());
    REXLOG_INFO("fs3: 2D art {} vertices of {}, {} batches of {}", most_used.load(), capacity,
                uint32_t(REX_LOAD_U32(iface + 0xDC)), kMaxBatches);
  }
  if (middle.empty()) {
    return;
  }
  // Room for what the rest of the frame needs is kept (the game itself doesn't check).
  if (used + middle.size() + 4096 > capacity) {
    __imp__sub_821C6750(ctx, base);
    return;
  }
  const PPCContext saved = ctx;
  ctx.r4.u64 = middle.size();
  __imp__sub_821C6860(ctx, base);
  uint32_t address = ctx.r3.u32;
  ctx = saved;
  for (const auto& p : middle) {
    StoreVertex2D(base, address, p);
    address += 24;
  }
  ctx.r5.u64 = used;
  ctx.r6.u64 = middle.size();
  __imp__sub_821C6750(ctx, base);
}

// The title screen is one painting of the stage's size (logo, players and all). Its edges fade
// into the moving background behind it, which covers the whole screen.
void FadeEdges(PPCContext& ctx, uint8_t* base, bool wide) {
  const uint32_t iface = ctx.r3.u32, first = ctx.r5.u32, count = ctx.r6.u32;
  const uint32_t buffer = REX_LOAD_U32(iface + 0x70);
  float Vertex2D::*axis = wide ? &Vertex2D::x : &Vertex2D::y;
  const float size = wide ? kStageW : kStageH, reach = wide ? 220.0f : 60.0f;
  constexpr int kSteps = 10;
  std::vector<Vertex2D> out, polygon;
  float cuts[2 * kSteps + 2];
  for (int i = 0; i <= kSteps; ++i) {
    cuts[i] = reach * float(i) / kSteps;
    cuts[2 * kSteps + 1 - i] = size - cuts[i];
  }
  for (uint32_t i = 0; i + 3 <= count; i += 3) {
    for (int c = 0; c + 1 < int(std::size(cuts)); ++c) {
      polygon.clear();
      for (uint32_t k = 0; k < 3; ++k) {
        polygon.push_back(LoadVertex2D(base, buffer + (first + i + k) * 24));
      }
      Clip(polygon, axis, cuts[c], 1.0f);
      Clip(polygon, axis, cuts[c + 1], -1.0f);
      for (auto& p : polygon) {
        const float t = std::clamp(std::min(p.*axis, size - p.*axis) / reach, 0.0f, 1.0f);
        const float alpha = float(p.color >> 24) * t * t * (3.0f - 2.0f * t);
        p.color = (p.color & 0x00FFFFFF) | (uint32_t(std::lround(alpha)) << 24);
      }
      for (size_t k = 2; k < polygon.size(); ++k) {
        out.insert(out.end(), {polygon[0], polygon[k - 1], polygon[k]});
      }
    }
  }
  const uint32_t used = REX_LOAD_U32(iface + 0x74);
  if (out.empty() || used + out.size() + 4096 > Capacity2D(base, iface)) {
    __imp__sub_821C6750(ctx, base);
    return;
  }
  const PPCContext saved = ctx;
  ctx.r4.u64 = out.size();
  __imp__sub_821C6860(ctx, base);
  uint32_t address = ctx.r3.u32;
  ctx = saved;
  for (const auto& p : out) {
    StoreVertex2D(base, address, p);
    address += 24;
  }
  ctx.r5.u64 = used;
  ctx.r6.u64 = out.size();
  __imp__sub_821C6750(ctx, base);
}
}  // namespace

REX_HOOK_RAW(sub_821C6750) {
  // Wide (or tall) screens: some 2D art has to cover the whole screen, scaled from the centre.
  //  - untextured quads covering the stage (the pause dim, fades): stretched;
  //  - textured quads covering the stage in the in-match layer (replay haze, wipes): scaled
  //    evenly until they cover the screen, so the art keeps its shape;
  //  - the goal screen's full-screen art (g_apt_cover_now): scaled evenly the same way, every
  //    piece, so they stay together; its score splat, badge and text stay as they are;
  //  - tall screens (16:10): the picture behind the menus, the same way. Wide ones show more of
  //    it instead (PatchBackground, ContinueArt). The title painting: FadeEdges.
  const float shift_x = g_hud_shift_x.load(std::memory_order_relaxed);
  const float shift_y = g_hud_shift_y.load(std::memory_order_relaxed);
  const uint32_t buffer = REX_LOAD_U32(ctx.r3.u32 + 0x70);
  if ((shift_x > 0.0f || shift_y > 0.0f) && ctx.r4.u32 == 1 && buffer == g_2d_buffer) {
    const bool textured = ctx.r7.u32 != 0;
    const bool match_layer = g_apt_layer == kLevelMatchOverlays;
    const bool goal_screen = match_layer && g_apt_movie == kMovieGoalScreen;
    const bool tall_menu = shift_y > 0.0f && REXCVAR_GET(wide_menu_art);
    const bool title = g_apt_layer == kLevelTitle && g_apt_movie == kMovieTitle;
    const bool menu_picture = tall_menu && g_apt_layer == kLevelBackground;
    const uint32_t first = ctx.r5.u32, vertices = ctx.r6.u32;
    const float stretch_x = (kStageW + 2.0f * shift_x) / kStageW;
    const float stretch_y = (kStageH + 2.0f * shift_y) / kStageH;
    const float cover = std::max(stretch_x, stretch_y);
    for (uint32_t q = 0; q + 6 <= vertices && q < 1536; q += 6) {
      const uint32_t index = first + q;
      if (index < g_2d_fresh_from) {
        continue;
      }
      const uint32_t v0 = buffer + index * 24;
      float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
      for (uint32_t i = 0; i < 6; ++i) {
        const float x = LoadFloat(base, v0 + i * 24), y = LoadFloat(base, v0 + i * 24 + 4);
        x0 = std::min(x0, x); x1 = std::max(x1, x);
        y0 = std::min(y0, y); y1 = std::max(y1, y);
      }
      const bool covers_stage =
          x0 <= 2.0f && x1 >= kStageW - 4.0f && y0 <= 2.0f && y1 >= kStageH - 2.0f;
      float sx = 1.0f, sy = 1.0f;
      if (covers_stage && !textured) {
        sx = stretch_x;
        sy = stretch_y;
      } else if ((covers_stage && (match_layer || (tall_menu && !title))) || (goal_screen && g_apt_cover_now) ||
                 menu_picture) {
        sx = sy = cover;
      } else {
        continue;
      }
      for (uint32_t i = 0; i < 6; ++i) {
        const uint32_t v = v0 + i * 24;
        StoreFloat(base, v, kStageW * 0.5f + (LoadFloat(base, v) - kStageW * 0.5f) * sx);
        StoreFloat(base, v + 4, kStageH * 0.5f + (LoadFloat(base, v + 4) - kStageH * 0.5f) * sy);
      }
    }
    g_2d_fresh_from = std::max(g_2d_fresh_from, first + vertices);
  }
  if (REXCVAR_GET(fs3_debug_log_big_2d)) {
    const uint32_t buffer = REX_LOAD_U32(ctx.r3.u32 + 0x70);
    const uint32_t vertices = ctx.r6.u32;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (uint32_t i = 0; buffer && i < std::min(vertices, 4096u); ++i) {
      const uint32_t v = buffer + (ctx.r5.u32 + i) * 24;
      x0 = std::min(x0, LoadFloat(base, v)); x1 = std::max(x1, LoadFloat(base, v));
      y0 = std::min(y0, LoadFloat(base, v + 4)); y1 = std::max(y1, LoadFloat(base, v + 4));
    }
    static std::set<std::tuple<uint32_t, int, int, int, int>> seen;
    if ((x1 - x0 >= 800.0f || g_apt_movie == kMovieGoalScreen || g_apt_layer == 0x4009 ||
         g_apt_layer == 0x404A) &&
        seen.emplace(ctx.r7.u32, int(x0) / 8, int(x1) / 8, int(y0) / 8, int(y1) / 8).second) {
      REXLOG_INFO("fs3 big batch: layer {:04X} movie {:04X} type {} count {} tex {:08X} "
                  "x {:.0f}..{:.0f} y {:.0f}..{:.0f} in_match {} path {:08X} {:08X} {:08X} {:08X} "
                  "cover {}",
                  g_apt_layer, g_apt_movie, ctx.r4.u32, ctx.r6.u32, ctx.r7.u32,
                  x0, x1, y0, y1, g_apt_in_match.load() ? 1 : 0, g_apt_path[3], g_apt_path[4],
                  g_apt_path[5], g_apt_path[6], g_apt_cover_now ? 1 : 0);
    }
  }
  if (REXCVAR_GET(fs3_debug_log_2d) > 0) {
    REXCVAR_SET(fs3_debug_log_2d, REXCVAR_GET(fs3_debug_log_2d) - 1);
    const uint32_t iface = ctx.r3.u32;
    const uint32_t type = ctx.r4.u32, first = ctx.r5.u32, count = ctx.r6.u32;
    const uint32_t buffer = REX_LOAD_U32(iface + 0x70);
    const uint32_t vertices = count;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    std::string v0;
    if (buffer) {
      for (uint32_t i = 0; i < std::min(vertices, 4096u); ++i) {
        const uint32_t v = buffer + (first + i) * 24;
        const float x = LoadFloat(base, v), y = LoadFloat(base, v + 4);
        x0 = std::min(x0, x); x1 = std::max(x1, x);
        y0 = std::min(y0, y); y1 = std::max(y1, y);
      }
      const uint32_t v = buffer + first * 24;
      v0 = fmt::format("{:.1f} {:.1f} {:.2f} {:08X} {:.3f} {:.3f}", LoadFloat(base, v),
                       LoadFloat(base, v + 4), LoadFloat(base, v + 8),
                       uint32_t(REX_LOAD_U32(v + 12)), LoadFloat(base, v + 16),
                       LoadFloat(base, v + 20));
    }
    REXLOG_INFO("fs3 2d batch: type {} first {} count {} tex {:08X} x {:.0f}..{:.0f} y {:.0f}..{:.0f}"
                " v0 [{}] chain{}",
                type, first, count, uint32_t(ctx.r7.u32), x0, x1, y0, y1, v0,
                GuestChain(ctx, base, 4));
  }
  if (shift_x > 0.0f && g_apt_layer == kLevelBackground && ctx.r4.u32 == 1 && buffer &&
      ctx.r6.u32 >= 3 && ctx.r6.u32 <= 1536 && REXCVAR_GET(wide_menu_art) &&
      !fs3::g_background_extended) {
    ContinueArt(ctx, base, shift_x);
    return;
  }
  if ((shift_x > 0.0f || shift_y > 0.0f) && g_apt_layer == kLevelTitle &&
      g_apt_movie == kMovieTitle && ctx.r4.u32 == 1 && ctx.r6.u32 == 6 && ctx.r7.u32 && buffer &&
      REXCVAR_GET(wide_menu_art)) {
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (uint32_t i = 0; i < 6; ++i) {
      const uint32_t v = buffer + (ctx.r5.u32 + i) * 24;
      x0 = std::min(x0, LoadFloat(base, v)), x1 = std::max(x1, LoadFloat(base, v));
      y0 = std::min(y0, LoadFloat(base, v + 4)), y1 = std::max(y1, LoadFloat(base, v + 4));
    }
    if (std::abs(x0) < 1.0f && std::abs(y0) < 1.0f && std::abs(x1 - kStageW) < 2.0f &&
        std::abs(y1 - kStageH) < 2.0f) {
      FadeEdges(ctx, base, shift_x > 0.0f);
      return;
    }
  }
  __imp__sub_821C6750(ctx, base);
}

// Movies (rw::movie::VideoRenderer): one quad (four vertices x y z u v, filled by sub_822139E8) over
// the 16:9 stage. On other screens it is enlarged evenly until it covers them (at 21:9 an eighth
// is cut off at the top and at the bottom). On much wider ones the height grows only half as much
// above 1.4, so the EA SPORTS BIG logo stays whole at 32:9 (18% wider than it should be there).
namespace {
thread_local bool g_movie_quad_fill = false;
thread_local uint32_t g_movie_vertices = 0;
}  // namespace

REX_EXTERN(__imp__sub_824FD540);
REX_HOOK_RAW(sub_824FD540) {  // lock a vertex buffer
  __imp__sub_824FD540(ctx, base);
  if (g_movie_quad_fill) {
    g_movie_vertices = ctx.r3.u32;
  }
}
REX_EXTERN(__imp__sub_822139E8);
REX_HOOK_RAW(sub_822139E8) {
  g_movie_vertices = 0;
  g_movie_quad_fill = true;
  __imp__sub_822139E8(ctx, base);
  g_movie_quad_fill = false;
  const uint32_t quad = g_movie_vertices;
  const float scale =
      std::max((kStageW + 2.0f * g_hud_shift_x) / kStageW, (kStageH + 2.0f * g_hud_shift_y) / kStageH);
  if (!quad || scale <= 1.0f || !REXCVAR_GET(wide_menu_art)) {
    return;
  }
  float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
  for (uint32_t v = quad; v < quad + 80; v += 20) {
    x0 = std::min(x0, LoadFloat(base, v)), x1 = std::max(x1, LoadFloat(base, v));
    y0 = std::min(y0, LoadFloat(base, v + 4)), y1 = std::max(y1, LoadFloat(base, v + 4));
  }
  if (x0 > 1.0f || y0 > 1.0f || x1 < kStageW - 1.0f || y1 < kStageH - 1.0f) {
    return;  // a small one
  }
  const float wide = (kStageW + 2.0f * g_hud_shift_x) / kStageW;
  const float scale_y = wide > 1.4f ? 1.4f + (wide - 1.4f) * 0.5f : scale;
  for (uint32_t v = quad; v < quad + 80; v += 20) {
    StoreFloat(base, v, kStageW * 0.5f + (LoadFloat(base, v) - kStageW * 0.5f) * scale);
    StoreFloat(base, v + 4, kStageH * 0.5f + (LoadFloat(base, v + 4) - kStageH * 0.5f) * scale_y);
  }
}

// The game's text maker for its menus (r3: +0x24 colour, +0x44 the text): a PC SETTINGS choice this PC
// can't use is drawn greyed out on the selected (light on red) row.
REX_EXTERN(__imp__sub_82524328);
REX_HOOK_RAW(sub_82524328) {
  constexpr uint32_t kColor = 0x24, kString = 0x44;
  const uint32_t text = ctx.r3.u32 ? uint32_t(REX_LOAD_U32(ctx.r3.u32 + kString)) : 0u;
  if (text && REX_LOAD_U32(ctx.r3.u32 + kColor) == 0xFFE6E6E6 &&
      fs3::PcSettingsUnavailable(reinterpret_cast<const char*>(base + text))) {
    REX_STORE_U32(ctx.r3.u32 + kColor, 0xFFAA7070);
  }
  __imp__sub_82524328(ctx, base);
}

REX_HOOK_RAW(sub_821C67E0) {
  if (REXCVAR_GET(fs3_debug_log_2d) > 0) {
    REXCVAR_SET(fs3_debug_log_2d, REXCVAR_GET(fs3_debug_log_2d) - 1);
    REXLOG_INFO("fs3 2d text: r4 {:08X} r5 {:08X} r6 {:08X} r7 {:08X} chain{}", ctx.r4.u32,
                ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, GuestChain(ctx, base, 4));
  }
  __imp__sub_821C67E0(ctx, base);
}

// EA's UI player (APT) walks its display tree in sub_8234F6C8(first_child, ?, ctx, r20, depth,
// ...): for each sibling it calls obj->vtable[1](obj, ctx, r20, depth) (push transform), recurses
// into the children, then obj->vtable[3] (pop); leaves draw through obj->vtable[4].
REX_HOOK_RAW(sub_8234F6C8) {
  if (false && ctx.r3.u32) {
    REXCVAR_SET(fs3_debug_log_2d, REXCVAR_GET(fs3_debug_log_2d) - 1);
    const uint32_t obj = ctx.r3.u32;
    const uint32_t vt = REX_LOAD_U32(obj);
    REXLOG_INFO("fs3 apt list: obj {:08X} vt {:08X} [1] {:08X} [3] {:08X} [4] {:08X} ctx {:08X} r4 {:08X} "
                "r6 {:08X} depth {} words {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}",
                obj, vt, uint32_t(REX_LOAD_U32(vt + 4)), uint32_t(REX_LOAD_U32(vt + 12)),
                uint32_t(REX_LOAD_U32(vt + 16)), ctx.r5.u32, ctx.r4.u32, ctx.r6.u32, ctx.r7.s32,
                uint32_t(REX_LOAD_U32(obj + 4)), uint32_t(REX_LOAD_U32(obj + 8)),
                uint32_t(REX_LOAD_U32(obj + 12)), uint32_t(REX_LOAD_U32(obj + 16)),
                uint32_t(REX_LOAD_U32(obj + 20)), uint32_t(REX_LOAD_U32(obj + 24)),
                uint32_t(REX_LOAD_U32(obj + 28)), uint32_t(REX_LOAD_U32(obj + 32)));
  }
  __imp__sub_8234F6C8(ctx, base);
}

// sub_8233A638(ctx, obj): push obj's transform (obj + 8 = matrix pointer, a b c d tx ty floats;
// 0 = identity; + 0xc colour transform; + 0x14 3D rotation) onto the render context.
// sub_82339280(ctx, obj): pop it. Containers push before their children, leaves around their draw.
namespace {
// HUD at the screen edges. The UI stage is 1280 x 720; on a wider (or taller) screen it is drawn
// centred, and each element is moved to the edge it belongs to. An element is the first object
// on a branch of the display tree that has its own position: placed in the left third of the
// stage it moves left by the extra width on each side, in the right third it moves right, in
// the middle it stays (the score bar, the clock). The same for top / bottom on 16:10.
struct AptFrame {
  float a, b, c, d, tx, ty;  // world matrix (x' = a x + c y + tx, y' = b x + d y + ty)
  bool decided;              // an ancestor (or this) already decided the anchor
  bool anchor_ok;            // inside a layer whose elements go to the edges
  // Goal screen (movie 0x401F): a group at the stage's corner is full-screen art, scaled to
  // cover the screen; a group inside it placed elsewhere (the score splat, badge and text) is
  // not. Decided on the movie's top two levels; everything deeper inherits.
  bool cover = false;
  bool cover_decided = false;
};
thread_local std::vector<AptFrame> g_apt_stack;
thread_local int g_apt_depth = 0;
// Layers (APT levels, at obj + 0x18 >> 16 on the root's children): 0x4009 backgrounds, 0x400A
// menu screens, 0x404B in-match overlays (score bar, clock, replay box, help pop-ups), 0x4065
// screen titles, 0x4066 the music ticker. Only the in-match overlays and, during a match, the
// ticker move to the edges; menus keep their 16:9 layout.
constexpr uint32_t kLevelTicker = 0x4066;
thread_local bool g_apt_match_layer_seen = false;
}  // namespace

REX_HOOK_RAW(sub_8233A638) {
  const uint32_t obj = ctx.r4.u32;
  const uint32_t m = REX_LOAD_U32(obj + 8);
  if (REXCVAR_GET(fs3_debug_log_2d) > 0 && g_apt_depth <= 3) {
    REXCVAR_SET(fs3_debug_log_2d, REXCVAR_GET(fs3_debug_log_2d) - 1);
    std::string mat = "identity";
    if (m) {
      mat = fmt::format("{:.3f} {:.3f} {:.3f} {:.3f} tx {:.1f} ty {:.1f}", LoadFloat(base, m),
                        LoadFloat(base, m + 4), LoadFloat(base, m + 8), LoadFloat(base, m + 12),
                        LoadFloat(base, m + 16), LoadFloat(base, m + 20));
    }
    REXLOG_INFO("fs3 apt push: depth {} obj {:08X} level {:04X} char {:08X} {}", g_apt_depth, obj,
                uint32_t(REX_LOAD_U32(obj + 0x18)) >> 16, uint32_t(REX_LOAD_U32(obj + 4)), mat);
  }
  ++g_apt_depth;

  const AptFrame parent = g_apt_stack.empty() ? AptFrame{1, 0, 0, 1, 0, 0, false, false}
                                              : g_apt_stack.back();
  float la = 1, lb = 0, lc = 0, ld = 1, ltx = 0, lty = 0;
  if (m) {
    la = LoadFloat(base, m);
    lb = LoadFloat(base, m + 4);
    lc = LoadFloat(base, m + 8);
    ld = LoadFloat(base, m + 12);
    ltx = LoadFloat(base, m + 16);
    lty = LoadFloat(base, m + 20);
  }
  AptFrame frame;
  frame.a = parent.a * la + parent.c * lb;
  frame.b = parent.b * la + parent.d * lb;
  frame.c = parent.a * lc + parent.c * ld;
  frame.d = parent.b * lc + parent.d * ld;
  frame.tx = parent.a * ltx + parent.c * lty + parent.tx;
  frame.ty = parent.b * ltx + parent.d * lty + parent.ty;
  frame.decided = parent.decided;
  frame.anchor_ok = parent.anchor_ok;
  if (g_apt_stack.empty()) {
    // The root: a new walk of the display tree.
    g_apt_in_match = g_apt_match_layer_seen;
    g_apt_match_layer_seen = false;
  } else if (g_apt_stack.size() == 2) {
    g_apt_movie = uint32_t(REX_LOAD_U32(obj + 0x18)) >> 16;
    if (g_apt_layer == kLevelMatchOverlays && g_apt_movie == kMovieScoreBar) {
      g_apt_match_layer_seen = true;
    }
  } else if (g_apt_stack.size() == 1) {
    const uint32_t level = uint32_t(REX_LOAD_U32(obj + 0x18)) >> 16;
    g_apt_layer = level;
    g_apt_movie = 0;
    frame.anchor_ok = level == kLevelMatchOverlays ||
                      (level == kLevelTicker && (g_apt_match_layer_seen || g_apt_in_match));
  }

  frame.cover = parent.cover;
  frame.cover_decided = parent.cover_decided;
  // Decided at the movie's top two levels only: deeper, the art's own pieces each have their
  // own place.
  if (g_apt_movie == kMovieGoalScreen && g_apt_stack.size() >= 4 && g_apt_stack.size() <= 5 &&
      !frame.cover_decided) {
    // Measured in the movie's own space (it zooms in slowly while it shows): the full-screen
    // art sits at the stage's corner, half a stage up and left of the movie's centre.
    const AptFrame& root = g_apt_stack[3];
    const float rdet = root.a * root.d - root.b * root.c;
    bool at_corner = false;
    if (std::abs(rdet) > 1e-6f) {
      const float wx = frame.tx - root.tx, wy = frame.ty - root.ty;
      const float px = (root.d * wx - root.c * wy) / rdet;
      const float py = (-root.b * wx + root.a * wy) / rdet;
      at_corner = std::abs(px + kStageW * 0.5f) < 48.0f && std::abs(py + kStageH * 0.5f) < 48.0f;
    }
    if (frame.cover && !at_corner) {
      frame.cover = false;
      frame.cover_decided = true;
    } else if (!frame.cover && at_corner) {
      frame.cover = true;
    }
  }

  const float shift_x = g_hud_shift_x.load(std::memory_order_relaxed);
  const float shift_y = g_hud_shift_y.load(std::memory_order_relaxed);
  float dx = 0.0f, dy = 0.0f;
  if (frame.anchor_ok && !frame.decided && m && (std::abs(ltx) > 0.5f || std::abs(lty) > 0.5f)) {
    frame.decided = true;
    if (shift_x > 0.0f) {
      dx = frame.tx < kStageW / 3.0f ? -shift_x : frame.tx > kStageW * 2.0f / 3.0f ? shift_x : 0.0f;
    }
    if (shift_y > 0.0f) {
      dy = frame.ty < kStageH / 3.0f ? -shift_y : frame.ty > kStageH * 2.0f / 3.0f ? shift_y : 0.0f;
    }
  }
  // Move in world units: the local translation changes by the parent's inverse.
  const float det = parent.a * parent.d - parent.b * parent.c;
  const bool move = (dx != 0.0f || dy != 0.0f) && std::abs(det) > 1e-6f;
  if (move) {
    const float lx = (parent.d * dx - parent.c * dy) / det;
    const float ly = (-parent.b * dx + parent.a * dy) / det;
    StoreFloat(base, m + 16, ltx + lx);
    StoreFloat(base, m + 20, lty + ly);
    frame.tx += dx;
    frame.ty += dy;
  }
  if (g_apt_stack.size() < 8) {
    g_apt_path[g_apt_stack.size()] = obj;
  }
  if (REXCVAR_GET(fs3_debug_log_big_2d) && g_apt_movie == kMovieGoalScreen &&
      g_apt_stack.size() >= 2 && g_apt_stack.size() <= 6) {
    static std::set<std::pair<size_t, uint32_t>> seen_nodes;
    const uint32_t ch = REX_LOAD_U32(obj + 4);
    if (seen_nodes.emplace(g_apt_stack.size(), ch).second) {
      REXLOG_INFO("fs3 goal node: depth {} obj {:08X} level {:04X} char {:08X} vt {:08X} local "
                  "{:.3f} {:.3f} {:.3f} {:.3f} tx {:.1f} ty {:.1f} world tx {:.1f} ty {:.1f} cover {}",
                  g_apt_stack.size(), obj, uint32_t(REX_LOAD_U32(obj + 0x18)) >> 16, ch,
                  uint32_t(REX_LOAD_U32(obj)), la, lb, lc, ld, ltx, lty, frame.tx, frame.ty,
                  frame.cover ? 1 : 0);
    }
  }
  if (REXCVAR_GET(fs3_debug_log_hud_anchor) && frame.anchor_ok && frame.decided && !parent.decided) {
    REXLOG_INFO("fs3 apt anchor: depth {} obj {:08X} world {:.1f} {:.1f} move {:.1f} {:.1f}",
                g_apt_depth - 1, obj, frame.tx - dx, frame.ty - dy, move ? dx : 0.0f,
                move ? dy : 0.0f);
  }
  g_apt_stack.push_back(frame);
  g_apt_cover_now = frame.cover;
  __imp__sub_8233A638(ctx, base);
  if (move) {
    StoreFloat(base, m + 16, ltx);
    StoreFloat(base, m + 20, lty);
  }
}
REX_HOOK_RAW(sub_82339280) {
  --g_apt_depth;
  if (!g_apt_stack.empty()) {
    g_apt_stack.pop_back();
  }
  g_apt_cover_now = !g_apt_stack.empty() && g_apt_stack.back().cover;
  if (g_apt_stack.size() < 2) {
    g_apt_layer = 0;
    g_apt_movie = 0;
  } else if (g_apt_stack.size() < 3) {
    g_apt_movie = 0;
  }
  __imp__sub_82339280(ctx, base);
}

// sub_82255058: the screen fade / flash (end of a replay, cuts): one rectangle over the whole
// stage, drawn with the stage matrix. It covers the whole screen, so the matrix stays as it is.
// Motion trace (testing): one text line per event, to see what the game's own time step and camera
// do at each frame rate. T = main loop tick (host us, the tick's time step in ms), S = swap,
// R = render clock advance (host us, measured seconds, seconds used, position before, position
// after, steps per second), C = a vertex constant upload of 3+ registers (caller, first register, count, first 16 floats).
REXCVAR_DEFINE_STRING(fs3_debug_motion_trace, "", "FIFA Street 3/Debug",
                      "Testing: write the main loop's time steps, swaps and camera constants here")
    .debug_only();
REXCVAR_DEFINE_INT32(fs3_debug_motion_trace_constants, 0, "FIFA Street 3/Debug",
                     "Testing: constant uploads written per swap in fs3_debug_motion_trace")
    .range(0, 10000)
    .debug_only();

namespace {
FILE* MotionTrace() {
  static FILE* file = [] {
    const std::string path = REXCVAR_GET(fs3_debug_motion_trace);
    FILE* f = path.empty() ? nullptr : std::fopen(path.c_str(), "w");
    if (f) {
      std::setvbuf(f, nullptr, _IOFBF, 1 << 20);
    }
    return f;
  }();
  return file;
}
long long TraceMicroseconds() {
  static const auto start = std::chrono::steady_clock::now();
  return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() -
                                                              start)
      .count();
}
std::atomic<int32_t> g_trace_constants_left{0};

// Whether the last frame drew an arena (fs3_fill_empty_sky): the 3D view was set (never in the
// menus) and things were drawn (12 constant uploads in the empty frames around a goal replay, 188
// or more with an arena).
std::atomic<uint32_t> g_constant_uploads{0};
std::atomic<bool> g_view_set{false};
std::atomic<bool> g_arena_drawn{false};
void TraceConstants(uint8_t* base, uint32_t lr, uint32_t device, uint32_t first, uint32_t count) {
  if (count < 3 || !MotionTrace() || g_trace_constants_left.load(std::memory_order_relaxed) <= 0) {
    return;
  }
  g_trace_constants_left.fetch_sub(1, std::memory_order_relaxed);
  std::string line = fmt::format("C {:08X} {} {}", lr, first, count);
  const uint32_t src = device + (first + 0x78) * 16;
  for (uint32_t i = 0; i < 16; ++i) {
    const uint32_t bits = REX_LOAD_U32(src + i * 4);
    float f;
    std::memcpy(&f, &bits, 4);
    line += fmt::format(" {:.6g}", f);
  }
  std::fprintf(MotionTrace(), "%s\n", line.c_str());
}
}  // namespace

// sub_821E83E0: the main loop tells its listeners the tick's time step (r4, whole milliseconds).
REX_HOOK_RAW(sub_821E83E0) {
  if (FILE* f = MotionTrace()) {
    std::fprintf(f, "T %lld %u\n", TraceMicroseconds(), ctx.r4.u32);
  }
  __imp__sub_821E83E0(ctx, base);
}

// sub_8250AB58: D3D Swap.
REX_HOOK_RAW(sub_8250AB58) {
  const uint32_t uploads = g_constant_uploads.exchange(0, std::memory_order_relaxed);
  g_arena_drawn.store(g_view_set.exchange(false, std::memory_order_relaxed) && uploads >= 60,
                      std::memory_order_relaxed);
  if (FILE* f = MotionTrace()) {
    std::fprintf(f, "S %lld %u %d\n", TraceMicroseconds(), uploads, g_arena_drawn.load() ? 1 : 0);
    g_trace_constants_left.store(REXCVAR_GET(fs3_debug_motion_trace_constants));
  }
  __imp__sub_8250AB58(ctx, base);
}

// sub_82277268: the frame's 3D view from the camera the game chose (r3: +0x3B0 position, +0x3C0
// target, +0x3D0 up, +0x3E0 vertical field of view in radians / near / far).
REXCVAR_DEFINE_STRING(fs3_debug_view, "", "FIFA Street 3/Debug",
                      "Testing: put the 3D view at x,y,z,yaw,pitch (degrees), e.g. 9,6,24,20,-15")
    .lifecycle(rex::cvar::Lifecycle::kHotReload)
    .debug_only();

namespace {
constexpr uint32_t kArenaName = 0x8269D538;  // "samba", "beach", ...

struct SceneView {
  // Offsets in the camera manager. The view is built from the first pair, a second matrix in the
  // same camera from the other one (position, position to target).
  static constexpr uint32_t kPosition = 0x3B0, kDirection = 0x3C0, kUp = 0x3D0, kFov = 0x3E0,
                            kPosition2 = 0x430, kDirection2 = 0x440, kEnd = 0x464;
  uint8_t* base;
  uint32_t object;
  uint32_t saved[(kEnd - kPosition) / 4];

  SceneView(uint8_t* b, uint32_t o) : base(b), object(o) {
    for (uint32_t i = 0; i < std::size(saved); ++i) {
      saved[i] = REX_LOAD_U32(object + kPosition + i * 4);
    }
  }
  void Restore() {
    for (uint32_t i = 0; i < std::size(saved); ++i) {
      REX_STORE_U32(object + kPosition + i * 4, saved[i]);
    }
  }
  float Get(uint32_t offset) const {
    const uint32_t bits = REX_LOAD_U32(object + offset);
    float v;
    std::memcpy(&v, &bits, 4);
    return v;
  }
  void Set(uint32_t offset, float v) { StoreFloat(base, object + offset, v); }
};

void ApplyDebugView(SceneView& view) {
  const std::string text = REXCVAR_GET(fs3_debug_view);
  float x, y, z, yaw, pitch;
  if (text.empty() || std::sscanf(text.c_str(), "%f,%f,%f,%f,%f", &x, &y, &z, &yaw, &pitch) != 5) {
    return;
  }
  const float r = std::numbers::pi_v<float> / 180.0f;
  const float d[3] = {std::sin(yaw * r) * std::cos(pitch * r), std::sin(pitch * r),
                      -std::cos(yaw * r) * std::cos(pitch * r)};
  const float p[3] = {x, y, z}, up[3] = {0, 1, 0};
  for (uint32_t i = 0; i < 3; ++i) {
    view.Set(SceneView::kPosition + i * 4, p[i]);
    view.Set(SceneView::kPosition2 + i * 4, p[i]);
    view.Set(SceneView::kDirection + i * 4, d[i]);
    view.Set(SceneView::kDirection2 + i * 4, d[i] * 20.0f);
    view.Set(SceneView::kUp + i * 4, up[i]);
  }
}
}  // namespace

// The arenas are built for the 16:9 cameras: the sky has no lower half and no side behind the camera,
// and the game clears the picture to black, so a wide picture shows black there (32:9: at the right
// end of Samba in play, in the goal replays of five more). In shapes wider than 16:9 the scene is
// cleared to the arena's sky colour near the horizon instead, which reads as sky or haze. Oil Rig's
// sky is complete. 16:9 keeps the console's black.
REXCVAR_DEFINE_BOOL(fs3_fill_empty_sky, true, "FIFA Street 3",
                    "Wider than 16:9: sky colour instead of black where an arena has no model");

namespace {
struct ArenaSky {
  const char* name;
  float r, g, b;
};
constexpr ArenaSky kArenaSkies[] = {
    {"Samba", 1.0f, 1.0f, 1.0f},          {"Beach", 0.94f, 1.0f, 1.0f},
    {"Riverside", 0.95f, 1.0f, 1.0f},     {"Mediterranean", 0.75f, 0.98f, 1.0f},
    {"Shipyard", 0.34f, 0.34f, 0.27f},    {"Rooftop", 0.18f, 0.115f, 0.085f},
};

const ArenaSky* SkyForClear(uint8_t* base, uint32_t target, uint32_t flags) {
  // The scene's target only: colour, depth and stencil together, as large as the picture.
  if (flags != 7 || !g_arena_drawn.load(std::memory_order_relaxed) ||
      REX_LOAD_U32(target + 0x1C) != REX_LOAD_U32(0x8269E7A4) ||
      REX_LOAD_U32(target + 0x20) != REX_LOAD_U32(0x8269E7A8) || !REXCVAR_GET(fs3_fill_empty_sky)) {
    return nullptr;
  }
  const uint32_t bits = REX_LOAD_U32(0x8269E7B4);
  float aspect;
  std::memcpy(&aspect, &bits, 4);
  if (aspect < 1.8f) {
    return nullptr;
  }
  const char* arena = reinterpret_cast<const char*>(base + kArenaName);
  for (const ArenaSky& sky : kArenaSkies) {
    if (std::strncmp(arena, sky.name, 128) == 0) {
      return &sky;
    }
  }
  return nullptr;
}
}  // namespace

REXCVAR_DEFINE_STRING(fs3_debug_clear, "", "FIFA Street 3/Debug",
                      "Testing: clear colour r,g,b of the 3D scene")
    .lifecycle(rex::cvar::Lifecycle::kHotReload)
    .debug_only();

// sub_821F16A8: clears a render target (r3) as it is bound (r4 = 1 colour, 2 depth, 4 stencil;
// f1-f4 = red, green, blue, alpha).
REX_HOOK_RAW(sub_821F16A8) {
  if (FILE* f = MotionTrace()) {
    std::fprintf(f, "K %08X %X %g %g %g %g |", ctx.r3.u32, ctx.r4.u32, ctx.f1.f64, ctx.f2.f64,
                 ctx.f3.f64, ctx.f4.f64);
    for (uint32_t i = 0; i < 0x74; i += 4) {
      std::fprintf(f, " %X", REX_LOAD_U32(ctx.r3.u32 + i));
    }
    std::fprintf(f, " | %08X\n", uint32_t(ctx.lr));
  }
  if (const ArenaSky* sky = SkyForClear(base, ctx.r3.u32, ctx.r4.u32)) {
    ctx.f1.f64 = sky->r;
    ctx.f2.f64 = sky->g;
    ctx.f3.f64 = sky->b;
  }
  const std::string text = REXCVAR_GET(fs3_debug_clear);
  float r, g, b;
  if (!text.empty() && std::sscanf(text.c_str(), "%f,%f,%f", &r, &g, &b) == 3 && (ctx.r4.u32 & 1)) {
    ctx.f1.f64 = r;
    ctx.f2.f64 = g;
    ctx.f3.f64 = b;
  }
  __imp__sub_821F16A8(ctx, base);
}

REX_HOOK_RAW(sub_82277268) {
  SceneView view(base, ctx.r3.u32);
  g_view_set.store(true, std::memory_order_relaxed);
  ApplyDebugView(view);
  if (FILE* f = MotionTrace()) {
    static bool named = false;
    if (!named) {
      named = true;
      std::fprintf(f, "ARENA %.32s\n", reinterpret_cast<const char*>(base + kArenaName));
    }
    std::string line = fmt::format("V {}", TraceMicroseconds());
    for (uint32_t o = 0x3B0; o < 0x464; o += 4) {
      const uint32_t bits = REX_LOAD_U32(ctx.r3.u32 + o);
      float v;
      std::memcpy(&v, &bits, 4);
      line += fmt::format(" {:.5g}", v);
    }
    std::fprintf(f, "%s\n", line.c_str());
  }
  __imp__sub_82277268(ctx, base);
  view.Restore();
}

// Frame pacing. Two things in the game make motion uneven when drawn frames don't all take exactly
// one vblank (measured 2026-12-12, NOTES 31):
// 1. A frame that misses its vblank, even by 0.1 ms, waits for the whole next one: 144 FPS came out
//    as 14 / 7 / 7 ms frames (109 FPS on an RTX 4090), 60 on a slower GPU as a 60 / 30 mix.
//    The console's D3D has a setting for this (the "present immediate threshold": how late, in
//    percent of a vblank period, a frame may still be flipped at once); the game leaves it at 0.
// 2. The render clock adds the time measured between two calls on the CPU, which varies by a few
//    ms even when the frames are shown evenly, and that variation is drawn as motion.
REXCVAR_DEFINE_BOOL(smooth_frame_pacing, true, "FIFA Street 3",
                    "Even motion at any frame rate (fs3_present_late_frames and fs3_even_motion; "
                    "off = both off, as on the console)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(fs3_present_late_frames, true, "FIFA Street 3",
                    "A frame that misses its vblank is shown at once instead of waiting for the "
                    "next one (off = as on the console: a late frame halves the frame rate)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(fs3_even_motion, true, "FIFA Street 3",
                    "Move players, ball and camera by an even time per frame (off = by the CPU time "
                    "measured each frame, as on the console)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// sub_8250A518: D3D's swap interrupt. r3 = new front buffer page | interval << 8 | threshold (%).
REX_HOOK_RAW(sub_8250A518) {
  if (REXCVAR_GET(smooth_frame_pacing) && REXCVAR_GET(fs3_present_late_frames)) {
    ctx.r3.u64 = (ctx.r3.u32 & ~0xFFu) | 100u;
  }
  __imp__sub_8250A518(ctx, base);
}

namespace {

// The even time step for the render clock: follows the measured time exactly over time, but spreads
// the frame-to-frame variation out.
class FrameClock {
 public:
  double Step(double measured, double period) {
    // Loading, a pause, a debugger: pass it through and start again.
    if (!(measured > 0.0) || measured > 0.25) {
      frames_ = 0;
      error_ = 0.0;
      return measured;
    }
    if (frames_ == 0) {
      average_ = measured;
    }
    // A long frame among normal ones (a hitch) must not drag the average.
    const double limited = std::clamp(measured, average_ * 0.5, average_ * 1.6);
    const double weight = std::max(1.0 / 24.0, 1.0 / double(++frames_));
    average_ += (limited - average_) * weight;
    frames_ = std::min(frames_, 1000);
    // Keeping up with the vblank: exactly one period per frame.
    const double step = std::abs(average_ - period) < 0.04 * period ? period : average_;
    error_ += measured - step;
    if (std::abs(error_) > 1.5 * step) {  // a real hitch: catch up at once
      const double out = std::max(0.0, step + error_);
      error_ = 0.0;
      return out;
    }
    const double correction = std::clamp(error_ * 0.05, -0.03 * step, 0.03 * step);
    error_ -= correction;
    return step + correction;
  }

 private:
  double average_ = 0.0;
  double error_ = 0.0;  // measured time not yet given to the game
  int frames_ = 0;
};
FrameClock g_frame_clock;

}  // namespace

// sub_8247F238: a stopwatch's elapsed time (f1, in its unit). Only the render clock's own reading
// (from sub_8229BDF0, seconds) is evened out.
REX_HOOK_RAW(sub_8247F238) {
  const uint32_t lr = uint32_t(ctx.lr);
  __imp__sub_8247F238(ctx, base);
  if (lr == 0x8229BE24 && REXCVAR_GET(smooth_frame_pacing) && REXCVAR_GET(fs3_even_motion)) {
    const double rate = std::clamp(REXCVAR_GET(video_mode_refresh_rate), 24.0, 240.0);
    ctx.f1.f64 = double(float(g_frame_clock.Step(ctx.f1.f64, 1.0 / rate)));
  }
}

// The render clock. The game simulates in fixed steps on one thread and draws between two of them
// on another: sub_8229BDF0 (called once per drawn frame) moves the clock at r3 by the time since
// the last call. +8 = position (u32 step, float part of a step), +0 = the position expected for
// the next frame, which tells the simulation when to run its next step.
REX_HOOK_RAW(sub_8229BDF0) {
  const uint32_t clock = ctx.r3.u32;
  FILE* trace = MotionTrace();
  auto position = [&]() {
    return double(REX_LOAD_U32(clock + 8)) + double(LoadFloat(base, clock + 12));
  };
  const double before = trace ? position() : 0.0;
  const double expected =
      trace ? double(REX_LOAD_U32(clock)) + double(LoadFloat(base, clock + 4)) : 0.0;
  __imp__sub_8229BDF0(ctx, base);
  if (trace) {
    std::fprintf(trace, "R %lld %.6f %.5f %.5f %.5f %.3f\n", TraceMicroseconds(),
                 double(LoadFloat(base, clock + 16)), before, expected, position(),
                 double(LoadFloat(base, 0x82663038)));
  }
}

namespace {
thread_local bool g_drawing_screen_fade = false;
}
REX_HOOK_RAW(sub_82255058) {
  g_drawing_screen_fade = true;
  __imp__sub_82255058(ctx, base);
  g_drawing_screen_fade = false;
}

// sub_82506F88: D3D SetVertexShaderConstantF (r3 device, r4 first register, r5 source float4s,
// r6 count); the device keeps the values at r3 + (r4 + 0x78) * 16, where the draws read them.
REX_HOOK_RAW(sub_82506F88) {
  const uint32_t lr = uint32_t(ctx.lr);
  const uint32_t device = ctx.r3.u32;
  const uint32_t first = ctx.r4.u32;
  const uint32_t count = ctx.r6.u32;
  __imp__sub_82506F88(ctx, base);
  g_constant_uploads.fetch_add(1, std::memory_order_relaxed);
  TraceConstants(base, lr, device, first, count);
  auto is_stage_matrix = [&]() {
    if (first != 0 || count < 4) {
      return false;
    }
    const uint32_t src = device + 0x78 * 16;
    auto f = [&](uint32_t i) {
      const uint32_t bits = REX_LOAD_U32(src + i * 4);
      float v;
      std::memcpy(&v, &bits, 4);
      return v;
    };
    return f(0) > 0.0f && f(5) < 0.0f && f(1) == 0.0f && f(4) == 0.0f && f(12) == -1.0f &&
           f(13) == 1.0f;
  };
  const bool log_new_callers = REXCVAR_GET(fs3_debug_log_big_2d);
  if (lr == 0x824BBADC && (REXCVAR_GET(fs3_debug_log_ui_constants) > 0 || log_new_callers) &&
      is_stage_matrix()) {
    if (REXCVAR_GET(fs3_debug_log_ui_constants) > 0) {
      REXCVAR_SET(fs3_debug_log_ui_constants, REXCVAR_GET(fs3_debug_log_ui_constants) - 1);
    }
    std::string text;
    const uint32_t src = device + (first + 0x78) * 16;
    for (uint32_t i = 0; i < std::min(count, 8u) * 4; ++i) {
      const uint32_t bits = REX_LOAD_U32(src + i * 4);
      float f;
      std::memcpy(&f, &bits, 4);
      text += fmt::format("{}{:.4f}", i % 4 == 0 ? " | " : " ", f);
    }
    // Guest back chain: [sp] = caller's sp, saved lr at [caller sp - 8].
    std::string chain;
    auto readable = [&](uint32_t address) {
#if defined(_WIN32)
      MEMORY_BASIC_INFORMATION info{};
      return VirtualQuery(base + address, &info, sizeof(info)) == sizeof(info) &&
             info.State == MEM_COMMIT && (info.Protect & (PAGE_READONLY | PAGE_READWRITE)) &&
             address + 4 <= uint32_t(uintptr_t(info.BaseAddress) - uintptr_t(base)) +
                                uint32_t(info.RegionSize);
#else
      return false;
#endif
    };
    uint32_t sp = uint32_t(ctx.r1.u32);
    for (int depth = 0; depth < 12 && readable(sp); ++depth) {
      sp = REX_LOAD_U32(sp);
      if (sp < 0x70000000 || sp >= 0x80000000 || !readable(sp - 8)) {
        break;
      }
      chain += fmt::format(" {:08X}", uint32_t(REX_LOAD_U32(sp - 8)));
    }
    static std::set<std::string> seen_chains;
    if (!log_new_callers || seen_chains.insert(chain).second) {
      REXLOG_INFO("fs3 ui consts: c{} x{} chain{}{}", first, count, chain, text);
    }
  }
  if (lr != 0x824BBADC || count < 4 || !g_aspect_active.load(std::memory_order_relaxed) ||
      g_drawing_screen_fade) {
    return;
  }
  const uint32_t dst = device + (first + 0x78) * 16;
  auto load = [&](uint32_t i) {
    const uint32_t bits = REX_LOAD_U32(dst + i * 4);
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
  };
  // Only the stage matrix: x scale alone in c0.x, y scale alone in c1.y, offset (-1, 1).
  const float sx = load(0), sy = load(5);
  if (!(sx > 0.0f && sy < 0.0f && load(1) == 0.0f && load(4) == 0.0f && load(12) == -1.0f &&
        load(13) == 1.0f)) {
    return;
  }
  const float stage_aspect = (2.0f / sx) / (2.0f / -sy);
  const float screen_aspect =
      float(REX_LOAD_U32(0x8269E7A4)) / float(std::max(1u, uint32_t(REX_LOAD_U32(0x8269E7A8))));
  if (screen_aspect > stage_aspect * 1.001f) {
    const float k = stage_aspect / screen_aspect;  // narrower in x, centred
    StoreFloat(base, dst + 0, sx * k);
    StoreFloat(base, dst + 48, -k);
  } else if (screen_aspect < stage_aspect * 0.999f) {
    const float k = screen_aspect / stage_aspect;  // shorter in y, centred
    StoreFloat(base, dst + 20, sy * k);
    StoreFloat(base, dst + 52, k);
  }
}

// The menu scripts' natives: sub_821BEAF8(n) is the script call's argument n as a C string,
// sub_8231DB18(n) the argument itself and sub_82320C80 its number; sub_821BEBA0 makes the
// returned script string from an EA string object {allocator, characters}, sub_821BEB50 returns
// an empty one. The PC SETTINGS entries and screen ask through them (fifastreet3_pc_settings.h).
namespace {

// Returns `text` to the script (the object and its characters on the guest stack; the callee
// copies them).
void ReturnScriptString(PPCContext& ctx, uint8_t* base, PPCRegister r1, const std::string& text) {
  // The frame holds the text (a few KB at most: all of PC SETTINGS' help lines).
  constexpr uint32_t kObject = 96, kText = 112;
  const uint32_t frame = std::min<uint32_t>((kText + uint32_t(text.size()) + 1 + 15) & ~15u, 16384);
  ctx.r1.u64 = r1.u32 - frame;
  REX_STORE_U32(ctx.r1.u32, r1.u32);
  const uint32_t object = ctx.r1.u32 + kObject, characters = ctx.r1.u32 + kText;
  std::snprintf(reinterpret_cast<char*>(base + characters), frame - kText, "%s", text.c_str());
  REX_STORE_U32(object, 0);
  REX_STORE_U32(object + 4, characters);
  ctx.r3.u64 = object;
  sub_821BEBA0(ctx, base);
  ctx.r1 = r1;
}

// Argument n of the current script call as a number.
int32_t ScriptNumber(PPCContext& ctx, uint8_t* base, uint32_t n) {
  ctx.r3.u64 = n;
  sub_8231DB18(ctx, base);
  sub_82320C80(ctx, base);
  return int32_t(ctx.r3.u32);
}

}  // namespace

// sub_821C8900: FS3_Localization.LocalizeString, `ltxt(key)`.
REX_HOOK_RAW(sub_821C8900) {
  const auto r1 = ctx.r1, r3 = ctx.r3, r4 = ctx.r4, r5 = ctx.r5;
  ctx.r3.u64 = 0;
  sub_821BEAF8(ctx, base);
  const char* key = reinterpret_cast<const char*>(base + ctx.r3.u32);
  const auto text = *key == '@' ? fs3::MouseText(key) : fs3::PcSettingsText(key);
  if (!text) {
    ctx.r3 = r3, ctx.r4 = r4, ctx.r5 = r5;
    __imp__sub_821C8900(ctx, base);
    return;
  }
  ReturnScriptString(ctx, base, r1, *text);
}

// sub_821D0138: FS3_Audio.PlaySound(name). Quiet while the mouse moves a list by several steps.
REX_HOOK_RAW(sub_821D0138) {
  if (fs3::MenuSoundsQuiet()) {
    ctx.r3.u64 = 0;
    sub_821BEB50(ctx, base);
    return;
  }
  __imp__sub_821D0138(ctx, base);
}

// sub_821CB2A0: FS3_Profile.GetSetting(id); the PC screen's ids are the port's.
REX_HOOK_RAW(sub_821CB2A0) {
  const auto r1 = ctx.r1, r3 = ctx.r3, r4 = ctx.r4, r5 = ctx.r5;
  const int32_t id = ScriptNumber(ctx, base, 0);
  if (id < fs3::kFirstPcSetting) {
    ctx.r3 = r3, ctx.r4 = r4, ctx.r5 = r5;
    __imp__sub_821CB2A0(ctx, base);
    return;
  }
  ReturnScriptString(ctx, base, r1, fs3::PcSettingsGet(id));
}

// sub_821CB308: FS3_Profile.SetSetting(id, value).
REX_HOOK_RAW(sub_821CB308) {
  const auto r3 = ctx.r3, r4 = ctx.r4, r5 = ctx.r5;
  const int32_t id = ScriptNumber(ctx, base, 0);
  if (id < fs3::kFirstPcSetting) {
    ctx.r3 = r3, ctx.r4 = r4, ctx.r5 = r5;
    __imp__sub_821CB308(ctx, base);
    return;
  }
  ctx.r3.u64 = 1;
  sub_821BEAF8(ctx, base);
  fs3::PcSettingsSet(id, reinterpret_cast<const char*>(base + ctx.r3.u32));
  sub_821BEB50(ctx, base);
}
