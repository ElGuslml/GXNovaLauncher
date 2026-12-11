// Clone Hero's songs for Warriors of Rock (the Custom tab's Songs; GHWoRRecomp's local_docs/132): the player's folders
// of songs are read where they are. The audio is never copied nor converted: the game decodes it as it plays. Each
// song's chart (a few KB) is converted to the game's own format, once, into
//   <user data>\clonehero\library.txt        the songs, read by the game at its start and by the Songs page
//   <user data>\clonehero\left_out.txt       the songs it cannot use and why
//   <user data>\clonehero\charts\<id>_song.pak.xen
// Rock Band's songs are read the same way, in the player's own packages or out of them (rockband_import.h).
// <user data>\clonehero\scores.txt is the game's (the songs' scores) and is never touched here.
//
// Read again (Scan again), only what changed is converted: each song keeps the stamp of its files. A song keeps its id,
// and so its scores, while it stays in its folder or its notes file is the same in another.
//
// A song's notes are its notes.chart's or its notes.mid's. The rules (natural and forced HOPOs, taps, open notes, the
// sustains dropped) are Clone Hero's, learned from scan-chart (MIT); the converter
// follows GHWoRRecomp's local_docs/evidence/132_clonehero/ch_chart.py step by step and gives the same files.

#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace launcher {

// The parts a chart has, for the page's letters (the game does not play the vocals yet).
enum CloneHeroPart : uint32_t { kChartGuitar = 1, kChartBass = 2, kChartDrums = 4, kChartVocals = 8 };

struct CloneHeroSong {
  std::string id;
  std::string title, artist, album, charter, genre;
  std::string year;      // four digits, or empty
  int duration = 0;      // seconds
  int level = -1;        // song.ini's diff_guitar (0 to 6), -1 when it has none
  uint32_t parts = 0;    // CloneHeroPart
  std::filesystem::path folder;
  std::filesystem::path package;  // a Rock Band song's: the file its audio is in (its folder: the package or the
                                  // songs.dta, and the song's name in it); empty for the others
  std::string search;    // its title, artist, album and charter in lower case, without accents
};

// Why a song is left out: "sng" (a .sng file that could not be read), "chart" (its chart could not be read or has no
// notes), "part" (no guitar, bass or drums), "audio" (no audio file), "format" (its audio is of another kind or could not be read), "encrypted" (a
// Rock Band song's audio), "duplicate" (the same chart as another folder's). `detail`: the format, the other folder, or the error (English).
struct CloneHeroLeftOut {
  std::string kind, detail;
  std::string title, artist;
  std::filesystem::path folder;
};

struct CloneHeroLibrary {
  std::vector<CloneHeroSong> songs;       // by title
  std::vector<CloneHeroLeftOut> left_out;
};

// The library's folder, <user data>\clonehero.
std::filesystem::path CloneHeroFolder(const std::filesystem::path& exe_dir);
// What the last scan left (empty before the first).
CloneHeroLibrary ReadCloneHeroLibrary(const std::filesystem::path& folder);

struct CloneHeroResult {
  bool ok = false;
  std::string error;       // "cancelled", or what failed
  int songs = 0;           // in the library
  int converted = 0;       // of them, new or changed
  int left_out = 0;
  std::vector<std::string> missing;  // folders that are not there now: their songs stay as they were
};

// Reads `roots` (folders at any depth) and writes the library. `progress` is told the songs done and their total (a
// total of 0 while the folders are being searched). Cancelled or failed, the library stays as it was.
CloneHeroResult ScanCloneHero(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& folder,
                              const std::function<void(int done, int total)>& progress = {},
                              const std::atomic<bool>* cancel = nullptr);
// Takes the songs out of the game: the library and the converted charts (the player's folders and scores stay).
void RemoveCloneHero(const std::filesystem::path& folder);

// `text` (UTF-8) in lower case without accents, for the search.
std::string SearchText(std::string_view text);

}  // namespace launcher
