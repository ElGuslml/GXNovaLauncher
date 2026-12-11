// Mods > Import's Highways (GHWoRRecomp's local_docs/100): a World Tour-era game's note highways (GH Metallica's 28,
// GH Van Halen's 21, World Tour's 9 among them in both) decoded from the player's own files into pictures of the
// Highway gallery's folder (highway.h), "GH Van Halen - Rockets.png", each named as its game names it in the launcher's
// language. The pack of the game lists them (highways.txt), so that Delete and another import take away its own and
// no other pack's.

#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <vector>

#include "character_import.h"

namespace launcher {

// The highways a source game offers (0: none, GH5's and Band Hero's own is Warriors of Rock's).
int HighwayCount(SourceGame game);
// Writes the game's highways into `folder` (made if missing) and lists them in `work` (the pack being written):
// result.highways, its files in result.highway_files. `progress` is told the highways done and their count.
void ImportHighways(SourceGame game, const SourceFiles& files, const std::filesystem::path& folder,
                    const std::filesystem::path& work, const ImportTexts& texts, ImportResult& result,
                    const std::function<void(int, int)>& progress = {}, const std::atomic<bool>* cancel = nullptr);
// The pictures a pack wrote (its highways.txt), as they are listed.
std::vector<std::filesystem::path> ReadImportedHighways(const std::filesystem::path& pack_dir);
// Deletes the pictures of `pictures` that no pack of `mods_folder` but `except_pack` lists and `keep` does not hold
// (a pack deleted, or replaced by another import); the count deleted.
int RemoveHighwayPictures(const std::vector<std::filesystem::path>& pictures, const std::filesystem::path& mods_folder,
                          const std::filesystem::path& except_pack, const std::vector<std::filesystem::path>& keep = {});

}  // namespace launcher
