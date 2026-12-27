// The game's launcher on macOS: main.cpp's program (read it for the why of each step), with what differs here.
//
// - It is libgxnova.dylib, which the game's own program opens (gxnova.h); Play starts that program again with
//   --gxnova_play. Of the two, the one with the window has the icon in the Dock (platform::ShowInDock).
// - Its files and the game's are in the folder that holds the .app, and nowhere else (install_folder.h).
// - Drawn with Metal (ui/gfx_metal.mm). The launcher lays out in pixels, as on Windows; SDL's window sizes and mouse are
//   in points (ScaleMouseEvent).
// - Full screen by default, as on Windows; F11, Alt+Enter or Ctrl+Cmd+F change it.

#include <SDL3/SDL.h>
#define SDL_MAIN_HANDLED  // main is the game's program's; SDL is told with SDL_SetMainReady()
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <unordered_map>

#include "app.h"
#include "controllers.h"
#include "game.h"
#include "game_process.h"
#include "gxnova.h"
#include "install_folder.h"
#include "launcher_log.h"
#include "launcher_version.h"
#include "platform.h"
#include "prepare.h"
#include "ui/backdrop.h"
#include "ui/gfx.h"
#include "ui/keyboard.h"
#include "ui/ui.h"

namespace {

using launcher::App;
namespace platform = launcher::platform;

// The mockup's window and the narrowest layout the pages are made for, in dp: the scale follows the
// window's height, unless the window is narrower than that layout.
constexpr float kDesignWidth = 1280.0f;
constexpr float kDesignHeight = 760.0f;
constexpr float kLayoutWidth = 1200.0f;
// The smallest window, in dp.
constexpr float kMinWidth = 1000.0f;
constexpr float kMinHeight = 600.0f;

float ScaleFor(int width, int height) {
  float scale = std::min(float(height) / kDesignHeight, float(width) / kLayoutWidth);
  // In steps of 1/40: fonts and icons are drawn again only when it changes.
  return std::clamp(std::round(scale * 40.0f) / 40.0f, 0.5f, 4.0f);
}

// Steam's Big Picture: the launcher fills the screen there.
bool SteamWantsFullscreen() { return platform::Environment("SteamGamepadUI").value_or("") == "1"; }

// What follows the program name on the command line (with the leading space).
std::wstring ForwardedArguments() {
  const std::wstring line = GetCommandLineW();
  const size_t end = line.find(L'"', 1);  // the program, always in quotes (platform_posix.cpp)
  return end == std::wstring::npos ? std::wstring() : line.substr(end + 1);
}

// The arguments the launcher received, each with its leading space, without those starting with one of `drop`
// (a quoted argument stays whole).
std::wstring ArgumentsWithout(std::initializer_list<const wchar_t*> drop) {
  std::wstring all = ForwardedArguments();
  std::wstring kept;
  size_t at = 0;
  while (at < all.size()) {
    while (at < all.size() && (all[at] == L' ' || all[at] == L'\t')) ++at;
    if (at >= all.size()) break;
    size_t end = at;
    bool quoted = false;
    while (end < all.size() && (quoted || (all[end] != L' ' && all[end] != L'\t'))) {
      if (all[end] == L'"') quoted = !quoted;
      ++end;
    }
    std::wstring argument = all.substr(at, end - at);
    bool dropped = false;
    for (const wchar_t* prefix : drop) {
      dropped = dropped || argument.rfind(prefix, 0) == 0;
    }
    if (!dropped) kept += L" " + argument;
    at = end;
  }
  return kept;
}

// A text with its %s filled.
std::string Formatted(const char* format, const char* a, const char* b = "") {
  char text[1024];
  std::snprintf(text, sizeof(text), format, a, b);
  return text;
}

void ShowError(const char* text) {
  launcher::Log("error shown: %s", text);
  launcher::SetWaiting(true);  // the message box waits for the player
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, launcher::game::kLauncherName, text, nullptr);
  launcher::SetWaiting(false);
}

