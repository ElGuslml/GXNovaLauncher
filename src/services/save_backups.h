// Backups of a game's saves (GHWoRRecomp 2026-12-17, Gustavo: a backup each time the game starts, at most 10, any of
// them restored from Settings > Saves). No SDL or Dear ImGui here, so that a game's program could link it too.
//
// What is copied, from the save root (the profile's folder the game runs with, profile_store.h's ForGame, else the
// installation's user data folder):
//   B13EBABEBABEBABE\<TITLEID>\   the game's saves
//   <TITLEID>\                    in a profile: its settings in that game and what the game keeps there of its own;
//                                 in the user data folder only <TITLEID>\profile\ (the rest there is not the player's)
// Not copied: the achievements' unlocks and the playtime (Gustavo: they stay as they are when a save is restored).
//
// Where: <store>\save_backups\<profile id>\<TITLEID>\<YYYY-MM-DD_HHMMSS>\ (without a profile, <user data>\save_backups\
// <TITLEID>\...), each a backup.toml and a files\ folder with the copies, as they are under the root.
//
// A backup is made only when the saves differ from every backup kept (their fingerprint): starting the game and leaving
// without playing makes none, and neither does the start after a restore (the saves are then that backup's), so a
// "restoring session" pushes no backup out. Automatic backups (Play) are kept up to a number, the oldest unpinned one
// deleted; pinned ones are kept until unpinned or deleted; "before restoring" and "before changing version" keep their
// newest one only.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace launcher::saves {

// Where a game's saves and their backups are.
struct Location {
  std::filesystem::path root;     // the profile's folder, or the user data folder
  std::filesystem::path backups;  // ...\save_backups\<profile id>\<TITLEID>
  bool profile = false;           // the root is a profile's (else the installation's user data folder)
  uint32_t title_id = 0;
};
// The game's location: the profile it runs with, else the user data folder (as the game decides).
Location Locate(const std::filesystem::path& user_data, uint32_t title_id);

enum class Kind {
  kAutomatic,      // at Play
  kManual,         // "Back up now": pinned
  kBeforeRestore,  // the saves as they were before a restore (one kept)
  kBeforeVersion,  // before another version of the game was installed (one kept)
};
const char* KindName(Kind kind);

struct Backup {
  std::filesystem::path folder;
  int64_t created = 0;     // Unix time
  int64_t created_ms = 0;  // the same in milliseconds: the list's order
  Kind kind = Kind::kAutomatic;
  bool pinned = false;
  std::string fingerprint;  // SHA-256 over the files' paths, sizes and contents
  uint64_t bytes = 0;
  int files = 0;
  std::string version;      // the game's version that made it
};

// The backups kept, newest first.
std::vector<Backup> List(const Location& location);

// The saves' fingerprint as they are now; `files` 0 when there are none.
struct Measure {
  std::string fingerprint;
  uint64_t bytes = 0;
  int files = 0;
};
Measure MeasureSaves(const Location& location);

struct Made {
  enum class Result { kMade, kUnchanged, kNothing, kFailed } result = Result::kFailed;
  Backup backup;     // kMade: the new one; kUnchanged: the backup that already has these saves
  std::string error;  // kFailed
};
// A backup of the saves as they are, unless a backup kept already has them (kUnchanged; a manual backup then pins
// that one) or there are none (kNothing). Automatic ones beyond `keep_automatic` go, the oldest first.
Made MakeBackup(const Location& location, Kind kind, std::string_view version, int keep_automatic);

bool SetPinned(const Backup& backup, bool pinned);
bool Delete(const Backup& backup);

// The backup's saves put in place of the current ones (only while the game is not running), the current ones kept
// first as "before restoring" when no backup has them. On a failure the saves are as they were.
struct Restored {
  bool ok = false;
  std::string error;
};
Restored Restore(const Location& location, const Backup& backup, std::string_view version);

}  // namespace launcher::saves
