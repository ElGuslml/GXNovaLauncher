// The Mods tab's Characters section (launcher next; character_import.h, game::kCharacterImport), in the category's
// place: one list, as the DLC page's, with a row for each source game with characters imported (what it has, and the
// switch for all its looks), folded at first (Gustavo, 2026-12-01: the cards above the list left it too little
// room). Since GHWoRRecomp 2026-12-02 the import itself is in Mods > Import (page_import.cpp; this file keeps its
// machinery: the sources' reading, the import's thread, the queue); with nothing imported, a line and a button there. Opened (A), a game shows its characters, each a row
// with its looks' count and a switch for all of them, opened to a row for each look with its own switch. The looks
// switched off are written to the options file (imported_characters_off) and left out by the game. A game whose songs
// have a band (SourceGameInfo::band_cvar: GH Van Halen's) has a row of values under its own, folded or not: Off (the
// players' own characters) or the band's look in its songs. The note at the foot is page_settings.cpp's.

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SDL3/SDL_dialog.h>
#include <imgui_internal.h>

#include "guitar_hero.h"
#include "dlc.h"
#include "game.h"
#include "highway_import.h"
#include "import_versions.h"
#include "install.h"
#include "launcher_log.h"
#include "pages.h"
#include "profile_store.h"
#include "song_import.h"

namespace launcher {

using namespace ui;

namespace {

// What the import's thread returns when the files chosen are not the game's.
constexpr char kNotTheGame[] = "not the game's files";

std::wstring Wide(const std::string& utf8) {
  int length = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
  std::wstring wide(size_t(std::max(length, 1)), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, wide.data(), length);
  wide.resize(wcslen(wide.c_str()));
  return wide;
}

std::string Utf8(const std::wstring& wide) {
  if (wide.empty()) return {};
  int length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), nullptr, 0, nullptr, nullptr);
  std::string text(size_t(std::max(length, 0)), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), text.data(), length, nullptr, nullptr);
  return text;
}

// "1,4 GB", or "350 MB" below a gigabyte (the DLC page's).
std::string SizeText(uint64_t bytes, const char* decimal_separator) {
  char text[32];
  if (bytes >= 1024ull * 1024 * 1024) {
    std::snprintf(text, sizeof(text), "%.1f GB", double(bytes) / (1024.0 * 1024.0 * 1024.0));
  } else {
    std::snprintf(text, sizeof(text), "%.0f MB", std::max(1.0, double(bytes) / (1024.0 * 1024.0)));
  }
  std::string out = text;
  std::replace(out.begin(), out.end(), '.', decimal_separator[0]);
  return out;
}

std::string Formatted(const char* format, const std::string& a) {
  char text[1024];
  std::snprintf(text, sizeof(text), format, a.c_str());
  return text;
}

const SourceGameInfo& InfoOf(SourceGame game) {
  for (const SourceGameInfo& g : SourceGames()) {
    if (g.game == game) return g;
  }
  return SourceGames().front();
}

std::string GameKey(const SourceGameInfo& info) { return info.id; }

// A character's row: its looks, in the definitions' order.
struct CharacterGroup {
  std::string key, name;
  std::vector<const ImportedLook*> looks;
  size_t on = 0;
};

}  // namespace

