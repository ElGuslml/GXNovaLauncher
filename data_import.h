// GXNova's "data move" module (gxnova_mode.h, Module::kDataMove): a game folder that was played standalone and is then
// started by RecompLauncher with the game's recomplauncher.json keeps its data in RecompLauncher's data folder from then
// on (DataFolder), which starts empty. What the game had stays where it was, unseen:
//   - userdata\ next to the program (the DLC, the mod packs, the imported content, the caches);
//   - the launcher's options and the game's base settings next to the program (game.h's kOptionsFile, kConfigFile);
//   - the profiles in the store every launcher shares standalone (%APPDATA%\ElGuslml Recomps: the saves, the
//     achievements, the playtime).
// RecompLauncher's rules forbid copying old data in by itself at the first start, so the launcher offers it, and the
// player presses: userdata\ is moved in (a rename: the data folder is inside the game's folder), the profiles copied (the
// other games, standalone, still use the shared store). Nothing else is replaced: a file the data folder already has
// stays, and the one of before stays where it was.
//
// The answer is kept in the data folder (gxnova_data_import.toml): offered once at the start; Settings > Saves offers it
// again while there is something to bring.

#pragma once

#include <filesystem>
#include <string>

namespace launcher::data_import {

struct Found {
  bool userdata = false;  // userdata\ next to the program has something
  bool settings = false;  // the options or the base settings next to the program
  int profiles = 0;       // profiles in the shared store the data folder's store does not have
  bool Any() const { return userdata || settings || profiles > 0; }
};
// What there is to bring (nothing outside kRecompLauncher's mode, or with ELGUSLML_RECOMPS_DIR, a test store, set).
Found Look(const std::filesystem::path& exe_dir);

enum class Answer { kNone, kDeclined, kDone };
Answer Asked();
// "Not now": not offered at the start again.
void Decline();

struct Result {
  bool ok = false;
  int moved = 0;     // files and folders moved from userdata\ (a folder moved whole counts once)
  int left = 0;      // files left in userdata\: the data folder has a file of that name already
  int profiles = 0;  // profiles copied
  std::string error;  // UTF-8
};
// Moves and copies (above; the settings of before replace the data folder's, which are the defaults the launcher wrote at
// its first start there), then writes the answer with a notice for the next start (TakeNotice).
Result MoveAndImport(const std::filesystem::path& exe_dir);
// After MoveAndImport the launcher starts again: true once, at that start (the notice is then cleared).
bool TakeNotice();

}  // namespace launcher::data_import
