// The songs players make for Guitar Hero World Tour: Definitive Edition, read in the player's own folders for the custom
// songs (clonehero_import.h). A song is a folder with
//   song.ini                              its title, artist, year, ... ([SongInfo])
//   Content\a<checksum>_song.pak.xen      its chart, section names, show and animations, in World Tour's format
//   Content\Music\<checksum>_1.fsb.xen    its music: three banks and the song list's preview (FSB4, MP3)
// and a folder of a category of its song list one with a category.ini. The chart is converted as World Tour's downloads
// are (WtSongConverter); the banks are the game's own kind, so it reads them where they are.
//
// Most were made with one of two programs. One brings the band's animations, the cameras and the lights, which are kept;
// the other only the notes: those songs get the show Clone Hero's songs get (stage_show.h).

#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "song_import.h"

namespace launcher {

struct WtdeSong {
  std::filesystem::path folder, pak;
  std::string checksum;                     // its name in its own game: song.ini's Checksum, else the pak's
  std::string author;                       // [ModInfo]'s
  std::map<std::string, std::string> info;  // [SongInfo], the keys in lower case
  struct Bank {
    std::string suffix;  // 1, 2, 3 or preview
    std::filesystem::path file;
  };
  std::vector<Bank> banks;  // those there are
  // The three banks of its music.
  bool HasMusic() const;
  std::string Info(const char* key) const;
};

// The song of `folder`, whose song.ini's text (UTF-8) is `ini`; none when it is no song of World Tour's: Definitive
// Edition (Clone Hero's have a song.ini too). A song without its pak has an empty `pak`.
std::optional<WtdeSong> ReadWtdeSong(const std::filesystem::path& folder, std::string_view ini);

// A category.ini's: the checksum its songs name (GameCategory), in lower case, and its name.
std::optional<std::pair<std::string, std::string>> ReadWtdeCategory(std::string_view ini);

// What a bank is.
struct WtdeBank {
  uint64_t size = 0;
  uint32_t data = 0;      // where its music starts
  uint32_t rate = 0;
  uint64_t frames = 0;
  int channels = 0;
  std::string encrypted;  // the name whose key it is encrypted with; empty: it is not
};
// Throws std::runtime_error when it is not a bank the game can play.
WtdeBank ReadWtdeBank(const std::filesystem::path& file);

// How loud the song is (LUFS, as loudness.h weighs the stems of the player's other songs), from a second of it at each of
// 24 places: none of its files is read whole. Throws std::runtime_error; loudness::Meter::kSilence when nothing is heard.
double MeasureWtdeLoudness(const WtdeSong& song);

struct WtdeChart {
  std::vector<uint8_t> pak;  // <id>_song.pak.xen
  uint32_t parts = 0;        // CloneHeroPart
  double guitar_rate = 0, bass_rate = 0, drums_rate = 0, vocals_rate = 0;  // the hardest difficulty's notes a second
  bool double_kick = false;
  uint32_t last_ms = 0;      // its last note's end
  bool own_show = false;     // the song brings its show
  int anims = 0, lost_anims = 0, clips = 0, lost_clips = 0;
  int loops = 0, other_loops = 0;
  size_t notes_cut = 0;      // CapNotes
};
// The song's pak made the game's, under the name `id`. Throws std::runtime_error. Several threads may convert at once.
WtdeChart MakeWtdeChart(const WtSongConverter& converter, const WtdeSong& song, std::span<const uint8_t> pak,
                        const std::string& id);

}  // namespace launcher
