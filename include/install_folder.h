// macOS: the folder the game is installed in. The game and its launcher write everything there and nowhere else, so
// that moving, copying or deleting that folder takes the whole game with it: the settings, userdata/, logs/,
// profile_store/ (the profiles and their saves) and assets/ (the disc's files). Under RecompLauncher with the game's
// file, its data folder (gxnova_mode.h) takes the place of all of them but assets/.
//
// Apart from platform.h, which stands for <windows.h>: the game's program includes this one too, and both see the same
// folder.

#pragma once

#include <filesystem>

namespace launcher::platform {

// The folder that holds the .app (a release's: the .app, assets/, README.txt). Not the .app itself, which is signed and
// is replaced by an update.
// - An .app opened where it was downloaded may run from a read-only copy macOS makes under another path (App
//   Translocation): the folder is the one the player sees, not the copy's.
// - An .app alone in a folder that is not the game's (Applications, Desktop, Downloads, Documents, the home folder, a
//   volume's root): a folder with the .app's name beside it, so that the game's files are not loose among the player's.
//   Putting the .app into that folder later changes nothing.
// A build run from its folder, not in an .app: that folder.
std::filesystem::path InstallFolder();

// Whether files can be made in `folder` (made if missing). False too when the player told macOS not to let the game into
// Downloads, Desktop or Documents.
bool FolderWritable(const std::filesystem::path& folder);

}  // namespace launcher::platform
