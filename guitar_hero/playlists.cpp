// See playlists.h.

#include "playlists.h"

#include "platform.h"

#include <algorithm>

#include "clonehero_import.h"

namespace launcher {

namespace fs = std::filesystem;

namespace {

std::wstring Wide(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())).wstring(); }

std::string Utf8(const fs::path& path) {
  const std::u8string s = path.u8string();
  return std::string(s.begin(), s.end());
}

std::string Lower(const std::string& utf8) {
  std::wstring w = Wide(utf8);
  CharLowerBuffW(w.data(), DWORD(w.size()));
  return Utf8(fs::path(w));
}

// song.ini's text as a name: one line, '|' being the separator of the library's list=.
std::string Clean(std::string text) {
  for (char& c : text) {
    if (c == '|') c = '/';
    if (c == '\t' || c == '\r' || c == '\n') c = ' ';
  }
  const size_t from = text.find_first_not_of(' '), to = text.find_last_not_of(' ');
  return from == std::string::npos ? std::string() : text.substr(from, to - from + 1);
}

}  // namespace

std::string PlaylistKey(std::span<const std::string> names) {
  if (names.empty()) return kNoPlaylist;
  std::string key;
  for (const std::string& name : names) key += (key.empty() ? "" : "|") + Lower(name);
  return key;
}

std::vector<PlaylistPlace> PlacePlaylists(const std::vector<PlaylistSong>& songs, const std::vector<fs::path>& roots) {
  const std::vector<std::string> root_names = CloneHeroRootNames(roots);
  std::vector<PlaylistPlace> places(songs.size());
  std::vector<bool> holds_playlists(roots.size(), false);
  for (size_t i = 0; i < songs.size(); ++i) {
    const PlaylistSong& song = songs[i];
    PlaylistPlace& place = places[i];
    const CloneHeroPlace on_disk = PlaceCloneHeroSong(song.folder, song.rock_band, roots);
    place.root = on_disk.root;
    if (on_disk.root >= 0) {
      fs::path dir = roots[size_t(on_disk.root)];
      for (const std::string& f : on_disk.folders) {
        dir /= fs::path(std::u8string(f.begin(), f.end()));
        place.names.push_back(f);
        place.folders.push_back(dir);
      }
      if (!on_disk.folders.empty()) holds_playlists[size_t(on_disk.root)] = true;
    }
    const std::string playlist = Clean(song.playlist), sub = Clean(song.sub_playlist);
    if (!playlist.empty()) {
      // The folder's own name written in song.ini: the folders inside it still count.
      const bool folder = !place.names.empty() && Lower(place.names[0]) == Lower(playlist);
      if (!folder || !sub.empty()) {
        place.names = {playlist};
        place.folders = {folder ? place.folders[0] : fs::path()};
      }
    } else if (!sub.empty() && !place.names.empty()) {
      place.names.resize(1);
      place.folders.resize(1);
    }
    if (!sub.empty() && !place.names.empty()) {
      place.names.push_back(sub);
      place.folders.emplace_back();
    }
  }
  for (PlaylistPlace& place : places) {
    if (place.names.empty() && place.root >= 0 && !holds_playlists[size_t(place.root)]) {
      place.names.push_back(root_names[size_t(place.root)]);
      place.folders.push_back(roots[size_t(place.root)]);
    }
  }
  // One name a playlist, whatever the order of the songs: the first by its letters.
  std::map<std::string, std::string> one;
  for (const PlaylistPlace& place : places) {
    for (size_t n = 1; n <= place.names.size(); ++n) {
      const std::string& name = place.names[n - 1];
      const auto [it, fresh] = one.emplace(PlaylistKey(std::span(place.names).first(n)), name);
      if (!fresh && name < it->second) it->second = name;
    }
  }
  for (PlaylistPlace& place : places) {
    for (size_t n = place.names.size(); n > 0; --n) {
      place.names[n - 1] = one[PlaylistKey(std::span(place.names).first(n))];
    }
  }
  return places;
}

void AdoptFolderNames(PlaylistNames& names, const std::vector<PlaylistPlace>& places) {
  if (names.by_folder.empty()) return;
  for (const PlaylistPlace& place : places) {
    for (size_t n = 1; n <= place.names.size(); ++n) {
      if (place.folders[n - 1].empty()) continue;
      const auto old = names.by_folder.find(CloneHeroFolderKey(place.folders[n - 1]));
      if (old != names.by_folder.end()) names.given.emplace(PlaylistKey(std::span(place.names).first(n)), old->second);
    }
  }
}

std::vector<std::string> ShownPlaylist(const PlaylistPlace& place, const PlaylistNames& names) {
  if (place.names.empty()) {
    const auto it = names.given.find(kNoPlaylist);
    return it != names.given.end() ? std::vector<std::string>{it->second} : std::vector<std::string>{};
  }
  std::vector<std::string> shown = place.names;
  for (size_t n = 1; n <= shown.size(); ++n) {
    if (const auto it = names.given.find(PlaylistKey(std::span(place.names).first(n))); it != names.given.end()) {
      shown[n - 1] = it->second;
    }
  }
  return shown;
}

}  // namespace launcher
