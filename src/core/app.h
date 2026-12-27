// The launcher's window contents: the sidebar and the pages of Gustavo's mockup (made for POTCAWERecomp),
// on the settings of settings.h. main.cpp owns the window and the loop.

#pragma once

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_video.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <array>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "achievements.h"
#include "control_rows.h"
#include "dlc.h"
#include "install.h"
#include "mod_packs.h"
#include "module.h"
#include "picture.h"
#include "pipelines.h"
#include "profile_store.h"
#include "data_import.h"
#include "save_backups.h"
#include "updater.h"

namespace launcher {
struct OptionRow;
}
#include "settings.h"
#include "texts.h"
#include "ui/ui.h"

namespace launcher {

// The launcher's version (res/version.h), shown in the sidebar and the Updates page.
extern const char* const kVersion;
// The common launcher code's version (launcher_version.h), the same in every game: the sidebar, the Updates page.
extern const char* const kLauncherVersion;

// Whether one of GXNova's modules runs in the mode the launcher started in (gxnova_mode.h, game.h's kModules).
inline bool ModuleOn(gxnova::Module module) { return gxnova::ModuleOn(game::kModules, module); }

// Opens a web page in the default browser.
void OpenUrl(const char* url);
// Opens a folder in Explorer.
void OpenFolder(const std::filesystem::path& folder);


// A page's name, for the log.
const char* PageName(Page page);
// The modules off in this mode, for the log ("updates, save backups"; "none").
std::string ModulesOffText();

class App {
 public:
  // kRestart: an update installed the launcher's new version, which main.cpp starts in place of this one.
  enum class Result { kNone, kPlay, kQuit, kRestart };

  App(Settings settings, uint32_t language);

  // The whole window, between ImGui::NewFrame() and ImGui::Render(). `size` in pixels.
  void Frame(ImVec2 size);
  // An SDL event before ImGui sees it; true when the launcher used it (a key being assigned).
  bool OnEvent(const SDL_Event& event);

  Result result() const { return result_; }
  void Quit() { result_ = Result::kQuit; }
  Page page() const { return page_; }
  // Closing (main.cpp): waits for the background reads still running, each named in the log.
  void WaitForTasks();
  // Something is changing on screen (a key being assigned, a message): keep drawing.
  bool Busy() const;
  // Not busy, but a progress bar moves: a few frames a second (Module::Progressing).
  bool Progressing() const;
  // What makes it busy, for the log ("" when nothing).
  std::string BusyReasons() const;
  // A key is being assigned: the controller does not navigate meanwhile (B cancels).
  bool Listening() const {
    return listen_bind_ >= 0 || pad_listen_ >= 0 || song_listen_ >= 0 || WhammyCalibrating();
  }
  // A controller button was just assigned: the controller does nothing until its buttons are up.
  bool GamepadLocked() const { return pad_release_wait_; }
  Settings& settings() { return settings_; }
  // The window, for the file dialog.
  void SetWindow(SDL_Window* window) { window_ = window; }
  const Texts& texts() const { return t_; }
  // Before the graphics device goes: the achievement icons' and the games' icons' textures.
  void ReleaseTextures();

  // Play, before the game starts (main.cpp): true when NativeXRenderer's pipelines are compiled first ("Compiling
  // shaders", pipelines.h; the launcher's screen until then, and Play again after). False the second time.
  bool PreparePipelinesFirst(const std::wstring& arguments);
  // Play, before the game starts (main.cpp): the saves backed up when they changed (Settings > Saves).
  void BackupSavesBeforePlay();
  // Play without the game's files under RecompLauncher (setup_missing_): refused, Home saying why. True when refused.
  bool RefusePlayWithoutSetup();
  // Play started the game (main.cpp): until its window shows, the launcher draws "Starting the game…" over its
  // page and takes no input.
  void GameStarted();
  // The Controls page's MIDI input closed, for the game to open it.
  void CloseMidi();
  bool GameRunning() const { return game_running_; }
  // The game exited (the launcher shows again): back on the Play page with PLAY focused, the achievements read
  // again, and a notice when the exit code is not 0.
  void GameExited(uint32_t exit_code);
  // Play could not start the game (main.cpp): why, and the system's code ("" for none), in a notice on Home.
  void StartFailed(std::string why, std::string code);
  // Cancel on "Starting the game…" (its button, Escape): main.cpp ends the game that is starting.
  void CancelStart() { cancel_start_ = true; }
  bool StartCancelled() const { return cancel_start_; }
  // While the game runs (main.cpp, at least once a minute): its playtime so far written to the profile.
  void GameTick();

  // The arguments of the launcher's next start after an update (main.cpp): it names the version it came from.
  std::string UpdatedFromArgument() const;

  // The module's pages (module.h) use the launcher's own state and widgets as its own pages do.
  friend class GuitarHero;

 private:
  // A setting changed: the options file (game::kOptionsFile) is written at once.
  void Changed();
  // The launcher's texts in another language (Settings > Game): from the next frame on, the game's texts and the
  // achievements' names too.
  void SetLanguage(uint32_t language);

