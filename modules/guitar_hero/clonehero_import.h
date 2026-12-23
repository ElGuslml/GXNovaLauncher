// Clone Hero's songs for Warriors of Rock (the Custom tab's Songs): the player's folders
// of songs are read where they are. The audio is never copied nor converted: the game decodes it as it plays. Each
// song's chart (a few KB) is converted to the game's own format, once, into
//   <user data>\clonehero\library.txt        the songs, read by the game at its start and by the Songs page
//   <user data>\clonehero\left_out.txt       the songs it cannot use and why
//   <user data>\clonehero\charts\<id>_song.pak.z   compressed ("GXZ1", the size, raw deflate; the game inflates it):
//                                            half the bytes; scans before 2026-12-13 wrote <id>_song.pak.xen, kept
//   <user data>\clonehero\ids.txt            every id ever given, by its chart's hash; never removed
//   <user data>\clonehero\drums\<key>.txt    the drummer's hits heard in a song's audio; never removed
//   <user data>\clonehero\list_names.txt     the names the player gave lists; never removed
// Rock Band's songs are read the same way, in the player's own packages or out of them (rockband_import.h), and those
// made for Guitar Hero World Tour: Definitive Edition, in their folders (wtde_song.h).
// <user data>\clonehero\scores.txt is the game's (the songs' scores) and is never touched here.
//
// Read again (Scan again), only what changed is converted: each song keeps the stamp of its files. A song keeps its id,
// and so its scores, while it stays in its folder, and afterwards as long as its notes file is the same: taken out and
// put back, moved or renamed (ids.txt).
//
// Each song has its list (library.txt's list=): the chosen folder's name and those of the
// folders below it down to the one the song is in, '|' between them; each as the page shows it, renamed or not
// (list_names.txt). Which playlist a song is in: playlists.h. A song in none has no list=. song.ini's playlist_track
// (track=) orders a playlist's songs.
//
// A song without a drum chart can have a drummer all the same: the hits heard in its audio (drum_hits.h), for the
// drummer's animation only. They are kept for good in <user data>\clonehero\drums\<key>.txt, the key made from the
// audio itself (library.txt's audio_key=): a song put back, moved or renamed finds them, and a changed audio does not.
//
// A song's notes are its notes.chart's or its notes.mid's. The rules (natural and forced HOPOs, taps, open notes, the
// sustains dropped) are Clone Hero's, learned from scan-chart (MIT); the converter
// follows our ch_chart.py step by step and gives the same files.

#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "playlists.h"

