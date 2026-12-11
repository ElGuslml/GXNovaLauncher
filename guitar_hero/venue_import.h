// Venues imported from Guitar Hero 5, Band Hero, GH Metallica and GH Van Halen into Warriors of Rock
// (game::kCharacterImport; GHWoRRecomp's local_docs/95, 99, 102, 104 and 110): each venue WoR lacks converted from the
// player's own files of the other game into WoR's layout and written into that game's pack (character_import.h's
// Mods\imported-<game>\), which the game loads (GHWoRRecomp's src/imported_venues.cpp):
//   files\data\zones\<zone>.pak.xen                the zone (its scenes re-laid, its materials WoR's, the globals and
//                                                  scripts it needs that WoR lacks in a QB file of its own, its
//                                                  lighting snapshots baked, its LUT)
//   files\data\zones\imported_venues_<game>.txt    their definitions ([venue] blocks)
//   files\data\streams\imported_encores_<game>.*   the encores' sounds (an FSB4 bank and its index; GH Van Halen's
//                                                  encores have none)
// The World Tour-era games' zones (GH Metallica's, GH Van Halen's) also get their scenes and props in WoR's layout,
// WoR's crowd peds and crowd sounds, their particles and light groups read as in their games, and GH Metallica's band
// encore clips in WoR's format (venue_wt.h).
// What the converter decides from the games' executables and debug names (which globals and scripts WoR lacks, the
// particle definitions, skeletons and textures to bring, the skins WoR has its own copy of) is in venue_recipes.inc,
// written by GHWoRRecomp's local_docs/evidence/95_gh5_venues/gen_recipe.py from its Python converter: names and keys
// only. Nothing of the games is in the launcher.

#pragma once

#include <atomic>
#include <filesystem>
#include <functional>

#include "character_import.h"

namespace launcher {

// The venues an import of the game brings (0 for a game without).
int VenueCount(SourceGame game);

// Converts the game's venues into `out_dir` (a pack being written: its files\data\zones and files\data\streams).
// `wor_data`: WoR's own DATA folder (its compressed\ZONES are the references). Adds the venues written, those with
// their encore's sound, a venue skipped and why, and the bytes to `result`; throws std::runtime_error when the game's
// files cannot be read. `progress` is told the venues done; `cancel` stops the work.
void ImportVenues(SourceGame game, const SourceFiles& files, const std::filesystem::path& wor_data,
                  const std::filesystem::path& out_dir, const ImportTexts& texts, ImportResult& result,
                  const std::function<void(int done, int total)>& progress = {},
                  const std::atomic<bool>* cancel = nullptr);

}  // namespace launcher