  // The shell (shell.cpp): the art under every page, darkened by `dim` (0 to 1); the header with the tabs, Donate and
  // the profile's avatar; the footer with the controller, the version and the controller's hints for the page.
  // kA .. kY and kView are ui::Button's (the same order).
  using HintKey = launcher::HintKey;
  using Hint = launcher::Hint;
  // The frame's contents (Frame draws them, then the page's fade-in and the focus frame over every window).
  void FrameContents(ImVec2 size);
  void Background(ImVec2 size, float dim);  // board_shell.cpp
  // Launcher 3.35: under the pages other than Play, the window's color and the whole art at 9 % over it.
  void BackgroundFaint(ImVec2 size);
  // Launcher 3.18: "More info" (Y on a page): a panel at the right over a flat veil, the page's long help in it, the
  // controller held in it until B (or its Close). `kicker` names what it is about ("More info", "Tips").
  struct InfoPanel {
    bool open = false;
    bool opened = false;  // its popup was opened
    std::string kicker;
    std::string title;
    std::string text;
    std::vector<std::string> bullets;
    bool release_notes = false;  // launcher 3.30: the release notes (ReleaseNotesSheet) instead of the text, wider
  };
  void OpenInfo(std::string kicker, std::string title, std::string text, std::vector<std::string> bullets = {});
  void InfoPanelWindow(ImVec2 size);
  InfoPanel info_;
  // Launcher 3.20: a value typed (Settings > Online's friend's address and port), in a sheet at the right as the info
  // panel's: its title, what to type, the field, Save (A, Enter) and Cancel (B, Escape). `accept` takes the text and
  // returns "" when it saved it, else what is wrong with it, shown under the field.
  struct TextSheet {
    bool open = false;
    bool opened = false;
    std::string kicker;
    std::string title;
    std::string text;
    std::string hint;
    std::string value;
    std::string error;
    bool refocus = false;  // the field typed in again (after an error)
    size_t max_chars = 64;
    std::function<std::string(const std::string&)> accept;
  };
  void OpenTextSheet(std::string kicker, std::string title, std::string text, std::string value, std::string hint,
                     size_t max_chars, std::function<std::string(const std::string&)> accept);
  void TextSheetWindow(ImVec2 size);
  TextSheet text_sheet_;
  // Launcher 3.22 (Gustavo): a question before what the player may not have meant: a page opening in the browser
  // (Donate, every version on GitHub) and quitting the launcher (B or Escape on Play, the Quit buttons; not the window's
  // own close, nor Windows asking). A card over a veil: its title, its line, Cancel (B, Escape) and the action (A, the
  // focus on it first).
  struct ConfirmDialog {
    bool open = false;
    bool opened = false;
    std::string title;
    std::string text;
    std::string action;
    ui::Icon icon = ui::Icon::kAlert;
    std::function<void()> accept;
    // Optional: Cancel's own label ("Not now"; empty: "Cancel"), and what Cancel does besides closing.
    std::string cancel_label;
    std::function<void()> decline;
    // The buttons: 2 (Cancel and the action), 1 (the action only; B and Escape do nothing) or 0 (none: a step that
    // runs, which its owner closes). `busy`: a turning ring in place of the icon.
    int buttons = 2;
    bool busy = false;
  };
  void AskConfirm(std::string title, std::string text, std::string action, std::function<void()> accept,
                  ui::Icon icon = ui::Icon::kAlert);
  void AskOpenUrl(const char* url, ui::Icon icon = ui::Icon::kGlobe);
  void AskQuit();
  void ConfirmWindow(ImVec2 size);
  ConfirmDialog confirm_;
  uint64_t online_internet_copied_at_ = 0;  // the same for the Internet row
  uint64_t online_copied_at_ = 0;  // Settings > Online: when "Your address" was copied (its line says so for 2 s)
  ImRect page_rect_;        // the page's area this frame (between the header and the footer)
  int fade_key_ = -1;       // the page last drawn, as the fade-in counts pages (the settings' categories are one)
  void Header(const ImRect& rect);
  void Footer(const ImRect& rect, std::span<const Hint> hints);
  std::vector<Hint> PageHints() const;
  // GXNova's shell (board_shell.cpp): the sections and what is at their right, over the window's top; the hints at its
  // bottom right, `margin` and `bottom` dp from its edges, the launcher's version at the left with `version`. A hint
  // clicked: its key (kLB or kRB for the sections').
  struct BarPress {
    bool pressed = false;
    HintKey key = HintKey::kA;
  };
  void TopBar(const ImRect& window);
  // Support (Donate) with its right edge at `right`, centred on `cy`; where it starts.
  float SupportButton(float right, float cy);
  // The first run's bar: the game's name, the steps, Support.
  void InstallBar(const ImRect& window);
  // The page's own hints, a click on one its button's press in the next frame: Pressed, for a controller's button or
  // its hint; HintClicked, for the hint alone (A's: what has the focus is pressed, App::FrameContents).
  void PageBar(const ImRect& window, float margin, float bottom, bool version);
  bool HintClicked(HintKey key) const { return hint_now_ && hint_key_ == key; }
  bool Pressed(ui::PadButton button) const { return ui::ButtonPressed(button) || HintClicked(HintKey(int(button))); }
  bool hint_now_ = false, hint_next_ = false;
  HintKey hint_key_ = HintKey::kA;
  // Under the screens other than Home: the background blurred and dark.
  void PageBackground(const ImRect& window);
  BarPress BottomBar(const ImRect& window, std::span<const Hint> hints, float margin, float bottom, bool version);
  // The connected controller (shell.cpp): a guitar first, then a drum kit, then any other.
  struct Device {
    ui::Icon icon = ui::Icon::kKeyboard;
    bool connected = false;
    int kind = 0;  // 0 keyboard and mouse, 1 guitar, 2 drum kit, 3 gamepad
  };
  static Device ConnectedDevice();
  // The header and the footer over the page, each a child window of its own; the header's controls join the page's
  // navigation (up from its top), the footer's hints take none.
  void Chrome(ImVec2 size);
  // The first run's steps in the header, between `left` and `right` (pixels).
  void InstallSteps(const ImRect& rect, float left, float right);
  // The tabs: whether `tab` (its first page) holds the current page; the next one that the game has, LB/RB's.
  bool OnTab(Page tab) const;
  void NextTab(int step);
  // Where B goes from the current page (a profile page's parent; Play from the tabs).
  Page BackPage() const;
  // The controller's up and down in a column of controls (`rows`, top first; each row one control, or two side by
  // side): the row above or below, in the same column; up from the first reaches the header, down from the last
  // stays. ImGui's own choice would take the nearest control, which can be the next column's (a list in a child
  // window). True when the focus was in the column and a move was taken.
  bool ColumnNav(std::span<const std::array<ImGuiID, 2>> rows);
  void SideColumnNav();
  void Donate();