void GuitarHero::ReadCharacterSources() {
  if (character_scan_.valid()) {
    character_rescan_ = true;  // read again after this one
    return;
  }
  const std::filesystem::path exe_dir = exe_dir_;
  const profiles::Store store = store_;
  const std::filesystem::path ghwtde =
      own_.ghwtde_folder.empty() ? std::filesystem::path() : std::filesystem::path(Wide(own_.ghwtde_folder));
  const uint32_t language = language_;
  character_scan_ = std::async(std::launch::async, [exe_dir, store, ghwtde, language] {
    std::vector<CharacterSource> out;
    const std::vector<profiles::GameInfo> games = store.found ? profiles::Games(store) : std::vector<profiles::GameInfo>{};
    for (const SourceGameInfo& info : SourceGames()) {
      CharacterSource source;
      source.game = info.game;
      // GHWT:DE's custom characters: the folder last chosen, while it still holds some.
      if (info.game == SourceGame::kGhwtde && !ghwtde.empty()) {
        std::error_code ec;
        if (std::filesystem::is_directory(ghwtde, ec)) {
          const auto mods = ModsFolderSource(ghwtde);
          if (HasGame(*mods, info.game)) {
            source.found = ghwtde;
            source.found_name = Utf8(ghwtde.filename().wstring());
            source.mods = ListWtdeMods(*mods);  // Custom > Characters' list
          }
        }
      }
      // Its recomp, where its launcher last ran: its assets\ beside it (an installation), else a folder above it's
      // (a development build, out\build\<preset>\ in its repository).
      for (const profiles::GameInfo& g : games) {
        if (g.title_id != info.title_id || g.launcher.empty() || !source.found.empty()) continue;
        std::filesystem::path dir = g.launcher.parent_path();
        for (int up = 0; up < 5 && !dir.empty() && source.found.empty(); ++up, dir = dir.parent_path()) {
          std::error_code ec;
          const std::filesystem::path folder = dir / "assets";
          if (std::filesystem::is_directory(folder, ec) && HasGame(*FolderSource(folder), info.game)) {
            source.found = folder;
            source.found_name = g.name;
          }
          if (dir == dir.parent_path()) break;
        }
      }
      const std::filesystem::path definitions =
          DefinitionsPath(ModsFolder(exe_dir) / PackFolderName(info.game), info.game);
      if (info.game == SourceGame::kGhwtde) source.left_out = ReadWtdeLeftOut(ModsFolder(exe_dir) / PackFolderName(info.game));
      std::error_code ec;
      // The venues of the game in any pack of the Mods folder (GHWoRRecomp's imported venues; Mods > Stage).
      source.venues = ReadImportedVenues(ModsFolder(exe_dir), info.id);
      const std::string pack = PackFolderName(info.game);
      for (const ImportedVenue& v : source.venues) source.own_venues += v.pack == pack ? 1 : 0;
      if (std::filesystem::exists(definitions, ec)) {
        source.imported = true;
        source.looks = ReadImportedLooks(definitions);
        source.instruments = ReadImportedInstruments(definitions);
      }
      // The pack's files: the characters' definitions and archive, the venues' zones and the encores' bank.
      const std::filesystem::path pack_files = ModsFolder(exe_dir) / pack / "files" / "data";
      for (const char* dir : {"pak/archive", "zones", "streams"}) {
        for (const auto& entry : std::filesystem::directory_iterator(pack_files / dir, ec)) {
          const uint64_t size = entry.file_size(ec);
          if (!ec) source.bytes += size;
        }
        ec.clear();
      }
      // Its highways' pictures (highway_import.h), counted and sized where they still are.
      for (const std::filesystem::path& picture : ReadImportedHighways(ModsFolder(exe_dir) / pack)) {
        const uint64_t size = std::filesystem::file_size(picture, ec);
        if (ec) {
          ec.clear();
          continue;
        }
        ++source.own_highways;
        source.bytes += size;
        source.highway_names.push_back(Utf8(picture.filename().wstring()));
      }
      // Its songs in the DLC folder (song_import.h): their song paks counted, the folder's files sized.
      if (SongCount(info.game)) {
        for (const auto& entry : std::filesystem::directory_iterator(DlcFolder(exe_dir) / SongFolderName(info.game), ec)) {
          const std::wstring name = entry.path().filename().wstring();
          if (name.size() > 18 && name.rfind(L"b", 0) == 0 && name.find(L"_song.pak.xen") == name.size() - 13) {
            ++source.songs;
          }
          const uint64_t size = entry.file_size(ec);
          if (!ec) source.bytes += size;
          ec.clear();
        }
        ec.clear();
      }
      // Its songs with their titles (GXNova's DLC > Import, the game's page).
      if (source.songs) source.song_list = ReadImportedSongs(DlcFolder(exe_dir) / SongFolderName(info.game), language);
      if (source.own_venues || source.own_highways || source.songs) source.imported = true;
      // What an importer since changed (import_versions.h): the pack's record, and the songs' folder's.
      {
        const auto pack_versions = ReadImportVersions(ModsFolder(exe_dir) / pack);
        const auto song_versions = ReadImportVersions(DlcFolder(exe_dir) / SongFolderName(info.game));
        const auto check = [&](ImportKind kind, bool present, const std::map<std::string, int>& recorded) {
          if (present && ImportOutdated(recorded, info.game, kind)) source.outdated.push_back(ImportKindName(kind));
        };
        check(ImportKind::kCharacters, !source.looks.empty(), pack_versions);
        check(ImportKind::kInstruments, !source.instruments.empty(), pack_versions);
        check(ImportKind::kVenues, source.own_venues > 0, pack_versions);
        check(ImportKind::kHighways, source.own_highways > 0, pack_versions);
        check(ImportKind::kSongs, source.songs > 0, song_versions);
      }
      out.push_back(std::move(source));
    }
    return out;
  });
}

void GuitarHero::BrowseCharacterSource(SourceGame game) {
  // As BrowseModPack: the dialog answers on a thread of its own, PollCharacters takes the file on the UI thread. A
  // game folder is chosen by its default.xex; GHWT:DE's custom characters by the folder that holds them.
  static const SDL_DialogFileFilter kFilters[] = {{"Disc image, default.xex", "iso;xiso;xex"}};
  character_dialog_game_ = game;
  auto* holder = new std::shared_ptr<DialogResult>(character_dialog_);
  if (game == SourceGame::kGhwtde) {
    SDL_ShowOpenFolderDialog(
        [](void* userdata, const char* const* folders, int) {
          auto* result = static_cast<std::shared_ptr<DialogResult>*>(userdata);
          if (folders && folders[0]) {
            std::lock_guard lock((*result)->mutex);
            (*result)->path = folders[0];
          }
          delete result;
        },
        holder, window_, own_.ghwtde_folder.empty() ? nullptr : own_.ghwtde_folder.c_str(), false);
    return;
  }
  SDL_ShowOpenFileDialog(
      [](void* userdata, const char* const* files, int) {
        auto* result = static_cast<std::shared_ptr<DialogResult>*>(userdata);
        if (files && files[0]) {
          std::lock_guard lock((*result)->mutex);
          (*result)->path = files[0];
        }
        delete result;
      },
      holder, window_, kFilters, 1, nullptr, false);
}

