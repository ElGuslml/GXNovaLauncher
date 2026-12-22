// The content index of every package (game::kDlcIndex).
//
// A game of Guitar Hero 5's engine resolves each downloaded package by its manifest, then loads one content index: the
// cdl<N>.pak and cdl<N>_text.pak of the resolved package whose N is the highest (Downloads_EnumContent,
// get_latest_content_index_file). Only that index's song lists count. Activision's packs carry each a list of every
// pack before them, but the community's carry their own songs (or a database of many: "GH:WoR Customs Database",
// cdl2000000000), so a package's songs were missing whenever another package's number was higher, even with a
// database, which lists only the packages its makers knew of.
//
// Before each Play the launcher merges the indexes of everything the game reads (GameContentSources) into one of its
// own, numbered above all of them, in the DLC folder:
//   gxnova-dlc-index\cdl2147483647.pak.xen        the empty QB file every gh6_dlc package carries
//   gxnova-dlc-index\cdl2147483647_text.pak.xen   the merged items and their texts
//   gxnova-dlc-index\cmanifest_<key>.pak.xen      the folder's manifest (its key: the folder's name), no songs
//   gxnova-dlc-index\sources.txt                  what it was made of (made again when that changes)
//   gxnova-dlc-index\songlist_sources.txt         the disc's sources' headings and icons the packages change (if any)
// The rules (as merge_index.py, the prototype):
// - a song list (a source's `list` in gh_songlist, an array of names): the disc's, then each index's names, once each;
// - its props (the source's `props`, a struct of songs): the disc's, then each index's songs, the index with the higher
//   number winning a song both define;
// - gh_songlist (the song list's sources) left out: the indexes that define it repeat the disc's sources, and the games
//   add their own sources to the disc's at the start (Clone Hero's). What one changes of a disc source's heading
//   (frontend_desc) or icon goes to gxnova-dlc-index\songlist_sources.txt ("<crc> frontend_desc=<qs> icon=<key>", hex;
//   BH2 Missing Exports names gh5_2 "Band Hero 2"), which the game applies to the disc's sources at the start
//   (GHWoRRecomp's src/song_sources.cpp); a source the disc lacks is left out;
// - the downloaded songs the player gave a source of their own (setlists.h, the Setlist Manager): out of
//   gh6_dlc_songlist and its props, into a list and props of that source's, which songlist_sources.txt names for the
//   game to add ("source <crc> list=<key> props=<key> icon=<key> name=<text>"). In the index and not in the game's
//   memory: the game unloads and loads it again at each search for downloads, and these come and go with it;
// - a list or props that comes out as the disc's is not written (the disc's global stays);
// - any other item and a file of another kind (the official packs' .stat): the index with the highest number;
// - the texts: the lines the written items name, the highest index's.
// The game keeps both paks in heap_downloads (1 MiB on the console; GH Warriors of Rock makes it 4 MiB, its setting
// ghwor.downloads_heap_extra_mb = 3, src/game_memory.cpp): an index past kDlcIndexMaxBytes is not written, the game
// then loading the highest package's as before. (A player's 500 packages made a 1008 KB index: past the console's
// room, nothing written, and the songs of every package but the highest one missing.)
// The number (GH Warriors of Rock's sub_823B0618, at each content file's name): the digits after "cdl" up to a '.'
// (cdl<N>_text.pak does not count), kept when greater than the one kept, compared unsigned (the first of two equal ones
// stays); get_latest_content_index_file then names the text pak "%s%i" of it, signed. So 2147483647: a package numbered
// above it would win, but its own text pak would not be found by that name.
#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace launcher {

inline constexpr char kDlcIndexFolder[] = "gxnova-dlc-index";
inline constexpr unsigned kDlcIndexNumber = 2147483647u;
// The heap's 4 MiB less 64 KB for the allocator's headers and the manifests loaded beside the index.
inline constexpr size_t kDlcIndexMaxBytes = size_t(4032) << 10;

struct DlcIndexResult {
  enum class State {
    kWritten,    // made and written
    kUnchanged,  // the folder's sources.txt the same: nothing read
    kNone,       // one index or none: nothing to merge, the folder removed
    kTooLarge,   // past kDlcIndexMaxBytes: not written, the folder removed
    kFailed,     // the game's files or a package not read: the folder removed
  };
  State state = State::kFailed;
  int indexes = 0;       // the packages' indexes merged
  size_t bytes = 0;      // the text pak's size
  double seconds = 0.0;
  std::string summary;              // one line for the log
  std::vector<std::string> notes;   // more lines for the log
};

// Makes the folder again when what the game reads changed (exe_dir: the launcher's; game_data: the game's files, whose
// data\compressed\PAK\qb.pak / qb.pab give the disc's lists). Reads a few KB of each package and the disc's scripts:
// run it off the UI thread.
DlcIndexResult BuildDlcIndex(const std::filesystem::path& exe_dir, const std::filesystem::path& game_data);

}  // namespace launcher
