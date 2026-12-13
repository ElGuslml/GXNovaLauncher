// The Custom tab's Songs (GHWoRRecomp 2026-12-10, Gustavo's mockup local_docs/launcher_design/recomplauncher-custom.html,
// section 3; local_docs/132): the player's folders of Clone Hero songs. At the top their card (Choose… / Change…, Scan
// again, Take out, the scan's progress); under it the search and the filters; then the songs, a row each, sorted by any
// column, and at their right the chosen one's album picture and facts. The folders are read and the charts converted by
// clonehero_import.h, on a thread; the audio stays where it is and the game plays it from there. A Rock Band package in
// those folders gives its songs too (rockband_import.h).
//
// The list draws the rows in view only (a library has thousands): the controller moves from row to row by its index.

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_gamepad.h>
#include <imgui_internal.h>

#include "guitar_hero.h"
#include "install.h"
#include "game.h"
#include "launcher_log.h"
#include "rockband_import.h"
#include "sng_file.h"
#include "ui/gfx.h"

namespace launcher {

using namespace ui;

namespace {

std::filesystem::path PathOf(const std::string& utf8) {
  return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string Utf8Of(const std::filesystem::path& path) {
  const std::u8string s = path.u8string();
  return std::string(s.begin(), s.end());
}

// printf of a text of the launcher's (its translations have the same arguments).
template <typename... Args>
std::string Text(const char* format, Args... args) {
  const int n = std::snprintf(nullptr, 0, format, args...);
  std::string s(size_t(std::max(n, 0)), '\0');
  std::snprintf(s.data(), s.size() + 1, format, args...);
  return s;
}

std::string Length(int seconds) { return Text("%d:%02d", seconds / 60, seconds % 60); }

// 12431 as "12 431".
std::string Grouped(int n) {
  std::string s = std::to_string(n);
  for (int at = int(s.size()) - 3; at > 0; at -= 3) s.insert(size_t(at), "\xC2\xA0");
  return s;
}

}  // namespace

namespace {

int CountCharters(const CloneHeroLibrary& library) {
  std::unordered_set<std::string> charters;
  for (const CloneHeroSong& s : library.songs) {
    if (!s.charter.empty()) charters.insert(SearchText(s.charter));
  }
  return int(charters.size());
}

}  // namespace

void GuitarHero::ReadCloneHero() {
  ++songs_read_serial_;  // a read still on the thread is older than this one
  songs_library_ = ReadCloneHeroLibrary(CloneHeroFolder(exe_dir_));
  songs_read_ = true;
  songs_dirty_ = true;
  songs_lists_stale_ = true;
  songs_charters_ = CountCharters(songs_library_);
}

void GuitarHero::ReadCloneHeroLater() {
  if (songs_reading_.valid()) return;  // one at a time: the next change is read after it
  songs_reading_serial_ = ++songs_read_serial_;
  songs_reading_ = std::async(std::launch::async, [folder = CloneHeroFolder(exe_dir_)] {
    LibraryRead read;
    read.library = ReadCloneHeroLibrary(folder);
    read.charters = CountCharters(read.library);
    return read;
  });
}

void GuitarHero::TakeCloneHeroRead() {
  if (!songs_reading_.valid() || songs_reading_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
  LibraryRead read;
  try {
    read = songs_reading_.get();
  } catch (const std::exception& e) {
    Log("clone hero: the library could not be read: %s", e.what());
    return;
  }
  if (songs_reading_serial_ != songs_read_serial_) return;  // read again meanwhile, on this thread
  const std::vector<CloneHeroSong>& was = songs_library_.songs;
  const std::vector<CloneHeroSong>& now = read.library.songs;
  // The lists are made from each song's folder, by its index: the same songs in the same places keep them.
  const bool same = songs_read_ && was.size() == now.size() &&
                    std::equal(was.begin(), was.end(), now.begin(), [](const CloneHeroSong& a, const CloneHeroSong& b) {
                      return a.id == b.id && a.folder == b.folder && a.package == b.package;
                    });
  songs_library_ = std::move(read.library);
  songs_charters_ = read.charters;
  songs_read_ = true;
  songs_dirty_ = true;
  if (!same) songs_lists_stale_ = true;
}

void GuitarHero::BrowseCloneHero() {
  auto* holder = new std::shared_ptr<DialogResult>(songs_dialog_);
  const std::string start = own_.clonehero_folders.empty() ? std::string() : own_.clonehero_folders.back();
  SDL_ShowOpenFolderDialog(
      [](void* userdata, const char* const* folders, int) {
        auto* result = static_cast<std::shared_ptr<DialogResult>*>(userdata);
        if (folders && folders[0]) {
          std::lock_guard lock((*result)->mutex);
          (*result)->path = folders[0];
        }
        delete result;
      },
      holder, window_, start.empty() ? nullptr : start.c_str(), false);
}

void GuitarHero::StartCloneHero() {
  if (own_.clonehero_folders.empty() && songs_add_root_.empty()) return;
  if (generation_job_) {
    generation_job_->cancel = true;
    songs_rescan_ = true;
    return;
  }
  if (songs_job_) {
    songs_rescan_ = true;  // a folder added meanwhile: read again after this one
    return;
  }
  auto job = std::make_unique<CloneHeroJob>();
  job->start = std::chrono::steady_clock::now();
  std::vector<std::filesystem::path> roots;
  std::string names;
  for (const std::string& folder : own_.clonehero_folders) {
    roots.push_back(PathOf(folder));
    names += (names.empty() ? "" : ", ") + folder;
  }
  if (!songs_add_root_.empty()) roots.push_back(songs_add_root_);
  CloneHeroJob* raw = job.get();
  const std::filesystem::path out = CloneHeroFolder(exe_dir_);
  ReserveCloneHeroIds(GameFilesFolder(exe_dir_));
  job->result = std::async(std::launch::async, [raw, roots, out] {
    // No drummer is heard for songs without a drum chart until the dialog that asks for it.
    return ScanCloneHero(roots, out, CloneHeroDrums::kNone,
                         [raw](int done, int total) {
                           raw->done = done;
                           raw->total = total;
                         },
                         &raw->cancel);
  });
  songs_job_ = std::move(job);
  songs_notice_.clear();
  Log("clone hero: reading %s", names.c_str());
}

void GuitarHero::PollCloneHero() {
  if (!game::kCharacterImport || !game::kHasModPacks) return;
  std::optional<std::string> chosen;
  {
    std::lock_guard lock(songs_dialog_->mutex);
    chosen.swap(songs_dialog_->path);
  }
  if (chosen) {
    std::vector<std::string>& folders = own_.clonehero_folders;
    std::vector<std::filesystem::path> roots;
    for (const std::string& f : folders) roots.push_back(PathOf(f));
    // No chosen folder inside another: a song would be in two of the player's folders.
    const CloneHeroOverlap overlap = FindCloneHeroOverlap(PathOf(*chosen), roots);
    if (overlap.kind == CloneHeroOverlap::kNone) {
      BeginSongAnalysis(PathOf(*chosen), true);
    } else {
      const std::string name =
          CloneHeroListNames(roots, ReadCloneHeroRenames(CloneHeroFolder(exe_dir_)))[size_t(overlap.index)];
      const char* text = overlap.kind == CloneHeroOverlap::kSame    ? gt().songs_folder_again
                         : overlap.kind == CloneHeroOverlap::kInside ? gt().songs_folder_inside
                                                                     : gt().songs_folder_holds;
      songs_notice_ = Text(text, name.c_str());
      songs_notice_error_ = true;
      Log("clone hero: %s not added: it %s %s", chosen->c_str(),
          overlap.kind == CloneHeroOverlap::kSame    ? "is"
          : overlap.kind == CloneHeroOverlap::kInside ? "is inside"
                                                      : "holds",
          folders[size_t(overlap.index)].c_str());
    }
  }
  if (songs_job_ && songs_job_->result.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    const CloneHeroResult r = songs_job_->result.get();
    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - songs_job_->start).count();
    songs_job_.reset();
    songs_notice_error_ = false;
    for (const std::string& missing : r.missing) Log("clone hero: %s is not there: its songs stay", missing.c_str());
    if (r.ok) {
      Log("clone hero: %d songs, %d of them new or changed, %d left out, in %.1f s", r.songs, r.converted, r.left_out, seconds);
      songs_notice_ = !r.missing.empty() ? Text(gt().songs_missing, r.missing.front().c_str())
                      : r.songs == 1 ? Text(gt().songs_done_one[r.converted ? 1 : 0], "1")
                                     : Text(gt().songs_done, Grouped(r.songs).c_str(), Grouped(r.converted).c_str());
      songs_notice_error_ = !r.missing.empty();
      if (!songs_add_root_.empty()) {
        own_.clonehero_folders.push_back(Utf8Of(songs_add_root_));
        Changed();
      }
      ReadCloneHero();
      if (songs_after_scan_)
        QueueSongGeneration(*songs_after_scan_, songs_after_scan_choice_, false, true);
      for (const CloneHeroLeftOut& o : songs_library_.left_out) {
        Log("clone hero: left out (%s%s%s): %s", o.kind.c_str(), o.detail.empty() ? "" : ": ", o.detail.c_str(),
            Utf8Of(o.folder).c_str());
      }
    } else if (r.error == "cancelled") {
      songs_notice_ = gt().songs_cancelled;
      Log("clone hero: the scan cancelled");
    } else {
      songs_notice_ = Text(gt().songs_failed, r.error.c_str());
      songs_notice_error_ = true;
      Log("clone hero: the scan failed after %.1f s: %s", seconds, r.error.c_str());
    }
    songs_after_scan_.reset();
    songs_add_root_.clear();
    if (songs_rescan_) {
      songs_rescan_ = false;
      StartCloneHero();
    }
  }
  // The chosen song's album picture, read on a thread.
  if (songs_art_loading_.valid() && songs_art_loading_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    const std::optional<Rgba> picture = songs_art_loading_.get();
    if (songs_art_ != ImTextureID_Invalid) ui::gfx::DestroyTexture(songs_art_);
    songs_art_ = picture ? ui::gfx::CreateTexture(picture->pixels.data(), picture->width, picture->height)
                         : ImTextureID_Invalid;
    songs_art_shown_ = songs_art_wanted_;
  }
}

namespace {

// The order of the lists: as Explorer's, numbers by their value ("Tier 2" before "Tier 10").
struct NameOrder {
  bool operator()(const std::string& a, const std::string& b) const {
    const std::wstring x = PathOf(a).wstring(), y = PathOf(b).wstring();
    const int order = CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS, x.c_str(),
                                      int(x.size()), y.c_str(), int(y.size()), nullptr, nullptr, 0);
    return order == CSTR_EQUAL ? a < b : order == CSTR_LESS_THAN;
  }
};

struct ListNode {
  int count = 0;  // its songs and those below
  std::map<std::string, ListNode, NameOrder> below;  // by folder name
};

// Whether a song in the list `place` is shown by the list `list`: it, or one below it.
bool InList(const std::string& place, const std::string& list) {
  if (list.ends_with("|*")) return place.size() == list.size() - 2 && list.starts_with(place);  // the loose songs
  return place == list || (place.size() > list.size() && place.starts_with(list) && place[list.size()] == '|');
}

}  // namespace

void GuitarHero::BuildCloneHeroLists() {
  songs_lists_stale_ = false;
  songs_dirty_ = true;
  const std::vector<std::string>& folders = own_.clonehero_folders;
  std::vector<std::filesystem::path> roots;
  for (const std::string& f : folders) roots.push_back(PathOf(f));
  const CloneHeroRenames renames = ReadCloneHeroRenames(CloneHeroFolder(exe_dir_));
  const std::vector<std::string> names = CloneHeroListNames(roots, renames);
  const std::vector<std::string> own_names = CloneHeroListNames(roots);
  const std::vector<CloneHeroSong>& songs = songs_library_.songs;
  // A list's name: the one given to it, else its folder's.
  auto given = [&](const std::filesystem::path& dir, bool loose, const std::string& own) {
    const auto it = renames.find(CloneHeroListKey(dir, loose));
    return it != renames.end() ? it->second : own;
  };

  std::vector<ListNode> mains(folders.size());
  std::vector<int> loose(folders.size(), 0);  // the songs directly in each folder
  songs_places_.assign(songs.size(), std::string());
  songs_place_names_.assign(songs.size(), std::string());
  for (size_t i = 0; i < songs.size(); ++i) {
    const CloneHeroPlace place = PlaceCloneHeroSong(songs[i].folder, !songs[i].package.empty(), roots);
    if (place.root < 0) continue;
    const size_t r = size_t(place.root);
    ListNode* node = &mains[r];
    std::string key = folders[r], label = names[r];
    std::filesystem::path dir = roots[r];
    ++node->count;
    for (const std::string& f : place.folders) {
      node = &node->below[f];
      ++node->count;
      key += "|" + f;
      dir /= PathOf(f);
      label += " \xE2\x80\xBA " + given(dir, false, f);
    }
    if (place.folders.empty()) {
      ++loose[r];
      label += " \xE2\x80\xBA " + given(roots[r], true, gt().songs_list_unsorted);
    }
    songs_places_[i] = std::move(key);
    songs_place_names_[i] = std::move(label);
  }

  // In display order: each main list, the lists below it by name, then its loose songs.
  songs_lists_.clear();
  auto add = [&](auto&& self, const ListNode& node, const std::string& key, const std::filesystem::path& dir,
                 int depth) -> void {
    // Those below by the names shown, the renamed ones among the others.
    std::vector<std::pair<std::string, const std::pair<const std::string, ListNode>*>> order;
    for (const auto& child : node.below) order.push_back({given(dir / PathOf(child.first), false, child.first), &child});
    std::stable_sort(order.begin(), order.end(),
                     [](const auto& a, const auto& b) { return NameOrder()(a.first, b.first); });
    for (const auto& [name, child] : order) {
      const auto& [folder_name, below] = *child;
      const std::string below_key = key + "|" + folder_name;
      const std::filesystem::path below_dir = dir / PathOf(folder_name);
      SongList list{below_key, name, depth, below.count, -1, !below.below.empty()};
      list.dir = below_dir;
      list.own = folder_name;
      list.renamed = renames.count(CloneHeroListKey(below_dir, false)) > 0;
      songs_lists_.push_back(std::move(list));
      self(self, below, below_key, below_dir, depth + 1);
    }
  };
  for (size_t r = 0; r < folders.size(); ++r) {
    // A folder without songs is listed too, so that it can still be taken out.
    SongList main{folders[r], names[r], 0, mains[r].count, int(r), mains[r].count > 0};
    main.dir = roots[r];
    main.own = own_names[r];
    main.renamed = renames.count(CloneHeroListKey(roots[r], false)) > 0;
    // Inside another chosen folder (or the same one again, chosen before): taking it out loses no song.
    for (size_t other = 0; other < folders.size() && main.inside.empty(); ++other) {
      if (other == r) continue;
      const CloneHeroOverlap overlap = FindCloneHeroOverlap(roots[r], {roots[other]});
      if (overlap.kind == CloneHeroOverlap::kInside || (overlap.kind == CloneHeroOverlap::kSame && other < r)) {
        main.inside = names[other];
      }
    }
    songs_lists_.push_back(std::move(main));
    add(add, mains[r], folders[r], roots[r], 1);
    if (loose[r]) {
      SongList list{folders[r] + "|*", given(roots[r], true, gt().songs_list_unsorted), 1, loose[r], -1, false};
      list.dir = roots[r];
      list.loose = true;
      list.own = gt().songs_list_unsorted;
      list.renamed = renames.count(CloneHeroListKey(roots[r], true)) > 0;
      songs_lists_.push_back(std::move(list));
    }
  }
  if (std::none_of(songs_lists_.begin(), songs_lists_.end(), [&](const SongList& l) { return l.key == songs_list_; })) {
    songs_list_.clear();
  }
}

std::string GuitarHero::RenameSongList(const std::string& key, const std::string& name) {
  const auto list = std::find_if(songs_lists_.begin(), songs_lists_.end(), [&](const SongList& l) { return l.key == key; });
  if (list == songs_lists_.end()) return {};
  if (name.find('|') != std::string::npos) return gt().songs_list_error_bar;
  // Not the name of a list beside it: under the same one (the main lists: each other).
  const std::string beside = key.substr(0, key.rfind('|'));
  const std::string wanted = SearchText(name.empty() ? list->own : name);
  for (const SongList& other : songs_lists_) {
    if (other.key == key || other.depth != list->depth) continue;
    if (list->depth && other.key.substr(0, other.key.rfind('|')) != beside) continue;
    if (SearchText(other.name) == wanted) return gt().custom_list_error_taken;
  }
  std::vector<std::filesystem::path> roots;
  for (const std::string& f : own_.clonehero_folders) roots.push_back(PathOf(f));
  // The folder's own name typed again is no name of the player's.
  const std::string given = name == list->own ? std::string() : name;
  FinishSongGeneration();
  if (!RenameCloneHeroList(CloneHeroFolder(exe_dir_), list->dir, list->loose, given, roots)) {
    return gt().songs_list_error_write;
  }
  Log("clone hero: the list %s %s%s", key.c_str(), given.empty() ? "has its own name again" : "is now ",
      given.c_str());
  songs_lists_stale_ = true;
  songs_dirty_ = true;
  return {};
}

void GuitarHero::AskSongListName(const std::string& key) {
  const auto list = std::find_if(songs_lists_.begin(), songs_lists_.end(), [&](const SongList& l) { return l.key == key; });
  if (list == songs_lists_.end()) return;
  OpenTextSheet(gt().gx_custom_songs, gt().custom_list_rename_title, gt().songs_list_sheet_text, list->name, list->own, 60,
                [this, key](const std::string& typed) {
                  const size_t from = typed.find_first_not_of(" \t"), to = typed.find_last_not_of(" \t");
                  return RenameSongList(key, from == std::string::npos ? std::string() : typed.substr(from, to - from + 1));
                });
}

void GuitarHero::FilterCloneHero() {
  if (songs_lists_stale_) BuildCloneHeroLists();
  songs_dirty_ = false;
  songs_shown_.clear();
  // Every word typed, anywhere in the song's names.
  std::vector<std::string> words;
  const std::string typed = SearchText(songs_search_);
  for (size_t i = 0; i < typed.size();) {
    const size_t end = std::min(typed.find(' ', i), typed.size());
    if (end > i) words.push_back(typed.substr(i, end - i));
    i = end + 1;
  }
  auto matches = [&](const std::string& in) {
    return std::all_of(words.begin(), words.end(), [&](const std::string& w) { return in.find(w) != std::string::npos; });
  };
  if (songs_filter_ == 4) {
    for (size_t i = 0; i < songs_library_.left_out.size(); ++i) {
      const CloneHeroLeftOut& o = songs_library_.left_out[i];
      if (matches(SearchText(o.title + "\n" + o.artist))) songs_shown_.push_back(int(i));
    }
    return;
  }
  const std::vector<CloneHeroSong>& songs = songs_library_.songs;
  // A search finds a song in any list.
  const bool in_list = words.empty() && !songs_list_.empty() && songs_places_.size() == songs.size();
  for (size_t i = 0; i < songs.size(); ++i) {
    if (songs_filter_ && !(songs[i].parts & (1u << (songs_filter_ - 1)))) continue;
    if (in_list && !InList(songs_places_[i], songs_list_)) continue;
    if (matches(songs[i].search)) songs_shown_.push_back(int(i));
  }
  // The songs come by title; another column, over it.
  auto by = [&](auto&& key) {
    std::vector<decltype(key(songs[0]))> keys;
    keys.reserve(songs.size());
    for (const CloneHeroSong& s : songs) keys.push_back(key(s));
    std::stable_sort(songs_shown_.begin(), songs_shown_.end(),
                     [&](int a, int b) { return keys[size_t(a)] < keys[size_t(b)]; });
  };
  if (!songs.empty()) {
    switch (songs_sort_) {
      case 1: by([](const CloneHeroSong& s) { return SearchText(s.artist); }); break;
      case 2: by([](const CloneHeroSong& s) { return s.year; }); break;
      case 3: by([](const CloneHeroSong& s) { return SearchText(s.charter); }); break;
      case 4: by([](const CloneHeroSong& s) { return s.duration; }); break;
      case 5: by([](const CloneHeroSong& s) { return s.level; }); break;
      default: break;
    }
  }
  if (songs_descending_) std::reverse(songs_shown_.begin(), songs_shown_.end());
}

void GuitarHero::CustomSongsCategory(const ImRect& rect) {
  ImGuiContext& g = *GImGui;
  preview_shown_ = false;
  if (!songs_read_) ReadCloneHero();
  if (songs_dirty_) FilterCloneHero();
  const std::vector<std::string>& folders = own_.clonehero_folders;
  const bool scanning = songs_job_ != nullptr || songs_rescan_;
  const bool chosen = !folders.empty();
  const std::vector<CloneHeroSong>& songs = songs_library_.songs;
  const std::vector<CloneHeroLeftOut>& left_out = songs_library_.left_out;
  const bool any = !songs.empty() || !left_out.empty();

  // Why a song is left out.
  auto reason = [&](const CloneHeroLeftOut& o) -> std::string {
    if (o.kind == "sng") return gt().songs_reason_sng;
    if (o.kind == "part") return gt().songs_reason_part;
    if (o.kind == "audio") return gt().songs_reason_audio;
    if (o.kind == "format") return o.detail.size() <= 5 ? Text(gt().songs_reason_format, o.detail.c_str()) : std::string(gt().songs_reason_audio_bad);
    if (o.kind == "encrypted") return gt().songs_reason_encrypted;
    if (o.kind == "duplicate") return gt().songs_reason_duplicate;
    return gt().songs_reason_chart;
  };

  // What the frame asks for, done after it.
  bool browse = false, scan = false, remove = false, cancel = false, change = false, generate = false;
  constexpr Type kLabel{Font::kSemiBold, 12, 0.08f};
  constexpr Type kPath{Font::kSemiBold, 16};
  constexpr Type kSmall{Font::kRegular, 14};

  // --- The folders' card ---
  const bool stacked = !scanning && chosen && !songs.empty() && rect.GetWidth() < Px(1020);
  const ImRect card(rect.Min, ImVec2(rect.Max.x, rect.Min.y + Px(stacked ? 118.0f : scanning ? 94.0f : 80.0f)));
  FillRect(card, col::kCard, 12.0f);
  const ButtonSpec primary{ButtonKind::kPrimary, Type{Font::kSemiBold, 15}, 40, 16, 10};
  const ButtonSpec ghost{ButtonKind::kGhost, Type{Font::kSemiBold, 15}, 40, 16, 10};
  struct Control {
    int kind;  // 0 choose or change, 1 scan, 2 take out, 3 cancel
    const ButtonSpec* spec;
    const char* label;
    float x;
  };
  std::vector<Control> controls;
  float control_x = card.Max.x - Px(16.0f);
  auto place = [&](int kind, const ButtonSpec* spec, const char* label) {
    control_x -= ButtonWidth(*spec, label);
    controls.push_back({kind, spec, label, control_x});
    control_x -= Px(10.0f);
  };
  if (scanning) {
    place(3, &ghost, t_.cancel);
  } else {
    if (any) place(2, &ghost, gt().songs_remove);
    if (!songs.empty()) place(4, &ghost, gt().gen_generate);
    if (chosen) place(1, &primary, gt().songs_scan);
    place(0, chosen ? &ghost : &primary, chosen ? gt().custom_change : gt().custom_choose);
  }
  std::vector<ImGuiID> card_ids;
  ImRect change_rect;
  const float button_y = stacked ? card.Max.y - Px(48.0f) : card.Min.y + Px(20.0f);
  for (auto it = controls.rbegin(); it != controls.rend(); ++it) {
    const char* id = it->kind == 0 ? "##songs_choose" : it->kind == 1 ? "##songs_scan" : it->kind == 2 ? "##songs_remove" : it->kind == 3 ? "##songs_cancel" : "##songs_generate";
    if (it->kind == 0) {
      change_rect = ImRect(ImVec2(it->x, button_y), ImVec2(it->x + ButtonWidth(*it->spec, it->label), button_y + Px(40.0f)));
    }
    if (Button(id, ImVec2(it->x, button_y), *it->spec, it->label)) {
      if (it->kind == 0) (chosen ? change : browse) = true;
      scan = scan || it->kind == 1;
      remove = remove || it->kind == 2;
      cancel = cancel || it->kind == 3;
      generate = generate || it->kind == 4;
    }
    card_ids.push_back(ImGui::GetItemID());
  }
  const float text_x = card.Min.x + Px(20.0f);
  const float text_right = stacked ? card.Max.x - Px(16.0f) : control_x - Px(10.0f);
  const float text_width = std::max(Px(60.0f), text_right - text_x);
  DrawLabel(kLabel, ImVec2(text_x, card.Min.y + Px(13.0f)), col::kLabel, Title(gt().custom_folder));
  const float path_y = card.Min.y + Px(13.0f) + LineHeight(kLabel) + Px(2.0f);
  std::string more = folders.size() > 1 ? Text("  +%d", int(folders.size()) - 1) : std::string();
  const std::string path = Ellipsize(kPath, chosen ? folders.front() : std::string(gt().custom_no_folder),
                                     text_width - MeasureText(kPath, more).x);
  DrawLabel(kPath, ImVec2(text_x, path_y), chosen ? col::kText : col::kTextMuted, path);
  if (!more.empty()) DrawLabel(kPath, ImVec2(text_x + MeasureText(kPath, path).x, path_y), col::kAccentLight, more);
  std::string state;
  ImU32 state_color = col::kTextDim;
  if (scanning) {
    const int total = songs_job_ ? songs_job_->total.load() : 0, done = songs_job_ ? songs_job_->done.load() : 0;
    state = total ? Text(gt().songs_converting, done, total) : std::string(gt().songs_searching);
    state_color = col::kTextMuted;
  } else if (!songs_notice_.empty()) {
    state = songs_notice_;
    state_color = songs_notice_error_ ? col::kError : col::kSuccess;
  } else if (any) {
    state = Text(gt().songs_counts, CountText(gt().n_songs, int(songs.size())).c_str(),
                 CountText(gt().n_charters, songs_charters_).c_str());
  } else {
    state = chosen ? gt().songs_none : gt().songs_choose_text;
  }
  const float state_y = path_y + LineHeight(kPath) + Px(1.0f);
  DrawLabel(kSmall, ImVec2(text_x, state_y), state_color, Ellipsize(kSmall, state, text_width));
  if (scanning) {
    const int total = songs_job_ ? songs_job_->total.load() : 0, done = songs_job_ ? songs_job_->done.load() : 0;
    const float bar_y = state_y + LineHeight(kSmall) + Px(6.0f);
    Progress(ImRect(ImVec2(text_x, bar_y), ImVec2(card.Max.x - Px(20.0f), bar_y + Px(4.0f))),
             total ? float(done) / float(total) : 0.0f, col::kChip, col::kAccent);
  }

  // --- The search and the filters ---
  const float foot_height = Px(52.0f);
  const float bottom = rect.Max.y - foot_height - Px(8.0f);
  float y = card.Max.y + Px(12.0f);
  if (generation_queue_.choice != CloneHeroDrums::kNone || !generation_error_.empty()) {
    DrawSongGeneration(ImRect(ImVec2(rect.Min.x, y), ImVec2(rect.Max.x, y + Px(57))), card_ids);
    y += Px(65);
  }
  std::vector<ImGuiID> tool_ids;
  if (any) {
    constexpr Type kChipText{Font::kSemiBold, 13};
    const float h = Px(38.0f), chip_h = Px(30.0f);
    const std::string left_label = Text(gt().songs_filter_left_out, int(left_out.size()));
    const char* labels[5] = {gt().songs_filter_all, gt().songs_filter_guitar, gt().songs_filter_bass, gt().songs_filter_drums,
                             left_label.c_str()};
    const int filters[5] = {0, 1, 2, 3, 4};
    if (left_out.empty() && songs_filter_ == 4) songs_filter_ = 0, songs_dirty_ = true;
    const int count = left_out.empty() ? 4 : 5;
    float chips = 0.0f;
    for (int i = 0; i < count; ++i) chips += MeasureText(kChipText, labels[i]).x + Px(24.0f) + Px(8.0f);
    const ImRect field(ImVec2(rect.Min.x, y), ImVec2(std::max(rect.Min.x + Px(160.0f), rect.Max.x - chips - Px(8.0f)), y + h));
    if (TextField("##songs_search", field, &songs_search_, 60, gt().songs_search_hint)) {
      songs_dirty_ = true;
      songs_index_ = 0;
      songs_scroll_top_ = true;
    }
    tool_ids.push_back(ImGui::GetID("##songs_search"));
    float x = field.Max.x + Px(16.0f);
    for (int i = 0; i < count; ++i) {
      const float w = MeasureText(kChipText, labels[i]).x + Px(24.0f);
      const ImRect chip(ImVec2(x, y + (h - chip_h) * 0.5f), ImVec2(x + w, y + (h + chip_h) * 0.5f));
      ImGui::PushID(i);
      ItemState item = Item("##songs_filter", chip);
      tool_ids.push_back(ImGui::GetItemID());
      ImGui::PopID();
      const bool on = songs_filter_ == filters[i];
      FillRect(chip, on ? col::kText : item.hovered ? Fade(col::kFocus, 0.10f) : col::kChip, 15.0f);
      if (item.focused) FocusRing(chip, 15.0f);
      const ImU32 color = on ? col::kBackground : i == 4 ? col::kError : col::kTextMuted;
      DrawLabel(kChipText, ImVec2(chip.Min.x + Px(12.0f), chip.Min.y), color, labels[i], chip_h);
      if (item.pressed && !on) {
        songs_filter_ = filters[i];
        songs_dirty_ = true;
        songs_index_ = 0;
        songs_scroll_top_ = true;
      }
      x = chip.Max.x + Px(8.0f);
    }
    y += h + Px(10.0f);
  }
  if (songs_dirty_) FilterCloneHero();

  // --- The list and, at its right, the song chosen ---
  const bool left_list = songs_filter_ == 4;
  const float panel_width = std::clamp(rect.GetWidth() * 0.25f, Px(200.0f), Px(300.0f));
  const ImRect area(ImVec2(rect.Min.x, y), ImVec2(rect.Max.x, bottom));
  const ImRect panel(ImVec2(area.Max.x - panel_width, area.Min.y), area.Max);
  const ImRect table(area.Min, ImVec2(panel.Min.x - Px(24.0f), area.Max.y));
  const int rows = int(songs_shown_.size());
  songs_index_ = std::clamp(songs_index_, 0, std::max(0, rows - 1));
  ImGuiID first_row = 0, current_row = 0;
  constexpr Type kHead{Font::kBold, 11, 0.06f};
  constexpr Type kCell{Font::kRegular, 14};
  constexpr Type kTitleCell{Font::kSemiBold, 15};

  if (!any) {
    // Nothing yet: what the section is for.
    if (!scanning) {
      constexpr Type kLine{Font::kRegular, 17};
      const float w = std::min(area.GetWidth() - Px(80.0f), Px(560.0f));
      const ImVec2 center((area.Min.x + area.Max.x) * 0.5f, area.Min.y + area.GetHeight() * 0.32f);
      DrawIcon(Icon::kGuitar, ImVec2(center.x - Px(24.0f), center.y - Px(60.0f)), 48.0f, col::kTextDim, 1.5f);
      DrawParagraph(kLine, ImVec2(center.x - w * 0.5f, center.y + Px(8.0f)), w, 1.5f, col::kTextMuted, gt().songs_empty, true, 0.5f);
    }
  } else {
    // The columns: title, artist, year, charter, length, parts, level (a song left out: title, artist, why).
    struct Column {
      const char* name;
      float x, width;
      int sort;
    };
    std::vector<Column> columns;
    const float width = table.GetWidth();
    const float pad = Px(10.0f);
    if (left_list) {
      columns = {{gt().songs_col_title, 0.0f, width * 0.32f, -1}, {gt().songs_col_artist, 0.0f, width * 0.24f, -1},
                 {gt().songs_col_reason, 0.0f, width * 0.44f, -1}};
    } else {
      const float year = Px(52.0f), length = Px(64.0f), parts = Px(74.0f), level = Px(84.0f);
      const float free = std::max(Px(240.0f), width - year - length - parts - level);
      columns = {{gt().songs_col_title, 0.0f, free * 0.42f, 0}, {gt().songs_col_artist, 0.0f, free * 0.33f, 1},
                 {gt().songs_col_year, 0.0f, year, 2},          {gt().songs_col_charter, 0.0f, free * 0.25f, 3},
                 {gt().songs_col_length, 0.0f, length, 4},      {gt().songs_col_parts, 0.0f, parts, -1},
                 {gt().songs_col_level, 0.0f, level, 5}};
    }
    float at = table.Min.x;
    for (Column& c : columns) c.x = at, at += c.width;
    const ImRect head(table.Min, ImVec2(table.Max.x, table.Min.y + Px(28.0f)));
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);  // the mouse's
    for (size_t i = 0; i < columns.size(); ++i) {
      const Column& c = columns[i];
      const ImRect cell(ImVec2(c.x, head.Min.y), ImVec2(c.x + c.width, head.Max.y));
      bool hovered = false;
      if (c.sort >= 0) {
        ImGui::PushID(int(i));
        ItemState item = Item("##songs_column", cell);
        ImGui::PopID();
        hovered = item.hovered;
        if (item.pressed) {
          songs_descending_ = songs_sort_ == c.sort && !songs_descending_;
          songs_sort_ = c.sort;
          songs_dirty_ = true;
        }
      }
      const bool on = c.sort >= 0 && songs_sort_ == c.sort && !left_list;
      const std::string name = Ellipsize(kHead, Title(c.name), c.width - pad - (on ? Px(16.0f) : 0.0f));
      DrawLabel(kHead, ImVec2(c.x + (i ? 0.0f : pad), head.Min.y), on || hovered ? col::kText : col::kLabel, name, head.GetHeight());
      if (on) {
        DrawIcon(songs_descending_ ? Icon::kChevronDown : Icon::kChevronUp,
                 ImVec2(c.x + (i ? 0.0f : pad) + MeasureText(kHead, name).x + Px(3.0f), head.GetCenter().y - Px(6.0f)), 12.0f,
                 col::kAccent, 2.4f);
      }
    }
    ImGui::PopItemFlag();
    FillRect(ImRect(ImVec2(head.Min.x, head.Max.y - Snap(Px(1.0f))), head.Max), col::kOutline);

    // The rows in view, and one past each end (the controller's next).
    const float row_height = Snap(Px(36.0f));
    const ImRect list(ImVec2(table.Min.x, head.Max.y), ImVec2(table.Max.x + Px(16.0f), table.Max.y));
    BeginScroll("##songs_list", list);
    if (songs_scroll_top_) {
      songs_scroll_top_ = false;
      ImGui::SetScrollY(0.0f);
    }
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float scroll = ImGui::GetScrollY();
    const int from = std::max(0, int(scroll / row_height) - 2);
    const int to = std::min(rows, int((scroll + list.GetHeight()) / row_height) + 3);
    auto row_id = [](int i) { return ImGui::GetID(reinterpret_cast<void*>(intptr_t(0x50000 + i))); };
    int move = -1;
    for (int i = from; i < to; ++i) {
      const ImRect row(ImVec2(origin.x, origin.y + row_height * float(i)),
                       ImVec2(origin.x + width, origin.y + row_height * float(i + 1)));
      const ImGuiID id = row_id(i);
      if (i == 0) first_row = id;
      ItemState item = Item(id, row);
      if (item.focused || item.pressed) songs_index_ = i;
      const bool selected = i == songs_index_;
      if (selected) current_row = id;
      if (item.focused) {
        FocusRow(row, 8.0f);
      } else if (selected) {
        FillRect(row, col::kCardRaised, 8.0f);
      } else if (item.hovered) {
        FillRect(row, Fade(col::kFocus, 0.04f), 8.0f);
      }
      if (!selected && !item.focused) {
        FillRect(ImRect(ImVec2(row.Min.x, row.Max.y - 1.0f), row.Max), Fade(col::kFocus, 0.05f));
      }
      // The controller, row by row: ImGui's own move does not see the rows that are not drawn.
      if (g.NavId == id && g.NavMoveSubmitted) {
        if (g.NavMoveDir == ImGuiDir_Down && i + 1 < rows) move = i + 1;
        if (g.NavMoveDir == ImGuiDir_Up && i > 0) move = i - 1;
      }
      const float h = row.GetHeight();
      if (left_list) {
        const CloneHeroLeftOut& o = left_out[size_t(songs_shown_[size_t(i)])];
        DrawLabel(kTitleCell, ImVec2(columns[0].x + pad, row.Min.y), col::kTextSoft,
                  Ellipsize(kTitleCell, o.title, columns[0].width - pad * 2.0f), h);
        DrawLabel(kCell, ImVec2(columns[1].x, row.Min.y), col::kTextMuted, Ellipsize(kCell, o.artist, columns[1].width - pad), h);
        DrawLabel(kCell, ImVec2(columns[2].x, row.Min.y), col::kError, Ellipsize(kCell, reason(o), columns[2].width - pad), h);
        continue;
      }
      const CloneHeroSong& s = songs[size_t(songs_shown_[size_t(i)])];
      DrawLabel(kTitleCell, ImVec2(columns[0].x + pad, row.Min.y), col::kText,
                Ellipsize(kTitleCell, s.title, columns[0].width - pad * 2.0f), h);
      DrawLabel(kCell, ImVec2(columns[1].x, row.Min.y), col::kTextSoft, Ellipsize(kCell, s.artist, columns[1].width - pad), h);
      DrawLabel(kCell, ImVec2(columns[2].x, row.Min.y), col::kTextMuted, s.year, h);
      DrawLabel(kCell, ImVec2(columns[3].x, row.Min.y), col::kTextMuted, Ellipsize(kCell, s.charter, columns[3].width - pad), h);
      DrawLabel(kCell, ImVec2(columns[4].x, row.Min.y), col::kTextMuted, Length(s.duration), h);
      // The parts the chart has: G B D, lit.
      constexpr Type kLetter{Font::kBold, 10};
      const char* letters[3] = {gt().songs_letter_guitar, gt().songs_letter_bass, gt().songs_letter_drums};
      for (int p = 0; p < 3; ++p) {
        const ImVec2 corner(columns[5].x + Px(20.0f) * float(p), row.GetCenter().y - Px(8.0f));
        const ImRect box(corner, ImVec2(corner.x + Px(17.0f), corner.y + Px(16.0f)));
        const bool on = s.parts & (1u << p);
        FillRect(box, on ? Fade(col::kAccent, 0.22f) : col::kChip, 3.0f);
        DrawLabel(kLetter, ImVec2(box.GetCenter().x - MeasureText(kLetter, letters[p]).x * 0.5f, box.Min.y),
                  on ? col::kAccentLight : col::kTextDim, letters[p], box.GetHeight());
      }
      // The level (song.ini's, 0 to 6): six dots.
      for (int d = 0; s.level >= 0 && d < 6; ++d) {
        ImGui::GetWindowDrawList()->AddCircleFilled(
            ImVec2(columns[6].x + Px(5.0f) + Px(12.0f) * float(d), row.GetCenter().y), Px(4.0f),
            d < s.level ? col::kAccent : col::kOutline, 16);
      }
    }
    if (move >= 0) {
      RequestFocus(row_id(move));
      ImGui::NavMoveRequestCancel();
    }
    if (!first_row && rows) first_row = row_id(0);
    if (!current_row && rows) current_row = row_id(songs_index_);
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(width, row_height * float(rows)));
    // The chosen row out of view is brought back to it by the focus: make sure it is drawn then.
    if (g.NavId && PendingFocus() == current_row && (songs_index_ < from || songs_index_ >= to)) {
      ImGui::SetScrollY(std::max(0.0f, row_height * float(songs_index_) - list.GetHeight() * 0.4f));
    }
    EndScroll();
    if (!rows) {
      const std::string none = gt().songs_no_match;
      DrawLabel(kCell, ImVec2(table.GetCenter().x - MeasureText(kCell, none).x * 0.5f, head.Max.y + Px(40.0f)), col::kTextDim, none);
    }