  // Pages, each in its own file (page_*.cpp). `rect` is the area right of the sidebar.
  void HomePage(ImVec2 size);  // page_home.cpp
  // GXNova's other screens, between its two bars.
  void BoardPage(ImVec2 size);
  // A page in GXNova's design; the others are shell.cpp's.
  // The DLC tab in the folder mode (game::kDlcMode) and its sections.
  static bool IsBoardPage(Page page);
  // The tab a page is under: the settings' categories are one; the profile's pages none (kCount).
  static Page TabOf(Page page);
  ImGuiID last_page_focus_ = 0;  // page_focus_ as the last frame left it
  void HomeNotice(const ImRect& window);
  void DlcPage(const ImRect& rect);
  void AchievementsPage(const ImRect& window);
  // The Controls tab (page_controls.cpp): the devices, the chosen one's mapping, its help. Its rows, in the mapping's
  // scrolling region at `origin` (pixels), `width` wide: a controller's (page_controls.cpp) or the keyboard's
  // (page_keyboard.cpp). Each returns their height.
  void ControlsPage(const ImRect& rect);
  // The controller `id`'s rows: its layout is its own (gamepad_device_remap, by its PadKey); `with_part`: its part's
  // row too (singing).
  float PadRows(ImVec2 origin, float width, SDL_JoystickID id, SDL_GamepadType type, SDL_JoystickType kind,
                bool with_part);
  // A controller's buttons in a song on Guitar Hero III's layout (game::kHasGh3PadLayout, the SDK's
  // gamepad_song_binds): the frets, the open note, Star Power and the whammy bar, each on up to two inputs of its own,
  // apart from the menus'.
  float SongRows(ImVec2 origin, float width, SDL_JoystickID id, SDL_GamepadType type);
  // The whammy bar's and the tilt's rows (game::kHasWhammy): how far the game reads it, and its assignment.
  float AxisRow(ImVec2 origin, float width, SDL_JoystickID id, SDL_JoystickType kind, bool tilt);
  bool WhammyCalibrating() const {
    return whammy_cal_.step == WhammyCalibration::kHold || whammy_cal_.step == WhammyCalibration::kRelease;
  }
  float KeyRows(ImVec2 origin, float width);
  // Singing (game::kHasMicrophones, page_microphone.cpp): the microphone's rows, a controller's part row (`key`: its
  // PadKey, or "keyboard"), the microphone's status in the devices list (with its dot's color), who sings (the
  // mapping's hint), and the level meter's recording, read while the rows are drawn.
  float MicRows(ImVec2 origin, float width);
  float PartRow(ImVec2 origin, float width, const std::string& key);
  // A selector row (the part, the drum kit): -1, 0 or 1, the step asked.
  // A selector row (launcher 3.18; a list since 3.23): its value a chip with a chevron, which opens the list of
  // `values` under it (ChoiceList), `current` checked. The index picked there, at the row's next frame; -1 otherwise.
  int SelectorRow(const char* id, ImVec2 origin, float width, const char* label, const std::vector<std::string>& values,
                  int current);
  // A selector's list (SelectorRow): its row, its values, the one checked and its chip (where the list opens); the
  // index picked, read by the row at its next frame. Drawn last on the Controls page, over the rows.
  struct Choice {
    ImGuiID row = 0;
    std::vector<std::string> values;
    int current = 0;
    ImRect chip;
    bool opened = false;
    int picked = -1;
  };
  Choice choice_;
  void ChoiceList();
  // A drum kit's lanes (launcher 3.19.1): five (Guitar Hero) or four (Rock Band). `real_kit`: a drum kit of its own.
  float KitRow(ImVec2 origin, float width, const std::string& key, bool real_kit);
  // The keyboard's keys of what it plays: the drum keys while it plays drums, else the guitar's.
  std::array<std::string, int(Bind::kCount)>& KeyBinds();
  std::string MicStatus(ImU32* dot);
  std::string SingersText();
  bool Sings(const std::string& key) const;
  bool PlaysDrums(const std::string& key) const;
  // A controller's identity in gamepad_device_subtypes and gamepad_device_remap, as the SDK's: its serial number, else
  // its GUID.
  const std::string& PadKey(SDL_JoystickID id);
  void UpdateMicMeter();
  void CloseMicMeter();
  // GXNova's Controls (page_controls_board.cpp, Gustavo's 2026-12-11 design, WoR-Controles-*): the devices
  // (page_controls.cpp; the chosen one marked), choosing one, a device's rows as data (a controller's, the keyboard's,
  // the microphone's: each in its page's file), its reset, its tips (Y), and the page.
  std::vector<ControlDevice> ControlDevices();
  void ChooseControlDevice(const ControlDevice& device);
  void PadControlRows(const ControlDevice& pad, std::vector<ControlRow>& rows);
  void KeyControlRows(std::vector<ControlRow>& rows);
  void MicControlRows(std::vector<ControlRow>& rows);
  // page_midi.cpp: a MIDI drum kit's.
  void MidiDevices(std::vector<ControlDevice>& devices);
  void MidiControlRows(const ControlDevice& device, std::vector<ControlRow>& rows);
  void ResetMidiKit(const std::string& input);
  void ResetControlDevice(const ControlDevice& device);
  void OpenControlTips(const ControlDevice& device);
  void ControlsBoard(const ImRect& window);
  std::string controls_board_row_;  // the chosen row, by its id
  int controls_board_slot_ = 0;     // and its slot
  bool controls_in_rows_ = false;   // the focus was last in the rows, not in the devices
  // The footer's hints (shell.cpp's PageHints): 0 the devices, 1 a row with buttons, 2 one with values, 3 a sensor,
  // 4 a fixed one, 5 waiting for a button or a key, 6 calibrating.
  int controls_hints_ = 0;
  ImGuiID editing_at_start_ = 0;  // ui::EditingRowId() as the frame began (B ends a row's change)
  // A controller's control, or a control of the song, waiting for a button: from now, for kListenTimeout.
  void StartPadListen(SDL_JoystickID id, int control);
  // `set`: Guitar Hero III's layout's buttons (0), strummed as a guitar (1), a drum kit's (2).
  void StartSongListen(SDL_JoystickID id, int action, int slot, int set = 0);
  int song_listen_set_ = 0;
  std::string& SongBindsText(int set);
  // A whammy bar's or a tilt's state (AxisRow's, kept up to date by it): its position (0-1), its assignment, the
  // calibration's step, the axes' values now (a calibration starts from them).
  struct AxisState {
    float position = 0.0f;
    bool assigned = false;
    int axis = -1;     // assigned: what it is on (kAxisNames)
    std::string axis_label;
    bool calibrating = false;
    bool holding = false;  // the calibration's first step
    bool failed = false;
    bool done = false;
    float seconds_left = 0.0f;
    std::array<int, 10> axes{};
  };
  AxisState UpdateAxis(SDL_JoystickID id, SDL_JoystickType kind, bool tilt);
  void StartCalibration(SDL_JoystickID id, bool tilt, const AxisState& state);
  void ClearCalibration(SDL_JoystickID id, bool tilt);
  // The Settings tab's categories (launcher 3.28): Display, Graphics, Effects, Audio, Game, Mods and Online (pages
  // kDisplay to kOnline).
  void SettingsPage(const ImRect& rect);
  // A Settings category's or Mods section's rows (page_settings.cpp), for `o` (the defaults' too: GXNova's reset).
  void SettingsRowsOf(Page page, Options& o, std::vector<OptionRow>& rows);
  // GXNova's Settings (page_settings_board.cpp, Gustavo's 2026-12-11 design): its sections (General is the Game
  // category with Online under it), the page, and Updates' own (page_updates.cpp).
  struct SettingsSection {
    Page page;
    const char* label;
    ui::Icon icon;
  };
  std::vector<SettingsSection> SettingsSections() const;
  void SettingsBoard(const ImRect& window);
  void UpdatesBoard(const ImRect& window, const ImRect& list, const ImRect& panel);
  Page settings_last_ = Page::kGame;  // the Settings tab opens on it
  // GXNova's Customize tab (page_settings_board.cpp, Gustavo's 2026-12-11 design WoR-Personalizar-*): Highway (its
  // rows, the preview and a short panel), Gameplay (with the sounds), Stage and Packs (page_mod_packs_board.cpp). Its
  // other sections go elsewhere (Navigate): Import, Characters, Instruments to DLC > Import, Sound to Gameplay, Tools
  // to Settings > General.
  Page mods_last_ = Page::kModsHighway;  // the Customize tab opens on it
  std::vector<SettingsSection> ModsSections() const;
  OptionRow DebugKeysRow(Options& o);
  void ModPacksBoard(const ImRect& window);
  std::string mod_packs_chosen_;  // its chosen row: "add", "open" or "pack:<folder>"
  int mouse_moved_frame_ = -1;  // the frame the mouse last moved in by the hand (OnEvent)
  std::string settings_board_row_[int(Page::kCount)];  // each section's chosen row, by its id
  // Settings > Updates (launcher 3.30, page_updates.cpp): the version, the card that checks or updates, its switches and
  // the release notes' row, in the category's place; the release notes in the info sheet.
  void UpdatesCategory(const ImRect& rect);
  float ReleaseNotesSheet(ImVec2 pos, float width, bool draw);
  // The Mods tab's Packs section (launcher next, page_mod_packs.cpp; its state with the DLC page's, below).
  void ModPacksCategory(const ImRect& rect);
  // The release notes (Markdown) at `pos`, `width` wide. Returns the height; draws only when `draw`.
  float ReleaseNotes(const std::string& markdown, ImVec2 pos, float width, bool draw);
  // When updates were last checked ("22/10/2026 18:04"), or "never".
  std::string LastCheckedText() const;