void GuitarHero::StartCharacterImport(SourceGame game, const std::filesystem::path& source, const ImportWhat& what) {
  if (character_import_) return;  // one at a time
  FinishSongGeneration();
  const SourceGameInfo& info = InfoOf(game);
  auto job = std::make_unique<CharacterImportJob>();
  job->game = game;
  job->source = Utf8(source.wstring());
  job->start = std::chrono::steady_clock::now();
  characters_notice_.clear();
  ImportTexts texts;
  texts.outfit = gt().characters_outfit;
  texts.style = gt().characters_style;
  texts.zombie = gt().characters_zombie;
  texts.language = language_;
  const std::filesystem::path wor = GameDataRoot(exe_dir_) / "data" / "pak" / "archive";
  const std::filesystem::path pack = ModsFolder(exe_dir_) / PackFolderName(info.game);
  CharacterImportJob* raw = job.get();
  job->result = std::async(std::launch::async, [raw, game, source, wor, pack, texts, what] {
    std::error_code ec;
    const auto files = game == SourceGame::kGhwtde                ? ModsFolderSource(source)
                       : std::filesystem::is_regular_file(source, ec) ? DiscSource(source)
                                                                      : FolderSource(source);
    if (!HasGame(*files, game)) {
      ImportResult r;
      r.error = kNotTheGame;
      return r;
    }
    return ImportCharacters(game, *files, wor, pack, texts,
                            [raw](int done, int total) {
                              raw->done = done;
                              raw->total = total;
                            },
                            &raw->cancel, what);
  });
  std::string kinds;
  for (const auto& [on, kind] : {std::pair{what.characters, "characters"}, std::pair{what.instruments, "instruments"},
                                 std::pair{what.venues, "venues"}, std::pair{what.highways, "highways"},
                                 std::pair{what.songs, "songs"}}) {
    if (on) kinds += (kinds.empty() ? "" : ", ") + std::string(kind);
  }
  Log("characters: importing %s's %s from %s%s%s", info.name, kinds.c_str(), job->source.c_str(),
      what.highways ? ", the highways into " : "", what.highways ? Utf8(what.highway_folder.wstring()).c_str() : "");
  character_import_ = std::move(job);
}

void GuitarHero::RemoveImportedCharacters(SourceGame game) {
  const SourceGameInfo& info = InfoOf(game);
  const std::string folder = PackFolderName(info.game);
  const std::string name = info.name;
  AskConfirm(Formatted(gt().characters_remove_title, name), gt().characters_remove_text, t_.mod_packs_remove,
             [this, folder, name, game] {
               // Its songs (song_import.h): the folder renamed out of the DLC folder first, then deleted.
               bool removed = false;
               if (SongCount(game)) {
                 std::error_code ec;
                 const std::filesystem::path songs = DlcFolder(exe_dir_) / SongFolderName(game);
                 if (std::filesystem::exists(songs, ec)) {
                   const std::filesystem::path old = songs.parent_path().parent_path() / (".removing " + SongFolderName(game));
                   std::filesystem::remove_all(old, ec);
                   std::filesystem::rename(songs, old, ec);
                   std::filesystem::remove_all(ec ? songs : old, ec);
                   removed = true;
                   Log("characters: %s's songs removed", name.c_str());
                 }
               }
               if (mod_packs_) {
                 for (size_t i = 0; i < mod_packs_->packs.size(); ++i) {
                   if (mod_packs_->packs[i].folder != folder) continue;
                   RemoveModPackAt(i);
                   removed = true;
                   break;
                 }
               }
               if (!removed) return;
               characters_notice_ = Formatted(gt().characters_removed, name);
               characters_notice_error_ = false;
               characters_notice_game_ = game;
               ReadCharacterSources();
             });
}

void GuitarHero::SetLooksOn(const std::vector<std::string>& ids, bool on) {
  std::vector<std::string>& off = own_.imported_off;
  for (const std::string& id : ids) {
    auto it = std::find(off.begin(), off.end(), id);
    if (on && it != off.end()) off.erase(it);
    if (!on && it == off.end()) off.push_back(id);
  }
  characters_notice_.clear();  // the card's line back to the count
  Changed();
}

