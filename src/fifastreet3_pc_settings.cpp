// fifastreet3 - PC SETTINGS: the port's settings in the game's own GAME SETTINGS screen.

#include "fifastreet3_pc_settings.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/overlay/launcher_overlay.h>

#include "fifastreet3_menu_script.h"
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
  std::vector<Row> rows;
  std::chrono::steady_clock::time_point defaults_armed{};
};
Session g;

// The game's menus write capitals (its font has them all), without accents.
std::string Upper(std::string text) {
  for (char& c : text) {
    c = char(std::toupper(static_cast<unsigned char>(c)));
  }
  return text;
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
  Row row{"update", "Updates", "Version", "", false, {}, 0};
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
  if (auto* model = g.model) {
    auto rows = std::make_shared<std::vector<Row>>();
    if (InUi([model, rows]() { *rows = model->Rows(); })) {
      g.rows = std::move(*rows);
    }
  }
  if (auto update = UpdateRow()) {
    // After "Check at start", on its page.
    g.rows.push_back(std::move(*update));
  }
  // The pages in the order the model gives them (Updates last).
  std::stable_sort(g.rows.begin(), g.rows.end(), [](const Row& a, const Row& b) {
    static constexpr std::string_view kOrder[] = {"Display",    "Graphics", "Performance", "Audio",
                                                  "Controller", "Updates"};
    auto rank = [](const std::string& p) {
      return int(std::find(std::begin(kOrder), std::end(kOrder), p) - std::begin(kOrder));
    };
    return rank(a.page) < rank(b.page);
  });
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
  // Capitals without accents, as the game writes its own (TETE-A-TETE).
  static constexpr Texts kTexts[] = {
      {1, "PC SETTINGS", "SCREEN, GRAPHICS, SOUND AND CONTROLLERS."},
      {3, "PC-EINSTELLUNGEN", "BILD, GRAFIK, TON UND CONTROLLER."},
      {4, "REGLAGES PC", "ECRAN, GRAPHISMES, SON ET MANETTES."},
      {5, "AJUSTES DE PC", "PANTALLA, GRAFICOS, SONIDO Y MANDOS."},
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
        return Upper(fmt::format("Version {} is out: PC SETTINGS, page UPDATES.", notice->version));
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
      {3, "SPIEL BEENDEN", "DAS SPIEL SCHLIESSEN UND ZUM DESKTOP ZURUECKKEHREN.",
       "FIFA STREET 3 BEENDEN?", "FIFA STREET 3 BEENDEN? DIESES SPIEL GEHT VERLOREN."},
      {4, "QUITTER LE JEU", "FERMER LE JEU ET REVENIR AU BUREAU.", "QUITTER FIFA STREET 3 ?",
       "QUITTER FIFA STREET 3 ? CE MATCH SERA PERDU."},
      {5, "SALIR DEL JUEGO", "CERRAR EL JUEGO Y VOLVER AL ESCRITORIO.", "SALIR DE FIFA STREET 3?",
       "SALIR DE FIFA STREET 3? SE PERDERA ESTE PARTIDO."},
      {6, "ESCI DAL GIOCO", "CHIUDI IL GIOCO E TORNA AL DESKTOP.", "USCIRE DA FIFA STREET 3?",
       "USCIRE DA FIFA STREET 3? QUESTA PARTITA ANDRA PERSA."},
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
    return "RESTORE DEFAULTS";
  }
  if (key == "PCS_DEFAULTS") {
    const auto now = std::chrono::steady_clock::now();
    if (now - g.defaults_armed > std::chrono::seconds(4)) {
      g.defaults_armed = now;
      return "PRESS Y AGAIN TO PUT EVERY PC SETTING BACK TO ITS DEFAULT.";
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
                             : row.help + (row.restart ? " Takes effect the next time the game starts." : "");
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
  REXLOG_INFO("PC SETTINGS: {} = {}", row.key, row.choices[index]);
  if (row.key == "update") {
    UpdateAction(value);
    return;
  }
  if (auto* model = g.model) {
    InUi([model, key = row.key, index]() { model->Choose(key, index); });
  }
}

}  // namespace fs3