  // Opens a page; `focus` puts the controller's focus on its first control (a tab changed with LB/RB).
  void Navigate(Page page, bool focus);
  void StartingOverlay(ImVec2 size);
  // "Compiling shaders" (page_pipelines.cpp), and its end: Play.
  void PreparingScreen(ImVec2 size);
  void PollPreparation();

  // The keyboard's key being assigned (page_keyboard.cpp).
  bool OnKeyCapture(const SDL_Event& event);
  // A controller's control being assigned a button (page_controls.cpp).
  bool OnPadCapture(const SDL_Event& event);
  void AssignPad(int input);
  // A control of Guitar Hero III's layout in a song being given an input (page_controls.cpp): its token in the SDK's
  // gamepad_song_binds ("north", "dpup", "lt", "lstick"...).
  void AssignSong(const std::string& token);
  void StartListening(int bind, int slot);
  // A key's assignment target past the menus' Binds: a song key, a drum key (GXNova's Controls).
  static constexpr int kSongKeyBase = 100;
  static constexpr int kDrumKeyBase = 200;
  std::string& ListenKeys(int target);
  void StopListening();
  void Assign(std::string token);
  // A Bind's name: the game's function on it (game.h, GameControlsFor), else the Xbox 360 control's.
  const char* BindName(int bind);
  // The SDK's developer keys (F3, F4, `) on the keyboard's controls, each with its control ("F4 (Red)"), or "".
  std::string DebugKeysOnControls();

  Settings settings_;
  Texts t_;  // TextsFor(language_), a copy: SetLanguage replaces it
  Page page_ = Page::kPlay;
  Result result_ = Result::kNone;
  bool gamepad_used_ = false;  // the last input came from a controller: the focus shows
  // Each controller's sticks and triggers over OnEvent's threshold (by joystick << 8 | axis): one counts as the
  // controller used when it crosses it, not while it rests over it (a guitar's whammy bar, launcher 3.11.4).
  std::unordered_map<uint64_t, bool> axes_over_;
  // The buttons' glyphs: the controller or the keyboard used last (ui::SetGlyphStyle); until then, a connected
  // controller's, or the keyboard's.
  void UseGlyphsOf(SDL_GamepadType type);
  ui::GlyphStyle glyph_style_ = ui::GlyphStyle::kKeyboard;
  const char* view_label_ = "View";
  bool glyphs_chosen_ = false;
  ImGuiID page_focus_ = 0;     // the control the controller enters the page on (App::Frame)
  ImGuiID back_focus_ = 0;     // B's target while the focus is in a page's second column (its list); 0: back to Play
  ImGuiID header_focus_ = 0;   // the header's control up from the page reaches: the current tab, or the avatar
  std::vector<ImGuiID> header_items_;  // the header's controls (tabs, Donate, avatar), this frame
  ImGuiID category_focus_ = 0; // the Settings tab's current category button
  int settings_row_[24] = {};  // the row in focus in each Mods section and Settings category (its help shows)
  std::string settings_row_id_;  // the id of that row on the page shown (the footer's hints)
  // The folding groups' rows that are open, by their keys (page_settings.cpp's fold_group; a module's lists too).
  std::map<std::string, bool> row_group_open_;
  ImGuiID settings_row_focus_ = 0;  // the Settings row in focus last (right from a category returns to it)
  // Launcher 3.22, the rows as an accordion: how open each row is (0 small, 1 the big row; by its ImGuiID), the rows'
  // rectangles last frame (the mouse's row is found before this frame's layout), whether the mouse is in use (its row
  // opens after resting on it), and until when the rows are still moving (Busy: frames while nothing else asks).
  std::map<ImGuiID, float> settings_row_open_;
  std::vector<ImRect> settings_row_rects_;
  int settings_rects_category_ = -1;
  int settings_drawn_frame_ = -1;
  int settings_hover_candidate_ = -1;
  double settings_hover_since_ = 0.0;
  bool settings_mouse_ = false;
  std::chrono::steady_clock::time_point settings_moving_until_{};
  bool controls_focus_mapping_ = false;  // a device chosen with A: the focus goes to its mapping
  ImGuiID mapping_first_ = 0;  // the Controls tab's first row control (the mapping's)
  std::vector<std::array<ImGuiID, 2>> mapping_rows_;  // its rows' controls, this frame (ColumnNav)
  bool focus_page_ = false;    // focus page_focus_ on the next frame (back from the game)
  bool focus_next_frame_ = false;  // set focus_page_ when the next frame starts (a section changed in this one)
  int focus_page_wait_ = 0;    // frames focus_page_ waited for a page with nothing to focus
  bool game_running_ = false;
  uint32_t game_exit_code_ = 0;
  std::string start_error_;       // the game did not start: why (StartFailed)
  std::string start_error_code_;
  bool cancel_start_ = false;     // Cancel on "Starting the game…"
  // While GXNova's screens are drawn one by one (2026-12): the ones not drawn yet open with --launcher_old_pages only.
  bool old_pages_ = false;
  // NativeXRenderer's pipelines being compiled before Play, and compiled (or skipped) for the Play that follows.
  PipelinePreparation preparation_;
  bool preparing_ = false, prepared_ = false;  // the last game's, when not 0: a notice on the Play page

