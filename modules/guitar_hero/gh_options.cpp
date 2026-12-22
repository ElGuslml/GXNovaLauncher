// The Guitar Hero module's options (gh_options.h).

#include "gh_options.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <iterator>
#include <ostream>
#include <system_error>

#include "character_import.h"
#include "dlc.h"
#include "module.h"
#include "options_file.h"

namespace launcher {

namespace {

// File names compared as Windows does, ASCII letters in any case.
bool SameName(std::string_view a, std::string_view b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
         });
}

}  // namespace

GuitarHeroOptions& GhOptions() {
  static GuitarHeroOptions options;
  return options;
}

std::string HighwayImageDim(const GuitarHeroOptions& o, std::string_view name) {
  for (const auto& [file, value] : o.highway_image_dims) {
    if (SameName(file, name)) return value;
  }
  return {};
}

void SetHighwayImageDim(GuitarHeroOptions& o, std::string_view name, std::string_view value) {
  auto& dims = o.highway_image_dims;
  dims.erase(std::remove_if(dims.begin(), dims.end(), [&](const auto& d) { return SameName(d.first, name); }),
             dims.end());
  if (!value.empty()) dims.emplace_back(std::string(name), std::string(value));
}

bool IsHighwayFavorite(const GuitarHeroOptions& o, std::string_view name) {
  return std::any_of(o.highway_favorites.begin(), o.highway_favorites.end(),
                     [&](const std::string& f) { return SameName(f, name); });
}

bool IsHighwayHidden(const GuitarHeroOptions& o, std::string_view name) {
  return std::any_of(o.highways_hidden.begin(), o.highways_hidden.end(),
                     [&](const std::string& f) { return SameName(f, name); });
}

void ToggleHighwayFavorite(GuitarHeroOptions& o, std::string_view name) {
  auto& favorites = o.highway_favorites;
  auto it = std::find_if(favorites.begin(), favorites.end(), [&](const std::string& f) { return SameName(f, name); });
  if (it != favorites.end()) {
    favorites.erase(it);
  } else {
    favorites.emplace_back(name);
  }
}

void AddHighwayRecent(GuitarHeroOptions& o, std::string_view name) {
  auto& recent = o.highway_recent;
  recent.erase(std::remove_if(recent.begin(), recent.end(), [&](const std::string& r) { return SameName(r, name); }),
               recent.end());
  recent.insert(recent.begin(), std::string(name));
  if (recent.size() > kHighwayRecentCount) recent.resize(kHighwayRecentCount);
}

void ResetHighwayOptions(GuitarHeroOptions& o) {
  GuitarHeroOptions defaults;
  o.highway_folder = o.highway_default_folder;
  o.highway_image = defaults.highway_image;
  o.highway_random_favorites = defaults.highway_random_favorites;
  o.highway_dim = defaults.highway_dim;
  o.gem_colors = defaults.gem_colors;
}