    // --- The song chosen ---
    FillRect(panel, col::kCard, 12.0f);
    constexpr Type kName{Font::kDisplayMedium, 20};
    constexpr Type kFact{Font::kRegular, 14};
    std::filesystem::path folder, package;
    std::string key, title;
    std::vector<std::pair<std::string, ImU32>> facts;
    if (rows) {
      const int at_index = songs_shown_[size_t(songs_index_)];
      if (left_list) {
        const CloneHeroLeftOut& o = left_out[size_t(at_index)];
        folder = o.folder;
        title = o.title;
        key = "out:" + Utf8Of(o.folder);
        if (!o.artist.empty()) facts.push_back({o.artist, col::kTextSoft});
        facts.push_back({reason(o), col::kError});
        facts.push_back({Utf8Of(o.kind == "duplicate" && !o.detail.empty() ? PathOf(o.detail) : o.folder), col::kTextDim});
      } else {
        const CloneHeroSong& s = songs[size_t(at_index)];
        folder = s.folder;
        if (!s.package.empty()) package = s.folder.parent_path();  // the package, or the songs.dta
        title = s.title;
        key = s.id;
        facts.push_back({s.artist, col::kTextSoft});
        if (!s.drum_note.empty()) {
          const char* message = s.drum_note.starts_with("AI ") ? gt().gen_ai_unavailable :
                                s.drum_note == "record unreadable" ? gt().gen_failed_record : gt().gen_failed_audio;
          facts.push_back({message, col::kError});
          facts.push_back({s.drum_note, col::kTextDim});
        }
        std::string album = s.album;
        if (!s.year.empty()) album += album.empty() ? s.year : " (" + s.year + ")";
        if (!album.empty()) facts.push_back({album, col::kTextMuted});
        // A Rock Band song's charter is its game.
        if (!s.charter.empty()) {
          facts.push_back({s.package.empty() ? Text(gt().songs_charter, s.charter.c_str()) : s.charter, col::kTextMuted});
        }
        std::string last = Length(s.duration);
        if (!s.genre.empty()) last += " \xC2\xB7 " + s.genre;
        facts.push_back({last, col::kTextMuted});
      }
    }
    const float inner = panel.GetWidth() - Px(28.0f);
    const float side = std::min(inner, std::max(Px(80.0f), panel.GetHeight() - Px(150.0f)));
    const ImRect art(ImVec2(panel.GetCenter().x - side * 0.5f, panel.Min.y + Px(14.0f)),
                     ImVec2(panel.GetCenter().x + side * 0.5f, panel.Min.y + Px(14.0f) + side));
    if (key != songs_art_shown_ && !songs_art_loading_.valid()) {
      songs_art_wanted_ = key;
      songs_art_loading_ = std::async(std::launch::async, [folder, package]() -> std::optional<Rgba> {
        if (!package.empty()) return LoadRockBandPicture(package, Utf8Of(folder.filename()));
        if (folder.extension() == L".sng") {
          const std::optional<SngFile> sng = ReadSng(folder);
          for (const char* name : {"album.png", "album.jpg", "album.jpeg"}) {
            if (!sng) break;
            const auto it = sng->files.find(name);
            if (it == sng->files.end()) continue;
            try {
              return DecodePicture(ReadSpan(it->second, size_t(32) << 20));
            } catch (const std::exception&) {
            }
          }
          return std::nullopt;
        }
        std::error_code ec;
        for (const wchar_t* name : {L"album.png", L"album.jpg", L"album.jpeg"}) {
          if (std::filesystem::is_regular_file(folder / name, ec)) return LoadSquarePicture(folder / name, 384);
        }
        return std::nullopt;
      });
    }
    if (key == songs_art_shown_ && songs_art_ != ImTextureID_Invalid) {
      DrawRoundedTexture(songs_art_, art, 6.0f);
    } else {
      FillRect(art, col::kChip, 6.0f);
      DrawIcon(Icon::kDisc, ImVec2(art.GetCenter().x - Px(24.0f), art.GetCenter().y - Px(24.0f)), 48.0f, col::kOutline, 1.4f);
    }
    float fy = art.Max.y + Px(10.0f);
    const float fx = panel.Min.x + Px(14.0f);
    ImGui::PushClipRect(panel.Min, ImVec2(panel.Max.x, panel.Max.y - Px(8.0f)), true);
    if (!title.empty()) fy += DrawParagraph(kName, ImVec2(fx, fy), inner, 1.15f, col::kText, title) + Px(4.0f);
    for (const auto& [text, color] : facts) {
      if (!text.empty()) fy += DrawParagraph(kFact, ImVec2(fx, fy), inner, 1.35f, color, text) + Px(2.0f);
    }
    ImGui::PopClipRect();
  }

  // --- The foot ---
  const ImRect foot(ImVec2(rect.Min.x, rect.Max.y - foot_height), rect.Max);
  FillRect(ImRect(foot.Min, ImVec2(foot.Max.x, foot.Min.y + Snap(Px(1.0f)))), col::kHairline);
  {
    const float note_x = foot.Min.x + Px(28.0f);
    const float note_width = foot.Max.x - note_x;
    const float note_y =
        foot.GetCenter().y - DrawParagraph(kSmall, ImVec2(0, 0), note_width, 1.4f, 0, gt().songs_note, false) * 0.5f;
    DrawIcon(Icon::kInfo, ImVec2(foot.Min.x, note_y + (Px(14.0f) * 1.4f - Px(18.0f)) * 0.5f), 18.0f, col::kTextDim, 1.9f);
    DrawParagraph(kSmall, ImVec2(note_x, note_y), note_width, 1.4f, col::kTextMuted, gt().songs_note);
  }

  // The controller: up and down between the card's buttons, the search's line and the rows; left from the first of a
  // line back to the categories.
  auto in = [&](const std::vector<ImGuiID>& ids) { return std::find(ids.begin(), ids.end(), g.NavId) != ids.end(); };
  const bool on_row = current_row && g.NavId == current_row;
  if (g.NavMoveSubmitted && g.ActiveId == 0) {
    ImGuiID to = 0;
    if (g.NavMoveDir == ImGuiDir_Down) {
      if (in(card_ids)) to = tool_ids.size() > 1 ? tool_ids[1] : current_row;
      if (in(tool_ids)) to = current_row;
    } else if (g.NavMoveDir == ImGuiDir_Up) {
      if (on_row && songs_index_ == 0) to = tool_ids.size() > 1 ? tool_ids[1] : 0;
      if (in(tool_ids)) to = card_ids.empty() ? 0 : card_ids.front();
      if (in(card_ids)) to = header_focus_;
    } else if (g.NavMoveDir == ImGuiDir_Left) {
      if (on_row || (!card_ids.empty() && g.NavId == card_ids.front()) || (!tool_ids.empty() && g.NavId == tool_ids.front())) {
        to = category_focus_;
      }
    }
    if (to) {
      RequestFocus(to);
      ImGui::NavMoveRequestCancel();
    }
  }
  page_focus_ = card_ids.empty() ? 0 : card_ids.front();
  settings_row_focus_ = current_row ? current_row : page_focus_;
  // B: from a row to the filters (a row may be far down the list), then to the categories.
  if (on_row && tool_ids.size() > 1) {
    back_focus_ = tool_ids[1];
  } else if (on_row || in(card_ids) || in(tool_ids)) {
    back_focus_ = category_focus_;
  }

  CustomMenuWindow();

  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
  if (!popup && !scanning && ButtonPressed(PadButton::kX)) (chosen ? change : browse) = true;
  if (cancel) {
    if (songs_job_) songs_job_->cancel = true;
    else songs_rescan_ = false;
  } else if (remove) {
    AskConfirm(gt().songs_remove_title, gt().songs_remove_text, gt().songs_remove, [this] {
      ForgetSongGeneration();
      RemoveCloneHero(CloneHeroFolder(exe_dir_));
      own_.clonehero_folders.clear();
      songs_notice_.clear();
      songs_filter_ = 0;
      Changed();
      ReadCloneHero();
      Log("clone hero: the songs taken out of the game");
    });
  } else if (generate) {
    BeginSongAnalysis({}, false);
  } else if (scan) {
    StartCloneHero();
  } else if (browse) {
    BrowseCloneHero();
  } else if (change) {
    // The folders: another one, or one no longer read.
    CustomMenu m;
    m.open = true;
    m.anchor = change_rect;
    m.labels.push_back(gt().songs_folder_add);
    m.icons.push_back(Icon::kPlus);
    for (const std::string& folder : folders) {
      m.labels.push_back(Text(gt().songs_folder_remove, folder.c_str()));
      m.icons.push_back(Icon::kClose);
    }
    m.pick = [this](int i) {
      if (i == 0) {
        BrowseCloneHero();
        return;
      }
      std::vector<std::string>& all = own_.clonehero_folders;
      if (size_t(i) > all.size()) return;
      Log("clone hero: %s no longer read", all[size_t(i) - 1].c_str());
      ForgetSongGeneration(PathOf(all[size_t(i) - 1]));
      all.erase(all.begin() + (i - 1));
      Changed();
      if (all.empty()) {
        RemoveCloneHero(CloneHeroFolder(exe_dir_));
        songs_notice_.clear();
        ReadCloneHero();
      } else {
        StartCloneHero();
      }
    };
    custom_menu_ = std::move(m);
  }

  // Y: what the section does.
  if (!popup && ButtonPressed(PadButton::kY)) {
    OpenInfo(t_.more_info, t_.group_custom_songs, gt().songs_help,
             {gt().songs_help_folder, gt().songs_help_game, gt().songs_help_scores, gt().songs_help_soon});
  }
}

}  // namespace launcher