namespace launcher {

// The parts a chart has, for the page's letters (vocals: it has lyrics the game can write, vocal_chart.h).
enum CloneHeroPart : uint32_t { kChartGuitar = 1, kChartBass = 2, kChartDrums = 4, kChartVocals = 8 };

// Where a song's drummer gets his hits: nowhere (he stands still), its drum chart, its own drum stem, the AI (with the
// detector of today or an earlier one) or the audio without the AI.
enum class CloneHeroDrummer { kNone, kChart, kStem, kAi, kAiOlder, kPlain };

struct CloneHeroSong {
  std::string id;
  std::string title, artist, album, charter, genre;
  std::string year;      // four digits, or empty
  int duration = 0;      // seconds
  int level = -1;        // song.ini's diff_guitar (0 to 6), -1 when it has none
  uint32_t parts = 0;    // CloneHeroPart
  int levels[4] = {};    // each part's difficulty in the game's list (1 to 10), 0 when it has none, in CloneHeroPart's order
  int track = 0;         // its place in its playlist (song.ini's playlist_track), 0 when it has none
  std::string playlist, sub_playlist;  // song.ini's
  CloneHeroDrummer drummer = CloneHeroDrummer::kNone;
  std::filesystem::path folder;
  std::filesystem::path package;  // a Rock Band song's: the file its audio is in (its folder: the package or the
                                  // songs.dta, and the song's name in it); empty for the others
  bool wtde = false;     // a song made for World Tour: Definitive Edition
  std::string search;    // its title, artist, album and charter in lower case, without accents
  std::string drum_note; // why the last attempt to hear its drums failed
  bool female = false;   // its singer: the player's choice (singers.txt), else the song's own, else male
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

// Where a song is among the player's folders: the chosen folder that holds it (an index of `roots`, -1 when none does;
// the first that does, as ScanCloneHero reads them) and the folders below it down to the one the song is in, none for a
// song directly in the chosen folder. A song's own folder is not one of them.
struct CloneHeroPlace {
  int root = -1;
  std::vector<std::string> folders;
};
// `folder`: CloneHeroSong::folder. `rock_band`: a Rock Band song's, whose folder is its package (or songs.dta) and its
// name in it: the folders are those that hold the file.
CloneHeroPlace PlaceCloneHeroSong(const std::filesystem::path& folder, bool rock_band,
                                  const std::vector<std::filesystem::path>& roots);

// The key of a folder, whatever its case.
std::wstring CloneHeroFolderKey(const std::filesystem::path& dir);
// The chosen folders' own names (a whole drive: its letter).
std::vector<std::string> CloneHeroRootNames(const std::vector<std::filesystem::path>& roots);

PlaylistNames ReadPlaylistNames(const std::filesystem::path& folder);
// Gives the playlist `key` (PlaylistKey) the name `name`, or with an empty one its own again, and writes the library's
// lists anew, converting nothing. False when it could not be written.
bool RenamePlaylist(const std::filesystem::path& folder, const std::string& key, const std::string& name,
                    const std::vector<std::filesystem::path>& roots);

// How `folder` shares songs with one of the `chosen` ones: it is that one, is inside it or holds it (by the paths' parts,
// whatever their case). `index` -1: with none.
struct CloneHeroOverlap {
  enum Kind { kNone, kSame, kInside, kHolds };
  Kind kind = kNone;
  int index = -1;
};
CloneHeroOverlap FindCloneHeroOverlap(const std::filesystem::path& folder,
                                      const std::vector<std::filesystem::path>& chosen);

// The library's folder, <user data>\clonehero.
std::filesystem::path CloneHeroFolder(const std::filesystem::path& exe_dir);
// What the last scan left (empty before the first).
CloneHeroLibrary ReadCloneHeroLibrary(const std::filesystem::path& folder);
// The player's choice of a song's singer, written at once to <folder>\singers.txt ("<id>=male|female" a line; the
// game reads it over library.txt's singer=). Kept apart from the library: a scan writes that one anew, and RemoveCloneHero
// leaves it, as the scores. False when it could not be written.
bool SetCloneHeroSinger(const std::filesystem::path& folder, const std::string& id, bool female);

struct CloneHeroResult {
  bool ok = false;
  std::string error;       // "cancelled", or what failed
  int songs = 0;           // in the library
  int converted = 0;       // of them, new or changed
  int left_out = 0;
  int pending = 0;         // changed and not chosen: as they were (new ones not added), offered again at the next scan
  bool cancelled = false;  // ok and cancelled: what was converted before the cancel is kept, the rest as it was
  std::vector<std::string> missing;  // folders that are not there now: their songs stay as they were
};

// Why a scan would convert a song again, from its files' sizes and times alone: a new
// song, its notes (or song.ini) changed, its audio changed, a newer converter of the notes, a newer measure of the
// audio, a song left out before (tried again), a song whose folder is gone (taken out).
enum class CloneHeroReason { kNew, kChart, kAudio, kConverter, kMeasure, kLeftOut, kGone, kCount };

// A song a scan would convert again (or take out).
struct CloneHeroPending {
  CloneHeroReason reason = CloneHeroReason::kNew;
  std::string id;                 // a song of the library's; empty: a new one
  std::string title, artist;      // the library's; a new song's folder name
  std::filesystem::path folder;   // as CloneHeroSong::folder
  bool rock_band = false;
  uint64_t audio_bytes = 0;       // its audio's files (read unless only its notes are converted)
  double seconds = 0;             // what converting it takes on this PC
};

// What the folders hold against the library, without reading any song's notes or audio (a scan's first step).
struct CloneHeroSurvey {
  bool ok = false;
  std::string error;
  int songs = 0;                  // found
  std::vector<CloneHeroPending> pending;
  std::vector<std::string> missing;
  bool rates_measured = false;    // the times from this PC's earlier scans of those drives (else: about)
};
CloneHeroSurvey SurveyCloneHero(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& folder,
                                const std::atomic<bool>& cancel, const std::filesystem::path& only = {});

// What a scan converts when the player chose (the scan's window): the songs whose folders are here (CloneHeroFolderKey;
// a gone song's: taken out). The others that changed stay as they were; a new song not chosen is not added.
struct CloneHeroChoice {
  std::set<std::wstring> folders;
  std::map<std::string, bool> again;  // songs converted again whatever changed, by id: true with their audio read
};

struct CloneHeroProgress {
  int phase = 0;              // 0 searching the folders, 1 comparing, 2 converting
  int done = 0, total = 0;
  double seconds_left = -1;   // < 0: not known yet
};

struct CloneHeroScan;

// What a scan does for a song without a drum chart that has no record of its drummer's hits yet: nothing, or hear them
// in its audio (drum_hits.h). A record is reused unless drum_again requests a different method or newer version.
enum class CloneHeroDrums { kNone, kPlain, kAi };

struct DrumCandidate {
  std::string id, stamp;
  std::filesystem::path folder;
  int seconds = 0;
  bool stem = false;
  bool record = false;
  bool failed = false;
  std::string method;
  int version = 0;
  bool sourced_stem = false;
  CloneHeroDrums choice = CloneHeroDrums::kNone;
  bool Matches(CloneHeroDrums choice) const;
};

// Some songs' audio, to measure this PC's speed with (clonehero_import.cpp).
struct DrumSamples;

struct SongAnalysis {
  CloneHeroResult scan;
  int charted = 0, stems = 0, records = 0;
  std::map<std::string, int> exclusions;
  std::vector<DrumCandidate> candidates;  // the songs without a drum chart
  std::shared_ptr<const DrumSamples> samples;
};

// What adding the folder `scope` to the chosen `roots` would bring: only that folder is read, the library is not changed.
SongAnalysis AnalyzeCloneHeroFolder(const std::vector<std::filesystem::path>& roots,
                                    const std::filesystem::path& folder, const std::filesystem::path& scope,
                                    const std::function<void(int, int)>& progress, const std::atomic<bool>& cancel);
// The same of the songs already in the library (`ids`: these; empty: all). No song folder is read.
SongAnalysis AnalyzeCloneHeroLibrary(const std::filesystem::path& folder, const std::set<std::string>& ids,
                                     const std::atomic<bool>& cancel);

// How fast this PC hears the drums: seconds of wall time per second of audio.
struct DrumRates {
  double plain = 0, ai = 0;
  bool gpu = false;        // the AI on the graphics card
  std::string ai_error;    // why the AI is not available
  bool measured = false;   // on this PC, not the starting values
};
// Those kept (<folder>\drum_rates.txt), when they are of this processor, graphics card and detector; else starting values.
DrumRates ReadDrumRates(const std::filesystem::path& folder);
// Whether the AI starts, and the rates: the kept ones, else measured with `samples` (about 20 s) and kept.
DrumRates MeasureDrumRates(const std::filesystem::path& folder, const std::shared_ptr<const DrumSamples>& samples,
                           const std::atomic<bool>& cancel);

struct DrumQueue {
  CloneHeroDrums choice = CloneHeroDrums::kNone;
  bool paused = false;
  bool cancelled = false;
  int done = 0, failed = 0;
  double rate = 0;
  std::vector<DrumCandidate> pending;
};

DrumQueue ReadDrumQueue(const std::filesystem::path& folder);
void SaveDrumQueue(const std::filesystem::path& folder, const DrumQueue& queue);
void GenerateDrumQueue(const std::filesystem::path& folder, DrumQueue& queue, const std::atomic<bool>& cancel,
                       const std::function<void(int done, int failed, int remaining_seconds, double rate)>& progress);

// Reads `roots` (folders at any depth) and writes the library. `progress` is told the songs done and their total (a
// total of 0 while the folders are being searched). Cancelled or failed, the library stays as it was; the drummers' hits
// already heard are kept. `only`: a folder of `roots` (one just added): the songs of the others stay as they are, unread.
CloneHeroResult ScanCloneHero(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& folder,
                              CloneHeroDrums drums = CloneHeroDrums::kNone,
                              const std::function<void(int done, int total)>& progress = {},
                              const std::atomic<bool>* cancel = nullptr, bool drum_again = false,
                              const std::filesystem::path& only = {});
struct CloneHeroScan {
  CloneHeroDrums drums = CloneHeroDrums::kNone;
  bool drum_again = false;
  std::filesystem::path only;
  const CloneHeroChoice* choice = nullptr;  // none: everything that changed
  std::function<void(const CloneHeroProgress&)> progress;
  const std::atomic<bool>* cancel = nullptr;
};
CloneHeroResult ScanCloneHero(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& folder,
                              const CloneHeroScan& how);
// How the folders differ from the library: the songs it does not have yet, and its songs whose folder is gone (not those
// of a chosen folder that is not there now). Nothing is converted or written; a changed chart is not noticed.
struct CloneHeroChanges {
  int added = 0, gone = 0;
};
CloneHeroChanges CountCloneHeroChanges(const std::vector<std::filesystem::path>& roots,
                                       const std::filesystem::path& folder, const std::atomic<bool>& cancel);
// Whether the library's lists are the playlists (false: written before 2026-12-15, to be scanned again).
bool CloneHeroHasPlaylists(const std::filesystem::path& folder);
// The songs on the game's disc (`game_files`: its data/compressed/SONGS/<name>_song.pak.xen): no new id is given the
// QBKey of one of their names. Read once a launcher, before the first scan. The songs made for World Tour: Definitive
// Edition are converted with those files too.
void ReserveCloneHeroIds(const std::filesystem::path& game_files);
// Takes the songs out of the game: the library and the converted charts (the player's folders, scores and ids stay).
void RemoveCloneHero(const std::filesystem::path& folder);

// `text` (UTF-8) in lower case without accents, for the search.
std::string SearchText(std::string_view text);

}  // namespace launcher
