// The launcher's window contents (app.h): the frame (the shell is shell.cpp's), the pages' shared pieces and the
// controller's shortcuts.

#include "app.h"

#include <SDL3/SDL_messagebox.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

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
#include "ui/gfx.h"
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

App::App(Settings settings, uint32_t language)
    : settings_(std::move(settings)),
      t_(TextsFor(language)),
      language_(language),
      exe_dir_(settings_.options_path.parent_path()) {
  // The first run: the game's files are not there yet, or --launcher_first_run asks for it (to install again, or
  // to see it in a development build, whose game falls back to the repository's files).
  installing_ = !GameInstalled(exe_dir_) || std::wstring(GetCommandLineW()).find(L"--launcher_first_run") != std::wstring::npos;
  if (!installing_) {
    // The profiles first: the achievements' unlocks may be the profile's (page_profile.cpp).
    LoadProfiles();
    profiles_loaded_ = true;
    LoadAchievements();
  }
  // Updates: what an update left is cleaned up, and a new version is looked for if allowed.
  update_url_ = CommandLineValue(L"--launcher_update_url=");
  if (update_url_.empty()) {
    update_url_ = game::kReleasesApi;
  }
  updated_from_ = CommandLineValue(L"--launcher_updated_from=");
  CleanUpAfterUpdate(exe_dir_);
  if (!installing_ && settings_.o.check_updates && !update_url_.empty()) {
    CheckForUpdatesNow();
  }
  // PLAY has the focus from the first frame (ImGui::SetItemDefaultFocus in PlayPage does not show it).
  focus_page_ = true;
}

bool App::Busy() const {
  Update::State update = update_.Get().state;
  bool updating = update == Update::State::kDownloading || update == Update::State::kVerifying ||
                  update == Update::State::kInstalling;
  // focus_page_ waits for the page, which the first run's screens do not draw.
  return listen_bind_ >= 0 || pad_listen_ >= 0 || song_listen_ >= 0 || whammy_cal_.step != WhammyCalibration::kOff ||
         FocusRequested() ||
         Animating() ||
         (focus_page_ && !installing_) || controls_focus_mapping_ ||
         std::chrono::steady_clock::now() < notice_until_ || achievements_loading_.valid() ||
         std::chrono::steady_clock::now() < settings_moving_until_ ||
         profile_games_loading_.valid() ||
         game_running_ || update_check_.valid() || updating || dlc_scan_.valid() || dlc_listing_.valid() ||
         dlc_freeing_.valid() || dlc_free_confirm_ || dlc_search_.valid() ||
         dlc_install_.Get().state == DlcInstall::State::kRunning || mic_meter_.stream || preparing_ ||
         mod_packs_scan_.valid() || mod_pack_adding_.valid() ||
         mod_pack_preparation_.Get().state == ModPackPreparation::State::kRunning ||
         character_scan_.valid() || character_import_ || songs_job_ || songs_art_loading_.valid() ||
         (game::kHighwayPreview && page_ == Page::kModsHighway) || (preview_shown_ && page_ == Page::kCustomCharacters) ||
         launcher::GameInputStatus() == launcher::GameInputState::kInstalling ||
         (installing_ && (iso_check_.valid() || extraction_.Get().state == Extraction::State::kRunning));
}