void GuitarHero::PollCharacters() {
  if (!game::kCharacterImport || !game::kHasModPacks) {
    return;
  }
  {
    std::optional<std::string> chosen;
    {
      std::lock_guard lock(character_dialog_->mutex);
      chosen.swap(character_dialog_->path);
    }
    if (chosen) {
      // A game folder chosen by its default.xex.
      std::filesystem::path path(Wide(*chosen));
      std::wstring file = path.filename().wstring();
      for (wchar_t& c : file) c = wchar_t(towlower(c));
      if (file == L"default.xex") path = path.parent_path();
      if (character_dialog_game_ == SourceGame::kGhwtde) {
        own_.ghwtde_folder = *chosen;
        Changed();
      }
      StartImport(character_dialog_game_, path);
    }
  }
  if (character_scan_.valid() && character_scan_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    character_sources_ = character_scan_.get();
    for (const CharacterSource& s : *character_sources_) {
      std::string outdated;
      for (const std::string& kind : s.outdated) outdated += (outdated.empty() ? "; older importer: " : ", ") + kind;
      Log("characters: %s: %s, %s%s", InfoOf(s.game).name,
          s.found.empty() ? "no recomp's files found" : ("found in " + Utf8(s.found.wstring())).c_str(),
          s.imported ? (std::to_string(s.looks.size()) + " looks imported").c_str() : "not imported",
          outdated.c_str());
    }
    if (character_rescan_) {
      character_rescan_ = false;
      ReadCharacterSources();
    }
  }
  if (character_import_ &&
      character_import_->result.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    const ImportResult r = character_import_->result.get();
    const SourceGameInfo& info = InfoOf(character_import_->game);
    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - character_import_->start).count();
    for (const std::string& skipped : r.skipped) Log("characters: %s left out: %s", info.name, skipped.c_str());
    for (const std::string& note : r.notes) Log("characters: %s: %s", info.name, note.c_str());
    characters_notice_error_ = !r.ok;
    characters_notice_game_ = character_import_->game;
    if (r.ok) {
      char time[32];
      std::snprintf(time, sizeof(time), "%.0f", seconds);
      char text[512];
      if (r.venues || r.highways || r.songs) {
        // "Done in 12 s: 21 characters · 13 venues, switched on."
        std::string what;
        auto count = [&](const char* format, int n) {
          if (!n) return;
          std::snprintf(text, sizeof(text), format, n);
          what += (what.empty() ? "" : " \xC2\xB7 ") + std::string(text);
        };
        count(gt().import_count_characters, r.characters);
        count(gt().import_count_venues, r.venues);
        count(gt().import_count_highways, r.highways);
        count(gt().import_count_songs, r.songs);
        std::snprintf(text, sizeof(text), gt().import_done, time, what.c_str());
      } else {
        std::snprintf(text, sizeof(text), gt().characters_done, r.characters, time);
      }
      characters_notice_ = text;
      if (!r.skipped.empty()) {
        std::snprintf(text, sizeof(text), gt().characters_skipped, int(r.skipped.size()));
        characters_notice_ += std::string(" ") + text;
      }
      Log("characters: %s: %d looks, %d venues (%d with their encore's sound), %d highways and %d songs imported in "
          "%.1f s (%llu bytes), %d with moving hair, %d left out",
          info.name, r.characters, r.venues, r.encores, r.highways, r.songs, seconds, (unsigned long long)r.bytes,
          r.with_hair, int(r.skipped.size()));
      character_pack_to_enable_ = PackFolderName(info.game);
      // GHWT:DE: lists from the folders under the chosen one (Custom > Characters, Gustavo 2026-12-10).
      if (character_import_->game == SourceGame::kGhwtde) {
        SuggestCustomLists(r.folders, std::filesystem::path(Wide(character_import_->source)));
      }
    } else if (r.error == "cancelled") {
      characters_notice_ = gt().characters_cancelled;
      characters_notice_error_ = false;
      Log("characters: %s: the import cancelled", info.name);
    } else if (r.error == kNotTheGame) {
      const std::filesystem::path chosen(Wide(character_import_->source));
      characters_notice_ = Formatted(gt().characters_not_game, Utf8(chosen.filename().wstring()));
      Log("characters: %s: %s does not hold its files", info.name, character_import_->source.c_str());
    } else {
      characters_notice_ = Formatted(gt().characters_failed, r.error);
      Log("characters: %s: not imported after %.1f s: %s", info.name, seconds, r.error.c_str());
    }
    character_import_.reset();
    ReadModPacks();
    ReadCharacterSources();
    // Mods > Import's Import all ticked: the next game waiting.
    while (!import_queue_.empty() && !character_import_) {
      const SourceGame next = import_queue_.front();
      import_queue_.erase(import_queue_.begin());
      if (!character_sources_) continue;
      for (const CharacterSource& s : *character_sources_) {
        if (s.game == next && !s.found.empty()) StartImport(next, s.found);
      }
    }
  }
  // A pack just imported: switched on once the Mods folder's reading has it.
  if (!character_pack_to_enable_.empty() && mod_packs_ && !mod_packs_scan_.valid() && !mod_pack_adding_.valid()) {
    for (size_t i = 0; i < mod_packs_->packs.size(); ++i) {
      ModPack& pack = mod_packs_->packs[i];
      if (pack.folder != character_pack_to_enable_ || pack.on) continue;
      const bool written = pack.state == ModPack::State::kReady && SetModPackOn(exe_dir_, *mod_packs_, i, true);
      Log("characters: pack %s %s", pack.folder.c_str(), written ? "on" : "not switched on");
    }
    character_pack_to_enable_.clear();
  }
}