void LoadModuleOptions(const Config& c, const std::filesystem::path& exe_dir) {
  GuitarHeroOptions& o = GhOptions();
  o = {};
  // The Highway gallery (launcher 3.30): the game's cvars, and the launcher's recent pictures.
  if (kHighwayPictures) {
    const game::HighwayGallery& gallery = game::kHighwayGallery;
    o.highway_folder = GetEscapedString(c, gallery.folder_cvar);
    o.highway_image = GetEscapedString(c, gallery.image_cvar);
    o.highway_random_favorites = GetString(c, gallery.random_from_cvar) == "favorites";
    o.highway_favorites = SplitList(GetEscapedString(c, gallery.favorites_cvar), '|');
    const std::string dim = GetString(c, gallery.dim_cvar);
    o.highway_dim = "off";
    for (const char* value : kHighwayDims) {
      if (dim == value) o.highway_dim = value;
    }
    for (const std::string& item : SplitList(GetEscapedString(c, gallery.image_dims_cvar), '|')) {
      const size_t colon = item.rfind(':');
      if (colon == std::string::npos) continue;
      const std::string value = item.substr(colon + 1);
      if (std::find_if(std::begin(kHighwayDims), std::end(kHighwayDims),
                       [&](const char* v) { return value == v; }) != std::end(kHighwayDims)) {
        o.highway_image_dims.emplace_back(item.substr(0, colon), value);
      }
    }
    o.highway_recent = SplitList(GetEscapedString(c, "launcher_highway_recent"), '|');
    if (game::kHighwayGallery.hidden_cvar) {
      o.highways_hidden = SplitList(GetEscapedString(c, game::kHighwayGallery.hidden_cvar), '|');
    }
    if (o.highway_recent.size() > kHighwayRecentCount) o.highway_recent.resize(kHighwayRecentCount);
  }
  if (game::kHighwayScene.colors_cvar) o.gem_colors = GetEscapedString(c, game::kHighwayScene.colors_cvar);
  if (game::kGameVenuesOffCvar) o.game_venues_off = SplitList(GetEscapedString(c, game::kGameVenuesOffCvar), '|');
  if (game::kDlcCharts) {
    o.dlc_charts = SplitList(GetEscapedString(c, "launcher_dlc_charts"), '|');
    o.dlc_charts_later = SplitList(GetEscapedString(c, "launcher_dlc_charts_later"), '|');
  }
  if (game::kCharacterImport) {
    o.imported_off = SplitList(GetEscapedString(c, "imported_characters_off"), '|');
    o.instruments_off = SplitList(GetEscapedString(c, "imported_instruments_off"), '|');
    o.venues_off = SplitList(GetEscapedString(c, "imported_venues_off"), '|');
    o.songs_off = SplitList(GetEscapedString(c, "imported_songs_off"), '|');
    o.encores_off = SplitList(GetEscapedString(c, "imported_venue_encores_off"), '|');
    o.import_offer_seen = GetBool(c, "launcher_import_offer_seen", false);
    o.ghwtde_folder = GetEscapedString(c, "launcher_ghwtde_folder");
    o.clonehero_folders = SplitList(GetEscapedString(c, "launcher_clonehero_folders"), '|');
    o.custom_lists.clear();
    for (const std::string& entry : SplitList(GetEscapedString(c, "imported_character_lists"), '|')) {
      const size_t eq = entry.find('=');
      GuitarHeroOptions::CustomList list;
      list.name = entry.substr(0, eq);
      if (list.name.empty()) continue;
      if (eq != std::string::npos) list.groups = SplitList(std::string_view(entry).substr(eq + 1), ',');
      o.custom_lists.push_back(std::move(list));
    }
    for (const SourceGameInfo& info : SourceGames()) {
      if (!info.band_cvar || info.band_looks.empty()) continue;
      const std::string value = GetString(c, info.band_cvar);
      const bool known = std::find_if(info.band_looks.begin(), info.band_looks.end(),
                                      [&](const char* v) { return value == v; }) != info.band_looks.end();
      o.band_looks[info.band_cvar] = known ? value : DefaultBandLook(info);
    }
    // A drummer's kit outside its venues (GH Van Halen's Alex) and a game's guest artists, kept beside the bands: one
    // of their values.
    for (const SourceGameInfo& info : SourceGames()) {
      for (const auto& [cvar, values] : {std::pair{info.kit_cvar, info.kit_values},
                                         std::pair{info.guests_cvar, info.guests_values}}) {
        if (!cvar || values.empty()) continue;
        const std::string value = GetString(c, cvar);
        const bool known =
            std::find_if(values.begin(), values.end(), [&](const char* v) { return value == v; }) != values.end();
        o.band_looks[cvar] = known ? value : cvar == info.guests_cvar ? DefaultGuests(info) : values.front();
      }
    }
    // Before GHWoR: Ultimate Edition the bands and guests started off, and the launcher wrote "off" into every
    // options file: once, an "off" there takes the new default (on), and the file remembers it was done.
    if (GetInt(c, "launcher_import_defaults", 1) < 2) {
      for (const SourceGameInfo& info : SourceGames()) {
        if (info.band_cvar && !info.band_looks.empty() && o.band_looks[info.band_cvar] == "off") {
          o.band_looks[info.band_cvar] = DefaultBandLook(info);
        }
        if (info.guests_cvar && !info.guests_values.empty() && o.band_looks[info.guests_cvar] == "off") {
          o.band_looks[info.guests_cvar] = DefaultGuests(info);
        }
      }
    }
    o.import_defaults = 2;
    // Who plays a song's band and guests (game::kAutoAssignCharactersCvar): all, bots or off; kept beside the bands.
    if (game::kAutoAssignCharactersCvar) {
      const std::string value = GetString(c, game::kAutoAssignCharactersCvar);
      o.band_looks[game::kAutoAssignCharactersCvar] = value == "bots" || value == "off" ? value : "all";
    }
    for (const SourceGameInfo& info : SourceGames()) {
      if (!info.venue_brightness_cvar) continue;
      const int value = GetInt(c, info.venue_brightness_cvar, 100);
      const bool known = std::find(std::begin(kVenueBrightness), std::end(kVenueBrightness), value) !=
                         std::end(kVenueBrightness);
      o.venue_brightness[info.venue_brightness_cvar] = known ? value : 100;
    }
  }
  // The Highway gallery's folder by default: Highways in the game's user data folder (launcher 3.30), written whole so
  // that the game finds it. A default folder of another place (the game moved) that is gone: this one's.
  if (kHighwayPictures) {
    const std::filesystem::path default_folder = GameUserDataFolder(exe_dir) / game::kHighwayGallery.folder;
    const std::u8string folder = default_folder.u8string();
    o.highway_default_folder.assign(reinterpret_cast<const char*>(folder.data()), folder.size());
    const std::filesystem::path chosen(
        std::u8string(reinterpret_cast<const char8_t*>(o.highway_folder.data()), o.highway_folder.size()));
    std::error_code ec;
    if (o.highway_folder.empty() ||
        (chosen.filename() == default_folder.filename() && !std::filesystem::is_directory(chosen, ec))) {
      o.highway_folder = o.highway_default_folder;
    }
  }
}