std::string App::BusyReasons() const {
  Update::State update = update_.Get().state;
  std::string reasons;
  auto add = [&reasons](bool on, const char* name) {
    if (on) reasons += std::string(reasons.empty() ? "" : ", ") + name;
  };
  add(listen_bind_ >= 0 || pad_listen_ >= 0 || song_listen_ >= 0, "a key being assigned");
  add(whammy_cal_.step != WhammyCalibration::kOff, "the whammy calibration");
  add(FocusRequested(), "a focus request");
  add(Animating(), "an animation");
  add(focus_page_ && !installing_, "the page's focus");
  add(controls_focus_mapping_, "the controls' focus");
  add(std::chrono::steady_clock::now() < notice_until_, "a notice");
  add(std::chrono::steady_clock::now() < settings_moving_until_, "the Settings rows moving");
  add(achievements_loading_.valid(), "the achievements' reading");
  add(profile_games_loading_.valid(), "the profile's games");
  add(game_running_, "the game");
  add(game::kHighwayPreview && page_ == Page::kModsHighway, "the highway's preview");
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
  add(character_scan_.valid() || character_import_, "the imported characters");
  add(mic_meter_.stream != nullptr, "the microphone's meter");
  add(preparing_, "compiling shaders");
  add(launcher::GameInputStatus() == launcher::GameInputState::kInstalling, "GameInput's installer");
  add(installing_ && (iso_check_.valid() || extraction_.Get().state == Extraction::State::kRunning), "the install");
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
    // The list for the other launchers, maybe just written by the game.
    if (store_.Current() && profiles::CopyAchievementList(store_, game::kTitleId, AchievementsFolder(exe_dir_)) &&
        profile_games_.empty()) {
      LoadProfileGames();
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
  ReleaseAchievementIcons();
  ui::gfx::DestroyTexture(game_icon_);
  game_icon_ = ImTextureID_Invalid;
  if (songs_art_ != ImTextureID_Invalid) ui::gfx::DestroyTexture(songs_art_);
  songs_art_ = ImTextureID_Invalid;
  songs_art_shown_ = "-";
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
  return std::string("--launcher_updated_from=") + kVersion;
}

void App::GameStarted() {
  result_ = Result::kNone;
  CloseMicMeter();
  game_running_ = true;
  game_exit_code_ = 0;
  profile_notice_.clear();
  // The profile the game runs with was used now.
  if (profiles::Profile* profile = store_.Find(store_.current); profile && !store_.read_only) {
    profile->last_used = std::chrono::duration_cast<std::chrono::seconds>(
                             std::chrono::system_clock::now().time_since_epoch()).count();
    profiles::SaveProfile(store_, *profile);
  }
  BeginSession();
}

void App::GameExited(uint32_t exit_code) {
  result_ = Result::kNone;
  game_running_ = false;
  game_exit_code_ = exit_code;
  CountSession(true);
  Navigate(Page::kPlay, false);
  focus_page_ = true;
  // The game may have unlocked some, or written the list for the first time; the profile pages show the new time.
  LoadAchievements();
  LoadProfileGames();
}

void App::StartingOverlay(ImVec2 size) {
  // A window over the page, which takes no input (main.cpp does not pass it any meanwhile).
  ImVec2 origin = ImGui::GetMainViewport()->Pos;
  ImGui::SetNextWindowPos(origin);
  ImGui::SetNextWindowSize(size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::Begin("##starting", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav);
  ImGui::PopStyleVar(2);
  ImDrawList* draw = ImGui::GetWindowDrawList();
  draw->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), Fade(col::kBackground, 0.88f));
  constexpr Type kText{Font::kSemiBold, 18};
  ImVec2 center(origin.x + size.x * 0.5f, origin.y + size.y * 0.5f);
  // A spinning arc above the text.
  float radius = Px(18.0f);
  ImVec2 spinner(center.x, center.y - Px(28.0f));
  float start = float(ImGui::GetTime()) * 5.0f;
  draw->PathArcTo(spinner, radius, 0.0f, 6.2831853f, 48);
  draw->PathStroke(col::kTrack, ImDrawFlags_None, Px(3.0f));
  draw->PathArcTo(spinner, radius, start, start + 1.9f, 24);
  draw->PathStroke(col::kAccent, ImDrawFlags_None, Px(3.0f));
  ImVec2 text_size = MeasureText(kText, t_.starting_game);
  ImVec2 text_pos(Snap(center.x - text_size.x * 0.5f), Snap(spinner.y + radius + Px(22.0f)));
  DrawLabel(kText, text_pos, col::kText, t_.starting_game);
  ImGui::End();
}