// The controllers SDL has, in its order.
void LogGamepads(const char* when) { launcher::Log("controllers %s: %s", when, launcher::ControllersText().c_str()); }

// The kind of an input event, for the log's first input after the game; null for the others.
const char* InputKind(uint32_t type) {
  switch (type) {
    case SDL_EVENT_KEY_DOWN:
      return "a key";
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      return "a mouse button";
    case SDL_EVENT_MOUSE_WHEEL:
      return "the mouse wheel";
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
      return "a controller button";
    default:
      return nullptr;
  }
}

// Whether an event can change what the launcher shows. A controller's stick or trigger moving inside ImGui's dead zone
// (8000; a DualSense's sticks move by a few units at rest, all the time) and its sensors and touchpad do not: counted as
// input, they kept the launcher drawing at the display's rate, a CPU core busy (Gustavo, 2026-11-04). A stick crossing
// the dead zone does, either way, and one held outside it keeps the menus repeating.
bool ChangesSomething(const SDL_Event& event, std::unordered_map<uint64_t, bool>& outside) {
  constexpr int kDeadZone = 8000;
  auto axis = [&outside](uint64_t key, int value) {
    bool out = std::abs(value) > kDeadZone;
    bool& was = outside[key];
    bool changed = out != was;
    was = out;
    return changed;  // a stick held over is GamepadHeld's (the left one); the right one rests over on a guitar
  };
  switch (event.type) {
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
      return axis((uint64_t(event.gaxis.which) << 8) | event.gaxis.axis, event.gaxis.value);
    case SDL_EVENT_JOYSTICK_AXIS_MOTION:
      return axis((uint64_t(event.jaxis.which) << 8) | 0x80 | event.jaxis.axis, event.jaxis.value);
    case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
    case SDL_EVENT_SENSOR_UPDATE:
    case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
    case SDL_EVENT_JOYSTICK_BATTERY_UPDATED:
    // The end of each report (a DualSense's: every frame), with or without a change in it.
    case SDL_EVENT_JOYSTICK_UPDATE_COMPLETE:
    case SDL_EVENT_GAMEPAD_UPDATE_COMPLETE:
      return false;
    default:
      return true;
  }
}

// A control that navigates held (as ImGui last read them: the D-pad, the face buttons, LB and RB, the left stick): the
// menus repeat, so keep drawing. Not the right stick or the triggers: a guitar's whammy bar rests on the right stick,
// fully over, and kept the launcher drawing all the time (launcher 3.11.4).
bool GamepadHeld() {
  constexpr ImGuiKey kNavigation[] = {
      ImGuiKey_GamepadDpadUp,     ImGuiKey_GamepadDpadDown,    ImGuiKey_GamepadDpadLeft,  ImGuiKey_GamepadDpadRight,
      ImGuiKey_GamepadFaceDown,   ImGuiKey_GamepadFaceRight,   ImGuiKey_GamepadFaceLeft,  ImGuiKey_GamepadFaceUp,
      ImGuiKey_GamepadL1,         ImGuiKey_GamepadR1,          ImGuiKey_GamepadStart,     ImGuiKey_GamepadBack,
      ImGuiKey_GamepadLStickUp,   ImGuiKey_GamepadLStickDown,  ImGuiKey_GamepadLStickLeft, ImGuiKey_GamepadLStickRight};
  for (ImGuiKey key : kNavigation) {
    if (ImGui::IsKeyDown(key)) {
      return true;
    }
  }
  return false;
}

const char* FocusText(SDL_Window* window) {
  return SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS ? "with the keyboard focus"
                                                             : "without the keyboard focus";
}