  // The Controls tab's keyboard.
  int listen_bind_ = -1;  // the Bind whose key is being assigned, or -1
  int listen_slot_ = 0;   // 0 = primary, 1 = secondary
  // When the key's assignment began: it ends by itself after kListenTimeout without a key (3.41: Escape is assignable,
  // so the keyboard alone cancels by waiting).
  std::chrono::steady_clock::time_point listen_started_{};
  static constexpr std::chrono::seconds kListenTimeout{6};
  uint8_t held_modifiers_ = 0;
  bool modifier_pressed_ = false;
  SDL_Scancode modifier_first_ = SDL_SCANCODE_UNKNOWN;  // the first of them pressed: alone, it is the key
  std::string notice_;  // a message in place of the keyboard mapping's hint, for a moment
  std::chrono::steady_clock::time_point notice_until_{};

  // The Controls tab's controllers.
  SDL_JoystickID selected_device_ = 0;  // the controller picked; while it is not connected, the first one
  bool keyboard_selected_ = false;      // the keyboard was picked instead
  SDL_GamepadType pad_type_ = SDL_GAMEPAD_TYPE_UNKNOWN;  // the chosen controller's type
  int pad_listen_ = -1;  // the control waiting for a button, or -1
  SDL_JoystickID pad_listen_id_ = 0;  // the controller it waits on
  // Each trigger (left, right) was released when the wait began: only then can it be the button pressed.
  std::array<bool, 2> pad_trigger_free_{};
  // The control of Guitar Hero III's layout in a song waiting for an input (SongRows), or -1, and which of its two
  // chips; each stick (left, right) was at rest when the wait began: only then can it be the input pushed.
  int song_listen_ = -1;
  int song_listen_slot_ = 0;
  std::array<bool, 2> song_stick_free_{};
  // The assignment of a whammy bar or a tilt (page_controls.cpp): pushed all the way or tilted and held (the axis that
  // moved and stayed, its value there), then let go (its value at rest); the result shown for a moment. SDL's six axes
  // and the accelerometer's three, each one's value where the step began and where it has stayed since `still_since`.
  struct WhammyCalibration {
    enum Step { kOff, kHold, kRelease, kDone, kFailed } step = kOff;
    static constexpr int kSources = 10;  // SDL_GamepadAxis, the accelerometer's axes, an Xbox One guitar's tilt
    SDL_JoystickID id = 0;
    bool tilt = false;
    std::chrono::steady_clock::time_point since;
    std::array<int, kSources> start{};
    std::array<int, kSources> still{};
    std::array<std::chrono::steady_clock::time_point, kSources> still_since{};
    int axis = -1;
    int full = 0;
  };
  WhammyCalibration whammy_cal_;
  // Where each controller's right stick's X rests, as the SDK judges it (change 60): 1 a stick (its middle), 2 a whammy
  // bar (-32768: a guitar that reports itself as a gamepad), 0 not known yet.
  struct RightXRest {
    int still = 0;
    std::chrono::steady_clock::time_point since;
    int kind = 0;
    bool moved = false;  // it has read other than 0 (an Xbox 360 guitar's bar reads 0 until it first moves)
  };
  std::map<SDL_JoystickID, RightXRest> right_x_rest_;
  bool pad_release_wait_ = false;
  std::map<SDL_JoystickID, std::string> pad_keys_;  // PadKey's, by controller

  // The Controls tab's microphone (page_microphone.cpp): chosen among the devices; its recording device heard for the
  // level meter while its rows are drawn (closed in the first frame without them).
  bool microphone_selected_ = false;
  struct MicMeter {
    SDL_AudioStream* stream = nullptr;
    std::string device;  // the usb_microphone_1 value it was opened for
    int channels = 1;
    float peak = 0.0f;   // the loudest sample lately, 0 to 1, falling
    std::chrono::steady_clock::time_point read_at{};
    std::chrono::steady_clock::time_point retry_at{};  // a device that did not open is tried again then
  } mic_meter_;
  int mic_meter_frame_ = -1;  // ImGui's frame count when the rows last read it

  // The Controls tab's MIDI drum kits (page_midi.cpp): the input chosen among the devices ("": none), open while its rows
  // are drawn (closed in the first frame without them, and before the game starts: a program may have it alone).
  std::string midi_selected_;
  struct MidiKitInput;
  std::shared_ptr<MidiKitInput> midi_;
  int midi_frame_ = -1;  // ImGui's frame count when the rows last read it

  // Achievements page.
  int achievement_filter_ = 0;
  size_t achievement_selected_ = 0;          // the detail's achievement (an index of achievements_->items)
  std::set<uint32_t> revealed_achievements_;  // secret ones revealed this session (their ids)
  int achievement_focus_secret_ = 0;  // launcher 3.18, the footer's A: the focused card is a secret one, 1 hidden, 2 revealed

  // The achievements (achievements.h): read on a thread when the launcher opens, and once the first run has
  // extracted the game; the game is asked to write their list when it is missing. The game's icon with them.
  struct AchievementsRead {
    std::optional<Achievements> list;
    std::optional<GameIcon> icon;
  };
  void LoadAchievements();
  void PollAchievements();
  void ReleaseAchievementIcons();
  // The icon of achievements_->items[index], made into a texture the first time it is drawn.
  ImTextureID AchievementIcon(size_t index);
  uint32_t language_;
  std::future<AchievementsRead> achievements_loading_;
  std::future<bool> achievement_list_copy_;  // the list copied into the profiles' store (PollAchievements)
  std::optional<Achievements> achievements_;
  std::vector<ImTextureID> achievement_icons_;
  bool achievements_requested_ = false;
  bool achievements_reload_ = false;  // the language changed while they were read: read them again

