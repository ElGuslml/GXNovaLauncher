// Custom > Songs' state (GHWoRRecomp's local_docs/132 and 159): the player's folders of Clone Hero songs, read and
// converted by clonehero_import.h on a thread, the library as playlists, the search, the filter and the order. The page
// is page_custom_songs_board.cpp's, the drummers' page_song_generation.cpp's. A Rock Band package in those folders gives
// its songs too (rockband_import.h).

#include "platform.h"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <map>
#include <set>
#include <span>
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

void GuitarHero::StartCloneHero() { StartCloneHero(nullptr); }

void GuitarHero::StartCloneHero(std::shared_ptr<const CloneHeroChoice> choice, std::filesystem::path chosen_only) {
  if (own_.clonehero_folders.empty() && songs_add_root_.empty()) return;
  if (songs_changes_job_) songs_changes_job_->cancel = true;
  songs_changes_.reset();
  if (generation_job_) {
    generation_job_->cancel = true;
    songs_rescan_ = true;
    songs_rescan_choice_ = std::move(choice);
    songs_rescan_only_ = std::move(chosen_only);
    return;
  }
  if (songs_job_) {
    if (!choice) {  // a folder added meanwhile: read again after this one
      songs_rescan_ = true;
      songs_rescan_choice_.reset();
      songs_rescan_only_.clear();
    }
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
  const std::filesystem::path out = CloneHeroFolder(exe_dir_);
  // A folder added: it alone is read, the others' songs stay as they are.
  std::filesystem::path only = std::move(chosen_only);
  if (!only.empty()) names = Utf8Of(only) + " (alone)";
  if (!songs_add_root_.empty()) {
    roots.push_back(songs_add_root_);
    if (CloneHeroHasPlaylists(out)) only = songs_add_root_, names = Utf8Of(songs_add_root_) + " (added)";
  }
  CloneHeroJob* raw = job.get();
  job->choice = std::move(choice);
  ReserveCloneHeroIds(GameFilesFolder(exe_dir_));
  job->result = std::async(std::launch::async, [raw, roots, out, only] {
    CloneHeroScan how;
    how.only = only;
    how.choice = raw->choice.get();
    how.cancel = &raw->cancel;
    // No drummer is heard for songs without a drum chart until the dialog that asks for it.
    how.progress = [raw](const CloneHeroProgress& p) {
      raw->phase = p.phase;
      raw->done = p.done;
      raw->total = p.total;
      raw->seconds_left = p.seconds_left;
    };
    return ScanCloneHero(roots, out, how);
  });
  if (job->choice) {
    Log("clone hero: converting %d songs chosen (%d again) in %s", int(job->choice->folders.size()),
        int(job->choice->again.size()), names.c_str());
  } else {
    Log("clone hero: reading %s", names.c_str());
  }
  songs_job_ = std::move(job);
  songs_notice_.clear();
}

void GuitarHero::PollCloneHero() {
  if (!game::kCharacterImport || !game::kHasModPacks) return;
  if (!songs_upgrade_seen_) {
    songs_upgrade_seen_ = true;
    if (!own_.clonehero_folders.empty() && !CloneHeroHasPlaylists(CloneHeroFolder(exe_dir_))) {
      Log("clone hero: a library of before the playlists: its folders read again");
      StartCloneHero();
    }
  }
  if (songs_changes_job_ && songs_changes_job_->result.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    const CloneHeroChanges changes = songs_changes_job_->result.get();
    if (!songs_changes_job_->cancel) {
      songs_changes_ = changes;
      if (changes.added || changes.gone) Log("clone hero: %d songs to add, %d gone", changes.added, changes.gone);
    }
    songs_changes_job_.reset();
  }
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
      AddSongFolder(PathOf(*chosen));
    } else {
      const std::string name = CloneHeroRootNames(roots)[size_t(overlap.index)];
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
      Log("clone hero: %d songs, %d of them new or changed, %d left out, %d with changes left as they were%s, in %.1f s",
          r.songs, r.converted, r.left_out, r.pending, r.cancelled ? " (cancelled)" : "", seconds);
      songs_notice_ = !r.missing.empty() ? Text(gt().songs_missing, r.missing.front().c_str())
                      : r.cancelled      ? CountText(gt().rs_cancelled_kept, r.converted)
                      : r.songs == 1     ? Text(gt().songs_done_one[r.converted ? 1 : 0], "1")
                                         : Text(gt().songs_done, Grouped(r.songs).c_str(), Grouped(r.converted).c_str());
      if (r.missing.empty() && !r.cancelled && r.pending) songs_notice_ += " " + CountText(gt().rs_pending, r.pending);
      songs_notice_error_ = !r.missing.empty();
      if (!songs_add_root_.empty()) {
        own_.clonehero_folders.push_back(Utf8Of(songs_add_root_));
        Changed();
      }
      ReadCloneHero();
      if (songs_after_scan_)
        QueueSongGeneration(*songs_after_scan_, songs_after_scan_choice_, false);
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
      StartCloneHero(std::move(songs_rescan_choice_), std::move(songs_rescan_only_));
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

// The order of the playlists: as Explorer's, numbers by their value ("Tier 2" before "Tier 10").
bool NameBefore(const std::string& a, const std::string& b) {
#ifndef _WIN32
  const int finder = platform::CompareNames(a, b);
  return finder == 0 ? a < b : finder < 0;
#else
  const std::wstring x = PathOf(a).wstring(), y = PathOf(b).wstring();
  const int order = CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS, x.c_str(),
                                    int(x.size()), y.c_str(), int(y.size()), nullptr, nullptr, 0);
  return order == CSTR_EQUAL ? a < b : order == CSTR_LESS_THAN;
#endif
}

struct ListNode {
  std::string own, name;
  std::set<std::filesystem::path> folders;
  std::vector<int> songs;  // directly in it
  std::map<std::string, ListNode> inside;  // by key
};

}  // namespace