void GuitarHero::CharactersCategory(const ImRect& rect) {
  ImGuiContext& g = *GImGui;
  characters_focus_kind_ = 0;
  if (!character_sources_ && !character_scan_.valid()) ReadCharacterSources();
  if (!mod_packs_read_) ReadModPacks();
  const float x = rect.Min.x;
  const float right = rect.Max.x;
  const float width = rect.GetWidth();
  constexpr Type kTitle{Font::kSemiBold, 18};
  constexpr Type kSmall{Font::kRegular, 14};
  constexpr Type kGroup{Font::kSemiBold, 17};
  constexpr Type kLook{Font::kMedium, 16};
  // A game's characters and their looks are indented under its row.
  const float indent = Px(32.0f);
  std::vector<std::array<ImGuiID, 2>> ids;
  ImGuiID first_id = 0;
  const bool importing = character_import_ != nullptr;
  const std::vector<std::string>& off = own_.imported_off;
  auto look_on = [&](const std::string& id) { return std::find(off.begin(), off.end(), id) == off.end(); };

  // What the frame asks for, done after it.
  std::optional<SourceGame> import_found, browse, remove;
  bool cancel = false;
  std::optional<size_t> pack_to_switch_on;
  std::vector<std::string> looks_changed;
  bool looks_on = false;
  std::optional<std::pair<std::string, std::string>> band_changed;  // a game's band: its cvar, its new value
  bool to_import = false;  // nothing imported: the button to Mods > Import
  int games_shown = 0;
  characters_looks_on_ = 0;

  ImRect area(ImVec2(x, rect.Min.y + Px(12.0f)), ImVec2(right + Px(16.0f), rect.Max.y));
  BeginScroll("##characters", area);
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  float row_y = origin.y;
  for (const SourceGameInfo& info : SourceGames()) {
    const CharacterSource* source = nullptr;
    if (character_sources_) {
      for (const CharacterSource& s : *character_sources_) {
        if (s.game == info.game) source = &s;
      }
    }
    const bool this_importing = importing && character_import_->game == info.game;
    size_t pack_index = SIZE_MAX;
    bool pack_on = false;
    if (mod_packs_) {
      for (size_t i = 0; i < mod_packs_->packs.size(); ++i) {
        if (mod_packs_->packs[i].folder == PackFolderName(info.game)) {
          pack_index = i;
          pack_on = mod_packs_->packs[i].on;
        }
      }
    }
    const bool imported = source && source->imported;
    const bool found = source && !source->found.empty();
    // Its characters: a row each, in the definitions' order.
    std::vector<CharacterGroup> groups;
    size_t looks_total = 0, looks_on_count = 0;
    if (imported) {
      for (const ImportedLook& l : source->looks) {
        const std::string key = GameKey(info) + "/" + l.group;
        auto it = std::find_if(groups.begin(), groups.end(), [&](const CharacterGroup& gr) { return gr.key == key; });
        if (it == groups.end()) {
          groups.push_back({key, l.group_name.empty() ? l.group : l.group_name, {}, 0});
          it = groups.end() - 1;
        }
        it->looks.push_back(&l);
        const bool on = look_on(l.id);
        it->on += on ? 1 : 0;
        looks_on_count += on ? 1 : 0;
        ++looks_total;
      }
    }
    const bool has_looks = !groups.empty();
    if (!has_looks) continue;  // Mods > Import imports it (GHWoRRecomp 2026-12-02)
    if (pack_on) characters_looks_on_ += int(looks_on_count);  // the game's count (game::kCharacterImportMaxLooks)
    if (info.game == SourceGame::kGhwtde) continue;  // in Custom > Characters (GHWoRRecomp 2026-12-10), counted here
    ++games_shown;
    const std::string game_key = std::string("game:") + info.id;
    const bool open = has_looks && row_group_open_[game_key];
    ImGui::PushID(info.id);

    // The game's row (the DLC page's groups, taller for its state line and its buttons): the chevron, its name and
    // state, Choose…, Import (again), Delete, and the switch for all its looks (mixed while some are on). A opens it,
    // X sets all of it; Cancel while it imports.
    const float text_height = LineHeight(kTitle) + Px(2.0f) + LineHeight(kSmall);
    const float row_height = Px(16.0f) * 2.0f + text_height + (this_importing ? Px(12.0f) : 0.0f);
    ImRect header(ImVec2(origin.x, row_y), ImVec2(origin.x + width, row_y + row_height));
    const float center_y = header.Min.y + Px(16.0f) + text_height * 0.5f;
    const ButtonSpec primary{ButtonKind::kPrimary, Type{Font::kSemiBold, 15}, 40, 16, 10};
    const ButtonSpec ghost{ButtonKind::kGhost, Type{Font::kSemiBold, 15}, 40, 16, 10};
    const ButtonSpec danger{ButtonKind::kDanger, Type{Font::kSemiBold, 15}, 40, 14, 10, Icon::kTrash, 16, 2.0f};
    // The controls, right to left, placed before the row's own item so that it ends where they start.
    struct Control {
      enum Kind { kSwitch, kCancel, kDelete, kImport, kChoose } kind;
      const ButtonSpec* spec;
      const char* label;
      float x;
    };
    std::vector<Control> controls;
    float control_x = header.Max.x - Px(16.0f);
    auto place = [&](Control::Kind kind, const ButtonSpec* spec, const char* label) {
      const float w = spec ? ButtonWidth(*spec, label) : Px(52.0f);
      control_x -= w;
      controls.push_back({kind, spec, label, control_x});
      control_x -= kind == Control::kSwitch ? Px(16.0f) : Px(12.0f);
    };
    // Only the switch for all its looks: Import, Import again, Choose… and Delete are Mods > Import's.
    if (source && has_looks && !this_importing) place(Control::kSwitch, nullptr, nullptr);
    (void)primary;
    (void)danger;
    (void)found;
    const bool all_on = has_looks && looks_on_count == looks_total;
    const bool mixed = looks_on_count > 0 && !all_on;
    ImGuiID row_first = 0, row_last = 0;
    bool row_focused = false;
    if (has_looks) {
      ItemState fold = Item("##fold", ImRect(header.Min, ImVec2(control_x + Px(4.0f), header.Max.y)), !importing);
      if (!importing) row_first = row_last = ImGui::GetItemID();
      row_focused = fold.focused;
      if (fold.focused) {
        FocusRow(header, 12.0f);
        characters_focus_kind_ = 3;
      } else if (fold.hovered) {
        FillRect(header, Fade(col::kFocus, 0.03f), 12.0f);
      }
      if (fold.pressed) row_group_open_[game_key] = !open;
      if (fold.focused && !importing && ButtonPressed(PadButton::kX)) {
        looks_on = !all_on;
        for (const auto& gr : groups)
          for (const ImportedLook* l : gr.looks) looks_changed.push_back(l->id);
        if (looks_on && pack_index != SIZE_MAX && !pack_on) pack_to_switch_on = pack_index;
      }
    }
    if (!row_focused) FillRect(ImRect(ImVec2(header.Min.x, header.Max.y - Snap(Px(1.0f))), header.Max), col::kHairline);
    for (auto it = controls.rbegin(); it != controls.rend(); ++it) {
      const Control& c = *it;
      bool pressed = false;
      ImGuiID id = 0;
      if (c.kind == Control::kSwitch) {
        bool value = all_on;
        if (Toggle("##all", ImVec2(c.x, center_y - Px(15.0f)), &value, !importing, mixed)) {
          looks_on = value;
          for (const auto& gr : groups)
            for (const ImportedLook* l : gr.looks) looks_changed.push_back(l->id);
          if (looks_on && pack_index != SIZE_MAX && !pack_on) pack_to_switch_on = pack_index;
        }
        id = ImGui::GetItemID();
      } else {
        const char* button_id = c.kind == Control::kCancel   ? "##cancel"
                                : c.kind == Control::kDelete ? "##delete"
                                : c.kind == Control::kImport ? "##import"
                                                             : "##choose";
        const bool enabled = c.kind == Control::kCancel || !importing;
        pressed = Button(button_id, ImVec2(c.x, center_y - Px(20.0f)), *c.spec, c.label, enabled);
        if (enabled) id = ImGui::GetItemID();
      }
      if (pressed) {
        if (c.kind == Control::kCancel) cancel = true;
        if (c.kind == Control::kDelete) remove = info.game;
        if (c.kind == Control::kImport) import_found = info.game;
        if (c.kind == Control::kChoose) browse = info.game;
      }
      if (id) {
        if (!row_first) row_first = id;
        row_last = id;
      }
    }
    if (row_first) {
      ids.push_back({row_first, row_last});
      if (!first_id) first_id = row_first;
    }
    // The chevron (or the guitar, a game with nothing imported; a spinner while it is read or imports), its name and
    // its state.
    const float name_x = header.Min.x + Px(16.0f) + Px(20.0f) + Px(12.0f);
    const float text_width = std::max(Px(60.0f), control_x - Px(8.0f) - name_x);
    const float ty = header.Min.y + Px(16.0f);
    if (!source || this_importing) {
      ImDrawList* draw = ImGui::GetWindowDrawList();
      ImVec2 c(header.Min.x + Px(16.0f) + Px(10.0f), center_y);
      const float start = float(ImGui::GetTime()) * 5.0f;
      draw->PathArcTo(c, Px(8.0f), start, start + 4.7f, 32);
      draw->PathStroke(col::kAccent, ImDrawFlags_None, Px(2.2f));
    } else if (has_looks) {
      DrawIcon(open ? Icon::kChevronDown : Icon::kChevronRight,
               ImVec2(header.Min.x + Px(16.0f), center_y - Px(10.0f)), 20.0f, col::kTextMuted, 2.0f);
    } else {
      DrawIcon(Icon::kGuitar, ImVec2(header.Min.x + Px(16.0f), center_y - Px(10.0f)), 20.0f, col::kTextDim, 1.9f);
    }
    DrawLabel(kTitle, ImVec2(name_x, ty), imported && looks_on_count ? col::kText : col::kTextSoft,
              Ellipsize(kTitle, info.name, text_width));
    std::string sub;
    ImU32 sub_color = col::kTextDim;
    char text[512];
    if (this_importing) {
      std::snprintf(text, sizeof(text), gt().characters_importing, int(character_import_->done),
                    int(character_import_->total));
      sub = text;
      sub_color = col::kTextMuted;
    } else if (!characters_notice_.empty() && characters_notice_game_ == info.game) {
      sub = characters_notice_;
      sub_color = characters_notice_error_ ? col::kError : col::kSuccess;
    } else if (!source) {
      sub = "\xE2\x80\xA6";
    } else if (imported) {
      std::snprintf(text, sizeof(text), gt().characters_imported, int(looks_total), int(looks_on_count),
                    SizeText(source->bytes, t_.decimal_separator).c_str());
      sub = text;
      if (pack_index != SIZE_MAX && !pack_on) {
        sub = gt().characters_off_in_packs;
        sub_color = col::kGlyphY;
      }
    } else if (found) {
      sub = Formatted(gt().characters_found, source->found_name);
    } else {
      sub = gt().characters_not_found;
    }
    DrawLabel(kSmall, ImVec2(name_x, ty + LineHeight(kTitle) + Px(2.0f)), sub_color, Ellipsize(kSmall, sub, text_width));
    if (this_importing) {
      const float bar_y = ty + text_height + Px(8.0f);
      const int total = character_import_->total;
      Progress(ImRect(ImVec2(name_x, bar_y), ImVec2(header.Max.x - Px(16.0f), bar_y + Px(4.0f))),
               total ? float(character_import_->done) / float(total) : 0.0f, col::kChip, col::kAccent);
    }
    row_y = header.Max.y;

    // A row of values under the game's (whether folded or not), once its characters are imported: its songs' band
    // (SourceGameInfo::band_cvar; GHWoRRecomp's local_docs/94 section 9: Off, the players' own characters, or the band's
    // looks) and its drummer's kit outside its venues (kit_cvar; local_docs/122: GH Van Halen's Alex, drum sets 1-5).
    // As Settings' rows: A starts changing it, left and right step it, A or B ends; the arrows with the mouse.
    auto value_row = [&](const char* row_name, const char* cvar, std::span<const char* const> values,
                         const std::function<std::string(const std::string&)>& label_of, bool first_soft, Icon icon,
                         const char* title, const char* hint) {
      const int count = int(values.size());
      int index = 0;
      if (auto it = own_.band_looks.find(cvar); it != own_.band_looks.end()) {
        for (int i = 0; i < count; ++i) {
          if (it->second == values[size_t(i)]) index = i;
        }
      }
      ImGui::PushID(row_name);
      ImRect band_row(ImVec2(origin.x + indent, row_y), ImVec2(origin.x + width, row_y + Px(64.0f)));
      ImGui::SetNextItemAllowOverlap();
      ItemState state = Item("##row", band_row, !importing);
      const ImGuiID band_id = ImGui::GetItemID();
      if (!importing) ids.push_back({band_id, band_id});
      const bool editing = RowEditing(band_id);
      int step = importing ? 0 : EditingStep(band_id);
      if (state.pressed && PressedByNav()) SetRowEditing(editing ? 0 : band_id);
      if (state.focused) {
        FocusRow(band_row, 12.0f);
        characters_focus_kind_ = 4;
      } else {
        if (state.hovered) FillRect(band_row, Fade(col::kFocus, 0.03f), 12.0f);
        FillRect(ImRect(ImVec2(band_row.Min.x, band_row.Max.y - Snap(Px(1.0f))), band_row.Max), col::kHairline);
      }
      // The value between its arrows at the right, its place among the values under it.
      const std::string label = label_of(values[size_t(index)]);
      constexpr Type kValue{Font::kSemiBold, 16};
      const float right_arrow = band_row.Max.x - Px(16.0f) - Px(28.0f);
      const float block = std::max(Px(130.0f), MeasureText(kValue, label).x);
      const float block_right = right_arrow - Px(4.0f);
      const float block_left = block_right - block;
      const float left_arrow = block_left - Px(4.0f) - Px(28.0f);
      const float dot = Px(6.0f), gap = Px(5.0f);
      const float block_height = LineHeight(kValue) + Px(5.0f) + dot;
      const float value_y = band_row.GetCenter().y - block_height * 0.5f;
      DrawLabel(kValue, ImVec2((block_left + block_right - MeasureText(kValue, label).x) * 0.5f, value_y),
                first_soft && index == 0 ? col::kTextSoft : col::kText, label);
      float dx = (block_left + block_right - (float(count) * dot + float(count - 1) * gap)) * 0.5f;
      for (int d = 0; d < count; ++d) {
        ImGui::GetWindowDrawList()->AddCircleFilled(
            ImVec2(dx + dot * 0.5f, value_y + LineHeight(kValue) + Px(5.0f) + dot * 0.5f), dot * 0.5f,
            d == index ? col::kText : Fade(col::kTextDim, 0.6f), 12);
        dx += dot + gap;
      }
      if (!importing) {
        if (ArrowButton("##prev", ImVec2(left_arrow, band_row.GetCenter().y - Px(14.0f)), true, editing)) step = -1;
        if (ArrowButton("##next", ImVec2(right_arrow, band_row.GetCenter().y - Px(14.0f)), false, editing)) step = 1;
      }
      if (step) band_changed = {cvar, values[size_t((index + step + count) % count)]};
      // Its icon, name and line at the left.
      DrawIcon(icon, ImVec2(band_row.Min.x + Px(16.0f), band_row.GetCenter().y - Px(10.0f)), 20.0f, col::kTextMuted,
               1.9f);
      const float band_x = band_row.Min.x + Px(16.0f) + Px(20.0f) + Px(12.0f);
      const float band_width = std::max(Px(60.0f), left_arrow - Px(12.0f) - band_x);
      const float band_text = LineHeight(kGroup) + Px(2.0f) + LineHeight(kSmall);
      const float band_y = band_row.GetCenter().y - band_text * 0.5f;
      DrawLabel(kGroup, ImVec2(band_x, band_y), col::kText, Ellipsize(kGroup, title, band_width));
      DrawLabel(kSmall, ImVec2(band_x, band_y + LineHeight(kGroup) + Px(2.0f)), col::kTextMuted,
                Ellipsize(kSmall, hint, band_width));
      row_y = band_row.Max.y;
      ImGui::PopID();
    };
    if (imported && info.band_cvar && !info.band_looks.empty()) {
      value_row("band", info.band_cvar, info.band_looks,
                [&](const std::string& v) -> std::string {
                  return v == "off"      ? gt().characters_band_off
                         : v == "normal" ? gt().characters_band_normal
                         : v == "zombie" ? gt().characters_zombie
                                         : gt().characters_band_young;
                },
                true, Icon::kMicrophone, gt().characters_band, gt().characters_band_hint);
    }
    if (imported && info.guests_cvar && !info.guests_values.empty()) {
      value_row("guests", info.guests_cvar, info.guests_values,
                [&](const std::string& v) -> std::string { return v == "on" ? t_.on : t_.off; }, true,
                Icon::kMicrophone, gt().characters_guests, gt().characters_guests_hint);
    }
    if (imported && info.kit_cvar && !info.kit_values.empty()) {
      value_row("kit", info.kit_cvar, info.kit_values,
                [&](const std::string& v) -> std::string { return Formatted(gt().characters_kit_value, v); }, false,
                Icon::kDrum, gt().characters_kit, gt().characters_kit_hint);
    }

    // Opened: its characters, a row each (56 dp: its chevron, name, how many looks are on and the switch for all of
    // them, mixed while some are), each opened to a row for each look (52 dp).
    if (open) {
      for (size_t gi = 0; gi < groups.size(); ++gi) {
        const CharacterGroup& group = groups[gi];
        ImGui::PushID(group.key.c_str());
        const bool group_open = row_group_open_[group.key];
        ImRect row_header(ImVec2(origin.x + indent, row_y), ImVec2(origin.x + width, row_y + Px(56.0f)));
        const bool group_all_on = group.on == group.looks.size();
        const bool group_mixed = group.on > 0 && !group_all_on;
        ImGui::SetNextItemAllowOverlap();
        ItemState fold = Item("##fold", row_header, !importing);
        if (!importing) ids.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
        if (fold.focused) {
          FocusRow(row_header, 12.0f);
          characters_focus_kind_ = 1;
        } else {
          if (fold.hovered) FillRect(row_header, Fade(col::kFocus, 0.03f), 12.0f);
          FillRect(ImRect(ImVec2(row_header.Min.x, row_header.Max.y - Snap(Px(1.0f))), row_header.Max), col::kHairline);
        }
        if (fold.pressed) row_group_open_[group.key] = !group_open;
        ImVec2 toggle(row_header.Max.x - Px(16.0f) - Px(52.0f), row_header.GetCenter().y - Px(15.0f));
        bool group_value = group_all_on;
        const bool by_switch = Toggle("##all", toggle, &group_value, !importing, group_mixed, false);
        const bool by_x = fold.focused && !importing && ButtonPressed(PadButton::kX);
        if (by_switch || by_x) {
          looks_on = by_switch ? group_value : !group_all_on;
          for (const ImportedLook* l : group.looks) looks_changed.push_back(l->id);
          if (looks_on && pack_index != SIZE_MAX && !pack_on) pack_to_switch_on = pack_index;
        }
        DrawIcon(group_open ? Icon::kChevronDown : Icon::kChevronRight,
                 ImVec2(row_header.Min.x + Px(16.0f), row_header.GetCenter().y - Px(10.0f)), 20.0f, col::kTextMuted,
                 2.0f);
        char on_text[64];
        std::snprintf(on_text, sizeof(on_text), t_.characters_group_on, int(group.on), int(group.looks.size()));
        const float on_width = MeasureText(kSmall, on_text).x;
        const float on_x = toggle.x - Px(10.0f) - on_width;
        const float group_name_x = row_header.Min.x + Px(16.0f) + Px(20.0f) + Px(12.0f);
        DrawLabel(kGroup, ImVec2(group_name_x, row_header.Min.y), group.on ? col::kText : col::kTextSoft,
                  Ellipsize(kGroup, group.name, on_x - Px(16.0f) - group_name_x), row_header.GetHeight());
        DrawLabel(kSmall, ImVec2(on_x, row_header.Min.y), col::kTextMuted, on_text, row_header.GetHeight());
        row_y = row_header.Max.y;
        if (group_open) {
          for (size_t li = 0; li < group.looks.size(); ++li) {
            const ImportedLook& look = *group.looks[li];
            const bool on = look_on(look.id);
            ImRect row(ImVec2(origin.x + indent, row_y), ImVec2(origin.x + width, row_y + Px(52.0f)));
            ImGui::PushID(int(li));
            ItemState state = Item("##look", row, !importing);
            if (!importing) ids.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
            if (state.focused) {
              FocusRow(row, 12.0f);
              characters_focus_kind_ = 2;
            } else {
              if (state.hovered) FillRect(row, Fade(col::kFocus, 0.03f), 12.0f);
              FillRect(ImRect(ImVec2(row.Min.x + Px(48.0f), row.Max.y - Snap(Px(1.0f))), row.Max), col::kHairline);
            }
            const float toggle_x = row.Max.x - Px(16.0f) - Px(52.0f);
            DrawToggle(ImVec2(toggle_x, row.GetCenter().y - Px(15.0f)), on, !importing, false, state.hovered);
            if (state.pressed) {
              looks_changed = {look.id};
              looks_on = !on;
              if (looks_on && pack_index != SIZE_MAX && !pack_on) pack_to_switch_on = pack_index;
            }
            const float look_x = row.Min.x + Px(48.0f) + Px(12.0f);
            DrawLabel(kLook, ImVec2(look_x, row.Min.y), on ? col::kText : col::kTextSoft,
                      Ellipsize(kLook, look.variant.empty() ? group.name : look.variant, toggle_x - Px(14.0f) - look_x),
                      row.GetHeight());
            ImGui::PopID();
            row_y = row.Max.y;
          }
        }
        ImGui::PopID();
      }
    }
    ImGui::PopID();
  }
  // Nothing imported yet: where it comes from, and a button there.
  if (games_shown == 0 && character_sources_) {
    constexpr Type kNone{Font::kRegular, 16};
    const float h = DrawParagraph(kNone, ImVec2(origin.x + Px(16.0f), row_y + Px(16.0f)), width - Px(32.0f), 1.4f,
                                  col::kTextMuted, gt().characters_none);
    const ButtonSpec go{ButtonKind::kPrimary, Type{Font::kSemiBold, 15}, 40, 16, 10};
    if (Button("##to_import", ImVec2(origin.x + Px(16.0f), row_y + Px(16.0f) + h + Px(16.0f)), go,
               gt().characters_to_import)) {
      to_import = true;
    }
    ids.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
    if (!first_id) first_id = ImGui::GetItemID();
    row_y += Px(16.0f) + h + Px(16.0f) + Px(40.0f) + Px(16.0f);
  }
  ImGui::SetCursorScreenPos(origin);
  ImGui::Dummy(ImVec2(width, row_y - origin.y));
  EndScroll();

  // The controller: up and down through the rows, left back to the categories (and B), right from a category onto
  // the first game's row (its fold, or its first button).
  ColumnNav(ids);
  for (size_t r = 0; r < ids.size(); ++r) {
    if (g.NavId == ids[r][0] && g.NavMoveSubmitted && g.NavMoveDir == ImGuiDir_Left) {
      RequestFocus(category_focus_);
      ImGui::NavMoveRequestCancel();
    }
  }
  page_focus_ = first_id;
  settings_row_focus_ = first_id;
  if (std::any_of(ids.begin(), ids.end(), [&](const auto& id) { return id[0] == g.NavId || id[1] == g.NavId; })) {
    back_focus_ = category_focus_;
  }

  if (to_import) {
    Navigate(Page::kModsImport, true);
  } else if (cancel && character_import_) {
    Log("characters: cancelling the import");
    character_import_->cancel = true;
  } else if (remove) {
    RemoveImportedCharacters(*remove);
  } else if (import_found && character_sources_) {
    for (const CharacterSource& s : *character_sources_) {
      if (s.game == *import_found && !s.found.empty()) StartCharacterImport(s.game, s.found);
    }
  } else if (browse) {
    BrowseCharacterSource(*browse);
  } else if (!looks_changed.empty()) {
    // Looks switched on in a game whose pack is off in Mods > Packs: its pack on too, or the game would not show them.
    if (pack_to_switch_on) SwitchModPack(*pack_to_switch_on, true);
    SetLooksOn(looks_changed, looks_on);
  } else if (band_changed) {
    own_.band_looks[band_changed->first] = band_changed->second;
    Log("characters: %s = %s", band_changed->first.c_str(), band_changed->second.c_str());
    Changed();
  }

  // Y: what an import is, where it reads from, the switches, the songs' bands, the player's save.
  if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) && ButtonPressed(PadButton::kY)) {
    OpenInfo(t_.more_info, t_.group_characters, gt().characters_help,
             {gt().characters_help_sources, gt().characters_help_switches, gt().characters_help_band, gt().characters_help_save,
              gt().characters_note});
  }
}

}  // namespace launcher
