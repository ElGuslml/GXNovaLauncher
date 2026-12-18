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
#include <map>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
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
  // Every file's path, where the source can list them (a folder of mods: GHWT:DE's custom characters); else none.
  virtual std::vector<std::string> List() const { return {}; }
};
// The game's texts in an XLanguage (1 English, 3 German, 4 French, 5 Spanish, 6 Italian;
// DATA/compressed/PAK/qs*.pak.xen), by their key, as UTF-8: the names of GH5's and Band Hero's characters and venues.
std::unordered_map<uint32_t, std::string> ReadGameTexts(const SourceFiles& files, uint32_t language);
// A folder holding the game's DATA (an installed recomp's assets\, an extracted disc).
std::unique_ptr<SourceFiles> FolderSource(const std::filesystem::path& root);
// An Xbox 360 disc image (iso.h).
std::unique_ptr<SourceFiles> DiscSource(const std::filesystem::path& image);
// A folder of mods: every file under it by its path from it (lower case, '/'), listed (GHWT:DE's custom characters,
// each mod a folder with its character.ini).
std::unique_ptr<SourceFiles> ModsFolderSource(const std::filesystem::path& root);
// The GHWT:DE mods of a folder (Custom > Characters): each character.ini's mod folder (its path from the root, '/'),
// its [CharacterInfo] Name= and [ModInfo] Author= / Version=, and the group ImportWtde gives it (its id's letters, lower
// case, numbered after a namesake as the import numbers it); `problem` set when the import cannot read it (no Name= or
// no Mesh=). In the import's order.
struct WtdeMod {
  std::string folder, name, author, version, group;
  bool problem = false;
};
std::vector<WtdeMod> ListWtdeMods(const SourceFiles& files);

// The source games, in the order the game's menu shows them (GHWoRRecomp's src/imported_characters.cpp kGames).
// kGhwtde: Guitar Hero World Tour: Definitive Edition's custom characters (a folder of the player's mods; wtde_skin.h).
enum class SourceGame { kGh3, kGhm, kGh5, kBh, kGhvh, kGhsh, kGhwtde, kGhwt, kGha };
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
  // Its imported venues' brightness (Mods > Stage, a row under the game's venues): the game's cvar, in percent
  // (kVenueBrightness). Null where the game's venues cannot be imported.
  const char* venue_brightness_cvar = nullptr;
  // Its drummer's own kits outside its venues (Mods > Characters, a row under the band's; GHWoRRecomp's
  // local_docs/122: GH Van Halen's Alex, five): the game's cvar and its values ("1".."5"). Null where none.
  const char* kit_cvar = nullptr;
  std::span<const char* const> kit_values = {};
  // Its guest artists in their songs (Mods > Characters, a row under the game's; GHWoRRecomp's local_docs/122): the
  // game's cvar and its values ("off", "on"). Null where none.
  const char* guests_cvar = nullptr;
  std::span<const char* const> guests_values = {};
};
// The values a game's rows start with (GHWoRRecomp's local_docs/171, GHWoR: Ultimate Edition): the band in its songs
// in its normal looks, and its guest artists on; any other row its first value.
inline const char* DefaultBandLook(const SourceGameInfo& info) {
  for (const char* v : info.band_looks) {
    if (std::string_view(v) == "normal") return v;
  }
  return info.band_looks.empty() ? "" : info.band_looks.front();
}
inline const char* DefaultGuests(const SourceGameInfo& info) {
  for (const char* v : info.guests_values) {
    if (std::string_view(v) == "on") return v;
  }
  return info.guests_values.empty() ? "" : info.guests_values.front();
}
// The brightness values Mods > Stage offers for a game's imported venues, in percent; 100 = as converted.
inline constexpr int kVenueBrightness[] = {80, 90, 100, 110, 120, 130, 140, 150, 160, 170, 180, 190, 200};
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
  std::string mesh;  // its skin and textures in the pack's archive (mesh.skin, mesh.tex), for the preview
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
  bool encore = true;  // its encore changes its stage (the definitions' encore, 1 when absent): listed twice in the game
};
// Every pack's venues of the game `game_id` (gh5, bh), in the packs' order then the definitions'.
std::vector<ImportedVenue> ReadImportedVenues(const std::filesystem::path& mods_folder, std::string_view game_id);

// What an import writes (Mods > Import's ticks): the characters, the game's own instruments (GH Van Halen's guitars
// and basses: a character then plays its own only with them).
struct ImportWhat {
  bool characters = true;
  bool instruments = true;
  bool venues = true;  // GH5's and Band Hero's venues (venue_import.h)
  // GH Metallica's and GH Van Halen's highways as pictures of the Highway gallery's folder (highway_import.h); none
  // when the folder is empty.
  bool highways = true;
  std::filesystem::path highway_folder;
  // GH Metallica's songs into the game's DLC folder (dlc.h's DlcFolder), a content folder of their own
  // (song_import.h); none when the folder is empty.
  bool songs = true;
  std::filesystem::path songs_folder;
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
  int venues = 0;                    // the venues written (venue_import.h)
  int encores = 0;                   // of them with their encore's sound
  int highways = 0;                  // the highways' pictures written (highway_import.h)
  std::vector<std::filesystem::path> highway_files;  // where
  int songs = 0;                     // the songs written (song_import.h)
  std::vector<std::string> skipped;  // a look not converted and why (the log)
  std::vector<std::string> notes;    // what was done, for the log (each venue's summary)
  uint64_t bytes = 0;                // the pack's size
  // GHWT:DE: each character's group and the folder under the chosen one that holds its mod's folder, lower case (a mod
  // straight in the chosen folder has none): Custom > Characters suggests a list for a folder of two or more.
  std::vector<std::pair<std::string, std::string>> folders;
  // GHWT:DE: the mods left out (their folder from the chosen one, lower case), the step they failed in ("ini", "skin",
  // "skeleton", "textures", "size") and why (English, the log's); also written to the pack's left_out.txt, which
  // Custom > Characters reads (ReadWtdeLeftOut).
  struct LeftOut {
    std::string folder, kind, reason;
  };
  std::vector<LeftOut> left_out;
};
// The pack's left_out.txt (ImportResult::left_out of its last import): by mod folder.
std::map<std::string, ImportResult::LeftOut> ReadWtdeLeftOut(const std::filesystem::path& pack_dir);

// Converts the game's characters into `pack_dir` (written whole: a pack there before is replaced only once the new
// one is complete). `wor_archives`: WoR's own pak\archive folder (its skeletons are the references). `progress` is
// told the looks done and their count; `cancel` stops the work (nothing left behind). Run it off the UI thread.
ImportResult ImportCharacters(SourceGame game, const SourceFiles& files, const std::filesystem::path& wor_archives,
                              const std::filesystem::path& pack_dir, const ImportTexts& texts,
                              const std::function<void(int done, int total)>& progress = {},
                              const std::atomic<bool>* cancel = nullptr, const ImportWhat& what = {});

}  // namespace launcher
