// The Guitar Hero module's options: the note highway's pictures, the imported characters, instruments and venues, the
// Custom tab's folders and lists. Read and written with the launcher's (module.h, LoadModuleOptions, SaveModuleOptions).

#pragma once

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "game.h"

namespace launcher {

struct GuitarHeroOptions {
  // The Mods tab's Highway section (game::kHighwayPreview, launcher 3.30), game::kHighwayGallery's cvars: the folder of
  // pictures (its default, game::kHighwayGallery.folder in the game's user data folder, set by LoadModuleOptions), the
  // picture ("" the game's own, kHighwayRandom a random one at each song), a random one among the favorites only, the
  // favorites (file names), the darkening of every picture (kHighwayDims' values) and each picture's own (a file name
  // and its value), and the gallery's recent pictures (launcher_highway_recent, the newest first).
  std::string highway_folder;
  std::string highway_default_folder;
  std::string highway_image;
  bool highway_random_favorites = false;
  std::vector<std::string> highway_favorites;
  std::string highway_dim = "off";
  std::vector<std::pair<std::string, std::string>> highway_image_dims;
  std::vector<std::string> highway_recent;
  // Customize > Highway > Note colors (game::kHighwayScene.colors_cvar): "" the game's, a profile's file name in the user
  // data's GemColors folder, or one of the disc's sets ("<pink>"; gem_color_profile.h).
  std::string gem_colors;
  // The Mods tab's Characters section (launcher next, game::kCharacterImport): the imported characters left out of the
  // game, by their id in the definitions (imported_characters_off, '|' between them).
  std::vector<std::string> imported_off;
  // Mods > Instruments and Mods > Stage (GHWoRRecomp 2026-12-02): the imported guitars and basses and the imported
  // venues left out, by their ids (imported_instruments_off, imported_venues_off, '|' between them).
  std::vector<std::string> instruments_off;
  std::vector<std::string> venues_off;
  // Customize > Stage, the game's own venues switched off (game::kGameVenuesOffCvar, their ids, '|' between them).
  std::vector<std::string> game_venues_off;
  // GXNova's DLC > Import, a game's page: its songs switched off (imported_songs_off, their names: dlc451, ...), its
  // venues' encore stages switched off (imported_venue_encores_off, venue ids) and its highway pictures switched off
  // (kHighwayGallery.hidden_cvar, file names).
  std::vector<std::string> songs_off;
  std::vector<std::string> encores_off;
  std::vector<std::string> highways_hidden;
  // Play's offer to import from the player's other Guitar Hero recomps, until Mods > Import is first opened
  // (launcher_import_offer_seen).
  bool import_offer_seen = false;
  // The folder of GHWT:DE custom characters last chosen in Mods > Import (UTF-8; launcher_ghwtde_folder): its row
  // imports from it again without asking.
  std::string ghwtde_folder;
  // Custom > Songs' folders of Clone Hero songs (UTF-8; launcher_clonehero_folders, '|' between them).
  std::vector<std::string> clonehero_folders;
  // The downloaded World Tour songs' charts (game::kDlcCharts, dlc_charts.h): the songs the player had converted
  // (launcher_dlc_charts, made again without asking), and those left for later (launcher_dlc_charts_later).
  std::vector<std::string> dlc_charts;
  std::vector<std::string> dlc_charts_later;
  // Custom > Characters' lists (GHWoRRecomp 2026-12-10, imported_character_lists): each a name and its characters (the
  // definitions' group, which an import again keeps), in the player's order; a character is in one list at most. Names
  // without | = , (the file's separators).
  struct CustomList {
    std::string name;
    std::vector<std::string> groups;
  };
  std::vector<CustomList> custom_lists;
  // Each source game's band in its songs (SourceGameInfo::band_cvar): its cvar -> one of its band_looks ("off" when
  // the file has none of them). Also a drummer's kit outside its venues (SourceGameInfo::kit_cvar: "1".."5").
  std::map<std::string, std::string> band_looks;
  // launcher_import_defaults: 2 once the bands and guests that were "off" have taken the new defaults (on) once.
  int import_defaults = 2;
  // Each source game's imported venues' brightness (SourceGameInfo::venue_brightness_cvar): its cvar -> percent, one of
  // kVenueBrightness (100 when the file has none of them).
  std::map<std::string, int> venue_brightness;
};

// The options in use.
GuitarHeroOptions& GhOptions();

// The Highway gallery (launcher 3.30): the picture's value for a random one at each song; the darkenings, every
// picture's and each one's ("off" as it is, "auto" as much as a picture is bright, a brightness in percent); how many
// recent pictures are kept.
inline constexpr const char* kHighwayRandom = "<random>";
inline constexpr const char* kHighwayDims[] = {"off", "auto", "90", "80", "70", "60", "50", "40"};
inline constexpr size_t kHighwayRecentCount = 12;
// Launcher 3.39: the Highway section's pictures (the gallery, the folder, the darkening), where the game reads them
// (kHighwayGallery's folder_cvar); without them the section has the preview and the shape and look rows only.
inline constexpr bool kHighwayPictures = game::kHighwayPreview && game::kHighwayGallery.folder_cvar != nullptr;
// A picture's own darkening ("" when it takes every picture's), and the list with it set ("" removes it).
std::string HighwayImageDim(const GuitarHeroOptions& o, std::string_view name);
void SetHighwayImageDim(GuitarHeroOptions& o, std::string_view name, std::string_view value);
bool IsHighwayFavorite(const GuitarHeroOptions& o, std::string_view name);
// A picture switched off in DLC > Import (highways_hidden): out of the gallery and of a random choice.
bool IsHighwayHidden(const GuitarHeroOptions& o, std::string_view name);
void ToggleHighwayFavorite(GuitarHeroOptions& o, std::string_view name);
// The picture used: first in the recent ones.
void AddHighwayRecent(GuitarHeroOptions& o, std::string_view name);
// The Highway section reset (X): it keeps the favorites, each picture's darkening and the recent ones.
void ResetHighwayOptions(GuitarHeroOptions& o);

}  // namespace launcher