void SaveModuleOptions(std::ostream& f) {
  const GuitarHeroOptions& o = GhOptions();
  // The Highway gallery (launcher 3.30): the folder of pictures, the one chosen ("" the game's own, "<random>"), where
  // a random one comes from, the favorites, the darkenings (every picture's, each one's).
  if (kHighwayPictures) {
    const game::HighwayGallery& gallery = game::kHighwayGallery;
    std::vector<std::string> dims;
    for (const auto& [name, value] : o.highway_image_dims) dims.push_back(name + ":" + value);
    f << gallery.folder_cvar << " = \"" << Escaped(o.highway_folder) << "\"\n";
    f << gallery.image_cvar << " = \"" << Escaped(o.highway_image) << "\"\n";
    f << gallery.random_from_cvar << " = \"" << (o.highway_random_favorites ? "favorites" : "all") << "\"\n";
    f << gallery.favorites_cvar << " = \"" << Escaped(JoinList(o.highway_favorites)) << "\"\n";
    f << gallery.dim_cvar << " = \"" << o.highway_dim << "\"\n";
    f << gallery.image_dims_cvar << " = \"" << Escaped(JoinList(dims)) << "\"\n";
    if (gallery.hidden_cvar) f << gallery.hidden_cvar << " = \"" << Escaped(JoinList(o.highways_hidden)) << "\"\n";
  }
  if (game::kHighwayScene.colors_cvar) f << game::kHighwayScene.colors_cvar << " = \"" << Escaped(o.gem_colors) << "\"\n";
  // Customize > Stage, the game's own venues switched off: the game reads it at its start.
  if (game::kGameVenuesOffCvar) {
    f << game::kGameVenuesOffCvar << " = \"" << Escaped(JoinList(o.game_venues_off)) << "\"\n";
  }
  if (game::kDlcCharts) {
    f << "launcher_dlc_charts = \"" << Escaped(JoinList(o.dlc_charts)) << "\"\n";
    f << "launcher_dlc_charts_later = \"" << Escaped(JoinList(o.dlc_charts_later)) << "\"\n";
  }
  // The imported characters left out (launcher next, game::kCharacterImport): the game reads it at its start.
  if (game::kCharacterImport) {
    f << "imported_characters_off = \"" << Escaped(JoinList(o.imported_off)) << "\"\n";
    // Mods > Instruments' and Mods > Stage's switches (GHWoRRecomp 2026-12-02): the game reads them at its start.
    f << "imported_instruments_off = \"" << Escaped(JoinList(o.instruments_off)) << "\"\n";
    f << "imported_venues_off = \"" << Escaped(JoinList(o.venues_off)) << "\"\n";
    f << "imported_songs_off = \"" << Escaped(JoinList(o.songs_off)) << "\"\n";
    f << "imported_venue_encores_off = \"" << Escaped(JoinList(o.encores_off)) << "\"\n";
    f << "launcher_import_offer_seen = " << (o.import_offer_seen ? "true" : "false") << "\n";
    f << "launcher_ghwtde_folder = \"" << Escaped(o.ghwtde_folder) << "\"\n";
    f << "launcher_clonehero_folders = \"" << Escaped(JoinList(o.clonehero_folders)) << "\"\n";
    // Custom > Characters' lists: each a group of its own in the game's menu.
    std::vector<std::string> lists;
    for (const GuitarHeroOptions::CustomList& list : o.custom_lists) {
      std::string entry = list.name + "=";
      for (size_t i = 0; i < list.groups.size(); ++i) entry += (i ? "," : "") + list.groups[i];
      lists.push_back(std::move(entry));
    }
    f << "imported_character_lists = \"" << Escaped(JoinList(lists)) << "\"\n";
    // Each source game's band in its songs (Mods > Characters): off, or the look it plays in.
    for (const SourceGameInfo& info : SourceGames()) {
      if (!info.band_cvar || info.band_looks.empty()) continue;
      auto it = o.band_looks.find(info.band_cvar);
      f << info.band_cvar << " = \"" << (it != o.band_looks.end() ? it->second : DefaultBandLook(info)) << "\"\n";
    }
    for (const SourceGameInfo& info : SourceGames()) {
      for (const auto& [cvar, values] : {std::pair{info.kit_cvar, info.kit_values},
                                         std::pair{info.guests_cvar, info.guests_values}}) {
        if (!cvar || values.empty()) continue;
        auto it = o.band_looks.find(cvar);
        const char* fallback = cvar == info.guests_cvar ? DefaultGuests(info) : values.front();
        f << cvar << " = \"" << (it != o.band_looks.end() ? it->second : fallback) << "\"\n";
      }
    }
    f << "launcher_import_defaults = " << o.import_defaults << "\n";
    if (game::kAutoAssignCharactersCvar) {
      auto it = o.band_looks.find(game::kAutoAssignCharactersCvar);
      f << game::kAutoAssignCharactersCvar << " = \"" << (it != o.band_looks.end() ? it->second : "all") << "\"\n";
    }
    // Each source game's imported venues' brightness (Mods > Stage), in percent: the game reads it at its start.
    for (const SourceGameInfo& info : SourceGames()) {
      if (!info.venue_brightness_cvar) continue;
      auto it = o.venue_brightness.find(info.venue_brightness_cvar);
      f << info.venue_brightness_cvar << " = " << (it != o.venue_brightness.end() ? it->second : 100) << "\n";
    }
  }
  if (kHighwayPictures) {
    f << "launcher_highway_recent = \"" << Escaped(JoinList(o.highway_recent)) << "\"\n";
  }
}

}  // namespace launcher