  // The game's icon (achievements.h's FindGameIcon): the sidebar's and the first run's logo, and the game's picture
  // in the profile pages; until it is found, the game's mark on accent. A list the game wrote before it wrote its
  // icon (an SDK before change 52) has the game asked once to write it again.
  void SetGameIcon(GameIcon icon);
  // The logo in `rect`: the icon, or the mark (`mark_size` dp) on accent.
  void GameLogo(const ImRect& rect, float mark_size);
  ImTextureID game_icon_ = ImTextureID_Invalid;
  std::vector<uint8_t> game_icon_png_;  // for the profiles' store
  bool game_icon_asked_ = false;

  // Updates (updater.h): checked on a thread when the launcher opens (if allowed) and on request.
  void CheckForUpdatesNow();
  void PollUpdates();
  // The version an update would install: the newest newer than this one, a pre-release only when the player asks for
  // betas (Options::beta_updates); null without a check.
  const Release* NewerRelease() const;
  std::string update_url_;     // game::kReleasesApi, or --launcher_update_url for a test; empty: no updates
  std::string updated_from_;   // --launcher_updated_from: this start follows an update from that version
  std::future<UpdateCheck> update_check_;
  std::optional<UpdateCheck> updates_;
  Update update_;
  // Launcher next (GHWoRRecomp 2026-12-17): another version than the newer one, chosen in Settings > Updates' list. The
  // version being installed (the card's title), and the install itself: the saves backed up first when it is older.
  std::string update_target_;
  void InstallRelease(const Release& release);
  // Settings > Updates' list of versions: the ones offered (stable ones, betas too with Options::beta_updates).
  std::vector<const Release*> OfferedReleases() const;
  std::string versions_chosen_;  // the list's chosen version (its tag): the panel shows its notes

  // Settings > Saves (page_saves.cpp, save_backups.h): the saves' backups of the profile the game runs with.
  void SavesBoard(const ImRect& window, const ImRect& list, const ImRect& panel);
  saves::Location SavesLocation() const;
  void LoadBackups();
  void SavesMessage(std::string text, bool error);
  std::vector<saves::Backup> backups_;
  saves::Location backups_location_;  // LoadBackups': the profile's store is read once, not each frame
  bool backups_loaded_ = false;       // false: read again (the section opened, a backup made at Play)
  std::string saves_chosen_;         // the chosen backup's folder name
  bool saves_focus_backup_ = false;  // the controller is on a backup's row (the hints)
  std::string saves_message_;        // under the card: what the last action did
  bool saves_message_error_ = false;

  // The first run (page_install.cpp): the game's files extracted from the player's ISO.
  enum class InstallStep { kWelcome, kChooseIso, kExtracting, kDone };
  struct DialogResult {
    std::mutex mutex;
    std::optional<std::string> path;  // UTF-8
  };
  void InstallScreen(ImVec2 size);
  void SetStep(InstallStep step) {
    install_step_ = step;
    step_changed_ = true;
  }
  void ChooseIso(const std::string& path);
  void BrowseIso();
  void PollInstall();
  std::string Gigabytes(uint64_t bytes) const;
  std::filesystem::path exe_dir_;
  bool installing_ = false;
  // Under RecompLauncher (gxnova_mode.h), without the first run: the game's files are not there, so Play waits for the
  // game to be set up in RecompLauncher (Home says so).
  bool setup_missing_ = false;
  // GXNova's data move (data_import.h): what a standalone folder had that RecompLauncher's data folder lacks; offered at
  // the start once, and in Settings > Saves while there is something.
  data_import::Found data_found_;
  bool profiles_wait_import_ = false;  // the offer is open: the profiles are read after its answer
  // The move itself (data_import.h), on a thread: the dialog says it is running, then what came and counts down to the
  // launcher's new start (the profiles, the DLC and the imports are read at the start); Restart now skips the wait.
  enum class DataImportStage { kNone, kWorking, kDone };
  DataImportStage data_import_stage_ = DataImportStage::kNone;
  std::future<data_import::Result> data_import_task_;
  data_import::Result data_import_result_;
  std::chrono::steady_clock::time_point data_restart_at_;
  // "Moving your data…" shows for 2 s at least (a move of a moment looked like a flicker); a longer one as long as it
  // takes.
  std::chrono::steady_clock::time_point data_import_started_;
  void PollDataImport();
  void RestartForImport();
  bool restart_plain_ = false;  // kRestart after the data move: not an update (UpdatedFromArgument)
  void OfferDataImport(bool at_start);
  void DoDataImport();
  InstallStep install_step_ = InstallStep::kWelcome;
  bool step_changed_ = true;
  std::string iso_pending_;  // the file being checked, UTF-8
  std::future<IsoCheck> iso_check_;
  std::optional<IsoCheck> iso_;
  std::shared_ptr<DialogResult> dialog_ = std::make_shared<DialogResult>();
  Extraction extraction_;
  std::string install_error_;  // not enough space, under the ISO card
  std::chrono::steady_clock::time_point rate_time_{};
  uint64_t rate_done_ = 0;
  double rate_ = 0.0;  // bytes per second, smoothed
  SDL_Window* window_ = nullptr;