void GuitarHero::BuildCloneHeroLists() {
  songs_lists_stale_ = false;
  songs_dirty_ = true;
  std::vector<std::filesystem::path> roots;
  for (const std::string& f : own_.clonehero_folders) roots.push_back(PathOf(f));
  const std::vector<CloneHeroSong>& songs = songs_library_.songs;
  std::vector<PlaylistSong> placed;
  placed.reserve(songs.size());
  for (const CloneHeroSong& s : songs) placed.push_back({s.folder, !s.package.empty(), s.playlist, s.sub_playlist});
  const std::vector<PlaylistPlace> places = PlacePlaylists(placed, roots);
  PlaylistNames names = ReadPlaylistNames(CloneHeroFolder(exe_dir_));
  AdoptFolderNames(names, places);

  ListNode all;
  std::vector<int> none;
  songs_places_.assign(songs.size(), {});
  for (size_t i = 0; i < songs.size(); ++i) {
    const PlaylistPlace& place = places[i];
    songs_places_[i] = ShownPlaylist(place, names);
    if (place.names.empty()) {
      none.push_back(int(i));
      continue;
    }
    ListNode* node = &all;
    for (size_t n = 1; n <= place.names.size(); ++n) {
      node = &node->inside[PlaylistKey(std::span(place.names).first(n))];
      node->own = place.names[n - 1];
      node->name = songs_places_[i][n - 1];
      if (!place.folders[n - 1].empty()) node->folders.insert(place.folders[n - 1]);
    }
    node->songs.push_back(int(i));
  }

  // A playlist's own songs in the charter's order, those without a number after them by title (the library's order).
  auto order = [&](std::vector<int>& list) {
    std::stable_sort(list.begin(), list.end(), [&](int a, int b) {
      const int x = songs[size_t(a)].track, y = songs[size_t(b)].track;
      return (x > 0 ? x : INT_MAX) < (y > 0 ? y : INT_MAX);
    });
  };
  songs_lists_.clear();
  auto add = [&](auto&& self, ListNode& node, int depth) -> std::vector<int> {
    std::vector<std::pair<const std::string*, ListNode*>> inside;
    for (auto& [key, child] : node.inside) inside.push_back({&key, &child});
    std::stable_sort(inside.begin(), inside.end(),
                     [](const auto& a, const auto& b) { return NameBefore(a.second->name, b.second->name); });
    std::vector<int> held;
    for (const auto& [key, child] : inside) {
      SongList list;
      list.key = *key;
      list.name = child->name;
      list.own = child->own;
      list.renamed = names.given.count(*key) > 0;
      list.depth = depth;
      list.parent = !child->inside.empty();
      list.folders.assign(child->folders.begin(), child->folders.end());
      const size_t at = songs_lists_.size();
      songs_lists_.push_back(std::move(list));
      std::vector<int> its = self(self, *child, depth + 1);
      order(child->songs);
      its.insert(its.end(), child->songs.begin(), child->songs.end());
      held.insert(held.end(), its.begin(), its.end());
      songs_lists_[at].songs = std::move(its);
    }
    return held;
  };
  std::vector<int> every = add(add, all, 0);
  if (!none.empty()) {
    order(none);
    every.insert(every.end(), none.begin(), none.end());
    SongList list;
    list.key = kNoPlaylist;
    list.own = gt().songs_no_playlist;
    const auto given = names.given.find(kNoPlaylist);
    list.renamed = given != names.given.end();
    list.name = list.renamed ? given->second : list.own;
    list.songs = std::move(none);
    songs_lists_.push_back(std::move(list));
  }
  songs_order_.assign(songs.size(), 0);
  for (size_t i = 0; i < every.size(); ++i) songs_order_[size_t(every[i])] = int(i);
  if (!songs_list_.empty() &&
      std::none_of(songs_lists_.begin(), songs_lists_.end(), [&](const SongList& l) { return l.key == songs_list_; })) {
    ShowSongs(SongsView::kSongs);
  }
}

void GuitarHero::ShowSongs(SongsView view, std::string list) {
  songs_view_ = view;
  songs_list_ = std::move(list);
  if (!songs_sort_picked_) {
    songs_sort_ = songs_list_.empty() ? kSortTitle : kSortPlaylist;
    songs_descending_ = false;
  }
  songs_dirty_ = true;
  songs_index_ = 0;
  songs_scroll_top_ = true;
}

