// fifastreet3 - PC SETTINGS: the port's settings in the game's own GAME SETTINGS screen.

#include "fifastreet3_pc_settings.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <future>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/overlay/launcher_overlay.h>

#include "fifastreet3_menu_script.h"
#include "fifastreet3_translate.h"
#include "fifastreet3_update.h"

REXCVAR_DECLARE(uint32_t, user_language);

namespace fs3 {

namespace {

using Row = rex::ui::SettingsModel::Row;
using State = rex::ui::LauncherDialog::UpdateNotice::State;

struct Session {
  std::mutex mutex;
  rex::ui::SettingsModel* model = nullptr;
  std::function<void(std::function<void()>)> run_in_ui;
  bool requested = false;  // PC SETTINGS was chosen: the next GAME SETTINGS screen is the PC one
  bool open = false;
  std::vector<Row> rows;                   // as shown: in the game's language
  std::map<std::string, std::string> unavailable_help;  // row key -> what can't be used, and why
  std::vector<std::string> update_choices;  // the Version row's, in English
  std::chrono::steady_clock::time_point defaults_armed{};
};
Session g;

// The game's menus write capitals. `text` is UTF-8 with the letters of the game's languages.
std::string Upper(std::string_view text) {
  std::string out;
  for (size_t i = 0; i < text.size(); ++i) {
    const auto c = static_cast<unsigned char>(text[i]);
    if (c == 0xC3 && i + 1 < text.size()) {
      // U+00C0 to U+00FF: small letters are 0x20 after their capitals.
      const auto next = static_cast<unsigned char>(text[++i]);
      if (next == 0x9F) {
        out += "SS";
      } else {
        const char capital = char(next >= 0xA0 && next != 0xB7 ? next - 0x20 : next);
        // The menu font lacks these; the game writes them plain too (TETE-A-TETE).
        static constexpr std::string_view kMissing = "\x82\x8A\x8B\x8E\x8F\x9B";
        if (const size_t at = kMissing.find(capital); at != std::string_view::npos) {
          out += "AEEIIU"[at];
        } else {
          out += char(c);
          out += capital;
        }
      }
    } else {
      out += c < 0x80 ? char(std::toupper(c)) : char(c);
    }
  }
  return out;
}

// A text of these pages in the game's language.
std::string Tr(std::string_view english) {
  return Translate(english, REXCVAR_GET(user_language));
}

// Runs `task` on the UI thread and waits for it (a second at most: the game never hangs on it);
// whether it ran in time. A late task still runs: it must not touch `g`.
bool InUi(std::function<void()> task) {
  if (!g.run_in_ui) {
    return false;
  }
  auto done = std::make_shared<std::promise<void>>();
  auto future = done->get_future();
  g.run_in_ui([task = std::move(task), done]() {
    task();
    done->set_value();
  });
  if (future.wait_for(std::chrono::seconds(1)) != std::future_status::ready) {
    REXLOG_WARN("PC SETTINGS: the UI thread didn't answer in time");
    return false;
  }
  return true;
}

// The Updates page's status row (from the updater; its state is read under its mutex).
std::optional<Row> UpdateRow() {
  auto notice = Updater();
  if (!notice) {
    return std::nullopt;
  }
  Row row{"update", "General", "Version", "", false, {}, 0};
  std::lock_guard lock(notice->mutex);
  const std::string current = notice->current.empty() ? "this version" : notice->current;
  switch (notice->state) {
    case State::kAvailable:
      row.choices = {notice->version + " is out"};
      row.help = "Install downloads the new version from GitHub and restarts the game. Your "
                 "settings and saves stay.";
      if (notice->can_install) {
        row.choices.push_back("Install " + notice->version);
      }
      break;
    case State::kLatest:
      row.choices = {current + " (latest)"};
      row.help = "This is the newest version.";
      break;
    case State::kChecking:
      row.choices = {"Checking"};
      break;
    case State::kDownloading:
      row.choices = {"Downloading"};
      row.help = "The game restarts by itself when the download is done.";
      break;
    case State::kReady:
      row.choices = {"Ready", "Restart now"};
      row.help = "The new version is installed; it runs from the next start.";
      break;
    case State::kManaged:
      row.choices = {"By the launcher"};
      row.help = notice->message;
      break;
    case State::kFailed:
      row.choices = {"Check failed", "Check now"};
      row.help = notice->message;
      break;
    default:
      row.choices = {"Not checked", "Check now"};
      row.help = "Asks GitHub whether a newer version is out.";
  }
  return row;
}

void UpdateAction(std::string_view choice) {
  auto notice = Updater();
  if (!notice) {
    return;
  }
  std::function<void()> action;
  {
    std::lock_guard lock(notice->mutex);
    if (choice.starts_with("INSTALL")) {
      action = notice->install;
    } else if (choice == "RESTART NOW") {
      action = notice->restart;
    } else if (choice == "CHECK NOW") {
      action = notice->check;
    }
  }
  if (action) {
    std::thread(action).detach();  // never on the game's thread
  }
  if (choice.starts_with("INSTALL")) {
    // Restart into the new version once it is in place.
    std::thread([notice]() {
      for (int i = 0; i < 600; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        std::function<void()> restart;
        {
          std::lock_guard lock(notice->mutex);
          if (notice->state == State::kFailed) {
            return;
          }
          if (notice->state == State::kReady) {
            restart = notice->restart;
          }
        }
        if (restart) {
          restart();
          return;
        }
      }
    }).detach();
  }
}

void LoadRows() {
  g.rows.clear();
  g.unavailable_help.clear();
  if (auto* model = g.model) {
    auto rows = std::make_shared<std::vector<Row>>();
    if (InUi([model, rows]() { *rows = model->Rows(); })) {
      g.rows = std::move(*rows);
    }
  }
  if (auto update = UpdateRow()) {
    // After "Check at start", on its page.
    g.update_choices = update->choices;
    g.rows.push_back(std::move(*update));
  }
  // A page here holds six or so settings, so they are spread a little differently from the
  // launcher's tabs.
  for (Row& row : g.rows) {
    if (row.key == "language" || row.key == "quality" || row.key == "fps_counter" ||
        row.key == "update_check") {
      // Quality too: the screen reads its values when a page opens, so the rows it sets must be
      // on other pages.
      row.page = "General";
    }
    if (row.key.starts_with("upscal") || row.key == "sharpening") {
      row.page = "Upscaling";
    }
    // What this PC can't use is still listed, greyed out (the screen draws it so: kNotAvailable),
    // and the help says why.
    for (size_t i = 0; i < row.unavailable.size() && i < row.choices.size(); ++i) {
      if (!row.unavailable[i].empty()) {
        g.unavailable_help[row.key] += fmt::format(" {}: {}", row.choices[i], Tr(row.unavailable[i]));
      }
    }
    if (row.key == "quality" && row.choices.back() != "Custom") {
      // Always there: the choices are read once, and changing one setting can lead to it.
      row.choices.push_back("Custom");
    }
  }
  std::stable_sort(g.rows.begin(), g.rows.end(), [](const Row& a, const Row& b) {
    static constexpr std::string_view kOrder[] = {"General", "Display", "Graphics", "Upscaling", "Effects",
                                                  "Performance", "Audio",   "Controller"};
    auto rank = [](const std::string& p) {
      return int(std::find(std::begin(kOrder), std::end(kOrder), p) - std::begin(kOrder));
    };
    return rank(a.page) < rank(b.page);
  });
  for (Row& row : g.rows) {
    row.page = Tr(row.page);
    row.label = Tr(row.label);
    row.help = Tr(row.help);
    if (const auto it = g.unavailable_help.find(row.key); it != g.unavailable_help.end()) {
      row.help += it->second;
    }
    for (std::string& choice : row.choices) {
      choice = Tr(choice);
    }
  }
}

const Row* RowAt(int32_t id) {
  const int32_t i = id - kFirstPcSetting;
  return g.open && i >= 0 && i < int32_t(g.rows.size()) ? &g.rows[i] : nullptr;
}

int NumberAfter(std::string_view key, std::string_view prefix) {
  return std::atoi(std::string(key.substr(prefix.size())).c_str());
}

// The PC SETTINGS entry: its name and help in the game's language.
std::string EntryText(bool help) {
  struct Texts {
    uint32_t language;  // XLanguage
    const char *name, *help;
  };
  static constexpr Texts kTexts[] = {
      {1, "PC SETTINGS", "SCREEN, GRAPHICS, SOUND AND CONTROLLERS."},
      {3, "PC-EINSTELLUNGEN", "BILD, GRAFIK, TON UND CONTROLLER."},
      {4, "RÉGLAGES PC", "ÉCRAN, GRAPHISMES, SON ET MANETTES."},
      {5, "AJUSTES DE PC", "PANTALLA, GRÁFICOS, SONIDO Y MANDOS."},
      {6, "IMPOSTAZIONI PC", "SCHERMO, GRAFICA, AUDIO E CONTROLLER."},
  };
  const Texts* texts = &kTexts[0];
  for (const Texts& t : kTexts) {
    if (t.language == REXCVAR_GET(user_language)) {
      texts = &t;
    }
  }
  if (help) {
    if (auto notice = Updater()) {
      std::lock_guard lock(notice->mutex);
      if (notice->state == State::kAvailable && !notice->version.empty()) {
        return Upper(Tr(fmt::format("Version {} is out: PC SETTINGS, page GENERAL.", notice->version)));
      }
    }
    return texts->help;
  }
  return texts->name;
}

// EXIT GAME's texts in the game's language.
std::string ExitText(std::string_view key) {
  struct Texts {
    uint32_t language;  // XLanguage
    const char *name, *help, *confirm, *match;
  };
  static constexpr Texts kTexts[] = {
      {1, "EXIT GAME", "CLOSE THE GAME AND GO BACK TO THE DESKTOP.", "EXIT FIFA STREET 3?",
       "EXIT FIFA STREET 3? THIS MATCH WILL BE LOST."},
      {3, "SPIEL BEENDEN", "DAS SPIEL SCHLIESSEN UND ZUM DESKTOP ZURÜCKKEHREN.",
       "FIFA STREET 3 BEENDEN?", "FIFA STREET 3 BEENDEN? DIESES SPIEL GEHT VERLOREN."},
      {4, "QUITTER LE JEU", "FERMER LE JEU ET REVENIR AU BUREAU.", "QUITTER FIFA STREET 3 ?",
       "QUITTER FIFA STREET 3 ? CE MATCH SERA PERDU."},
      {5, "SALIR DEL JUEGO", "CERRAR EL JUEGO Y VOLVER AL ESCRITORIO.", "¿SALIR DE FIFA STREET 3?",
       "¿SALIR DE FIFA STREET 3? SE PERDERÁ ESTE PARTIDO."},
      {6, "ESCI DAL GIOCO", "CHIUDI IL GIOCO E TORNA AL DESKTOP.", "USCIRE DA FIFA STREET 3?",
       "USCIRE DA FIFA STREET 3? QUESTA PARTITA ANDRÀ PERSA."},
  };
  const Texts* texts = &kTexts[0];
  for (const Texts& t : kTexts) {
    if (t.language == REXCVAR_GET(user_language)) {
      texts = &t;
    }
  }
  return key == kExitGameHelpKey           ? texts->help
         : key == kExitGameConfirmKey      ? texts->confirm
         : key == kExitGameConfirmMatchKey ? texts->match
                                           : texts->name;
}

std::function<void()> g_exit_game;

}  // namespace

void SetExitGame(std::function<void()> exit_game) {
  std::lock_guard lock(g.mutex);
  g_exit_game = std::move(exit_game);
}

void SetPcSettingsModel(rex::ui::SettingsModel* model,
                        std::function<void(std::function<void()>)> run_in_ui) {
  std::lock_guard lock(g.mutex);
  g.model = model;
  g.run_in_ui = std::move(run_in_ui);
}

std::optional<std::string> PcSettingsText(std::string_view key) {
  if (key == kExitGameNowKey) {
    REXLOG_INFO("EXIT GAME: closing");
    std::function<void()> exit_game;
    {
      std::lock_guard lock(g.mutex);
      exit_game = g_exit_game;
    }
    if (exit_game) {
      exit_game();
    }
    return "";
  }
  if (key.starts_with(kExitGameKey)) {
    return ExitText(key);
  }
  if (!key.starts_with("PCS_") && !key.starts_with(kPcSettingsKey)) {
    return std::nullopt;
  }
  std::lock_guard lock(g.mutex);
  if (key == kPcSettingsModeKey) {
    g.requested = true;
    return "";
  }
  if (key == kPcSettingsKey) {
    return EntryText(false);
  }
  if (key == kPcSettingsHelpKey) {
    return EntryText(true);
  }
  if (key == "PCS_OPEN") {
    if (!g.requested) {
      return "";
    }
    g.requested = false;
    LoadRows();
    g.open = true;
    g.defaults_armed = {};
    REXLOG_INFO("PC SETTINGS opened ({} settings)", g.rows.size());
    return "1";
  }
  if (key == "PCS_CLOSE") {
    if (g.open) {
      g.open = false;
      if (auto* model = g.model) {
        InUi([model]() { model->SaveAll(); });
      }
      REXLOG_INFO("PC SETTINGS closed, settings saved");
    }
    return "";
  }
  if (key == "PCS_PAGES" || key == "PCS_PAGE_START") {
    std::string pages, starts;
    for (size_t i = 0; i < g.rows.size(); ++i) {
      if (i == 0 || g.rows[i].page != g.rows[i - 1].page) {
        pages += (pages.empty() ? "" : "|") + Upper(g.rows[i].page);
        starts += fmt::format("{}|", i);
      }
    }
    starts += std::to_string(g.rows.size());
    return key == "PCS_PAGES" ? pages : starts;
  }
  if (key == "PCS_COUNT") {
    return std::to_string(g.rows.size());
  }
  if (key == "PCS_DEFAULTS_HELP") {
    return Upper(Tr("Restore defaults"));
  }
  if (key == "PCS_DEFAULTS") {
    const auto now = std::chrono::steady_clock::now();
    if (now - g.defaults_armed > std::chrono::seconds(4)) {
      g.defaults_armed = now;
      return Upper(Tr("Press Y again to put every PC setting back to its default."));
    }
    g.defaults_armed = {};
    if (auto* model = g.model) {
      InUi([model]() { model->RestoreDefaults(); });
    }
    LoadRows();
    REXLOG_INFO("PC SETTINGS: defaults restored");
    return "";
  }
  if (key == "PCS_LABELS" || key == "PCS_HELPS") {
    // All rows, "|" between them (the screen splits them).
    std::string texts;
    for (const Row& row : g.rows) {
      std::string text = key == "PCS_LABELS"
                             ? row.label
                             : row.help + (row.restart ? " " + Tr("Takes effect the next time the game starts.") : "");
      std::replace(text.begin(), text.end(), '|', '/');
      texts += (texts.empty() ? "" : "|") + Upper(std::move(text));
    }
    return texts;
  }
  if (key.starts_with("PCS_CHOICES")) {
    const Row* row = RowAt(kFirstPcSetting + NumberAfter(key, "PCS_CHOICES"));
    if (!row) {
      return "";
    }
    std::string choices;
    for (const auto& c : row->choices) {
      choices += (choices.empty() ? "" : "|") + Upper(c);
    }
    return choices;
  }
  return "";
}

bool PcSettingsUnavailable(std::string_view text) {
  std::lock_guard lock(g.mutex);
  if (!g.open) {
    return false;
  }
  for (const Row& row : g.rows) {
    for (size_t i = 0; i < row.unavailable.size() && i < row.choices.size(); ++i) {
      if (!row.unavailable[i].empty() && Upper(row.choices[i]) == text) {
        return true;
      }
    }
  }
  return false;
}

std::string PcSettingsGet(int32_t id) {
  std::lock_guard lock(g.mutex);
  const Row* row = RowAt(id);
  if (!row || row->choices.empty()) {
    return "";
  }
  return Upper(row->choices[std::clamp(row->index, 0, int(row->choices.size()) - 1)]);
}

void PcSettingsSet(int32_t id, std::string_view value) {
  std::lock_guard lock(g.mutex);
  const int32_t i = id - kFirstPcSetting;
  if (!g.open || i < 0 || i >= int32_t(g.rows.size())) {
    return;
  }
  Row& row = g.rows[i];
  int index = -1;
  for (size_t k = 0; k < row.choices.size(); ++k) {
    if (Upper(row.choices[k]) == value) {
      index = int(k);
    }
  }
  if (index < 0 || index == row.index) {
    return;
  }
  row.index = index;
  if (index < int(row.unavailable.size()) && !row.unavailable[index].empty()) {
    REXLOG_INFO("PC SETTINGS: {} = {} not on this PC", row.key, row.choices[index]);
    return;  // shown greyed out; the setting stays as it was
  }
  REXLOG_INFO("PC SETTINGS: {} = {}", row.key, row.choices[index]);
  if (row.key == "update") {
    if (index < int(g.update_choices.size())) {
      UpdateAction(Upper(g.update_choices[index]));
    }
    return;
  }
  if (auto* model = g.model) {
    const std::string key = row.key;
    const bool custom = key == "quality" && index + 1 == int(row.choices.size());
    InUi([model, key, index]() { model->Choose(key, index); });
    // Quality sets other rows, and they change what it says ("Custom" stays until something does).
    if (!custom) {
      LoadRows();
    }
  }
}

}  // namespace fs3