  // The DLC page (dlc.h), in the game's mode (game::kDlcMode); the folder dialog, or a folder dropped on the window.
  // Both modes list the packages extracted into the game's content folder (ListDlc), each on or off.
  void BrowseDlc();
  void ListDlc();
  void PollDlc();
  // kFolder (page_dlc.cpp): the player's DLC folder, its packages read by the game where they are, each on or off; and
  // the packages extracted by launchers before 3.16. Both read when the launcher opens (a package the game does not
  // read is off before Play) and after a change.
  void DlcFolderPage(const ImRect& rect);
  void PollDlcFolder();
  void ChooseDlcLibrary(const std::string& path);  // UTF-8
  void ReadDlcLibrary();
  // "Remove copies": the extracted copies of the folder's packages, deleted once the player confirms (its dialog).
  void DlcFreeDialog();
  std::shared_ptr<DialogResult> dlc_dialog_ = std::make_shared<DialogResult>();
  std::future<DlcLibrary> dlc_scan_;
  std::optional<DlcLibrary> dlc_library_;
  bool dlc_rescan_ = false;  // a change while the folder was read: read it again
  std::future<FreedDlc> dlc_freeing_;
  bool dlc_free_confirm_ = false;  // the dialog shown
  bool dlc_free_opened_ = false;
  std::string dlc_freed_text_;  // what the last removal freed, shown under the folder
  std::map<uint64_t, bool> dlc_group_open_;  // the list's groups the player opened or shut (page_dlc.cpp's keys)
  // Launcher 3.18: what the focus is on in the list, for the footer's hints: 0 another control, 1 a group (all of it
  // on: dlc_focus_all_on_), 2 a package of the folder, 3 an extracted one.
  int dlc_focus_kind_ = 0;
  // A page's side column (the sections, a game's parts, the views), drawn each frame by the page that has one: left
  // from its content goes to the active entry, right from an entry back to the page's last row (SideColumnNav).
  std::vector<ImGuiID> side_ids_;
  ImGuiID side_active_id_ = 0;
  bool dlc_focus_all_on_ = false;
  ImGuiID dlc_list_entry_ = 0;  // where right from the folder's column enters the list: its row in focus last, or its first
  std::future<std::vector<InstalledDlc>> dlc_listing_;
  std::optional<std::vector<InstalledDlc>> dlc_installed_;
  std::string dlc_confirm_;  // the installed folder whose Remove waits for a second press
  bool dlc_listed_ = false;  // read once, and after each change
  bool dlc_relist_ = false;  // a change while the list was read: read it again
  bool dlc_changed_ = false;  // read, or a package switched: the module is told once nothing is being read (DlcRead)
  // GXNova's DLC tab (page_dlc_board.cpp; Gustavo's 2026-12-11 design, WoR-DLC-*): its sections at the left (LT and RT
  // change them), the official DLC's page (the folder's card, the packages by game, the extracted copies) and its
  // panel, the chosen row's: a package's state, size, format, game and file; a game's count. The module draws Import,
  // a source game's page and Custom (Module::DrawBoard).
  void DlcBoard(const ImRect& window);
  void DlcSections(const ImRect& window);
  void OfficialDlcBoard(const ImRect& window);
  // The row whose panel shows: "f" the folder's card, "c" the copies' card, "g<key>" a group, "p<i>" a package of
  // the folder (its index), "i<i>" an extracted one.
  std::string dlc_chosen_;
  // kInstall (page_dlc_install.cpp): the packages found in the folder chosen, installed by the game at once.
  void DlcInstallPage(const ImRect& rect);
  void PollDlcInstall();
  void SearchDlc(const std::string& path);  // UTF-8
  std::string dlc_searched_;                // the folder searched, UTF-8
  std::future<std::vector<DlcPackage>> dlc_search_;
  std::optional<std::vector<DlcPackage>> dlc_found_;
  DlcInstall dlc_install_;
  bool dlc_refresh_after_install_ = false;
  std::set<std::string> dlc_turned_off_;  // packages the game does not read, turned off this session (game::kDlcRule)
  std::vector<std::string> dlc_installing_names_;  // the folders of the packages being installed
  std::set<std::string> dlc_new_;                  // installed this session: marked "New" in the list

  // The Mods tab's Packs section (launcher next, mod_packs.h, game::kHasModPacks): the Mods folder's packs, read when
  // the launcher opens (a pack updated is off before Play) and after each change; a pack added on a thread (the file
  // dialog, or a zip or a folder dropped on the window), one with patches prepared on another as it is switched on.
  void PollModPacks();
  void ReadModPacks();
  void BrowseModPack();
  void AddModPackFrom(const std::string& path, bool replace);  // UTF-8
  void SwitchModPack(size_t index, bool on);
  void RemoveModPackAt(size_t index);  // its folder deleted (RemoveModPack), the list read again
  std::future<ModPacks> mod_packs_scan_;
  std::optional<ModPacks> mod_packs_;
  bool mod_packs_read_ = false;    // read once, and after each change
  bool mod_packs_rescan_ = false;  // a change while the folder was read: read it again
  std::future<ModPackAdd> mod_pack_adding_;
  std::string mod_pack_adding_path_;  // what is being added, UTF-8
  // Play pressed while the Mods folder is read or a pack added: the game starts once they end (PollModPacks), so that
  // it never mounts a half-made enabled.txt or a pack being replaced. Dropped when a question comes (a replace).
  bool play_after_mod_packs_ = false;
  std::shared_ptr<DialogResult> mod_pack_dialog_ = std::make_shared<DialogResult>();
  ModPackPreparation mod_pack_preparation_;
  std::string mod_packs_notice_;  // under the folder: what the last addition or preparation did
  bool mod_packs_notice_error_ = false;
  int mod_packs_focus_kind_ = 0;  // the footer's hints: 0 the card, 1 a pack, 2 the pack being prepared

  // The profiles (page_profile.cpp, profile_store.h): the first profile's dialog when there is none, and this
  // installation's saves from before the profiles copied into the current one.
  enum class ProfileDialog { kNone, kCreate, kConflict };
  void LoadProfiles();
  void CheckMigration();
  void RunMigration(profiles::Keep keep);
  void OpenCreateProfile(bool first);
  void ProfileDialogs(ImVec2 size);
  // `accept`: the footer's A was clicked.
  void CreateProfileCard(const ImRect& window, bool accept);
  void ConflictCard(const ImRect& window, bool accept);
  void BrowsePhoto();
  void PollPhoto();
  void SetPhoto(std::optional<Rgba> photo);
  // The avatar of the dialog or of a profile in a `size` dp circle at `pos`, with a ring of its color.
  void DrawAvatar(ImVec2 pos, float size, std::string_view avatar, ImTextureID photo, int color);
  // The profile pages (profile_view.cpp, page_profile_*.cpp): every game whose launcher ran, with the current
  // profile's achievements of it; the sidebar's card and its menu; the summary, the games, a game's achievements, the
  // profile's editing.
 public:
  struct ProfileGame {
    profiles::GameInfo info;
    std::optional<Achievements> achievements;  // nullopt: its list was not copied yet
    profiles::Playtime playtime;               // the current profile's
    std::vector<ImTextureID> icons;            // made the first time each is drawn
    std::optional<Rgba> picture_pixels;        // the game's icon (info.picture), until it is made a texture
    ImTextureID picture = ImTextureID_Invalid;
    bool current = false;                      // this launcher's game
    bool installed = false;                    // its launcher is where it last ran
    // When it was last played with this profile, or else when its launcher last ran.
    int64_t LastSeen() const { return playtime.last ? playtime.last : info.seen; }
  };
  struct ProfileTotals {
    int unlocked = 0;
    int total = 0;
    uint32_t gamerscore = 0;
    uint32_t total_gamerscore = 0;
    int games = 0;
    int Level() const { return int(gamerscore / 100) + 1; }
  };
  // The profile's playtime over every game: totals, streaks of days with play, and this week (Monday first).
  struct ProfileActivity {
    int64_t seconds = 0;
    int played = 0;          // games with playtime
    int streak = 0;          // days in a row with play, up to today (or yesterday, before today's first game)
    int best_streak = 0;
    int64_t week[7] = {};
    int64_t week_seconds = 0;
    int today = 0;           // today's index in week
  };

