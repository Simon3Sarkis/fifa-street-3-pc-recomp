// fifastreet3 - setup: a small install window on the first start, like a PC game's setup (Windows).
//
// There is no settings window before the game: the settings are PC SETTINGS in the game's menus. The
// first start shows a small window (SDK rex/ui/native_setup.h, shared with the sibling ports) that
// asks for the player's disc image or game folder and where to install, checks the game's program,
// then copies the port there, copies the game's files into game\, prepares every shader (the installed
// program once more, without a window), makes the Start menu and desktop shortcuts and ends with Play.
// setup.txt in the install folder marks it done; later starts go straight into the game. gpu.txt
// holds the graphics card, driver and port version the shaders were built for: when they change, a
// small window builds them again before the game starts, never during play.
//
// The window's icon and the shortcuts' come from the player's own disc (TITLEIMAGE.PNG, the game's
// tile on the console's dashboard); nothing of the game is shipped.
//
// Copies that already have a game (an .iso next to the program, a path in the settings file, or
// RecompLauncher's) never see the setup window. Linux has no setup window: without a game the
// settings window (launcher) asks for it.
//
// Test switches: setup (false: never), setup_force, setup_gpu_check and the SDK's setup_test_choices
// "iso|folder", setup_shortcut_folder, setup_test_snap_dir, setup_test_play.

#include "fifastreet3_install.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cwchar>
#include <cstdlib>
#include <string>
#include <vector>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/ui/image_decode.h>
#include <rex/ui/native_setup.h>

#include "fifastreet3_launcher.h"

#if REX_PLATFORM_WIN32
#include <windows.h>
#endif

REXCVAR_DEFINE_BOOL(setup, true, "FIFA Street 3",
                    "Show the setup window (disc, install location, shortcuts) when no playable game is "
                    "found, and after a port update that has to redo part of the install");
REXCVAR_DEFINE_BOOL(setup_force, false, "FIFA Street 3/Debug",
                    "Tests: show the setup window even when a playable game is found");
REXCVAR_DEFINE_BOOL(setup_gpu_check, true, "FIFA Street 3",
                    "Installed copies: when the graphics card or driver changed since the shaders were "
                    "compiled (gpu.txt), compile them again in a small window before the game starts");