// SDL gives the mouse in points; ImGui and the pages take pixels.
void ScaleMouseEvent(SDL_Event& event, float density) {
  switch (event.type) {
    case SDL_EVENT_MOUSE_MOTION:
      event.motion.x *= density;
      event.motion.y *= density;
      event.motion.xrel *= density;
      event.motion.yrel *= density;
      break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
      event.button.x *= density;
      event.button.y *= density;
      break;
    case SDL_EVENT_MOUSE_WHEEL:
      event.wheel.mouse_x *= density;
      event.wheel.mouse_y *= density;
      break;
    case SDL_EVENT_DROP_FILE:
    case SDL_EVENT_DROP_POSITION:
    case SDL_EVENT_DROP_COMPLETE:
      event.drop.x *= density;
      event.drop.y *= density;
      break;
    default:
      break;
  }
}

}  // namespace

extern "C" __attribute__((visibility("default"))) int GXNovaRun(const GXNovaStart* start) {
  const std::filesystem::path program = platform::ExecutablePath();
  // Where the launcher's and the game's files are, not always the program's folder.
  const std::filesystem::path exe_dir = platform::InstallFolder();
  const bool writable = platform::FolderWritable(exe_dir);
  launcher::OpenLog(exe_dir);
  launcher::Log("%s %s, %s %s, %s", launcher::game::kLauncherName, RECOMP_LAUNCHER_VERSION_STR,
                launcher::game::kRecompExecutable, launcher::game::kVersion, platform::SystemText().c_str());
  launcher::Log("folder: %s", launcher::LogText(exe_dir.wstring()).c_str());
  launcher::Log("opened by %s%s", launcher::LogText(program.filename().wstring()).c_str(),
                start && start->in_game ? ", the game's own program" : "");
  if (std::wstring arguments = ForwardedArguments(); !arguments.empty()) {
    launcher::Log("arguments:%s", launcher::LogText(arguments).c_str());
  }
  launcher::Log("mode: %s", gxnova::ModeName(gxnova::CurrentMode()));
  // RecompLauncher's setup step (prepare.h): no window.
  if (gxnova::HasArgument(launcher::kPrepareArgument)) {
    const int code = launcher::RunPrepare(exe_dir);
    launcher::Log("prepare: exit code %d", code);
    return code;
  }
  // The game started from here asks nothing before its window (src/startup.cpp: the shaders are the launcher's).
  setenv("GXNOVA_LAUNCHER", "1", 1);
  launcher::Settings settings = launcher::LoadSettings(exe_dir);
  uint32_t language = launcher::TextsLanguage(settings.o.launcher_language);
  const launcher::Texts& t = launcher::TextsFor(language);

  SDL_SetMainReady();
  if (!writable) {
    ShowError(Formatted(t.folder_read_only, launcher::game::kLauncherName, exe_dir.c_str()).c_str());
    return 1;
  }
  launcher::UseGamepadMappingsFile();
  launcher::UsePlayStationGuitarDongles();
  launcher::ChooseGameInputReports();
  // Full screen without a Space of its own: macOS slides from one Space to another, after the call returns, and the
  // window has to leave for the game's and come back at once. It covers the display, camera housing included; the pages
  // draw only their picture that high.
  SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "0");
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
    ShowError(SDL_GetError());
    return 1;
  }

  // Centered on the primary display, at the size it had (or the mockup's), and no larger than its usable area. Points.
  const SDL_DisplayID display = SDL_GetPrimaryDisplay();
  SDL_Rect work{0, 0, 1280, 800};
  SDL_GetDisplayUsableBounds(display, &work);
  const int work_width = work.w;
  const int work_height = work.h;
  launcher::Size logical = settings.o.ui_size.first > 0 && settings.o.ui_size.second > 0
                               ? settings.o.ui_size
                               : launcher::Size{int(kDesignWidth), int(kDesignHeight)};
  const float width = float(logical.first);
  const float height = float(logical.second);
  const float fit = std::min({1.0f, float(work_width) * 0.92f / width, float(work_height) * 0.92f / height});
  const int min_width = std::min(int(kMinWidth), work_width);
  const int min_height = std::min(int(kMinHeight), work_height);
  const int window_width = std::max(int(width * fit), min_width);
  const int window_height = std::max(int(height * fit), min_height);

  SDL_Window* window = SDL_CreateWindow(launcher::game::kLauncherName, window_width, window_height,
                                        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                            SDL_WINDOW_METAL);
  if (!window) {
    ShowError(SDL_GetError());
    SDL_Quit();
    return 1;
  }
  SDL_SetWindowPosition(window, work.x + (work_width - window_width) / 2, work.y + (work_height - window_height) / 2);
  SDL_SetWindowMinimumSize(window, min_width, min_height);
  bool fullscreen = settings.o.ui_fullscreen || SteamWantsFullscreen() ||
                    work_width < int(kMinWidth) || work_height < int(kMinHeight);
  if (settings.o.ui_maximized) {
    SDL_MaximizeWindow(window);
  }
  if (fullscreen) {
    SDL_SetWindowFullscreen(window, true);
  }

  // The background picture read while Direct3D, the fonts and the App start, at the size the window will have when it
  // is shown (a full screen's is its monitor's): the first frame has it.
  {
    const float density = std::max(1.0f, SDL_GetDisplayContentScale(display));
    SDL_Rect screen = work;
    SDL_GetDisplayBounds(display, &screen);
    const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(display);
    const float pixels = mode && mode->pixel_density > 0.0f ? mode->pixel_density : density;
    const int width = int(float(fullscreen ? screen.w : settings.o.ui_maximized ? work_width : window_width) * pixels);
    const int height = int(float(fullscreen ? screen.h : settings.o.ui_maximized ? work_height : window_height) * pixels);
    ui::PrefetchBackdrop(width, height);
  }

  launcher::Log("window %dx%d points on a %dx%d work area, %.2f pixels a point%s%s", window_width, window_height,
                work_width, work_height, SDL_GetWindowPixelDensity(window), fullscreen ? ", fullscreen" : "",
                settings.o.ui_maximized ? ", maximized" : "");
  // A dump when the window stops answering or the closing takes too long (launcher_log.h). Declared before the App:
  // it outlives the App's background tasks, whose futures wait when the App goes.
  launcher::Watchdog watchdog(window);
  if (!ui::gfx::Init(window)) {
    ShowError(Formatted(t.no_direct3d, launcher::game::kLauncherName).c_str());
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImGui::GetStyle().FontSizeBase = 16.0f;
  // The widgets draw their own focus ring (ui::FocusRing).
  ImGui::GetStyle().Colors[ImGuiCol_NavCursor] = ImVec4(0, 0, 0, 0);
  ImGui_ImplSDL3_InitForMetal(window);
  if (!ui::LoadFonts()) {
    ShowError((std::string(launcher::game::kLauncherName) + ": the fonts are missing from the executable.").c_str());
    return 1;
  }

  App app(std::move(settings), language);
  app.SetWindow(window);
  // The window's size for the next time, in points, and every setting: before the game starts
  // and when the launcher closes.
  auto save = [&] {
    SDL_WindowFlags flags = SDL_GetWindowFlags(window);
    launcher::Options& o = app.settings().o;
    o.ui_maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
    if (!(flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN))) {
      int w = 0;
      int h = 0;
      SDL_GetWindowSize(window, &w, &h);
      o.ui_size = {w, h};
    }
    return launcher::SaveOptions(app.settings());
  };
  launcher::OpenControllers();
  LogGamepads("at the start");
  platform::Process game;
  uint64_t game_started_at = 0;  // SDL_GetTicks()
  uint64_t returned_at = 0;      // SDL_GetTicks() when the launcher came back from the game
  bool log_first_input = false;  // the first input after the game, and whether the window had the focus
  bool logged_unprimed = false;  // the controller still waits for its buttons to be up
  std::unordered_map<uint64_t, bool> axes_outside;  // ChangesSomething's sticks and triggers outside the dead zone
  uint64_t last_drawn = 0;                           // SDL_GetTicks() of the last frame drawn
  // Drawing all the time for 10 s (the log says which events kept it so).
  uint64_t window_start = 0;
  uint32_t window_frames = 0;
  std::unordered_map<uint32_t, uint32_t> window_events;
  launcher::Page logged_page = launcher::Page::kCount;
  bool hidden = false;  // the game's window is on screen
  SDL_Rect place{};     // where the window was when the game started
  bool start_cancelled = false;  // Cancel on "Starting the game…": the game was ended
  bool shown = false;
  bool primed = false;
  int idle_frames = 0;
  float scale = 0.0f;
  for (;;) {
    // The watchdog's heartbeat (launcher_log.h); while the game runs the launcher waits for it on purpose.
    launcher::Heartbeat();
    launcher::SetWaiting(app.GameRunning());
    // Play: the game starts, and the launcher stays.
    if (app.result() == App::Result::kPlay && app.RefusePlayWithoutSetup()) {
      continue;
    }
    if (app.result() == App::Result::kPlay) {
      if (!save()) {
        ShowError(Formatted(app.texts().save_failed, launcher::game::kOptionsFile).c_str());
      }
      // NativeXRenderer's pipelines first, when this executable, its list or the driver has not had them compiled
      // (pipelines.h): the game's tool reads the options just saved. Play comes back when it is done or skipped.
      if (app.PreparePipelinesFirst(ArgumentsWithout({L"--launcher_"}))) {
        continue;
      }
      // The controllers are the game's while it runs (both reading a DualSense would also set its lights twice).
      launcher::CloseControllers();
      SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
      std::filesystem::path exe = launcher::GameProgram(exe_dir);
      bool found = std::filesystem::exists(exe);
      // The launcher's own options are not the game's.
      std::wstring game_arguments = ArgumentsWithout({L"--launcher_"});
      app.BackupSavesBeforePlay();
      launcher::Log("Play: starting %s%s", launcher::LogText(exe.wstring()).c_str(),
                    launcher::LogText(game_arguments).c_str());
      if (found && game.Start(exe, launcher::GameCommandLine(exe) + game_arguments, exe.parent_path())) {
        launcher::Log("the game runs (process %u)", game.id());
        game_started_at = SDL_GetTicks();
        SDL_GetWindowPosition(window, &place.x, &place.y);
        SDL_GetWindowSize(window, &place.w, &place.h);
        app.GameStarted();
      } else {
        launcher::Log(found ? "the game did not start" : "the game's program is missing");
        launcher::ChooseGameInputReports();
        SDL_InitSubSystem(SDL_INIT_GAMEPAD);
        launcher::OpenControllers();
        app.GameExited(0);
        if (!found) {
          app.StartFailed(Formatted(app.texts().game_missing, launcher::game::kRecompExecutable,
                                    launcher::game::kLauncherName),
                          "");
        } else {
          app.StartFailed(app.texts().start_failed, platform::ErrorMessage(game.error()));
        }
      }
    }
    if (app.GameRunning()) {
      app.GameTick();
      if (app.StartCancelled() && !start_cancelled && !hidden) {
        launcher::Log("the start was cancelled");
        start_cancelled = true;
        game.Kill();
      }
      if (game.Exited()) {
        // Back: the launcher on the Play page, in front, with the controllers.
        uint32_t exit_code = start_cancelled ? 0 : game.ExitCode();
        start_cancelled = false;
        launcher::Log("the game exited (code 0x%08X) after %.1f s", exit_code,
                      double(SDL_GetTicks() - game_started_at) / 1000.0);
        game.Kill();
        launcher::ChooseGameInputReports();
        SDL_InitSubSystem(SDL_INIT_GAMEPAD);
        launcher::OpenControllers();
        SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
        // The releases of the key or click that started the game went unseen (the launcher took no input since).
        io.ClearInputKeys();
        io.ClearInputMouse();
        app.GameExited(exit_code);
        if (hidden) {
          platform::ShowInDock(true);
          // Where it was: the game's fullscreen, in a smaller display mode, has macOS move the other windows.
          if (!(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN)) {
            SDL_SetWindowSize(window, place.w, place.h);
            SDL_SetWindowPosition(window, place.x, place.y);
            SDL_SyncWindow(window);
          }
          SDL_ShowWindow(window);
          hidden = false;
        }
        platform::Activate();
        SDL_RaiseWindow(window);
        launcher::Log("back: %s in front, %s", platform::FrontProgram().c_str(), FocusText(window));
        LogGamepads("after the game");
        returned_at = SDL_GetTicks();
        log_first_input = true;
        logged_unprimed = false;
        // The button that quit the game may still be held: nothing is pressed until all are up.
        primed = false;
        idle_frames = 0;
      } else if (!hidden && game.WindowShown()) {
        launcher::Log("the game's window is on screen: the launcher hides");
        SDL_HideWindow(window);
        platform::LetActivate(game.id(), true);
        platform::ShowInDock(false);
        hidden = true;
      } else if (!hidden) {
        platform::LetActivate(game.id());  // to the game's window when it opens
      }
      if (hidden) {
        // Nothing to draw: see twice a second whether the game has exited (App::GameTick writes the playtime each minute).
        SDL_WaitEventTimeout(nullptr, 500);
        SDL_PumpEvents();
        SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
        continue;
      }
    }

    // Nothing changed for a while: wait for input instead of drawing the same frame.
    const bool idle = idle_frames > 30 && !app.Busy() && !GamepadHeld();
    const uint64_t still = app.Progressing() ? 33 : 250;  // between two frames while idle, in ms
    if (idle) {
      SDL_WaitEventTimeout(nullptr, int(still));
    }
    bool input = false;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      ++window_events[event.type];
      input = ChangesSomething(event, axes_outside) || input;
      ScaleMouseEvent(event, SDL_GetWindowPixelDensity(window));
      if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        launcher::Log("focus lost: the foreground is %s", platform::FrontProgram().c_str());
      } else if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
        launcher::Log("focus back");
      } else if (event.type == SDL_EVENT_WINDOW_OCCLUDED || event.type == SDL_EVENT_WINDOW_MINIMIZED ||
                 event.type == SDL_EVENT_WINDOW_RESTORED) {
        launcher::Log("window %s", event.type == SDL_EVENT_WINDOW_OCCLUDED   ? "occluded"
                                   : event.type == SDL_EVENT_WINDOW_MINIMIZED ? "minimized"
                                                                              : "restored");
      }
      if (event.type == SDL_EVENT_JOYSTICK_ADDED || event.type == SDL_EVENT_GAMEPAD_ADDED ||
          event.type == SDL_EVENT_GAMEPAD_REMOVED) {
        launcher::OpenControllers();
      }
      if (event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED) {
        const char* name = SDL_GetGamepadNameForID(event.gdevice.which);
        const bool twin = event.type == SDL_EVENT_GAMEPAD_ADDED && launcher::IsGameInputTwin(event.gdevice.which);
        launcher::Log("controller %s: %s%s", event.type == SDL_EVENT_GAMEPAD_ADDED ? "connected" : "disconnected",
                      name ? name : "?", twin ? " (GameInput's twin of another: left out)" : "");
      }
      if (log_first_input && !app.GameRunning()) {
        if (const char* kind = InputKind(event.type)) {
          log_first_input = false;
          launcher::Log("first input after the game, %.1f s after it: %s, the window %s",
                        double(SDL_GetTicks() - returned_at) / 1000.0, kind, FocusText(window));
        }
      }
      if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
        ui::gfx::Resize(event.window.data1, event.window.data2);
      }
      // While the game starts the launcher cannot be closed (the game would close with it), and takes no input but
      // Cancel's: the mouse's, and Escape.
      if (app.GameRunning()) {
        if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE && !event.key.repeat) {
          app.CancelStart();
        } else if (event.type == SDL_EVENT_MOUSE_MOTION || event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                   event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
          ImGui_ImplSDL3_ProcessEvent(&event);
        }
        continue;
      }
      if (event.type == SDL_EVENT_QUIT ||
          (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == SDL_GetWindowID(window))) {
        launcher::Log("closing: %s", event.type == SDL_EVENT_QUIT ? "macOS asked" : "the window was closed");
        app.Quit();
        break;
      }
      if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && !app.Listening() &&
          (event.key.key == SDLK_F11 || (event.key.key == SDLK_RETURN && (event.key.mod & SDL_KMOD_ALT)) ||
           (event.key.key == SDLK_F && (event.key.mod & SDL_KMOD_GUI) && (event.key.mod & SDL_KMOD_CTRL)))) {
        fullscreen = !fullscreen;
        launcher::Log("fullscreen %s", fullscreen ? "on" : "off");
        SDL_SetWindowFullscreen(window, fullscreen);
        if (!SteamWantsFullscreen()) {
          app.settings().o.ui_fullscreen = fullscreen;
          launcher::SaveOptions(app.settings());
        }
        continue;
      }
      if (app.OnEvent(event)) {
        continue;
      }
      ImGui_ImplSDL3_ProcessEvent(&event);
    }
    idle_frames = input ? 0 : idle_frames + 1;
    if (app.result() == App::Result::kQuit || app.result() == App::Result::kRestart) {
      break;
    }
    if (app.result() == App::Result::kPlay) {
      continue;
    }
    // Idle, and what came changes nothing on screen (a controller's noise): no frame, unless a quarter of a second (a
    // progress bar's: 33 ms) passed since the last one.
    if (idle && !input && SDL_GetTicks() - last_drawn + 1 < still) {
      continue;
    }
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
      SDL_WaitEventTimeout(nullptr, 100);
      continue;
    }

    int pixel_width = 0;
    int pixel_height = 0;
    if (!shown) {
      // Shown before its first frame, which is then drawn at the size it has on screen: drawn while hidden it was at
      // the windowed size, and a full screen showed it for a moment in its corner on black. Its background picture
      // first (PrefetchBackdrop), for half a second at most.
      ui::WaitForBackdrop(500);
      SDL_ShowWindow(window);
      SDL_RaiseWindow(window);
      shown = true;
      int shown_width = 0;
      int shown_height = 0;
      SDL_GetWindowSizeInPixels(window, &shown_width, &shown_height);
      if (shown_width > 0 && shown_height > 0) ui::gfx::Resize(shown_width, shown_height);
    }
    SDL_GetWindowSizeInPixels(window, &pixel_width, &pixel_height);
    if (float s = ScaleFor(pixel_width, pixel_height); s != scale) {
      scale = s;
      ui::SetScale(scale);
      ui::ReleasePictures();
    }
    // The controller navigates once the buttons held at the start are up, and not while a key is being
    // assigned (B cancels that, App::OnKeyCapture).
    // A controller button held when the window opened (the A that started the launcher from Big Picture) must
    // not press anything; neither must the one just assigned on the Gamepad page (App::GamepadLocked), nor the
    // one that quit the game.
    if (!primed && !ui::AnyGamepadButtonDown()) {
      primed = true;
    }
    if (!primed && !logged_unprimed && returned_at && SDL_GetTicks() - returned_at > 3000) {
      // Still a button or a trigger read as held, 3 s after the game: a controller resting pressed would keep the
      // controller from navigating.
      logged_unprimed = true;
      std::string held;
      for (int key = ImGuiKey_GamepadStart; key <= ImGuiKey_GamepadR3; ++key) {
        if (ImGui::IsKeyDown(ImGuiKey(key))) {
          held += std::string(held.empty() ? "" : ", ") + ImGui::GetKeyName(ImGuiKey(key));
        }
      }
      launcher::Log("the controller does not navigate yet: %s held", held.c_str());
    }
    if (app.page() != logged_page) {
      logged_page = app.page();
      launcher::Log("page: %s", launcher::PageName(logged_page));
    }
    // Nor while the on-screen keyboard is open (ui/keyboard.h): it alone reads the controller and the keyboard.
    const bool typing = ui::KeyboardOpen();
    if (primed && !app.Listening() && !app.GamepadLocked() && !app.GameRunning() && !typing) {
      io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    } else {
      io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
    }
    if (typing) {
      io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
    } else {
      io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    }

    ui::gfx::NewFrame();
    ImGui_ImplSDL3_NewFrame();
    // Pixels: no framebuffer scale (the backend gives the size in points).
    io.DisplaySize = ImVec2(float(pixel_width), float(pixel_height));
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    if (SDL_GetMouseFocus() != window && !(SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_MASK(SDL_BUTTON_LEFT))) {
      // The backend's position for a mouse outside the window is in points: none instead.
      io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
    ImGui::NewFrame();
    app.Frame(ImVec2(float(pixel_width), float(pixel_height)));
    ImGui::Render();
    ui::gfx::BeginFrame(ui::col::kBackground);
    ui::gfx::Render(ImGui::GetDrawData());
    ui::gfx::Present();
    last_drawn = SDL_GetTicks();
    // Drawing all the time for 10 s (more than 30 frames a second): which events kept it so.
    ++window_frames;
    if (last_drawn - window_start >= 10'000) {
      if (window_frames > 300) {
        std::string events;
        for (const auto& [type, count] : window_events) {
          char item[48];
          std::snprintf(item, sizeof(item), "%s0x%X x%u", events.empty() ? "" : ", ", type, count);
          events += item;
        }
        std::string busy = app.BusyReasons();
        launcher::Log("drawing all the time: %u frames in %.1f s; busy: %s; a controller held: %s; events (SDL type x "
                      "count): %s",
                      window_frames, double(last_drawn - window_start) / 1000.0, busy.empty() ? "no" : busy.c_str(),
                      GamepadHeld() ? "yes" : "no", events.empty() ? "none" : events.c_str());
      }
      window_start = last_drawn;
      window_frames = 0;
      window_events.clear();
    }
  }

  launcher::Log(app.result() == App::Result::kRestart ? "closing to start again" : "closing");
  watchdog.Closing();
  launcher::Log(save() ? "options saved" : "the options could not be saved");
  // After an update: the new launcher, in place of this one. This process waits for it (and is gone only then), so
  // that Steam still sees the program it started running.
  platform::Process next;
  bool restarted = false;
  if (app.result() == App::Result::kRestart) {
    std::wstring arguments = ArgumentsWithout({L"--launcher_updated_from", L"--launcher_first_run"});
    std::string from = app.UpdatedFromArgument();
    if (!from.empty()) arguments += L" " + std::wstring(from.begin(), from.end());
    const std::filesystem::path& restart = program;
    launcher::Log("starting %s", launcher::LogText(restart.wstring()).c_str());
    restarted = next.Start(restart, L"\"" + restart.wstring() + L"\"" + arguments, restart.parent_path());
    if (!restarted) ShowError(platform::ErrorMessage(next.error()).c_str());
  }
  app.WaitForTasks();
  app.ReleaseTextures();
  ui::ReleasePictures();
  ImGui_ImplSDL3_Shutdown();
  ui::gfx::Shutdown();  // ImGui's Metal backend too
  ImGui::DestroyContext();
  launcher::Log("closing: ImGui and Metal done");
  SDL_DestroyWindow(window);
  SDL_Quit();
  launcher::Log("closed");
  if (restarted) {
    watchdog.Stop();
    next.Wait(std::chrono::milliseconds(-1));
    return int(next.ExitCode());
  }
  return 0;
}
