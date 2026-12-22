// The Setlist Manager (game::kSetlistManager; DLC > Setlist Manager, page_setlists_board.cpp), by Jazzverso: the player's
// downloaded songs for this game told apart in its song list by the game they come from.
//
// The community's packages bring the songs of other games (Guitar Hero II's, Guitar Hero On Tour's, their own) as
// downloads of this one, so the song list has them all together under its downloaded songs. Here the player says which
// game a folder's or a package's songs are from, and each game becomes a source of the song list, with its own heading:
// sorted and told apart as the disc's own sources are.
//
// Two files keep it, beside the DLC folder (<title ID>\custom-sources), each line's fields between tabs. They are of the
// songs and not of the packages: a package switched off or moved keeps what the player chose for its songs.
//   custom_sources.txt        <crc> <its list's name> <its props' name> <icon's key, or 0> <name>    (hex)
//   custom_source_songs.txt   <the source's crc> <the song's key>                                    (hex)
// The content index of every package (dlc_index.h) gives each source its list and props, and the game adds the sources
// to its song list at the start (GHWoRRecomp's src/song_sources.cpp). A change is in the game the next time it is played.

#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "dlc.h"

namespace launcher {

// The list whose songs can be moved: the downloaded songs of this game (Warriors of Rock's). Those of the other games on
// its disc have a source of their own already.
inline constexpr char kSetlistsFrom[] = "gh6_dlc_songlist";
inline constexpr char kSetlistsFromProps[] = "gh6_dlc_songlist_props";

// The sources offered: the series' games. `crc` is the source's name in the game (a title ID, or one made up for a game
// that has none on the Xbox 360), kept in the player's files; `icon` a picture the game's disc has, null: the downloaded
// songs'.
struct SetlistPreset {
  uint32_t crc;
  const char* name;
  const char* icon;
};
std::span<const SetlistPreset> SetlistPresets();

struct Setlists {
  struct Source {
    std::string name;  // UTF-8
    uint32_t icon = 0;
  };
  std::map<uint32_t, Source> sources;   // by crc
  std::map<uint32_t, uint32_t> songs;   // a song's key: its source's crc
  // The sources with songs, the presets first in their order.
  std::vector<uint32_t> Used() const;
  // The songs of `keys` under a source, out of the one they were in; a source left without songs goes.
  void Assign(std::span<const uint32_t> keys, const SetlistPreset& preset);
  // The songs with the downloaded ones again: those of `keys`, or a source and all of its own.
  void PutBack(std::span<const uint32_t> keys);
  void Remove(uint32_t crc);

 private:
  void DropEmpty();
};
// The names of a source's list and props in the game's scripts.
std::string SetlistListName(uint32_t crc);
std::string SetlistPropsName(uint32_t crc);

std::filesystem::path SetlistsFolder(const std::filesystem::path& exe_dir);
// The files the choices are kept in (dlc_index.h makes the index again when they change).
std::filesystem::path SetlistSourcesFile(const std::filesystem::path& exe_dir);
std::filesystem::path SetlistSongsFile(const std::filesystem::path& exe_dir);
Setlists LoadSetlists(const std::filesystem::path& exe_dir);
// False, with why in `error`, when they could not be written: the files of before stay.
bool SaveSetlists(const std::filesystem::path& exe_dir, const Setlists& lists, std::string* error);

// The songs that can be moved, by the package that brings them.
struct SetlistPackage {
  std::string path;  // in the player's DLC folder (LibraryDlc::relative); an extracted one's folder
  std::string name;  // UTF-8
  bool installed = false;  // extracted, not of the player's DLC folder
  std::vector<uint32_t> songs;
};
struct SetlistSurvey {
  std::vector<SetlistPackage> packages;  // those with songs to move
  int read = 0;                          // the packages and folders looked at
  int songs = 0;                         // the songs, each once
  double seconds = 0.0;
};
// What the game reads (GameContentSources) and `library`, the player's DLC folder as it was last read. A package has a
// song when it has its music, a<name>_1.fsb, as the game itself looks for it (MusicStoreSongDownloadedAndPatched); the
// name is in the song's props, in some package's content index. A few KB of each package: run it off the UI thread.
SetlistSurvey SurveySetlists(const std::filesystem::path& exe_dir, const DlcLibrary& library);

}  // namespace launcher