namespace fs3 {

namespace fs = std::filesystem;
namespace setup = rex::ui::setup;

#if !REX_PLATFORM_WIN32

bool RunSetup(const fs::path&, bool, fs::path*, const fs::path&) {
  return true;
}
void ApplyGameIcon(void*, const fs::path&) {}

#else

namespace {

constexpr const char* kGameName = "FIFA Street 3";
constexpr const char* kExeName = "fifastreet3.exe";
constexpr const char* kIconName = "fifastreet3.ico";
// Raised when a port update needs part of the install done again (setup.txt holds the last one done).
constexpr int kSetupVersion = 1;
constexpr const char* kMarker = "setup.txt";
constexpr const char* kGpuFile = "gpu.txt";

int ReadMarker(const fs::path& dir) {
  int version = 0;
  if (FILE* f = rex::filesystem::OpenFile(dir / kMarker, "rb")) {
    if (fscanf(f, "%d", &version) != 1) version = 0;
    fclose(f);
  }
  return version;
}

std::string WriteMarker(const fs::path& dir) {
  FILE* f = rex::filesystem::OpenFile(dir / kMarker, "wb");
  if (!f) return "Couldn't write setup.txt in the install folder.";
  fprintf(f, "%d\n", kSetupVersion);
  return fclose(f) == 0 ? std::string() : std::string("Couldn't write setup.txt in the install folder.");
}

std::string ReadGpuFile(const fs::path& dir) {
  std::string line;
  if (FILE* f = rex::filesystem::OpenFile(dir / kGpuFile, "rb")) {
    char buffer[512] = {};
    if (fgets(buffer, sizeof(buffer), f)) line = buffer;
    fclose(f);
  }
  while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
  return line;
}

// "<done> <total>" from the SDK's shader build progress file (0 0 if none yet).
void ReadProgress(const fs::path& file, uint64_t* done, uint64_t* total) {
  *done = *total = 0;
  if (FILE* f = rex::filesystem::OpenFile(file, "rb")) {
    unsigned long long d = 0, t = 0;
    if (fscanf(f, "%llu %llu", &d, &t) == 2) {
      *done = d;
      *total = t;
    }
    fclose(f);
  }
}

bool IsIso(const fs::path& p) {
  std::string ext = p.extension().string();
  for (auto& c : ext) c = char(tolower(static_cast<unsigned char>(c)));
  return ext == ".iso";
}

// The disc image (.iso) or an extracted game folder, checked by its program (default.xex). The port
// is made from the NTSC version's; another version is let through with a "not tested" note.
setup::DiscCheck CheckDisc(const fs::path& path) {
  std::error_code ec;
  if (!fs::is_directory(path, ec) && !IsIso(path)) {
    return {false, "Select the game's disc image (.iso) or a folder with its files."};
  }
  const auto check = CheckGame(path);
  return {check.ok, check.message, check.ok && check.warning};
}

std::string PortVersion() {
  std::string version;
  if (FILE* f = rex::filesystem::OpenFile(rex::filesystem::GetExecutableFolder() / "VERSION", "rb")) {
    char buffer[64] = {};
    if (fgets(buffer, sizeof(buffer), f)) version = buffer;
    fclose(f);
  }
  while (!version.empty() && isspace(static_cast<unsigned char>(version.back()))) version.pop_back();
  return version;
}

// What the prepared shaders are good for: this card, driver and version of the port.
std::string ShaderStamp() {
  const std::string gpu = setup::GpuFingerprint();
  return gpu.empty() ? gpu : gpu + " | port " + PortVersion();
}

// The icon for the window and the shortcuts, from the game's tile.
void MakeIcon(const fs::path& game, const fs::path& dir) {
  std::error_code ec;
  if (fs::exists(dir / kIconName, ec)) return;
  const std::vector<uint8_t> png = ReadGameArt(game);
  int w = 0, h = 0;
  const std::vector<uint8_t> rgba =
      png.empty() ? png : rex::ui::DecodeImageRGBA(png.data(), png.size(), w, h);
  if (rgba.empty() || !setup::WriteIcon(rgba, w, h, dir / kIconName)) {
    REXLOG_WARN("Setup: no icon from the game's TITLEIMAGE.PNG");
  }
}

// The driver-side step: the installed exe prepares the game's shaders and builds every pipeline
// (headless, the SDK's --build_shaders with a progress file; that run also writes the icon), then the
// graphics card and driver they were built for go to gpu.txt (in gpu_dir: the install folder, or for a
// RecompLauncher copy its shader cache folder, so clearing the cache there redoes this step).
setup::Step ShaderStep(const fs::path& install, const fs::path& gpu_dir,
                       std::vector<std::string> extra_args = {}) {
  return {"Compiling shaders", 2.0, [=](setup::StepContext& ctx) {
            const fs::path exe = install / kExeName;
            const fs::path progress = install / "setup_progress.txt";
            std::error_code ec;
            fs::remove(progress, ec);
            ctx.Detail("Reading the game's shaders");
            std::vector<std::string> args = {"--build_shaders=true",
                                             "--shader_build_progress_file=" + rex::path_to_utf8(progress)};
            args.insert(args.end(), extra_args.begin(), extra_args.end());
            std::string error = setup::RunProgram(
                exe, args,
                install, ctx, [&]() {
                  uint64_t done, total;
                  ReadProgress(progress, &done, &total);
                  if (total) {
                    ctx.Progress(double(done) / double(total));
                    ctx.Detail(fmt::format("{} of {} compiled", done, total));
                  }
                });
            fs::remove(progress, ec);
            if (!error.empty()) return error;
            const std::string gpu = ShaderStamp();
            fs::create_directories(gpu_dir, ec);
            if (FILE* f = rex::filesystem::OpenFile(gpu_dir / kGpuFile, "wb")) {
              fprintf(f, "%s\n", gpu.c_str());
              fclose(f);
            }
            REXLOG_INFO("Setup: shaders compiled for {}", gpu);
            return std::string();
          }};
}

std::vector<setup::Step> MakeSteps(const setup::Choices& c, const fs::path& exe_dir, bool update_only) {
  const fs::path install = c.install_dir;
  const fs::path exe = install / kExeName;
  std::vector<setup::Step> steps;
  if (!update_only) {
    // Again just before copying: the disc may have changed since it was picked.
    const fs::path disc = c.discs[0];
    steps.push_back({"Checking the disc", 0.05, [=](setup::StepContext& ctx) {
                       ctx.Detail(rex::path_to_utf8(disc.filename()));
                       const auto check = CheckDisc(disc);
                       ctx.Progress(1.0);
                       return check.ok ? std::string() : check.message;
                     }});
    steps.push_back({"Installing the game", 0.2, [=](setup::StepContext& ctx) {
                       std::string error = setup::CopyFolder(
                           exe_dir, install, {"licenses", "fonts"},
                           {"fifastreet3.user.toml", kIconName, kMarker, kGpuFile, "portable.txt",
                            "setup_progress.txt", "*.iso", "*.pdb", "*.ilk", "*.exp", "*.lib", "*.bin",
                            "*.part", "*.ninja", ".ninja_deps", ".ninja_log", "*.cmake", "*.rc", "*.in",
                            "*.pc", "*.log", "CMakeCache.txt", "compile_commands.json"},
                           ctx);
                       if (!error.empty()) return error;
                       std::error_code ec;
                       if (!fs::exists(exe, ec)) {
                         return std::string("The program (fifastreet3.exe) isn't in the install folder.");
                       }
                       // Saves, settings, shaders and logs stay in the install folder (one folder to keep
                       // or delete).
                       if (!fs::exists(install / "portable.txt", ec)) {
                         if (FILE* f = rex::filesystem::OpenFile(install / "portable.txt", "wb")) fclose(f);
                       }
                       return std::string();
                     }});
    steps.push_back({"Installing the game", 6.0, [=](setup::StepContext& ctx) {
                       std::error_code ec;
                       const fs::path game = install / "game";
                       std::string error = fs::is_directory(disc, ec)
                                               ? setup::CopyFolder(disc, game, {"*"}, {}, ctx)
                                               : setup::ExtractDiscImage(disc, game, ctx);
                       if (error.empty()) MakeIcon(game, install);
                       return error;
                     }});
  }
  steps.push_back(ShaderStep(install, install));
  const bool desktop = c.desktop_shortcut, start_menu = c.start_menu_shortcut;
  steps.push_back({"Creating shortcuts", 0.1, [=](setup::StepContext& ctx) {
                     const fs::path icon = install / kIconName;
                     std::error_code ec;
                     if (!fs::exists(icon, ec)) {
                       REXLOG_WARN("Setup: no icon from the game (the shortcuts keep the program's)");
                     }
                     const std::string lnk = std::string(kGameName) + ".lnk";
                     if (start_menu) {
                       ctx.Detail("Start menu");
                       std::string error =
                           setup::MakeShortcut(setup::StartMenuFolder() / fs::u8path(lnk), exe, icon, kGameName);
                       if (!error.empty()) return error;
                     }
                     if (desktop) {
                       ctx.Detail("Desktop");
                       std::string error =
                           setup::MakeShortcut(setup::DesktopFolder() / fs::u8path(lnk), exe, icon, kGameName);
                       if (!error.empty()) return error;
                     }
                     ctx.Progress(1.0);
                     return WriteMarker(install);
                   }});
  return steps;
}

bool StartInstalled(const fs::path& install) {
  const fs::path exe = install / kExeName;
  std::wstring cmd = L"\"" + exe.wstring() + L"\"";
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, install.c_str(), &si,
                      &pi)) {
    REXLOG_ERROR("Setup: couldn't start {} ({})", rex::path_to_utf8(exe), GetLastError());
    return false;
  }
  REXLOG_INFO("Setup: started the installed game (pid {})", pi.dwProcessId);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return true;
}

