// The launcher's window contents (app.h): the frame (the shell is shell.cpp's), the pages' shared pieces and the
// controller's shortcuts.

#include "app.h"

#include <SDL3/SDL_messagebox.h>

#include "platform.h"
#ifdef _WIN32
#include <shellapi.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <iterator>

#include "controllers.h"
#include "game.h"
#include "launcher_log.h"
#include "launcher_version.h"
#include "ui/backdrop.h"
#include "ui/board.h"
#include "ui/gfx.h"
#include "ui/keyboard.h"
#include "version.h"

namespace launcher {

using namespace ui;

const char* const kVersion = game::kVersion;
const char* const kLauncherVersion = RECOMP_LAUNCHER_VERSION_STR;

namespace {

// The value of a launcher option on the command line (--launcher_update_url=...), or empty.
std::string CommandLineValue(const std::wstring& name) {
  std::wstring line = GetCommandLineW();
  size_t at = line.find(name);
  if (at == std::wstring::npos) return {};
  at += name.size();
  bool quoted = at < line.size() && line[at] == L'"';
  if (quoted) ++at;
  size_t end = line.find(quoted ? L'"' : L' ', at);
  std::wstring value = line.substr(at, end == std::wstring::npos ? std::wstring::npos : end - at);
  int length = WideCharToMultiByte(CP_UTF8, 0, value.data(), int(value.size()), nullptr, 0, nullptr, nullptr);
  std::string out(size_t(length), '\0');
  WideCharToMultiByte(CP_UTF8, 0, value.data(), int(value.size()), out.data(), length, nullptr, nullptr);
  return out;
}

}  // namespace

#ifndef _WIN32
void OpenFolder(const std::filesystem::path& folder) { platform::OpenInSystem(folder.string()); }

void OpenUrl(const char* url) { platform::OpenInSystem(url); }
#else
void OpenFolder(const std::filesystem::path& folder) {
  ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void OpenUrl(const char* url) {
  // SDL_OpenURL is not in the SDK's SDL build (SDL_MISC off).
  int length = MultiByteToWideChar(CP_UTF8, 0, url, -1, nullptr, 0);
  std::wstring wide(size_t(std::max(length, 1)), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, url, -1, wide.data(), length);
  ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
#endif

App::App(Settings settings, uint32_t language)
    : settings_(std::move(settings)),
      t_(TextsFor(language)),
      language_(language),
      exe_dir_(settings_.exe_dir),
      module_(MakeModule(*this)) {
  // The first run: the game's files are not there yet, or --launcher_first_run asks for it (to install again, or
  // to see it in a development build, whose game falls back to the repository's files).
  installing_ = !GameInstalled(exe_dir_) || std::wstring(GetCommandLineW()).find(L"--launcher_first_run") != std::wstring::npos;
  // Without the first run (RecompLauncher set the game up: its Easy Setup and the --prepare step), a game without its
  // files says so on Home instead (setup_missing_).
  if (installing_ && !ModuleOn(gxnova::Module::kDiscInstall)) {
    installing_ = false;
    setup_missing_ = !GameInstalled(exe_dir_);
    if (setup_missing_) start_error_ = t_.gx_setup_missing;
  }
  Log("mode: %s; modules off: %s", gxnova::ModeName(gxnova::CurrentMode()), ModulesOffText().c_str());
  // Started by RecompLauncher in a folder played standalone before: its data offered first (data_import.h), before the
  // profiles are read (RecompLauncher's store starts empty: a first profile would be asked for over the offer).
  if (ModuleOn(gxnova::Module::kDataMove)) {
    if (data_import::TakeNotice()) {
      profile_notice_ = t_.gx_data_done;
      profile_notice_error_ = false;
    }
    data_found_ = data_import::Look(exe_dir_);
    Log("data from before: userdata %s, settings %s, %d profiles to copy; answer %d", data_found_.userdata ? "yes" : "no",
        data_found_.settings ? "yes" : "no", data_found_.profiles, int(data_import::Asked()));
    if (data_found_.Any() && data_import::Asked() == data_import::Answer::kNone && !installing_) {
      OfferDataImport(true);
      profiles_wait_import_ = true;
    }
  }
  if (!installing_) {
    // The profiles first: the achievements' unlocks may be the profile's (page_profile.cpp).
    if (!profiles_wait_import_) {
      LoadProfiles();
      profiles_loaded_ = true;
    }
    LoadAchievements();
  }
  old_pages_ = std::wstring(GetCommandLineW()).find(L"--launcher_old_pages") != std::wstring::npos;
  // Updates: what an update left is cleaned up, and a new version is looked for if allowed.
  update_url_ = CommandLineValue(L"--launcher_update_url=");
  if (update_url_.empty()) {
    update_url_ = game::kReleasesApi;
  }
  // Under RecompLauncher it installs and updates the game: no check, no Updates page (an empty URL is no updates).
  if (!ModuleOn(gxnova::Module::kUpdates)) {
    update_url_.clear();
  }
  updated_from_ = CommandLineValue(L"--launcher_updated_from=");
  CleanUpAfterUpdate(exe_dir_);
  if (!installing_ && settings_.o.check_updates && !update_url_.empty()) {
    CheckForUpdatesNow();
  }
  // PLAY has the focus from the first frame (ImGui::SetItemDefaultFocus in PlayPage does not show it).
  focus_page_ = true;
}

void App::OfferDataImport(bool at_start) {
  AskConfirm(t_.gx_data_title, t_.gx_data_text, t_.gx_data_action, [this] { DoDataImport(); }, Icon::kDrive);
  confirm_.cancel_label = t_.gx_not_now;
  // Not now: the profiles are read then (a first one asked for if the store has none).
  confirm_.decline = [this, at_start] {
    if (at_start) data_import::Decline();
    profiles_wait_import_ = false;
  };
}

void App::DoDataImport() {
  if (data_import_stage_ != DataImportStage::kNone) return;
  // The dialog stays, saying what runs (the move is on a thread: a store with many profiles takes a moment), with no
  // buttons until it is done.
  confirm_ = ConfirmDialog{};
  confirm_.open = true;
  confirm_.title = t_.gx_data_working_title;
  confirm_.text = t_.gx_data_working_text;
  confirm_.icon = Icon::kDrive;
  confirm_.buttons = 0;
  confirm_.busy = true;
  data_import_stage_ = DataImportStage::kWorking;
  data_import_started_ = std::chrono::steady_clock::now();
  const std::filesystem::path exe_dir = exe_dir_;
  data_import_task_ = std::async(std::launch::async, [exe_dir] { return data_import::MoveAndImport(exe_dir); });
}

void App::PollDataImport() {
  constexpr auto kWorkingAtLeast = std::chrono::seconds(2);
  if (data_import_stage_ == DataImportStage::kWorking && data_import_task_.valid() &&
      std::chrono::steady_clock::now() - data_import_started_ >= kWorkingAtLeast &&
      data_import_task_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    data_import_result_ = data_import_task_.get();
    data_found_ = data_import::Look(exe_dir_);
    if (!data_import_result_.ok) {
      // What was moved is in place; the profiles as they are now. The dialog says why, and closes.
      data_import_stage_ = DataImportStage::kNone;
      profiles_wait_import_ = false;
      char text[512];
      std::snprintf(text, sizeof(text), t_.gx_data_failed, data_import_result_.error.c_str());
      confirm_ = ConfirmDialog{};
      confirm_.open = true;
      confirm_.title = t_.gx_data_failed_title;
      confirm_.text = text;
      confirm_.action = t_.close;
      confirm_.buttons = 1;
      return;
    }
    // Done: what came, and the launcher's new start in a few seconds (or at once with A).
    data_import_stage_ = DataImportStage::kDone;
    data_restart_at_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    confirm_ = ConfirmDialog{};
    confirm_.open = true;
    confirm_.title = t_.gx_data_ready_title;
    confirm_.icon = Icon::kCheck;
    confirm_.action = t_.gx_restart_now;
    confirm_.buttons = 1;
    confirm_.accept = [this] { RestartForImport(); };
  }
  if (data_import_stage_ == DataImportStage::kDone) {
    const auto left = data_restart_at_ - std::chrono::steady_clock::now();
    const int seconds = std::max(0, int(std::chrono::ceil<std::chrono::seconds>(left).count()));
    char text[512];
    std::snprintf(text, sizeof(text), t_.gx_data_ready_text, data_import_result_.profiles, data_import_result_.moved,
                  seconds);
    confirm_.text = text;
    if (left <= std::chrono::steady_clock::duration::zero()) RestartForImport();
  }
}

void App::RestartForImport() {
  if (result_ == Result::kRestart) return;
  Log("data from before: the launcher starts again to read it");
  // The settings of before, read again (the launcher saves its own when it closes), then a new start: the profiles, the
  // DLC, the packs and the imports as the moved data has them.
  settings_ = LoadSettings(exe_dir_);
  restart_plain_ = true;
  result_ = Result::kRestart;
}

bool App::RefusePlayWithoutSetup() {
  if (!setup_missing_) return false;
  if (GameInstalled(exe_dir_)) {
    setup_missing_ = false;  // set up meanwhile
    return false;
  }
  Log("Play: the game is not set up (RecompLauncher's Set Up)");
  result_ = Result::kNone;
  start_error_ = t_.gx_setup_missing;
  start_error_code_.clear();
  return true;
}

bool App::Busy() const {
  Update::State update = update_.Get().state;
  bool updating = update == Update::State::kDownloading || update == Update::State::kVerifying ||
                  update == Update::State::kInstalling;
  // focus_page_ waits for the page, which the first run's screens do not draw.
  return listen_bind_ >= 0 || pad_listen_ >= 0 || song_listen_ >= 0 || whammy_cal_.step != WhammyCalibration::kOff ||
         FocusRequested() ||
         Animating() || BackdropBusy() ||
         (focus_page_ && !installing_ && profile_dialog_ == ProfileDialog::kNone) || controls_focus_mapping_ ||
         std::chrono::steady_clock::now() < notice_until_ || achievements_loading_.valid() ||
         std::chrono::steady_clock::now() < settings_moving_until_ ||
         profile_games_loading_.valid() ||
         game_running_ || update_check_.valid() || updating || dlc_scan_.valid() || dlc_listing_.valid() ||
         dlc_freeing_.valid() || dlc_free_confirm_ || dlc_search_.valid() ||
         dlc_install_.Get().state == DlcInstall::State::kRunning || mic_meter_.stream || midi_ || preparing_ ||
         mod_packs_scan_.valid() || mod_pack_adding_.valid() ||
         mod_pack_preparation_.Get().state == ModPackPreparation::State::kRunning ||
         !module_->BusyWith().empty() ||
         launcher::GameInputStatus() == launcher::GameInputState::kInstalling ||
         (installing_ && (iso_check_.valid() || extraction_.Get().state == Extraction::State::kRunning)) ||
         data_import_stage_ != DataImportStage::kNone;
}

bool App::Progressing() const { return module_->Progressing(); }

std::string App::BusyReasons() const {
  Update::State update = update_.Get().state;
  std::string reasons;
  auto add = [&reasons](bool on, const char* name) {
    if (on) reasons += std::string(reasons.empty() ? "" : ", ") + name;
  };
  add(listen_bind_ >= 0 || pad_listen_ >= 0 || song_listen_ >= 0, "a key being assigned");
  add(whammy_cal_.step != WhammyCalibration::kOff, "the whammy calibration");
  add(FocusRequested(), "a focus request");
  add(Animating() || BackdropBusy(), "an animation");
  add(focus_page_ && !installing_, "the page's focus");
  add(controls_focus_mapping_, "the controls' focus");
  add(std::chrono::steady_clock::now() < notice_until_, "a notice");
  add(std::chrono::steady_clock::now() < settings_moving_until_, "the Settings rows moving");
  add(achievements_loading_.valid(), "the achievements' reading");
  add(profile_games_loading_.valid(), "the profile's games");
  add(game_running_, "the game");
  add(update_check_.valid(), "the update check");
  add(update == Update::State::kDownloading || update == Update::State::kVerifying ||
          update == Update::State::kInstalling,
      "an update");
  add(dlc_scan_.valid() || dlc_listing_.valid() || dlc_freeing_.valid() || dlc_free_confirm_ || dlc_search_.valid() ||
          dlc_install_.Get().state == DlcInstall::State::kRunning,
      "the DLC");
  add(mod_packs_scan_.valid() || mod_pack_adding_.valid() ||
          mod_pack_preparation_.Get().state == ModPackPreparation::State::kRunning,
      "the mod packs");
  for (const char* name : module_->BusyWith()) add(true, name);
  add(mic_meter_.stream != nullptr, "the microphone's meter");
  add(midi_ != nullptr, "a MIDI kit's page");
  add(preparing_, "compiling shaders");
  add(launcher::GameInputStatus() == launcher::GameInputState::kInstalling, "GameInput's installer");
  add(installing_ && (iso_check_.valid() || extraction_.Get().state == Extraction::State::kRunning), "the install");
  add(data_import_stage_ != DataImportStage::kNone, "the data move");
  return reasons;
}

void App::LoadAchievements() {
  achievements_requested_ = true;
  std::filesystem::path exe_dir = exe_dir_;
  uint32_t language = language_;
  bool ask_icon = !game_icon_asked_ && game_icon_ == ImTextureID_Invalid;
  game_icon_asked_ = true;
  achievements_loading_ = std::async(std::launch::async, [exe_dir, language, ask_icon] {
    AchievementsRead read;
    read.list = launcher::LoadAchievements(exe_dir, language);
    read.icon = FindGameIcon(exe_dir);
    if ((!read.list || (!read.icon && ask_icon)) && WriteAchievementList(exe_dir)) {
      read.list = launcher::LoadAchievements(exe_dir, language);
      read.icon = FindGameIcon(exe_dir);
    }
    return read;
  });
}

void App::PollAchievements() {
  if (achievement_list_copy_.valid() &&
      achievement_list_copy_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    if (achievement_list_copy_.get() && profile_games_.empty() && store_.Current()) {
      LoadProfileGames();
    }
  }
  if (!achievements_loading_.valid() ||
      achievements_loading_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
    return;
  }
  AchievementsRead read = achievements_loading_.get();
  if (achievements_reload_) {
    achievements_reload_ = false;
    LoadAchievements();
  }
  if (read.icon) {
    SetGameIcon(std::move(*read.icon));
  }
  if (std::optional<Achievements>& list = read.list) {
    ReleaseAchievementIcons();
    achievements_ = std::move(list);
    achievement_icons_.assign(achievements_->items.size(), ImTextureID_Invalid);
    // The list for the other launchers, maybe just written by the game: copied on a thread (with its icons it took the
    // window 1.7 s after the data move, the launcher's first frame left on screen at its first size).
    if (store_.Current() && !achievement_list_copy_.valid()) {
      achievement_list_copy_ = std::async(std::launch::async, [store = store_, from = AchievementsFolder(exe_dir_)] {
        return profiles::CopyAchievementList(store, game::kTitleId, from);
      });
    }
  }
}

ImTextureID App::AchievementIcon(size_t index) {
  if (!achievements_ || index >= achievement_icons_.size()) {
    return ImTextureID_Invalid;
  }
  Achievement& a = achievements_->items[index];
  if (achievement_icons_[index] == ImTextureID_Invalid && !a.icon.empty()) {
    achievement_icons_[index] = ui::gfx::CreateTexture(a.icon.data(), a.icon_width, a.icon_height);
    a.icon.clear();  // on the GPU now
    a.icon.shrink_to_fit();
  }
  return achievement_icons_[index];
}

void App::ReleaseAchievementIcons() {
  for (ImTextureID& texture : achievement_icons_) {
    ui::gfx::DestroyTexture(texture);
    texture = ImTextureID_Invalid;
  }
}

void App::ReleaseTextures() {
  ReleaseBackdrop();
  ReleaseAchievementIcons();
  ui::gfx::DestroyTexture(game_icon_);
  game_icon_ = ImTextureID_Invalid;
  module_->ReleaseTextures();
  for (ProfileGame& game : profile_games_) {
    ui::gfx::DestroyTexture(game.picture);
    game.picture = ImTextureID_Invalid;
  }
}

void App::SetGameIcon(GameIcon icon) {
  if (game_icon_ == ImTextureID_Invalid) {
    game_icon_ = ui::gfx::CreateTexture(icon.picture.pixels.data(), icon.picture.width, icon.picture.height);
  }
  game_icon_png_ = std::move(icon.png);
  // For the other launchers (once there is a store: RegisterThisGame writes it when the first profile makes one).
  if (store_.found && !store_.read_only) {
    profiles::SaveGameIcon(store_, game::kTitleId, game_icon_png_);
  }
}

void App::GameLogo(const ImRect& rect, float mark_size) {
  float rounding = game::kBrandRound ? 20.0f : 8.0f;
  if (game_icon_ != ImTextureID_Invalid) {
    DrawRoundedTexture(game_icon_, rect, rounding);
    StrokeRect(rect, Fade(col::kText, 0.08f), rounding);
    return;
  }
  FillRect(rect, col::kAccent, rounding);
  DrawIcon(Icon::kBrand, ImVec2(rect.GetCenter().x - Px(mark_size) * 0.5f, rect.GetCenter().y - Px(mark_size) * 0.5f),
           mark_size, col::kOnAccent, 2.0f);
}

void App::Changed() {
  static bool reported = false;
  if (!SaveOptions(settings_) && !reported) {
    reported = true;
    char text[512];
    std::snprintf(text, sizeof(text), t_.save_failed, game::kOptionsFile);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, game::kLauncherName, text, nullptr);
  }
}

void App::SetLanguage(uint32_t language) {
  language_ = language;
  t_ = TextsFor(language);
  // The achievements' names and descriptions are read in the launcher's language where the game has it.
  if (achievements_loading_.valid()) {
    achievements_reload_ = true;
  } else if (achievements_requested_) {
    LoadAchievements();
  }
  if (store_.Current()) {
    LoadProfileGames();
  }
}

const Release* App::NewerRelease() const {
  return updates_ ? updates_->Newer(Version::Parse(kVersion), settings_.o.beta_updates) : nullptr;
}

void App::CheckForUpdatesNow() {
  if (update_check_.valid() || update_url_.empty()) return;
  std::string url = update_url_;
  update_check_ = std::async(std::launch::async, [url] { return CheckForUpdates(url); });
}

void App::PollUpdates() {
  if (update_check_.valid() && update_check_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    updates_ = update_check_.get();
    if (updates_->ok) {
      settings_.o.last_update_check = int64_t(std::time(nullptr));
      Changed();
    }
  }
  // Installed: main.cpp starts the new launcher.
  if (update_.Get().state == Update::State::kDone && result_ == Result::kNone) {
    result_ = Result::kRestart;
  }
}

std::string App::UpdatedFromArgument() const {
  if (restart_plain_) return {};
  return std::string("--launcher_updated_from=") + kVersion;
}

void App::GameStarted() {
  result_ = Result::kNone;
  CloseMicMeter();
  game_running_ = true;
  game_exit_code_ = 0;
  start_error_.clear();
  cancel_start_ = false;
  profile_notice_.clear();
  // The profile the game runs with was used now.
  if (profiles::Profile* profile = store_.Find(store_.current); profile && !store_.read_only) {
    profile->last_used = std::chrono::duration_cast<std::chrono::seconds>(
                             std::chrono::system_clock::now().time_since_epoch()).count();
    profiles::SaveProfile(store_, *profile);
  }
  BeginSession();
}

void App::StartFailed(std::string why, std::string code) {
  start_error_ = std::move(why);
  start_error_code_ = std::move(code);
}

void App::GameExited(uint32_t exit_code) {
  result_ = Result::kNone;
  game_running_ = false;
  cancel_start_ = false;
  game_exit_code_ = exit_code;
  // The game's own rows as the game left them in the options file (its in-game menu changes them while it runs).
  ReloadGameRows(settings_);
  CountSession(true);
  Navigate(Page::kPlay, false);
  focus_page_ = true;
  // The game may have unlocked some, or written the list for the first time; the profile pages show the new time.
  LoadAchievements();
  LoadProfileGames();
}

std::string ModulesOffText() {
  static const char* const kNames[] = {"updates", "disc install", "shader preparation", "save backups",
                                       "GameInput install", "data move"};
  static_assert(std::size(kNames) == size_t(gxnova::Module::kCount));
  std::string text;
  for (int i = 0; i < int(gxnova::Module::kCount); ++i) {
    if (!ModuleOn(gxnova::Module(i))) text += std::string(text.empty() ? "" : ", ") + kNames[i];
  }
  return text.empty() ? "none" : text;
}

const char* PageName(Page page) {
  static const char* const kNames[] = {
      "Play",           "DLC",           "Achievements",      "Mods: Import",    "Mods: Highway",
      "Mods: Gameplay", "Mods: Hit window", "Mods: Stage",   "Mods: Sound",       "Mods: Tools",     "Mods: Packs",
      "Mods: Characters", "Mods: Instruments",
      "Custom: Characters", "Custom: Songs",
      "Controls",
      "Settings: Display",
      "Settings: Graphics", "Settings: Effects", "Settings: Audio", "Settings: Game", "Settings: Online",
      "Settings: Updates", "Settings: Saves",
      "Profiles",       "Profile",       "Profile: a game",   "Profile: edit",
      "DLC: Import",    "DLC: a game",   "DLC: Custom",   "DLC: Custom characters", "DLC: Custom songs",
      "DLC: Setlist Manager"};
  static_assert(std::size(kNames) == size_t(Page::kCount));
  return page < Page::kCount ? kNames[int(page)] : "?";
}

void App::WaitForTasks() {
  WaitLogged(achievements_loading_, "the achievements' reading");
  WaitLogged(data_import_task_, "the data move");
  WaitLogged(achievement_list_copy_, "the achievements' list for the other launchers");
  WaitLogged(update_check_, "the update check");
  WaitLogged(iso_check_, "the ISO check");
  WaitLogged(dlc_scan_, "the DLC folder's reading");
  WaitLogged(dlc_freeing_, "the DLC copies' removal");
  WaitLogged(dlc_search_, "the DLC search");
  WaitLogged(dlc_listing_, "the installed DLC's listing");
  WaitLogged(profile_games_loading_, "the profile's games");
  WaitLogged(mod_packs_scan_, "the Mods folder's reading");
  WaitLogged(mod_pack_adding_, "a mod pack's addition");
  module_->WaitForTasks();
  // A preparation stops between its reads and writes, its file left unwritten.
  if (mod_pack_preparation_.Get().state == ModPackPreparation::State::kRunning) {
    Log("closing: a mod pack's preparation cancelled");
    mod_pack_preparation_.Cancel();
  }
}

void App::Navigate(Page page, bool focus) {
  // The other screens are being redrawn (old_pages_).
  if (!IsBoardPage(page) && !old_pages_) return;
  if (page == Page::kOnline) page = Page::kGame;  // GXNova's Settings: under General
  // GXNova's Customize tab: its sections' new homes.
  if (!old_pages_ && IsModsPage(page)) {
    if (page == Page::kModsImport) page = mods_last_;
    if (page == Page::kModsSound) page = Page::kModsGameplay;
    if (page == Page::kModsTools) page = Page::kGame;
    if (page == Page::kModsCharacters || page == Page::kModsInstruments) page = Page::kDlcImport;
  }
  StopListening();
  SetRowEditing(0);
  // Settings > Saves: the profile's backups read again each time it opens (another profile may be current).
  if (page == Page::kSaves && page_ != page) backups_loaded_ = false;
  page_ = page;
  // GXNova's Settings: its chosen row takes the focus however the page opened (shown only for a controller), so
  // that the keys reach its rows after a click.
  if (focus || IsSettingsPage(page)) {
    focus_page_ = true;
  }
}

void App::UseGlyphsOf(SDL_GamepadType type) {
  glyphs_chosen_ = true;
  switch (type) {
    case SDL_GAMEPAD_TYPE_PS3:
      glyph_style_ = ui::GlyphStyle::kPlayStation;
      view_label_ = "Select";
      break;
    case SDL_GAMEPAD_TYPE_PS4:
      glyph_style_ = ui::GlyphStyle::kPlayStation;
      view_label_ = "Share";
      break;
    case SDL_GAMEPAD_TYPE_PS5:
      glyph_style_ = ui::GlyphStyle::kPlayStation;
      view_label_ = "Create";
      break;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
      glyph_style_ = ui::GlyphStyle::kNintendo;
      view_label_ = "\xE2\x88\x92";  // the Switch's minus
      break;
    default:
      glyph_style_ = ui::GlyphStyle::kXbox;
      view_label_ = type == SDL_GAMEPAD_TYPE_XBOXONE ? "View" : "Back";
      break;
  }
}

void App::BoardPage(ImVec2 size) {
  Board board(size);
  const ImRect window = BoardWindow(size);
  PageBackground(window);
  switch (page_) {
    case Page::kAchievements:
      AchievementsPage(window);
      break;
    case Page::kProfiles:
      ProfilesPage(window);
      break;
    case Page::kProfile:
      ProfilePage(window);
      break;
    case Page::kProfileGame:
      ProfileGamePage(window);
      break;
    case Page::kProfileEdit:
      ProfileEditPage(window);
      break;
    default:
      if (IsSettingsPage(page_)) SettingsBoard(window);
      if (IsModsPage(page_)) SettingsBoard(window);
      if (page_ == Page::kControls) ControlsBoard(window);
      if (IsDlcPage(page_)) DlcBoard(window);
      break;
  }
  TopBar(window);
  if (!confirm_.open && !game_running_ && profile_dialog_ == ProfileDialog::kNone) {
    PageBar(window, 72.0f, 30.0f, false);
  }
}

void App::Frame(ImVec2 size) {
  // The on-screen keyboard (ui/keyboard.h): read before the page, which then gets no input. Not with a guitar, whose
  // tilt rests on a trigger.
  if (KeyboardOpen()) {
    if (game_running_) {
      CloseKeyboard();
    } else {
      KeyboardBeginFrame(ConnectedDevice().kind != 1);
    }
  }
  FrameContents(size);
  // Over every window: the page fading in after it changed (launcher 3.18), then the focus outline (ui.h), which slides
  // from the item that had the focus. Not over "Starting the game…".
  if (!game_running_) {
    DrawFade(page_rect_, col::kBackground);
    KeyboardEndFrame(size, {t_.hint_select, t_.keyboard_erase, t_.keyboard_space, t_.keyboard_shift,
                            t_.keyboard_symbols, t_.keyboard_cursor, t_.keyboard_done, t_.cancel});
    DrawFocusFrame();
  }
}

void App::FrameContents(ImVec2 size) {
  // The row being changed as the frame begins: drawn, a row that lost the focus to ImGui's own cancel (B, before the
  // launcher reads B below) stops being changed.
  editing_at_start_ = EditingRowId();
  if (focus_next_frame_) {
    focus_next_frame_ = false;
    focus_page_ = true;
  }
  // ImGui's navigation must not take X (Square) held as its window switcher: the launcher's X is its own.
  GImGui->ConfigNavWindowingWithGamepad = false;
  if (!glyphs_chosen_) {
    int count = 0;
    SDL_JoystickID* pads = Gamepads(&count);
    if (pads && count > 0) {
      UseGlyphsOf(SDL_GetGamepadTypeForID(pads[0]));
      glyphs_chosen_ = false;  // a connected controller's until an input says which
    } else {
      glyph_style_ = ui::GlyphStyle::kKeyboard;
    }
    SDL_free(pads);
  }
  // Settings > General's on-screen buttons (GXNova): a controller's as Xbox's or PlayStation's, whatever it is; the
  // keyboard's keys stay.
  if (settings_.o.ui_glyphs != 0 && glyph_style_ != ui::GlyphStyle::kKeyboard) {
    const bool xbox = settings_.o.ui_glyphs == 1;
    const bool same = (glyph_style_ == ui::GlyphStyle::kXbox) == xbox && glyph_style_ != ui::GlyphStyle::kNintendo;
    ui::SetGlyphStyle(xbox ? ui::GlyphStyle::kXbox : ui::GlyphStyle::kPlayStation,
                      same ? view_label_ : xbox ? "View" : "Create");
  } else {
    ui::SetGlyphStyle(glyph_style_, view_label_);
  }
  PollDataImport();
  PollAchievements();
  PollProfileGames();
  PollUpdates();
  PollDlc();
  PollModPacks();
  module_->Poll();
  ImGuiViewport* viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(viewport->Pos);
  ImGui::SetNextWindowSize(size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::Begin("##launcher", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus |
                   ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::PopStyleVar(3);

  // A hint clicked in the last frame: A's presses what has the focus (the profile's form and the first run take it as
  // their main button).
  hint_now_ = hint_next_;
  hint_next_ = false;
  if (installing_) {
    header_items_.clear();
    header_focus_ = 0;
  }
  // "Compiling shaders" first: it runs after Play, and its poll is what starts the game.
  // Both screens ask too (Quit, Donate's browser: AskConfirm), so the confirmation is drawn after them as after the
  // pages (launcher 3.35.1: until then the first run's Quit opened a dialog that was never drawn, and the launcher
  // waited for it, its footer showing the dialog's keys).
  if (preparing_) {
    PreparingScreen(size);
    ImGui::End();
    ConfirmWindow(size);
    return;
  }
  if (installing_) {
    InstallScreen(size);
    ImGui::End();
    ConfirmWindow(size);
    return;
  }
  // After the first run: the profiles (a first profile to make, this installation's saves).
  if (!profiles_loaded_ && !profiles_wait_import_) {
    profiles_loaded_ = true;
    LoadProfiles();
  }

  ImVec2 origin = viewport->Pos;
  // GXNova's screens draw their own background; under the older pages the whole art, faint (launcher 3.35).
  const bool board = IsBoardPage(page_);
  if (!board) {
    BackgroundFaint(size);
  }
  float header_height = Snap(Px(72.0f));
  float footer_height = Snap(Px(52.0f));
  ImRect main(ImVec2(origin.x, origin.y + header_height), ImVec2(origin.x + size.x, origin.y + size.y - footer_height));
  page_rect_ = board ? ImRect(origin, ImVec2(origin.x + size.x, origin.y + size.y)) : main;
  // Another page (the Settings tab's categories count as one): it fades in.
  if (int key = IsSettingsPage(page_)  ? int(Page::kDisplay)
                : IsModsPage(page_)    ? int(Page::kModsImport)
                : IsCustomPage(page_)  ? int(Page::kCustomCharacters)
                : IsDlcPage(page_) && page_ != Page::kDlcImportGame && page_ != Page::kDlcCustomCharacters &&
                                       page_ != Page::kDlcCustomSongs ? int(Page::kDlc)
                                       : int(page_);
      key != fade_key_) {
    if (fade_key_ >= 0) StartFade();
    fade_key_ = key;
  }
  page_focus_ = 0;
  back_focus_ = 0;
  if (board) {
    header_items_.clear();
    header_focus_ = 0;
  }
  if (HintClicked(HintKey::kA) && board && page_ != Page::kProfileEdit) {
    const ImGuiContext& g = *GImGui;
    ImGui::ActivateItemByID(g.NavId && g.NavCursorVisible ? g.NavId : last_page_focus_);
  }
  CaptureFirstItem();
  const Page drawn = page_;
  switch (page_) {
    case Page::kPlay:
      HomePage(size);
      break;
    case Page::kAchievements:
    case Page::kProfiles:
    case Page::kProfile:
    case Page::kProfileGame:
    case Page::kProfileEdit:
      BoardPage(size);
      break;
    case Page::kDlc:
    case Page::kDlcImport:
    case Page::kDlcImportGame:
    case Page::kDlcCustom:
    case Page::kDlcCustomCharacters:
    case Page::kDlcCustomSongs:
    case Page::kDlcSetlistManager:
      if (board) {
        BoardPage(size);
      } else {
        DlcPage(main);
      }
      break;
    case Page::kControls:
      if (old_pages_) {
        ControlsPage(main);
      } else {
        BoardPage(size);
      }
      break;
    case Page::kModsImport:
    case Page::kModsHighway:
    case Page::kModsGameplay:
    case Page::kModsTiming:
    case Page::kModsStage:
    case Page::kModsSound:
    case Page::kModsTools:
    case Page::kModsPacks:
    case Page::kModsCharacters:
    case Page::kModsInstruments:
      if (board) {
        BoardPage(size);
      } else {
        SettingsPage(main);
      }
      break;
    case Page::kCustomCharacters:
    case Page::kCustomSongs:
      SettingsPage(main);
      break;
    case Page::kDisplay:
    case Page::kGraphics:
    case Page::kEffects:
    case Page::kAudio:
    case Page::kGame:
    case Page::kOnline:
    case Page::kUpdates:
    case Page::kSaves:
      BoardPage(size);
      break;
    case Page::kCount:
      break;
  }
  // The microphone's level meter records only while its rows show.
  if (mic_meter_frame_ != ImGui::GetFrameCount()) {
    CloseMicMeter();
  }
  if (midi_ && midi_frame_ != ImGui::GetFrameCount()) {
    CloseMidi();
  }
  // The control a controller enters the page on: the page's choice (PLAY), or its first.
  ImGuiID first = CapturedFirstItem();
  if (!page_focus_) {
    page_focus_ = first;
  }
  last_page_focus_ = page_focus_;

  // GXNova's screens have their bars already, in the same window.
  if (!board) {
    Chrome(size);
  }

  ImGuiContext& g = *GImGui;
  // Up from the page's top (nothing above in the page) reaches the header, at its current tab; down from the header
  // with nothing found goes back to the page's control. ImGui does not score the header's controls from the page's,
  // nor the page's from the header's (sibling windows).
  if (g.NavMoveScoringItems && g.NavMoveResultLocal.ID == 0 && g.NavMoveResultLocalVisible.ID == 0 &&
      g.NavMoveResultOther.ID == 0) {
    bool in_header = std::find(header_items_.begin(), header_items_.end(), g.NavId) != header_items_.end();
    if (g.NavMoveDir == ImGuiDir_Up && !in_header && header_focus_) {
      RequestFocus(header_focus_);
      ImGui::NavMoveRequestCancel();
    } else if (g.NavMoveDir == ImGuiDir_Down && in_header && page_focus_) {
      RequestFocus(page_focus_);
      ImGui::NavMoveRequestCancel();
    }
  }
  // The controller's shortcuts: LB/RB change the tab, Start plays, B goes back to Play (on Play it quits), Y on Play
  // opens Donate. Not while a list is open (B closes it) or a key is being assigned.
  static bool popup_was_open = false;
  bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
  // The controller's buttons are ImGui's state, not events: one just assigned on the Gamepad page still looks
  // pressed. It does nothing until all are up.
  if (pad_release_wait_ && !AnyGamepadButtonDown()) {
    pad_release_wait_ = false;
  }
  if (!popup && !popup_was_open && !Listening() && !pad_release_wait_) {
    if (page_ == Page::kProfile && (Pressed(PadButton::kLB) || Pressed(PadButton::kRB))) {
      profile_tab_ = 1 - profile_tab_;  // the profile's sections, the focus on the new one's first control
      focus_next_frame_ = true;  // once the new section is drawn
    } else if (Pressed(PadButton::kLB)) {
      NextTab(-1);
    } else if (Pressed(PadButton::kRB)) {
      NextTab(1);
    } else if (ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false)) {
      result_ = Result::kPlay;
    } else if (ButtonPressed(PadButton::kView) && store_.Current()) {
      // View (Back, Select): the profiles, as the header's avatar.
      profiles_selected_ = store_.current;
      Navigate(Page::kProfiles, true);
    } else if (page_ == Page::kPlay && !g.NavCursorVisible &&
               (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) {
      // PLAY is the page's default button: Enter plays while no control shows the focus (ImGui would not activate
      // it then).
      result_ = Result::kPlay;
    } else if (board && page_ != Page::kProfileEdit && !g.NavCursorVisible &&
               (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) {
      // As Play on Home: the page's first control, while none shows the focus.
      ImGui::ActivateItemByID(last_page_focus_);
    } else if (Pressed(PadButton::kB)) {
      if (const ImGuiID editing = editing_at_start_) {
        // B ends a row's change (Settings, the microphone, a controller's part), the focus kept on it.
        SetRowEditing(0);
        RequestFocus(editing);
      } else if (back_focus_ && g.NavId != back_focus_) {
        // From a page's list back to its first column (the Settings tab's categories).
        RequestFocus(back_focus_);
        ImGui::SetNavCursorVisible(true);
      } else if (page_ == Page::kPlay) {
        AskQuit();  // launcher 3.22: asked first
      } else {
        // A game's achievements go back to the games.
        if (page_ == Page::kProfileGame) profile_tab_ = 1;
        Navigate(BackPage(), true);
      }
    }
  }
  popup_was_open = popup;

  // When the launcher opens and back from the game: PLAY has the focus, shown when a controller is connected, so
  // that A (or Enter) plays at once (ImGui activates only an item whose focus is shown).
  // The page drawn this frame's: after a tab changed in it, the next frame's page gives it.
  // A page with nothing to focus (the Play page without the game's files) gives up after 30 frames: the request kept
  // the launcher busy, drawing at the display's rate (launcher 3.11.1).
  // Nor under a dialog, whose own control has it.
  if (focus_page_ && profile_dialog_ == ProfileDialog::kNone && drawn == page_ && (page_focus_ || ++focus_page_wait_ > 30)) {
    if (page_focus_) {
      // Shown when a controller is connected or was used (the page opened with the mouse shows none).
      RequestFocus(page_focus_, gamepad_used_ || SDL_HasGamepad());
      ImGui::SetNavCursorVisible(gamepad_used_ || SDL_HasGamepad());
    }
    focus_page_ = false;
    focus_page_wait_ = 0;
  }

  module_->DrawOverlay();
  ImGui::End();
  ProfileDialogs(size);
  InfoPanelWindow(size);
  TextSheetWindow(size);
  ConfirmWindow(size);
  // Not while a profile dialog waits (its first frame, before its popup takes the input).
  if (profile_dialog_ != ProfileDialog::kNone && result_ == Result::kPlay) {
    result_ = Result::kNone;
  }
  // Not while the Mods folder is read or a pack added: the game would read enabled.txt before the reading cleans it,
  // or mount a pack being replaced. Play waits for them (PollModPacks starts it), the Play page saying so.
  // An import of characters too: its pack is put in place at its end.
  if (result_ == Result::kPlay) module_->PreparePlay();
  if (game::kHasModPacks && result_ == Result::kPlay &&
      (mod_packs_scan_.valid() || mod_pack_adding_.valid() || module_->HoldsPlay())) {
    result_ = Result::kNone;
    if (!play_after_mod_packs_) Log("Play: waiting for the mod packs (the folder's reading or a pack's addition)");
    play_after_mod_packs_ = true;
    profile_notice_ = t_.mod_packs_play_waits;
    profile_notice_error_ = false;
  }
  if (game_running_) {
    StartingOverlay(size);
  }
}

bool App::OnEvent(const SDL_Event& event) {
  // Under the on-screen keyboard the page does not scroll, nor take a file dropped on it.
  if (KeyboardOpen() && (event.type == SDL_EVENT_MOUSE_WHEEL || event.type == SDL_EVENT_DROP_FILE)) {
    return true;
  }
  switch (event.type) {
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
      bool crossed = false;
      if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        // Its first report only records where it rests: a guitar's whammy bar rests fully over.
        const uint64_t key = (uint64_t(event.gaxis.which) << 8) | event.gaxis.axis;
        const bool over = std::abs(int(event.gaxis.value)) > 16000;
        auto it = axes_over_.find(key);
        crossed = it != axes_over_.end() && over && !it->second;
        axes_over_[key] = over;
      }
      const SDL_JoystickID which =
          event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? event.gbutton.which : event.gaxis.which;
      // A button makes its controller the one that navigates. A stick or trigger does not, and only that controller's
      // change the glyphs: a guitar's tilt, on its triggers, crosses this all the time.
      if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        NavigateWith(which);
        mouse_moved_frame_ = -1;
      }
      if ((event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || crossed) && NavigatesWith(which)) {
        gamepad_used_ = true;
        UseGlyphsOf(SDL_GetGamepadTypeForID(which));
      }
      break;
    }
    case SDL_EVENT_MOUSE_MOTION:
      gamepad_used_ = false;
      // Moved by the hand: a window taking the focus reports where the cursor rests, which picks nothing.
      if (event.motion.xrel != 0.0f || event.motion.yrel != 0.0f) mouse_moved_frame_ = ImGui::GetFrameCount();
      break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_KEY_DOWN:
      gamepad_used_ = false;
      if (event.type == SDL_EVENT_KEY_DOWN) mouse_moved_frame_ = -1;
      // The keyboard's keys (not on mouse motion alone: a nudged mouse does not change them).
      glyph_style_ = ui::GlyphStyle::kKeyboard;
      glyphs_chosen_ = true;
      break;
    case SDL_EVENT_DROP_FILE:
      // An ISO dropped on the window, on the first run's ISO step.
      if (installing_ && install_step_ == InstallStep::kChooseIso && event.drop.data) {
        ChooseIso(event.drop.data);
      }
      // A folder dropped on the DLC page: the DLC folder (kFolder), or searched for packages to install (kInstall).
      if (!installing_ && page_ == Page::kDlc && event.drop.data) {
        if constexpr (game::kDlcMode == game::DlcMode::kFolder) {
          ChooseDlcLibrary(event.drop.data);
        } else {
          SearchDlc(event.drop.data);
        }
      }
      // Launcher next: a pack's zip or folder dropped on the Mods tab's Packs section.
      if (!installing_ && page_ == Page::kModsPacks && event.drop.data) {
        AddModPackFrom(event.drop.data, false);
      }
      return true;
    default:
      break;
  }
  return OnKeyCapture(event) || OnPadCapture(event);
}

}  // namespace launcher
