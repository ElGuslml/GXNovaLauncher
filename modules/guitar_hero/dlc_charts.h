// Guitar Hero World Tour's downloaded songs without the official "Guitar Hero World Tour DLC Patch" (game::kDlcCharts).
//
// Warriors of Rock lists World Tour's 158 downloaded songs, and plays one when its content has two files:
// a<song>_1.fsb (its music, in the song's own package) and b<song>_song.pak (its chart in the newer format). The second
// is in no song's package: Activision gave 152 of them in a free package of charts, the "Guitar Hero World Tour DLC
// Patch", and the community's "Guitar Hero Hendrix DLC Patch" (the Hendrix Pack for WoR) has the other six. Without it
// the songs are in the list, grey, and the game asks for an update.
//
// A song's own package has its chart in World Tour's format (a<song>_s.pak, or a<song>_song.pak in Death Magnetic's).
// What the player accepts to convert goes into one content folder of ours in the DLC folder, the charts alone (the music
// is read where it is):
//   gxnova-dlc-charts\b<song>_song.pak.xen     as the official package's: song_official_ghwt_dlc.bin has what that one
//                                              has otherwise, so a song's notes are the same with either
//   gxnova-dlc-charts\cmanifest_<key>.pak.xen  the folder's manifest, its songs
//   gxnova-dlc-charts\charts.txt               each song and the version of the converter it was made with
// An official chart that the game reads wins: ours of the same song is deleted as soon as one is there and on.

#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "dlc.h"

namespace launcher {

inline constexpr char kDlcChartsFolder[] = "gxnova-dlc-charts";
// Raised when the songs come out otherwise: those made by an older one count as missing, and are made again.
inline constexpr int kDlcChartsVersion = 1;

// The packages with the charts, by the names their headers give them.
inline constexpr char kDlcChartsPackage[] = "Guitar Hero World Tour DLC Patch";
inline constexpr char kDlcChartsHendrixPackage[] = "Guitar Hero Hendrix DLC Patch";

struct DlcChartSong {
  std::string name;              // "dlc14"
  std::filesystem::path source;  // the package file or the folder that has its music and its World Tour chart
  std::string package;           // its name
  bool hendrix = false;          // its chart is in the Hendrix pack, not in Activision's
};
// Content with charts the songs lack that the player has turned off.
struct DlcChartsOff {
  std::string name;      // as the DLC page shows it
  std::string relative;  // a package of the player's DLC folder, by LibraryDlc::relative; else empty
  std::string folder;    // an extracted one, by InstalledDlc::folder; else empty
  int songs = 0;         // how many of the missing it has
};
struct DlcChartsSurvey {
  std::vector<DlcChartSong> missing;   // in the game without a chart: none official, none of ours (or an old one)
  std::vector<std::string> made;       // ours, in use
  std::vector<DlcChartsOff> off;
  std::vector<std::string> dropped;    // ours, deleted now: the official chart is there
  double seconds = 0.0;
  int Hendrix() const;                 // of the missing
};
// What the game reads (GameContentSources) and `library`, the player's DLC folder as it was last read. A few KB of each
// package: run it off the UI thread.
DlcChartsSurvey SurveyDlcCharts(const std::filesystem::path& exe_dir, const DlcLibrary& library);

struct DlcChartsResult {
  std::vector<std::string> made;
  std::vector<std::string> failed;  // "dlc14: why" (English, for the log)
  uint64_t bytes = 0;
  double seconds = 0.0;
  bool cancelled = false;  // those made until then are kept
  std::string error;       // nothing could be made
};
// Converts `songs` (a survey's missing). `game_data`: the game's files. Several threads; `progress` is told the songs
// done, from any of them.
DlcChartsResult MakeDlcCharts(const std::filesystem::path& exe_dir, const std::filesystem::path& game_data,
                              const std::vector<DlcChartSong>& songs, const std::function<void(int done)>& progress = {},
                              const std::atomic<bool>* cancel = nullptr);
// The charts of ours deleted. False when a file could not be (the game running).
bool RemoveDlcCharts(const std::filesystem::path& exe_dir);

}  // namespace launcher
