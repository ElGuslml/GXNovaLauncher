// Characters imported from other Guitar Hero games into Warriors of Rock (game::kCharacterImport; GHWoRRecomp's
// local_docs/87, 89, 91, 92 and 95: GH III, GH Metallica, GH Van Halen, GH5 and Band Hero): the player's own files of
// the other game (an installed recomp, a disc image or a folder) are
// read, each character converted to WoR's formats and written as a mod pack of its own, Mods\imported-<game>\
// (mod_packs.h), which the game loads at its start (GHWoRRecomp's src/imported_characters.cpp):
//   files\data\pak\archive\cas_imported_<game>.pak.xen / .pab.xen   the pieces (skins, textures, skeletons, cloth,
//                                                                    instrument parts)
//   files\data\pak\archive\cas_imported_<game>.txt                   their definitions ([character], [instrument],
//                                                                    [instrument_preset] and [song] blocks; a World
//                                                                    Tour-era character's look= 1, 2 or zombie)
// Nothing of the games is in the launcher: only where to find each piece and how to convert it.

#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace launcher {

// The other game's files, by their path from the game's root (DATA/COMPRESSED/PAK/Axel_1.pak.xen), case ignored.
class SourceFiles {
 public:
  virtual ~SourceFiles() = default;
  virtual bool Exists(std::string_view path) const = 0;
  virtual std::optional<std::vector<uint8_t>> Read(std::string_view path) const = 0;
  // `size` bytes of a file from `offset` (an archive's file in GH5's 500 MB cas_pieces.pab): nullopt past its end.
  virtual std::optional<std::vector<uint8_t>> ReadRange(std::string_view path, uint64_t offset, size_t size) const = 0;
  // Where they are, for the player (UTF-8).
  virtual std::string Describe() const = 0;
};
// A folder holding the game's DATA (an installed recomp's assets\, an extracted disc).
std::unique_ptr<SourceFiles> FolderSource(const std::filesystem::path& root);
// An Xbox 360 disc image (iso.h).
std::unique_ptr<SourceFiles> DiscSource(const std::filesystem::path& image);

// The source games, in the order the game's menu shows them (GHWoRRecomp's src/imported_characters.cpp kGames).
enum class SourceGame { kGh3, kGhm, kGh5, kBh, kGhvh };
struct SourceGameInfo {
  SourceGame game;
  const char* id;     // the game's key in the files: cas_imported_<id>, Mods\imported-<id>
  const char* name;   // "Guitar Hero III: Legends of Rock"
  uint32_t title_id;  // its recomp in the profile store
  // Its songs' band (its pack's [song] blocks; GHWoRRecomp's local_docs/94 section 9): the game's cvar and its values,
  // "off" first (the players' own characters), then the band's looks ("normal", "alternate", "zombie": the
  // definitions' look= 1, 2, zombie). Null where its songs have no band.
  const char* band_cvar = nullptr;
  std::span<const char* const> band_looks = {};
};
const std::vector<SourceGameInfo>& SourceGames();
// The source's files hold the game (the files the import needs are there).
bool HasGame(const SourceFiles& files, SourceGame game);

// The game's pack in the Mods folder (imported-<game>) and its definitions there
// (files\data\pak\archive\cas_imported_<game>.txt).
std::string PackFolderName(SourceGame game);
std::filesystem::path DefinitionsPath(const std::filesystem::path& pack_dir, SourceGame game);
// A look of a pack's definitions: its id (the game's, imported_characters_off's), its character (group, its name) and
// its variant's name.
struct ImportedLook {
  std::string id, group, group_name, variant;
};
std::vector<ImportedLook> ReadImportedLooks(const std::filesystem::path& definitions);
// An instrument of a pack's definitions (its [instrument_preset]: GH Van Halen's guitars and basses): its id (the
// game's, imported_instruments_off's), its name and whether it is a bass.
struct ImportedInstrument {
  std::string id, name;
  bool bass = false;
};
std::vector<ImportedInstrument> ReadImportedInstruments(const std::filesystem::path& definitions);
// A venue of the Mods folder's packs (files\data\zones\imported_venues_<game>.txt, GHWoRRecomp's
// src/imported_venues.cpp): its id (imported_venues_off's), its name and the pack holding it.
struct ImportedVenue {
  std::string id, name, pack;
};
// Every pack's venues of the game `game_id` (gh5, bh), in the packs' order then the definitions'.
std::vector<ImportedVenue> ReadImportedVenues(const std::filesystem::path& mods_folder, std::string_view game_id);

// What an import writes (Mods > Import's ticks): the characters, the game's own instruments (GH Van Halen's guitars
// and basses: a character then plays its own only with them).
struct ImportWhat {
  bool characters = true;
  bool instruments = true;
};

// The words of the variants' names, in the launcher's language ("Outfit", "Style": GH III's own terms, 2026-11-30;
// "Zombie").
struct ImportTexts {
  std::string outfit = "Outfit";
  std::string style = "Style";
  std::string zombie = "Zombie";  // GH Metallica's zombie looks
  // The launcher's language (an XLanguage id: 1 English, 3 German, 4 French, 5 Spanish, 6 Italian): GH5's and Band
  // Hero's names and outfits are read from that language's texts of the player's game (qs*.pak).
  uint32_t language = 1;
};

struct ImportResult {
  bool ok = false;
  std::string error;                 // in English (the log), when not ok
  int characters = 0;                // the definitions written
  int with_hair = 0;                 // of them with moving hair (a .clt, hair_cloth.h)
  int instruments = 0;               // the instrument parts written (guitars' and basses' bodies, necks, ...)
  std::vector<std::string> skipped;  // a look not converted and why (the log)
  uint64_t bytes = 0;                // the pack's size
};

// Converts the game's characters into `pack_dir` (written whole: a pack there before is replaced only once the new
// one is complete). `wor_archives`: WoR's own pak\archive folder (its skeletons are the references). `progress` is
// told the looks done and their count; `cancel` stops the work (nothing left behind). Run it off the UI thread.
ImportResult ImportCharacters(SourceGame game, const SourceFiles& files, const std::filesystem::path& wor_archives,
                              const std::filesystem::path& pack_dir, const ImportTexts& texts,
                              const std::function<void(int done, int total)>& progress = {},
                              const std::atomic<bool>* cancel = nullptr, const ImportWhat& what = {});

}  // namespace launcher