fs::path FindIsoNextTo(const fs::path& dir) {
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator(dir, ec)) {
    if (IsIso(entry.path()) && CheckGame(entry.path()).ok) return entry.path();
  }
  return {};
}

}  // namespace

bool RunSetup(const fs::path& exe_dir, bool scripted, fs::path* game_path, const fs::path& cache_root) {
  const bool test = !rex::cvar::GetFlagByName("setup_test_choices").empty();
  if (!REXCVAR_GET(setup) || rex::cvar::GetFlagByName("build_shaders") == "true") {
    return true;
  }
  const bool playable = CheckGame(*game_path).ok;
  const int marker = ReadMarker(exe_dir);
  // RecompLauncher manages this copy (RECOMPLAUNCHER set): installed by the launcher, not by this setup.
  const char* recomp_launcher = std::getenv("RECOMPLAUNCHER");
  const bool in_place = recomp_launcher && *recomp_launcher;
  // An installed copy (scripted runs too): a new graphics card or driver gets its pipelines before play.
  // A RecompLauncher copy too, and on its first start (no gpu.txt next to its cache): without this step
  // the first start prepares every shader before its first frame with nothing on screen.
  const fs::path gpu_dir = in_place && !cache_root.empty() ? cache_root : exe_dir;
  if (playable && (marker >= kSetupVersion || in_place) && !test && !REXCVAR_GET(setup_force)) {
    if (!REXCVAR_GET(setup_gpu_check)) return true;
    const std::string gpu = ShaderStamp();
    const std::string saved = ReadGpuFile(gpu_dir);
    if (gpu.empty() || gpu == saved) return true;
    REXLOG_INFO("Setup: graphics card or driver changed ({} -> {}): updating the shaders",
                saved.empty() ? std::string("none saved") : saved, gpu);
    setup::Options update;
    update.game_name = kGameName;
    update.window_title = kGameName;
    update.intro = saved.empty() ? "Compiling the game's shaders for your graphics card (once, before the first start)."
                                 : "Updating the shaders for your graphics card, driver or this new version.";
    update.run_at_once = true;
    update.play_when_done = true;
    update.preset.install_dir = exe_dir;
    update.art = ReadGameArt(*game_path);
    update.make_steps = [exe_dir, gpu_dir](const setup::Choices&) {
      return std::vector<setup::Step>{ShaderStep(exe_dir, gpu_dir)};
    };
    const setup::Outcome outcome = setup::Run(update, nullptr);
    return outcome != setup::Outcome::kClosed;
  }
  if (scripted && !test) return true;
  // A RecompLauncher copy without a playable game (its Easy Setup gives the game's path in the settings
  // file; this is a player who skipped it): install here, no other folder, no shortcuts.
  const bool update = playable && marker > 0 && marker < kSetupVersion;
  if (playable && !update && !REXCVAR_GET(setup_force) && !test) return true;

  setup::Options options;
  options.game_name = kGameName;
  options.intro = "Installs the game from your own disc image or game folder. They are only read.";
  options.discs.push_back({"Game disc", "FIFA Street 3 (USA).iso", 0, "", false, "", true});
  options.check_disc = [](size_t, const fs::path& p) { return CheckDisc(p); };
  options.disc_art = [](size_t, const fs::path& p) { return ReadGameArt(p); };
  options.space_needed = [](const setup::Choices& c) {
    uint64_t bytes = uint64_t(1024) << 20;  // shaders, saves, logs
    if (c.discs.empty() || c.discs[0].empty()) return bytes;
    std::error_code ec;
    if (fs::is_directory(c.discs[0], ec)) {
      for (const auto& e : fs::recursive_directory_iterator(c.discs[0], ec)) {
        if (e.is_regular_file(ec)) bytes += e.file_size(ec);
      }
    } else {
      bytes += setup::DiscImageBytes(c.discs[0]);
    }
    return bytes;
  };
  options.make_steps = [exe_dir, update](const setup::Choices& c) { return MakeSteps(c, exe_dir, update); };
  options.done_text =
      "Press Play to start it, now or later from the Start menu or the desktop. The disc image or game folder "
      "isn't needed any more. The options are in PC SETTINGS in the game's main menu and pause menu.";
  options.preset.discs.resize(1);
  if (in_place) {
    options.in_place = true;
    options.preset.install_dir = exe_dir;
    options.done_text =
        "Press Play to start it, now or later from RecompLauncher. The disc image or game folder isn't needed any "
        "more. The options are in PC SETTINGS in the game's main menu and pause menu.";
  }
  if (update) {
    options.run_at_once = true;
    options.preset.install_dir = exe_dir;
    options.preset.desktop_shortcut = false;  // kept as they are
    options.preset.start_menu_shortcut = false;
    options.intro = "Updating the install for this version of the port.";
  } else {
    if (marker > 0 || in_place) options.preset.install_dir = exe_dir;  // repair where it is installed
    options.preset.discs[0] = FindIsoNextTo(exe_dir);
  }

  setup::Choices chosen;
  const setup::Outcome outcome = setup::Run(options, &chosen);
  switch (outcome) {
    case setup::Outcome::kUnavailable:
      return playable;
    case setup::Outcome::kClosed:
      return false;
    case setup::Outcome::kPlay:
      break;
  }
  std::error_code ec;
  if (fs::equivalent(chosen.install_dir, exe_dir, ec)) {
    if (!update) *game_path = exe_dir / "game";
    return true;
  }
  StartInstalled(chosen.install_dir);
  return false;
}

void ApplyGameIcon(void* native_window, const fs::path& game) {
  const fs::path dir = rex::filesystem::GetExecutableFolder();
  MakeIcon(game, dir);
  setup::ApplyWindowIcon(native_window, dir / kIconName);
}

#endif

}  // namespace fs3
