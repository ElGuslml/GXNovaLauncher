// Songs imported from GH Metallica into Warriors of Rock (game::kCharacterImport): WoR's disc already defines every GH
// Metallica song under its own name (dlc351 .. dlc399); the player's own files of GH Metallica (an installed recomp, a
// disc image or a folder) are read and each song written under that name into a content folder of its own,
// imported-songs-<game> (dlc.h's imported folders), as Activision's imports are laid out, so the game and online play
// take it as the official song:
//   cmanifest_<package key>.pak.xen   the dlc_manifest (format gh6_dlc, the songs' numbers)
//   cdl<N>.pak.xen, cdl<N>_text.pak.xen   the empty QB file and the songs' list entries with their texts (WoR's own)
//   b<dlc>_song.pak.xen               the chart (.note, .perf, .mid.qb, .qs), the song scripts, GH Metallica's motion
//                                     capture and clips (the mic chain and the drummer's sticks made for WoR's
//                                     skeletons)
//   a<dlc>_1/_2/_3/_preview.fsb.xen   the disc's banks, decrypted with their name's key and encrypted with the new one
//   songs.txt, loops.txt              the game's notes on the songs; the sets of the band's body loops and the lists of
//                                     animations each one loads (GHWoRRecomp's src/imported_characters.cpp)
//   loops\data\pak\archive\anim_loops_<game>.pak.xen, .pab.xen
//                                     the game's own body loops, under names no other game has (song_import.cpp,
//                                     GameLoops); GHWoRRecomp puts the loops folder over the game's files
// Our own reading of the formats: song_import.cpp began as our Python prototype (ghm_package.py, ghm_song.py,
// build_mocap_test.py) step by step. What the converter takes from the games' debug names and from files the player may
// lack is in song_recipes.inc (names, keys and four bones' bind translations, written by
// 118_ghm_songs/gen_song_recipe.py) and in song_recipes_anims.inc (the loop paks' names, and in which pak of its disc
// each animation is that a song's clips name and its own paks lack). Nothing of the games is in the launcher.

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lip_sync.h"
#include "stage_show.h"

#include "character_import.h"