 private:
  void RegisterThisGame();
  void LoadProfileGames();
  void PollProfileGames();
  ProfileTotals Totals() const;
  // Playtime: the session counted from Play to the game's exit (profile_view.cpp).
  void BeginSession();
  void CountSession(bool end);
  // "86 h", "2,5 h", "45 min"; "12 días", "1 día".
  std::string HoursText(int64_t seconds) const;
  std::string DaysText(int days) const;
  // The game played last with this profile (profile_games_'s index), or profile_games_.size() if none was.
  size_t LastPlayedGame() const;
  // A game's Play or Continue: this launcher's game starts; another's launcher opens in place of this one.
  bool CanPlay(const ProfileGame& game) const { return game.current || game.installed; }
  void PlayProfileGame(const ProfileGame& game);
  ImTextureID ProfileGameIcon(ProfileGame& game, size_t index);
  ImTextureID AvatarTexture(const profiles::Profile& profile);
  void ForgetAvatar(const std::string& id);
  void SwitchProfile(const std::string& id);
  std::string UsedText(int64_t unix_time) const;    // "Usado ayer"
  std::string WhenText(int64_t unix_time) const;    // "hoy", "ayer", "3 de diciembre" ("... de 2025" in another year)
  std::string UnlockDate(uint64_t filetime) const;  // "12 de octubre de 2026"
  std::string DurationText(int64_t seconds) const;  // "6 h 20 min"
  // A game's icon, else its mark on its accent, in a `size` dp square at `pos`.
  void GameTile(ImVec2 pos, float size, const ProfileGame& game);
  // "Who's playing?" (page_profiles.cpp): every profile, switching, creating.
  void ProfilesPage(const ImRect& window);
  // The profile at the left of its pages (its showcase at the foot with `showcase`); the page's own area at its right.
  ImRect ProfileAside(const ImRect& window, bool showcase);
  void ProfilePage(const ImRect& window);
  void ProfileSummary(const ImRect& body);
  void ProfileGames(const ImRect& window, const ImRect& body);
  void ProfileGamePage(const ImRect& window);
  void ProfileEditPage(const ImRect& window);
  bool profile_games_focused_ = false;  // one of the games' buttons has the focus
  void OpenProfileEdit();
  // The edit page empty, creating another profile.
  void OpenProfileCreate();
  // One of a game's achievements; true when it is to be pinned to the showcase, or taken off it.
  bool AchievementRow(const ImRect& row, const Achievement& a, ImTextureID icon, bool pinned, bool pin_enabled);
  std::vector<ProfileGame> profile_games_;
  ProfileActivity profile_activity_;
  // The games, and every profile's gamerscore over them (the profiles page's levels), read on a thread.
  struct ProfileGamesRead {
    std::vector<ProfileGame> games;
    std::map<std::string, uint32_t> gamerscores;
  };
  std::future<ProfileGamesRead> profile_games_loading_;
  bool profile_games_again_ = false;  // LoadProfileGames asked while a reading ran: again when it ends
  std::map<std::string, uint32_t> profile_gamerscores_;
  std::string profiles_selected_;       // the profiles page's chosen card (a profile's id)
  std::filesystem::path session_profile_;  // the running session's profile folder; empty: none is counted
  int64_t session_start_ = 0;              // Unix time
  uint64_t session_mark_ = 0;              // QueryUnbiasedInterruptTime of the last count (100 ns, sleep excluded)
  bool session_counted_ = false;           // its first stretch was written
  std::map<std::string, ImTextureID> avatar_textures_;
  int profile_tab_ = 0;                 // 0 the summary, 1 the games
  int profile_sort_ = 0;                // the games: last played, most played, most complete, name
  size_t profile_game_ = 0;             // the game of the achievements page, in profile_games_
  int profile_game_filter_ = 0;         // its filter: unlocked, locked, all
  std::string edit_id_;                 // the profile the edit page was opened for; empty: creating one
  Page edit_back_ = Page::kProfiles;    // where Cancel and B go from it
  std::string edit_name_;
  std::string edit_motto_;
  int edit_avatar_ = 0;                 // in profiles::kAvatars; -1 the photo
  int edit_color_ = 0;
  std::optional<Rgba> edit_photo_;      // a photo chosen while editing, not saved yet
  ImTextureID edit_photo_texture_ = ImTextureID_Invalid;
  bool edit_delete_armed_ = false;      // Delete pressed once
  std::string edit_message_;
  bool edit_message_error_ = false;
  profiles::Store store_;
  bool profiles_loaded_ = false;        // LoadProfiles ran (after the first run, if there was one)
  profiles::LegacyData legacy_;
  ProfileDialog profile_dialog_ = ProfileDialog::kNone;
  bool profile_dialog_opened_ = false;  // its popup was opened (the first frame focuses the name)
  bool profile_first_ = false;          // the first profile: the dialog cannot be closed
  std::string new_name_;
  int new_avatar_ = 0;                  // in profiles::kAvatars; -1 the photo
  int new_color_ = 0;
  std::optional<Rgba> new_photo_;
  ImTextureID new_photo_texture_ = ImTextureID_Invalid;
  std::string profile_error_;           // under the dialog's fields
  std::shared_ptr<DialogResult> photo_dialog_ = std::make_shared<DialogResult>();
  std::string profile_notice_;          // the Play page's notice: the saves copied, or why not
  bool profile_notice_error_ = false;

  // The pages a module adds (module.h: modules/guitar_hero/, or none). The last member: gone before the rest.
  std::unique_ptr<Module> module_;
};

}  // namespace launcher
