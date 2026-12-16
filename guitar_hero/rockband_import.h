// Rock Band's songs for Warriors of Rock (the Custom tab's Songs, clonehero_import.h; GHWoRRecomp's
// local_docs/137): the player's own Xbox 360 packages (STFS: LIVE, PIRS or CON) read where they are. A package's
// songs\songs.dta names its songs; each has its notes (a .mid, as Clone Hero's) and its audio (a .mogg: an Ogg Vorbis
// with every instrument's channels), which the game plays from inside the package. The same files out of a package, as
// they are in it (a songs.dta, and songs\<name>\<name>.mid and .mogg beside it), are read too. A song whose .mogg is
// encrypted is told apart (RockBandAudio::encrypted) and not read.

#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "picture.h"
#include "span_file.h"

namespace launcher {

// A file of a package: its first block and its length; or one out of it (`loose`).
struct RockBandFile {
  uint32_t block = 0, size = 0;
  bool contiguous = false;
  std::filesystem::path loose;
};

// What a channel of a song's audio adds to the two sides of where it plays.
struct RockBandChannel {
  int channel = 0;
  float left = 0, right = 0;
};

// A file of a song's audio: in two channels as it is, or its channels played as `mix` says (a Rock Band song's).
struct SongFile {
  FileSpan span;
  std::vector<RockBandChannel> mix;
  float weight_db = 0;  // the loudness measure's weight (clonehero_import.cpp: the game's own level for the stem)
};

struct RockBandSong {
  std::filesystem::path package;             // the package, or the songs.dta of loose files
  std::string key;                           // its name in the package ("whitewedding")
  std::map<std::string, std::string> ini;    // as a song.ini's: name, artist, album, year, genre, diff_guitar ...
  std::string game;                          // the game it came from ("Rock Band 2")
  std::string singer;                        // "male" or "female", or empty
  std::optional<RockBandFile> notes, audio, picture, face;  // face: its .milo_xbox (rb_face.h)
  // Where each channel plays: by Clone Hero's stem names (guitar, bass, vocals, drums_1 ..., song, crowd) and "preview",
  // everything but the crowd.
  std::map<std::string, std::vector<RockBandChannel>> mixes;
};

struct RockBandAudio {
  bool encrypted = false;
  std::filesystem::path file;   // the package, or the loose .mogg
  std::vector<FilePart> parts;  // where the Ogg Vorbis is in it
};

// The songs of a package, or of a loose songs.dta; none for any other file.
std::vector<RockBandSong> ReadRockBandPackage(const std::filesystem::path& path);
// A song's .mid, whole. Throws std::runtime_error.
std::vector<uint8_t> ReadRockBandNotes(const RockBandSong& song);
// A song's .milo_xbox, whole; empty without one.
std::vector<uint8_t> ReadRockBandFace(const RockBandSong& song);
// Where a song's audio is. Throws std::runtime_error.
RockBandAudio FindRockBandAudio(const RockBandSong& song);
// The album picture of the song `key` of a package or a songs.dta; nullopt without one.
std::optional<Rgba> LoadRockBandPicture(const std::filesystem::path& package, const std::string& key);

}  // namespace launcher