namespace launcher {

// The songs an import of the game brings (0 for a game without).
int SongCount(SourceGame game);
// The content folder's name (imported-songs-<game id>).
std::string SongFolderName(SourceGame game);

// A song of an imported game's content folder (DLC > Import, a game's songs; GHWoRRecomp's imported_songs_off): its
// name in the game (dlc451), its title and artist in the launcher's language (the folder's own texts, cdl<N>_text's
// .qs; English where that language has none), its year, its length in seconds (its list entry's duration, else its
// first bank's header) and whether its song pak carries animations (GH Metallica's and GH Van Halen's motion capture,
// GH5's and Band Hero's guests' clips). `language`: an XLanguage id (1 English, 3 German, 4 French, 5 Spanish, 6
// Italian). In the list's order; none when the folder is not there.
struct ImportedSong {
  std::string dlc, title, artist;
  int year = 0;
  int seconds = 0;
  bool mocap = false;
};
std::vector<ImportedSong> ReadImportedSongs(const std::filesystem::path& folder, uint32_t language);

// What the official import has that the game's disc lacks or has otherwise, per song: the vocal star
// power and band moments whole, some vocal sections whole, the instrument notes' elements to take away and to add, and
// the lyric syllables and vocal marker lines as pieces of the disc's own (no text). Where a song has no entry its
// vocal star power is made by rule (vocal_star_rule).
struct OfficialSong {
  struct Whole {
    std::string section;     // vocalstarpower, bandmoment, vocals, vocalphrase, vocalfreeform, guitarmarkers
    std::vector<uint8_t> data;  // its elements, encoded as the .note writes them
  };
  struct Notes {
    std::string section;     // <part><difficulty>instrument, or another of numbers alone
    std::vector<uint8_t> remove, add;  // its elements (an instrument's: 8 bytes, time, length, bits, accent)
  };
  // [start, end) of the text of the disc's element `index`: source 'l' its lyric syllables, 'm' its vocal markers; 'L'
  // and 'M' the same with the piece's first letter's case changed; 'p' the punctuation mark `index`, no letter.
  struct Piece {
    char source;
    uint16_t index, start, end;
  };
  struct TextRow {
    uint32_t time;
    std::vector<Piece> pieces;
    uint16_t from = 0, copies = 0;  // copies > 0: the section's own elements [from, from + copies) as they are instead
  };
  struct Text {
    std::string section;     // vocallyrics, vocalsmarkers: the whole section
    std::vector<TextRow> rows;
  };
  std::vector<Whole> whole;
  std::vector<Notes> notes;
  std::vector<Text> texts;
  // The song's entry in WoR's list: fields put in place of WoR's (GH Van Halen's placeholders: duration, difficulty
  // ratings) or added, and fields left out (by key).
  std::vector<std::pair<std::string, uint32_t>> props;
  std::vector<uint32_t> drop;
};
// {dlc: its entry}.
using OfficialTable = std::vector<std::pair<std::string, OfficialSong>>;
// GH Metallica's (song_official.inc).
const OfficialTable& GhmOfficialTable();
// GH Van Halen's (song_official_ghvh.inc: AddyMills's GHVH Export Pack's vocal star power, band moments and songlist
// fields).
const OfficialTable& GhvhOfficialTable();
// GH Smash Hits' (song_official_ghsh.inc: the official import's vocals, vocal star power and band moments for its 21
// songs, AddyMills's for WoR's 26 placeholders).
const OfficialTable& GhshOfficialTable();

struct SongImportResult {
  int songs = 0;
  int loop_sets = 0;
  uint64_t bytes = 0;
  std::vector<std::string> notes;  // per song, for the log
};

// Converts the game's songs into `out_dir` (the content folder itself, written whole). `wor_data`: WoR's own DATA
// folder (its qb.pab, texts and skeletons are the references). `only`: the dlc names to convert (empty: all). Throws
// std::runtime_error when a file cannot be read. The game's official table (GhmOfficialTable) is applied. `progress` is
// told the songs done; `cancel` stops the work.
SongImportResult ImportSongs(SourceGame game, const SourceFiles& files, const std::filesystem::path& wor_data,
                             const std::filesystem::path& out_dir, const std::set<std::string>& only = {},
                             const std::function<void(int done, int total)>& progress = {},
                             const std::atomic<bool>* cancel = nullptr);

// The manifest of a content folder of songs (format gh6_dlc): its file's name (cmanifest_<the folder's key>.pak.xen) and
// the file. `display`: the folder's name in the game; `stem`: its content index's ("cdl0": none); `numbers`: its songs'.
std::pair<std::string, std::vector<uint8_t>> SongFolderManifest(std::string_view display, std::string_view stem,
                                                                const std::vector<uint32_t>& numbers);

// --- a song in World Tour's format from outside its disc ---
// (its downloaded songs, dlc_charts.h; GH World Tour: Definitive Edition's custom songs, wtde_songs.h)

// Guitar Hero World Tour's downloaded songs' (song_official_ghwt_dlc.bin): what the official "Guitar Hero World Tour
// DLC Patch" has otherwise, numbers only, so each song's .note comes out as that package's byte for byte.
const OfficialTable& GhwtDlcOfficialTable();

struct WtSong {
  std::string key;   // its name inside the pak, in lower case (songs\<key>.mid.qb)
  std::string name;  // its name in the game
  // Its section names (songs/<key>.mid_text.qs) in English, French, Italian, German and Spanish; empty: none.
  std::array<std::vector<uint8_t>, 5> section_names;
  const OfficialSong* official = nullptr;
  bool custom = false;  // a song made by the community: what its compiler left as a stand-in is taken out
};
// A section of the .note: its elements' type and size, and the elements.
struct CustomSection {
  std::string type;
  uint32_t size = 0;
  std::vector<uint8_t> data;
};
struct WtSongPak {
  std::vector<uint8_t> pak;     // <name>_song.pak.xen (b<name>_song.pak.xen in a package)
  int anims = 0;                // the animations it carries
  int lost_anims = 0;           // of a community song: those that cannot be converted, left out
  int clips = 0, lost_clips = 0;  // the clips it plays, and those left out: neither in the song nor in the game
  std::map<std::string, uint32_t> counts;  // its .note's sections: how many elements each has
  size_t notes_cut = 0;         // of a community song: notes past kMaxTrackNotes left out
  bool second_pedal = false;    // its expert drums have the second pedal's notes
  uint32_t last_ms = 0;         // its last note's end
  std::vector<uint32_t> own_events;  // its own scripts its events call that the game's list of events lacks
  // A song made by the community: the events that play one of the band's loops the game has, and those of another
  // (they play one of the game's); its .note's sections; its note tracks by name (anim, drums, crowd, lightshow,
  // cameras), empty those it lacks; its section names with their times (ms).
  int loops = 0, other_loops = 0;
  std::map<std::string, CustomSection> sections;
  std::map<std::string, std::vector<uint32_t>> tracks;
  std::vector<std::pair<uint32_t, std::u16string>> section_names;
};
class WtSongConverter {
 public:
  // `wor_data`: WoR's own DATA folder. Throws std::runtime_error when the game's files cannot be read.
  explicit WtSongConverter(const std::filesystem::path& wor_data);
  ~WtSongConverter();
  // The song's pak (its own, as it is in the package or the folder) made the game's. Throws std::runtime_error. Several
  // threads may convert at once.
  WtSongPak Convert(std::span<const uint8_t> pak, const WtSong& song) const;
  // Whether the pak has the song of that name.
  static bool HasSong(std::span<const uint8_t> pak, const std::string& key);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// --- a song of the player's own (Clone Hero's, clonehero_import.h) ---

struct CustomSong {
  std::string id;  // the song's name in the game: its checksum and the stem of its files
  // The .note's sections by name (<part><difficulty>instrument, fretbar, timesig, guitarmarkers, ...); those left out
  // are written empty.
  std::map<std::string, CustomSection> sections;
  std::vector<std::u16string> section_names;  // the guitar markers' texts (CustomMarkerKey)
  StageShow show;                             // the lights, the cameras, the band (stage_show.h)
  // The faces' own animations, in order (lip_sync.h): the guitarist's, the bassist's, the drummer's, the singer's.
  std::array<std::vector<FaceClip>, 4> faces;
};
// The game keeps the notes of the part a player plays in arrays of 8,192 floats inside its note track (the object
// sub_8218BF88 works on: arrays at +0x80C4 and +0x100C4, then the track's own fields, +0x180FC an array pointer). A song
// with more crashed the game as it loaded (a 15-minute solo medley's 9,252 notes). So a
// section keeps the first kMaxTrackNotes (one under, in case the game adds an entry of its own), and the star power
// phrases and tap spans that start after the last note kept are left out with them. Every section's entries start with
// their time in ms (big-endian). `key`: the part and its difficulty ("guitarexpert"). The notes left out.
constexpr size_t kMaxTrackNotes = 8191;
size_t CapNotes(std::map<std::string, CustomSection>& sections, const std::string& key);

// The key of a song's bank named `name` ("<song>_1"): GH5's and Warriors of Rock's banks are encrypted with their name's.
std::vector<uint8_t> SongBankKey(std::string_view name);

// The key a guitar marker names its section by: its text's, as the pak's .qs files write it.
uint32_t CustomMarkerKey(const std::u16string& name);
// The song's pak (<id>_song.pak.xen) as the imported songs' are laid out: the .note, the .mid.qb's empty arrays, the
// section names in the five languages, the song's show and its singers' faces.
std::vector<uint8_t> CustomSongPak(const CustomSong& song);

}  // namespace launcher
