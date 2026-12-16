// Songs imported from GH Metallica into Warriors of Rock (game::kCharacterImport; GHWoRRecomp's local_docs/108 and
// 118): WoR's disc already defines every GH Metallica song under its own name (dlc351 .. dlc399); the player's own
// files of GH Metallica (an installed recomp, a disc image or a folder) are read and each song written under that
// name into a content folder of its own, imported-songs-<game> (dlc.h's imported folders), as Activision's imports
// are laid out, so the game and online play take it as the official song:
//   cmanifest_<package key>.pak.xen   the dlc_manifest (format gh6_dlc, the songs' numbers)
//   cdl<N>.pak.xen, cdl<N>_text.pak.xen   the empty QB file and the songs' list entries with their texts (WoR's own)
//   b<dlc>_song.pak.xen               the chart (.note, .perf, .mid.qb, .qs), the song scripts, GH Metallica's motion
//                                     capture and clips (the mic chain and the drummer's sticks made for WoR's
//                                     skeletons), its band loops
//   a<dlc>_1/_2/_3/_preview.fsb.xen   the disc's banks, decrypted with their name's key and encrypted with the new one
//   songs.txt, loops.txt              the game's notes on the songs and GH Metallica's loop sets (GHWoRRecomp's
//                                     src/imported_characters.cpp)
// Our own reading of the formats: song_import.cpp follows the Python prototype in GHWoRRecomp's
// local_docs/evidence/118_ghm_songs (ghm_package.py, ghm_song.py) and 108_song_import (build_mocap_test.py) step by
// step, and its folder is the prototype's byte for byte. What the converter takes from the games' debug names and from
// files the player may lack is in song_recipes.inc (names, keys and four bones' bind translations, written by
// 118_ghm_songs/gen_song_recipe.py). Nothing of the games is in the launcher.

#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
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

// What the official import has that the game's disc lacks or has otherwise, per song (local_docs/120): the vocal star
// power and band moments whole, some vocal sections whole, the instrument notes' elements to take away and to add, and
// the lyric syllables and vocal marker lines as pieces of the disc's own (no text). Where a song has no entry its
// vocal star power is made by rule (vocal_star_rule).
struct OfficialSong {
  struct Whole {
    std::string section;     // vocalstarpower, bandmoment, vocals, vocalphrase, vocalfreeform, guitarmarkers
    std::vector<uint8_t> data;  // its elements, encoded as the .note writes them
  };
  struct Notes {
    std::string section;     // <part><difficulty>instrument
    std::vector<uint8_t> remove, add;  // 8-byte elements (time, length, bits, accent)
  };
  // [start, end) of the text of the disc's element `index`: source 'l' its lyric syllables, 'm' its vocal markers.
  struct Piece {
    char source;
    uint16_t index, start, end;
  };
  struct TextRow {
    uint32_t time;
    std::vector<Piece> pieces;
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
// fields; GHWoRRecomp's local_docs/122).
const OfficialTable& GhvhOfficialTable();
// GH Smash Hits' (song_official_ghsh.inc: the official import's vocals, vocal star power and band moments for its 21
// songs, AddyMills's for WoR's 26 placeholders; GHWoRRecomp's local_docs/123).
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

// --- a song of the player's own (Clone Hero's, clonehero_import.h) ---

// A section of the .note: its elements' type and size, and the elements.
struct CustomSection {
  std::string type;
  uint32_t size = 0;
  std::vector<uint8_t> data;
};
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
// The key a guitar marker names its section by: its text's, as the pak's .qs files write it.
uint32_t CustomMarkerKey(const std::u16string& name);
// The song's pak (<id>_song.pak.xen) as the imported songs' are laid out: the .note, the .mid.qb's empty arrays, the
// section names in the five languages, the song's show and its singers' faces.
std::vector<uint8_t> CustomSongPak(const CustomSong& song);

}  // namespace launcher
