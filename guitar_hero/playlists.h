// The playlists of the player's own songs (GHWoRRecomp's local_docs/159): which one each song is in, by Clone Hero's
// rule, the same for the launcher's page and for the game (library.txt's list=).
//
// A song's playlist is the first folder below the chosen one that holds it ("Anti Hero 2"); the folders between that
// one and the song are playlists inside it ("[AH2] 01. Classic..."), as Clone Hero's "full playlist" option and YARG's
// name them. song.ini's playlist= and sub_playlist= win over the folders. Two chosen folders with a playlist of one
// name have one playlist together. A chosen folder whose songs are all directly in it is a playlist itself; songs
// directly in one that also has playlists are in none.
//
// Playlists the player makes, with songs from anywhere, are to come: the page's lists hold their songs themselves
// (GuitarHero::SongList::songs), so that a song can be in more than one.

#pragma once

#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace launcher {

// What places a song.
struct PlaylistSong {
  std::filesystem::path folder;  // CloneHeroSong::folder
  bool rock_band = false;        // its folder is its package (or songs.dta) and its name in it
  std::string playlist, sub_playlist;  // song.ini's
};

struct PlaylistPlace {
  std::vector<std::string> names;  // the playlist and those inside it down to the song's; empty: in none
  std::vector<std::filesystem::path> folders;  // each one's folder on the disk, empty for one song.ini names
  int root = -1;                   // the chosen folder that holds the song, -1 when none does
};

// The names the player gave (list_names.txt): by PlaylistKey, and by folder those given before 2026-12-15, when the
// lists were the folders.
struct PlaylistNames {
  std::map<std::string, std::string> given;
  std::map<std::wstring, std::string> by_folder;
};

// The key of the songs in no playlist.
inline constexpr const char* kNoPlaylist = "|";

// The key of a playlist, from its names and those above it: whatever their case, '|' between them.
std::string PlaylistKey(std::span<const std::string> names);

// Where each of `songs` is. Names that differ in their case only are one playlist, and have one name in the result.
std::vector<PlaylistPlace> PlacePlaylists(const std::vector<PlaylistSong>& songs,
                                          const std::vector<std::filesystem::path>& roots);

// The names given to folders, for the playlists those folders are in now.
void AdoptFolderNames(PlaylistNames& names, const std::vector<PlaylistPlace>& places);

// The names to show for `place`: the player's, else its own. Empty for a song in no playlist the player gave no name to.
std::vector<std::string> ShownPlaylist(const PlaylistPlace& place, const PlaylistNames& names);

}  // namespace launcher