std::string GuitarHero::RenameSongList(const std::string& key, const std::string& name) {
  const auto list = std::find_if(songs_lists_.begin(), songs_lists_.end(), [&](const SongList& l) { return l.key == key; });
  if (list == songs_lists_.end()) return {};
  if (name.find('|') != std::string::npos) return gt().songs_list_error_bar;
  // Not the name of a playlist beside it: inside the same one (the first ones: each other).
  auto holder = [](const SongList& l) { return l.depth ? l.key.substr(0, l.key.rfind('|')) : std::string(); };
  const std::string wanted = SearchText(name.empty() ? list->own : name);
  for (const SongList& other : songs_lists_) {
    if (other.key == key || other.depth != list->depth || holder(other) != holder(*list)) continue;
    if (SearchText(other.name) == wanted) return gt().custom_list_error_taken;
  }
  std::vector<std::filesystem::path> roots;
  for (const std::string& f : own_.clonehero_folders) roots.push_back(PathOf(f));
  // Its own name typed again is no name of the player's.
  const std::string given = name == list->own ? std::string() : name;
  FinishSongGeneration();
  if (!RenamePlaylist(CloneHeroFolder(exe_dir_), key, given, roots)) return gt().songs_list_error_write;
  Log("clone hero: the playlist %s %s%s", key.c_str(), given.empty() ? "has its own name again" : "is now ", given.c_str());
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
  if (songs_list_.empty() && songs_view_ != SongsView::kSongs) {
    for (size_t i = 0; i < songs_library_.left_out.size(); ++i) {
      const CloneHeroLeftOut& o = songs_library_.left_out[i];
      if ((o.kind == "duplicate") != (songs_view_ == SongsView::kDuplicates)) continue;
      if (matches(SearchText(o.title + "\n" + o.artist))) songs_shown_.push_back(int(i));
    }
    return;
  }
  const std::vector<CloneHeroSong>& songs = songs_library_.songs;
  auto take = [&](int i) {
    const CloneHeroSong& s = songs[size_t(i)];
    if ((songs_part_ && !(s.parts & songs_part_)) || !matches(s.search)) return;
    songs_shown_.push_back(i);
  };
  // A search finds a song in any playlist.
  const auto list = std::find_if(songs_lists_.begin(), songs_lists_.end(),
                                 [&](const SongList& l) { return words.empty() && l.key == songs_list_; });
  if (list != songs_lists_.end()) {
    for (const int i : list->songs) take(i);
  } else {
    for (size_t i = 0; i < songs.size(); ++i) take(int(i));
  }
  auto by = [&](auto&& key) {
    std::vector<decltype(key(songs[0]))> keys;
    keys.reserve(songs.size());
    for (const CloneHeroSong& s : songs) keys.push_back(key(s));
    std::stable_sort(songs_shown_.begin(), songs_shown_.end(),
                     [&](int a, int b) { return keys[size_t(a)] < keys[size_t(b)]; });
  };
  if (!songs.empty()) {
    std::sort(songs_shown_.begin(), songs_shown_.end());  // by title, the library's order: what each column's equals keep
    switch (songs_sort_) {
      case kSortArtist: by([](const CloneHeroSong& s) { return SearchText(s.artist); }); break;
      case kSortYear: by([](const CloneHeroSong& s) { return s.year; }); break;
      case kSortCharter: by([](const CloneHeroSong& s) { return SearchText(s.charter); }); break;
      case kSortLength: by([](const CloneHeroSong& s) { return s.duration; }); break;
      case kSortLevel: by([](const CloneHeroSong& s) { return s.level; }); break;
      case kSortAlbum: by([](const CloneHeroSong& s) { return SearchText(s.album); }); break;
      case kSortPlaylist:
        std::sort(songs_shown_.begin(), songs_shown_.end(),
                  [&](int a, int b) { return songs_order_[size_t(a)] < songs_order_[size_t(b)]; });
        break;
      default: break;
    }
  }
  if (songs_descending_) std::reverse(songs_shown_.begin(), songs_shown_.end());
}

void GuitarHero::LookForSongChanges() {
  if (songs_changes_job_ || songs_job_ || songs_rescan_ || own_.clonehero_folders.empty()) return;
  const auto now = std::chrono::steady_clock::now();
  if (songs_changes_at_ != std::chrono::steady_clock::time_point{} && now - songs_changes_at_ < std::chrono::minutes(1)) return;
  songs_changes_at_ = now;
  std::vector<std::filesystem::path> roots;
  for (const std::string& f : own_.clonehero_folders) roots.push_back(PathOf(f));
  songs_changes_job_ = std::make_unique<ChangesJob>();
  songs_changes_job_->result = std::async(std::launch::async, [job = songs_changes_job_.get(), roots, folder = CloneHeroFolder(exe_dir_)] {
    return CountCloneHeroChanges(roots, folder, job->cancel);
  });
}

}  // namespace launcher
