// GXNova's modes and modules: what the launcher does depends on who started it.
//
// - Standalone: the game was downloaded from its releases (the zip or the setup) and is started by its own program.
//   Everything as it always was: the launcher installs the game from the player's disc image, updates itself, backs
//   the saves up, and the data lives where it always lived (userdata\ next to the program, the profiles in the shared
//   store, %APPDATA%\ElGuslml Recomps).
// - RecompLauncher: RecompLauncher (recomplauncher.com) installed and started it, RECOMPLAUNCHER=1. RecompLauncher
//   installs and updates the game itself and forbids a game updating itself under it, so GXNova's updates are off.
//   - With the game's recomplauncher.json (RECOMPLAUNCHER_DATA is set: the folder RecompLauncher keeps the game's data
//     in, {install}\recompdata): RecompLauncher also sets the game up from the player's copy (Easy Setup and the
//     game's --prepare step) and backs the saves up, so those modules are off too; everything the game and the
//     launcher write goes into that folder (DataFolder), the profiles' store included.
//   - Without it (a release from before the file, which RecompLauncher installs as it is): only the updates are off.
//
// A module is a part of the launcher that can be on or off per mode: each game says where each of its modules runs
// (game.h's kModules, usually kDefaultModules). Header only, with no dependency: the launcher, its profiles' store and
// the game's program read the same mode (the game inherits the variables from the launcher that starts it).

#pragma once

#include <cstdlib>
#include <filesystem>
#include <string>

namespace gxnova {

enum class Mode {
  kStandalone,
  kRecompLauncherBare,  // RECOMPLAUNCHER=1 without RECOMPLAUNCHER_DATA: the release has no recomplauncher.json
  kRecompLauncher,      // RECOMPLAUNCHER=1 and RECOMPLAUNCHER_DATA
};

namespace detail {

// A variable as a path, which holds the system's own characters; empty when it is not set.
inline std::filesystem::path Environment(const wchar_t* name) {
#ifdef _WIN32
  wchar_t* value = nullptr;
  size_t length = 0;
  if (_wdupenv_s(&value, &length, name) != 0 || !value) return {};
  std::filesystem::path text(value);
  std::free(value);
  return text;
#else
  const char* value = std::getenv(std::filesystem::path(name).c_str());
  return value ? std::filesystem::path(value) : std::filesystem::path();
#endif
}

struct State {
  Mode mode = Mode::kStandalone;
  std::filesystem::path data;
};

inline const State& Read() {
  static const State state = [] {
    State s;
    if (Environment(L"RECOMPLAUNCHER") != L"1") return s;
    const std::filesystem::path data = Environment(L"RECOMPLAUNCHER_DATA");
    if (data.empty()) {
      s.mode = Mode::kRecompLauncherBare;
      return s;
    }
    s.mode = Mode::kRecompLauncher;
    s.data = data;
    return s;
  }();
  return state;
}

}  // namespace detail

// Read once, at the first call.
inline Mode CurrentMode() { return detail::Read().mode; }
inline bool UnderRecompLauncher() { return CurrentMode() != Mode::kStandalone; }
inline const char* ModeName(Mode mode) {
  switch (mode) {
    case Mode::kRecompLauncherBare:
      return "RecompLauncher (no recomplauncher.json)";
    case Mode::kRecompLauncher:
      return "RecompLauncher";
    default:
      return "standalone";
  }
}

// RecompLauncher's data folder for the game (RECOMPLAUNCHER_DATA), in kRecompLauncher only; empty otherwise. Under it:
//   userdata\           what userdata\ next to the program holds standalone (DLC, mod packs, imported content, the
//                       achievements' list, cache\)
//   profile_store\      the profiles' store (profile_store.h): the saves, the achievements' unlocks, the playtime
//   logs\               the game's and the launcher's logs
//   <config>, <options> the game's base settings and the launcher's options (game.h's kConfigFile, kOptionsFile)
inline const std::filesystem::path& DataFolder() { return detail::Read().data; }

// The folders under DataFolder (empty paths standalone).
inline std::filesystem::path DataUserFolder() { return DataFolder().empty() ? DataFolder() : DataFolder() / L"userdata"; }
inline std::filesystem::path DataProfileStore() {
  return DataFolder().empty() ? DataFolder() : DataFolder() / L"profile_store";
}
inline std::filesystem::path DataLogFolder() { return DataFolder().empty() ? DataFolder() : DataFolder() / L"logs"; }

// --- Modules ---

enum class Module {
  kUpdates,           // GXNova updating itself: the check at the start, Settings > Updates, Home's card
  kDiscInstall,       // the first run: the game's files from the player's disc image (page_install.cpp)
  kShaderPrep,        // "Compiling shaders" before Play when the pipelines are not compiled (pipelines.h)
  kSaveBackups,       // the saves' backups at Play, Settings > Saves (save_backups.h)
  kGameInputInstall,  // Controls' Install button for Microsoft GameInput (an MSI: Windows asks for an administrator)
  kDataMove,          // RecompLauncher's data folder empty while the game's folder has data: offered to move it in
  kCount
};

// The modes a module runs in.
struct Modes {
  bool standalone = true;
  bool recomp_launcher_bare = true;
  bool recomp_launcher = true;
  constexpr bool In(Mode mode) const {
    return mode == Mode::kStandalone           ? standalone
           : mode == Mode::kRecompLauncherBare ? recomp_launcher_bare
                                               : recomp_launcher;
  }
};
inline constexpr Modes kEverywhere{true, true, true};
inline constexpr Modes kStandaloneOnly{true, false, false};
inline constexpr Modes kWithoutRecompLauncherSetup{true, true, false};  // standalone, or RecompLauncher without the file
inline constexpr Modes kRecompLauncherOnly{false, false, true};
inline constexpr Modes kNowhere{false, false, false};

struct ModuleTable {
  Modes modes[int(Module::kCount)];
  constexpr const Modes& operator[](Module module) const { return modes[int(module)]; }
};

// What RecompLauncher's rules ask for: no self-update under it, no administrator; with the game's file, its Easy Setup
// and its save backups in place of GXNova's. The shaders stay everywhere: the --prepare step compiles them, and GXNova
// does it again only when something changed since (a new driver).
inline constexpr ModuleTable kDefaultModules = {{
#ifdef _WIN32
    kStandaloneOnly,               // kUpdates
#else
    kNowhere,                      // kUpdates: the releases are for Windows
#endif
    kWithoutRecompLauncherSetup,   // kDiscInstall
    kEverywhere,                   // kShaderPrep
    kWithoutRecompLauncherSetup,   // kSaveBackups
#ifdef _WIN32
    kStandaloneOnly,               // kGameInputInstall
#else
    kNowhere,                      // kGameInputInstall
#endif
    kRecompLauncherOnly,           // kDataMove
}};

inline bool ModuleOn(const ModuleTable& table, Module module) { return table[module].In(CurrentMode()); }

}  // namespace gxnova