const char* PageName(Page page) {
  static const char* const kNames[] = {
      "Play",           "DLC",           "Achievements",      "Mods: Import",    "Mods: Highway",
      "Mods: Gameplay", "Mods: Stage",   "Mods: Sound",       "Mods: Tools",     "Mods: Packs",
      "Mods: Characters", "Mods: Instruments",
      "Custom: Characters", "Custom: Songs",
      "Controls",
      "Settings: Display",
      "Settings: Graphics", "Settings: Effects", "Settings: Audio", "Settings: Game", "Settings: Online",
      "Settings: Updates",
      "Profiles",       "Profile",       "Profile: a game",   "Profile: edit"};
  static_assert(std::size(kNames) == size_t(Page::kCount));
  return page < Page::kCount ? kNames[int(page)] : "?";
}

void App::WaitForTasks() {
  auto wait = [](auto& future, const char* name) {
    if (!future.valid() || future.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      return;
    }
    Log("closing: waiting for %s", name);
    auto start = std::chrono::steady_clock::now();
    future.wait();
    Log("closing: %s done after %.1f s", name,
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
  };
  wait(achievements_loading_, "the achievements' reading");
  wait(update_check_, "the update check");
  wait(iso_check_, "the ISO check");
  wait(dlc_scan_, "the DLC folder's reading");
  wait(dlc_freeing_, "the DLC copies' removal");
  wait(dlc_search_, "the DLC search");
  wait(dlc_listing_, "the installed DLC's listing");
  wait(profile_games_loading_, "the profile's games");
  wait(mod_packs_scan_, "the Mods folder's reading");
  wait(mod_pack_adding_, "a mod pack's addition");
  wait(character_scan_, "the imported characters' reading");
  // An import stops between two looks, nothing of it left in the Mods folder.
  if (character_import_) {
    Log("closing: the characters' import cancelled");
    character_import_->cancel = true;
    wait(character_import_->result, "the characters' import");
  }
  // So does a scan of Clone Hero's songs, the library left as it was.
  if (songs_job_) {
    Log("closing: the scan of Clone Hero's songs cancelled");
    songs_job_->cancel = true;
    wait(songs_job_->result, "the scan of Clone Hero's songs");
  }
  wait(songs_art_loading_, "an album picture's reading");
  // A preparation stops between its reads and writes, its file left unwritten.
  if (mod_pack_preparation_.Get().state == ModPackPreparation::State::kRunning) {
    Log("closing: a mod pack's preparation cancelled");
    mod_pack_preparation_.Cancel();
  }
}

void App::Navigate(Page page, bool focus) {
  StopListening();
  SetRowEditing(0);
  page_ = page;
  if (focus) {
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

void App::Frame(ImVec2 size) {
  FrameContents(size);
  // Over every window: the page fading in after it changed (launcher 3.18), then the focus outline (ui.h), which slides
  // from the item that had the focus. Not over "Starting the game…".
  if (!game_running_) {
    DrawFade(page_rect_, col::kBackground);
    DrawFocusFrame();
  }
}

void App::FrameContents(ImVec2 size) {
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
  ui::SetGlyphStyle(glyph_style_, view_label_);
  PollAchievements();
  PollProfileGames();
  PollUpdates();
  PollDlc();
  PollModPacks();
  PollCharacters();
  PollCloneHero();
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
  if (!profiles_loaded_) {
    profiles_loaded_ = true;
    LoadProfiles();
  }

  ImVec2 origin = viewport->Pos;
  // The art in full under Play; under the other pages the whole art, faint (launcher 3.35).
  if (page_ == Page::kPlay) {
    Background(size, 0.0f);
  } else {
    BackgroundFaint(size);
  }
  float header_height = Snap(Px(72.0f));
  float footer_height = Snap(Px(52.0f));
  ImRect main(ImVec2(origin.x, origin.y + header_height), ImVec2(origin.x + size.x, origin.y + size.y - footer_height));
  page_rect_ = main;
  // Another page (the Settings tab's categories count as one): it fades in.
  if (int key = IsSettingsPage(page_)  ? int(Page::kDisplay)
                : IsModsPage(page_)    ? int(Page::kModsImport)
                : IsCustomPage(page_)  ? int(Page::kCustomCharacters)
                                       : int(page_);
      key != fade_key_) {
    if (fade_key_ >= 0) StartFade();
    fade_key_ = key;
  }
  page_focus_ = 0;
  back_focus_ = 0;
  CaptureFirstItem();
  const Page drawn = page_;
  switch (page_) {
    case Page::kPlay:
      PlayPage(main);
      break;
    case Page::kDlc:
      DlcPage(main);
      break;
    case Page::kAchievements:
      AchievementsPage(main);
      break;
    case Page::kControls:
      ControlsPage(main);
      break;
    case Page::kModsImport:
    case Page::kModsHighway:
    case Page::kModsGameplay:
    case Page::kModsStage:
    case Page::kModsSound:
    case Page::kModsTools:
    case Page::kModsPacks:
    case Page::kModsCharacters:
    case Page::kModsInstruments:
    case Page::kCustomCharacters:
    case Page::kCustomSongs:
    case Page::kDisplay:
    case Page::kGraphics:
    case Page::kEffects:
    case Page::kAudio:
    case Page::kGame:
    case Page::kOnline:
    case Page::kUpdates:
      SettingsPage(main);
      break;
    case Page::kProfiles:
      ProfilesPage(main);
      break;
    case Page::kProfile:
      ProfilePage(main);
      break;
    case Page::kProfileGame:
      ProfileGamePage(main);
      break;
    case Page::kProfileEdit:
      ProfileEditPage(main);
      break;
    case Page::kCount:
      break;
  }
  // The microphone's level meter records only while its rows show.
  if (mic_meter_frame_ != ImGui::GetFrameCount()) {
    CloseMicMeter();
  }
  // The control a controller enters the page on: the page's choice (PLAY), or its first.
  ImGuiID first = CapturedFirstItem();
  if (!page_focus_) {
    page_focus_ = first;
  }

  Chrome(size);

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
    if (page_ == Page::kProfile && (ButtonPressed(PadButton::kLB) || ButtonPressed(PadButton::kRB))) {
      profile_tab_ = 1 - profile_tab_;  // the profile's sections, the focus on the new one's first control
      focus_next_frame_ = true;  // once the new section is drawn
    } else if (ButtonPressed(PadButton::kLB)) {
      NextTab(-1);
    } else if (ButtonPressed(PadButton::kRB)) {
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
    } else if (ButtonPressed(PadButton::kB)) {
      if (AnyRowEditing()) {
        SetRowEditing(0);  // B ends a row's change (Settings, the microphone, a controller's part)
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
  if (focus_page_ && drawn == page_ && (page_focus_ || ++focus_page_wait_ > 30)) {
    if (page_focus_) {
      // Shown when a controller is connected or was used (the page opened with the mouse shows none).
      RequestFocus(page_focus_, gamepad_used_ || SDL_HasGamepad());
      ImGui::SetNavCursorVisible(gamepad_used_ || SDL_HasGamepad());
    }
    focus_page_ = false;
    focus_page_wait_ = 0;
  }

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
  if (game::kHasModPacks && result_ == Result::kPlay &&
      (mod_packs_scan_.valid() || mod_pack_adding_.valid() || character_import_ || songs_job_)) {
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
      }
      if ((event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || crossed) && NavigatesWith(which)) {
        gamepad_used_ = true;
        UseGlyphsOf(SDL_GetGamepadTypeForID(which));
      }
      break;
    }
    case SDL_EVENT_MOUSE_MOTION:
      gamepad_used_ = false;
      break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_KEY_DOWN:
      gamepad_used_ = false;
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
