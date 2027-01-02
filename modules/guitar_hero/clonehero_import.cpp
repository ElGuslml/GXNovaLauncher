// clonehero_import.h. The chart's conversion follows our ch_chart.py, each
// function naming its Python twin; the song's pak is written by song_import.cpp's CustomSongPak.

#include "clonehero_import.h"

#include <windows.h>
#ifdef _WIN32
#include <winioctl.h>
#else
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

#include "audio_file.h"
#include "dlc.h"
#include "drum_ai.h"
#include "drum_hits.h"
#include "folder_key.h"
#include "gh_formats.h"
#include "launcher_log.h"
#include "loudness.h"
#include "backing_voices.h"
#include "rb_face.h"
#include "rb_performance.h"
#include "rockband_import.h"
#include "sng_file.h"
#include "song_import.h"
#include "vocal_chart.h"
#include "wtde_song.h"

#pragma clang fp contract(off)

namespace launcher {
namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

// A change in the conversion of the notes: the next scan offers to convert every song's chart again (its audio is not
// read again). The window says what the version brings (CloneHeroConverterNews).
constexpr int kConverterVersion = 13;  // 13: Rock Band's own show
// The same for Rock Band's songs only.
constexpr int kRockBandVersion = 2;  // 2: Rock Band's own face animation
// World Tour: Definitive Edition's songs have their own converter (wtde_song.h) and measure of their loudness, and their
// own numbers for them: a change in the ones above converts none of them again, nor the other way round.
constexpr int kWtdeVersion = 1;
constexpr int kWtdeMeasureVersion = 1;
// A change in how a song's audio is measured (its length, loudness and limiter): the next scan offers to read every
// song's audio again. 1: BS.1770 over the whole song and a limiter (converter 8).
constexpr int kAudioMeasureVersion = 1;
// The first converter whose songs have audio_measure 1 without the line.
constexpr int kFirstConverterMeasured = 8;

// --- text -------------------------------------------------------------------------------------------------------------

std::string Utf8Of(const fs::path& p) {
  const std::u8string s = p.u8string();
  return std::string(s.begin(), s.end());
}

fs::path PathOf(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

std::wstring WideOf(std::string_view utf8) {
  if (utf8.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), w.data(), n);
  return w;
}

std::string NarrowOf(std::wstring_view w) {
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(size_t(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}

std::string LowerAscii(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string_view Trim(std::string_view s) {
  while (!s.empty() && (uint8_t(s.front()) <= ' ')) s.remove_prefix(1);
  while (!s.empty() && (uint8_t(s.back()) <= ' ')) s.remove_suffix(1);
  return s;
}

// A song's text file as UTF-8: UTF-8 (with a mark or not), UTF-16 with its mark, else Windows-1252.
std::string TextOf(const Bytes& b) {
  if (b.size() >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) return std::string(b.begin() + 3, b.end());
  if (b.size() >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) || (b[0] == 0xFE && b[1] == 0xFF))) {
    std::wstring w;
    const bool little = b[0] == 0xFF;
    for (size_t i = 2; i + 1 < b.size(); i += 2) w += wchar_t(little ? b[i] | b[i + 1] << 8 : b[i] << 8 | b[i + 1]);
    return NarrowOf(w);
  }
  const char* data = reinterpret_cast<const char*>(b.data());
  if (b.empty() || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, int(b.size()), nullptr, 0) > 0) {
    return std::string(b.begin(), b.end());
  }
  const int n = MultiByteToWideChar(1252, 0, data, int(b.size()), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(1252, 0, data, int(b.size()), w.data(), n);
  return NarrowOf(w);
}

Bytes ReadBytes(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error("could not be opened");
  return Bytes(std::istreambuf_iterator<char>(in), {});
}

template <typename F>
void EachLine(std::string_view text, F&& f) {
  for (size_t at = 0; at <= text.size();) {
    size_t end = text.find('\n', at);
    if (end == std::string_view::npos) end = text.size();
    f(Trim(text.substr(at, end - at)));
    at = end + 1;
  }
}

// A song.ini's text as it is shown: without Clone Hero's markup (<color=#...>, <b>).
std::string Plain(std::string_view s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '<') {
      const size_t end = s.find('>', i);
      if (end != std::string_view::npos) {
        i = end;
        continue;
      }
    }
    if (uint8_t(s[i]) >= ' ') out += s[i];
  }
  return std::string(Trim(out));
}

// The first whole number in `s`, or `fallback`.
int Number(const std::string& s, int fallback) {
  for (size_t i = 0; i < s.size(); ++i) {
    if (std::isdigit(static_cast<unsigned char>(s[i]))) {
      const bool minus = i > 0 && s[i - 1] == '-';
      const long long v = std::strtoll(s.c_str() + i, nullptr, 10);
      if (v > 2000000000) return fallback;
      return int(minus ? -v : v);
    }
  }
  return fallback;
}

using Ini = std::unordered_map<std::string, std::string>;  // the keys in lower case

Ini ReadIni(const FileSpan& file) {
  Ini out;
  EachLine(TextOf(ReadSpan(file, size_t(1) << 20)), [&](std::string_view line) {
    if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') return;
    const size_t eq = line.find('=');
    if (eq == std::string_view::npos) return;
    out[LowerAscii(std::string(Trim(line.substr(0, eq))))] = std::string(Trim(line.substr(eq + 1)));
  });
  return out;
}

std::string Get(const Ini& ini, const char* key) {
  const auto it = ini.find(key);
  return it == ini.end() ? std::string() : it->second;
}

uint64_t Fnv(uint64_t h, const void* data, size_t size) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < size; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
  return h;
}
constexpr uint64_t kFnvStart = 0xCBF29CE484222325ull;

std::string Hex16(uint64_t v) {
  char s[24];
  std::snprintf(s, sizeof s, "%016llx", static_cast<unsigned long long>(v));
  return s;
}

// --- the chart (ch_chart.py) --------------------------------------------------------------------------------------------

// read_chart: the sections' lines as (tick, value); [Song]'s as they are.
struct Chart {
  std::unordered_map<std::string, std::vector<std::pair<int64_t, std::string>>> tracks;
  Ini song;
};

Chart ReadChart(std::string_view text) {
  Chart chart;
  std::string section;
  EachLine(text, [&](std::string_view line) {
    if (line.size() >= 2 && line.front() == '[' && line.back() == ']') {
      section = std::string(line.substr(1, line.size() - 2));
      if (section != "Song") chart.tracks[section].clear();
      return;
    }
    const size_t eq = line.find('=');
    if (section.empty() || eq == std::string_view::npos) return;
    const std::string key(Trim(line.substr(0, eq)));
    const std::string value(Trim(line.substr(eq + 1)));
    if (section == "Song") {
      std::string_view v = value;
      if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
      chart.song[LowerAscii(key)] = std::string(v);
      return;
    }
    char* end = nullptr;
    const long long tick = std::strtoll(key.c_str(), &end, 10);
    if (end == key.c_str() || tick < 0) return;
    chart.tracks[section].emplace_back(tick, value);
  });
  return chart;
}

std::vector<std::string> Words(std::string_view s) {
  std::vector<std::string> out;
  for (size_t i = 0; i < s.size();) {
    while (i < s.size() && uint8_t(s[i]) <= ' ') ++i;
    size_t end = i;
    while (end < s.size() && uint8_t(s[end]) > ' ') ++end;
    if (end > i) out.emplace_back(s.substr(i, end - i));
    i = end;
  }
  return out;
}

// A tempo: from `tick`, a beat lasts num / den milliseconds (a .chart's 60,000,000 / thousandths of a beat a minute; a
// .mid's microseconds / 1000).
struct Tempo {
  int64_t tick = 0;
  double num = 60000000.0, den = 120000.0;
  double start = 0.0;
};
struct Signature {
  int64_t tick;
  int beats, unit;
};

// TempoMap: ticks to milliseconds. `shift` (ms): where tick 0 is in the audio. The last of two tempos at a tick rules.
class TempoMap {
 public:
  TempoMap(int resolution, std::vector<Tempo> tempos, double shift)
      : res_(resolution), shift_(shift), tempos_(std::move(tempos)) {
    std::stable_sort(tempos_.begin(), tempos_.end(), [](const Tempo& a, const Tempo& b) { return a.tick < b.tick; });
    if (tempos_.empty() || tempos_.front().tick > 0) tempos_.insert(tempos_.begin(), Tempo{});
    double ms = 0.0;
    for (size_t i = 0; i < tempos_.size(); ++i) {
      if (i) {
        const Tempo& before = tempos_[i - 1];
        ms += double(tempos_[i].tick - before.tick) * before.num / before.den / res_;
      }
      tempos_[i].start = ms;
    }
  }
  double Ms(int64_t tick) const {
    const Tempo& t = At(tick);
    return t.start + double(tick - t.tick) * t.num / t.den / res_ + shift_;
  }
  double BeatMs(int64_t tick) const {
    const Tempo& t = At(tick);
    return t.num / t.den;
  }
  int resolution() const { return res_; }

 private:
  const Tempo& At(int64_t tick) const {
    auto it = std::upper_bound(tempos_.begin(), tempos_.end(), tick,
                               [](int64_t t, const Tempo& x) { return t < x.tick; });
    return it == tempos_.begin() ? *it : *std::prev(it);
  }
  int res_;
  double shift_;
  std::vector<Tempo> tempos_;
};

struct Note {
  int64_t tick = 0;
  uint32_t frets = 0;  // bits 0-4, 7 the open note; the drums': DrumTrack's
  int64_t length = 0;
  bool hopo = false, tap = false;
};

struct Track {
  std::vector<Note> notes;
  std::vector<std::pair<int64_t, int64_t>> star;
};

// A part: each difficulty it has notes in.
using Part = std::array<std::optional<Track>, 4>;
bool Any(const Part& p) {
  return std::any_of(p.begin(), p.end(), [](const std::optional<Track>& t) { return bool(t); });
}

// What a song's notes file says, a notes.chart's or a notes.mid's.
struct Source {
  int resolution = 192;
  std::vector<Tempo> tempos;
  std::vector<Signature> signatures;
  Part guitar, bass, drums;
  bool five_lanes = false;  // the drums': a Guitar Hero kit's, else four
  bool vocals = false;
  std::vector<std::pair<int64_t, DrumPiece>> hits;  // the drums' hardest difficulty, in order
  std::vector<std::pair<int64_t, std::string>> sections;
  struct Sung {
    int64_t tick = 0, end = 0;  // end 0: not said
    std::string text;
  };
  std::vector<Sung> lyrics;  // in order, for the singer's mouth and the show
  // The singer's part (vocal_chart.h), in ticks.
  struct SungNote {
    int64_t tick = 0, end = 0;
    int pitch = 0;
  };
  struct {
    std::vector<SungNote> notes;
    std::vector<std::pair<int64_t, std::string>> texts;  // the lyric events, as written
    std::vector<std::pair<int64_t, int64_t>> phrases, star;
  } sing;
  // The others who sing: the second and the third voice, and when the guitarist, the bassist and the drummer sing along.
  // `told`: the song says when somebody does.
  std::array<std::vector<Sung>, 2> harmonies;
  std::array<std::vector<std::pair<int64_t, int64_t>>, 3> along;
  bool told = false;
  // Rock Band's performance (rb_performance.h), by the tracks' names: from, to and the note; the texts.
  struct Acts {
    std::vector<std::tuple<int64_t, int64_t, int>> notes;
    std::vector<std::pair<int64_t, std::string>> texts;
  };
  std::map<std::string, Acts> performance;
  Ini song;  // a .chart's [Song]
};

int Count(uint32_t bits) {
  int n = 0;
  for (; bits; bits &= bits - 1) ++n;
  return n;
}

// track_groups and resolve.
Track ReadTrack(const std::vector<std::pair<int64_t, std::string>>& lines, int threshold, int64_t cutoff) {
  struct Group {
    uint32_t frets = 0;
    int64_t length = 0;
    bool forced = false, tap = false;
  };
  std::map<int64_t, Group> by;
  Track track;
  for (const auto& [tick, value] : lines) {
    const std::vector<std::string> p = Words(value);
    if (p.size() < 3) continue;
    const int n = std::atoi(p[1].c_str());
    const int64_t length = std::max<int64_t>(0, std::strtoll(p[2].c_str(), nullptr, 10));
    if (p[0] == "N") {
      Group& g = by[tick];
      if ((n >= 0 && n <= 4) || n == 7) {
        g.frets |= 1u << n;
        g.length = std::max(g.length, length);
      } else if (n == 5) {
        g.forced = true;
      } else if (n == 6) {
        g.tap = true;
      }
    } else if (p[0] == "S" && n == 2) {
      track.star.emplace_back(tick, length);
    }
  }
  const Note* last = nullptr;
  track.notes.reserve(by.size());
  for (const auto& [tick, g] : by) {
    if (!g.frets) continue;
    const bool chord = Count(g.frets) > 1;
    const bool natural = last && tick - last->tick <= threshold && !chord && last->frets != g.frets;
    Note n;
    n.tick = tick;
    n.frets = g.frets;
    n.length = g.length <= cutoff ? 0 : g.length;
    n.hopo = natural != g.forced;
    n.tap = g.tap;
    track.notes.push_back(n);
    last = &track.notes.back();
  }
  return track;
}

// A difficulty's drums. `lanes`: the hits as a .chart numbers them (0 the kick, 1 to 3 the red, yellow and blue, 4 the
// green, or the orange of five lanes, 5 the green, 32 the second kick). The notes' bits: the game's (0 green, 1 red, 2
// yellow, 3 blue, 4 orange), 5 the kick, 6 the second one.
Track DrumTrack(const std::vector<std::pair<int64_t, int>>& lanes, bool five) {
  std::map<int64_t, uint32_t> by;
  for (const auto& [tick, lane] : lanes) {
    uint32_t bit = 0;
    switch (lane) {
      case 0: bit = 0x20; break;
      case 1: bit = 0x02; break;
      case 2: bit = 0x04; break;
      case 3: bit = 0x08; break;
      case 4: bit = five ? 0x10 : 0x01; break;
      case 5: bit = 0x01; break;
      case 32: bit = 0x40; break;
      default: continue;
    }
    by[tick] |= bit;
  }
  Track track;
  for (const auto& [tick, bits] : by) {
    Note n;
    n.tick = tick;
    n.frets = bits & 0x20 ? bits & ~0x40u : bits;
    track.notes.push_back(n);
  }
  return track;
}

// Whether a song's drums are five lanes: song.ini says so, or some of its notes are the fifth's (a stray one does not
// make it five).
bool FiveLanes(const Ini& ini, int fifth) {
  const std::string told = LowerAscii(Get(ini, "five_lane_drums"));
  return told == "true" || told == "1" || (told.empty() && fifth > 8);
}

int64_t Round(double x) { return int64_t(std::nearbyint(x)); }  // to even, as Python's round

struct Section {
  CustomSection s;
  void U32(uint32_t v) { gh::AppendBE32(s.data, v); }
  void U16(uint32_t v) {
    s.data.push_back(uint8_t(v >> 8));
    s.data.push_back(uint8_t(v));
  }
  void U8(uint32_t v) { s.data.push_back(uint8_t(v)); }
};

// instrument_records: the notes as the game's. Bits 0-4 the frets, 5 the open note, 6 HOPO. A note without a sustain
// is a quarter of a beat long, or less when the next comes sooner. The accent byte: a sustained note and the notes that
// start during it are a passage; each clears from 0x1F the passage's frets other than its own (the disc's own rule, all
// of its guitar and bass notes; without it a chord played over a held note ends the hold).
CustomSection Instrument(const std::vector<Note>& notes, const TempoMap& map) {
  struct Record {
    int64_t t, length;
    uint32_t bits, clear;
  };
  std::vector<Record> recs;
  recs.reserve(notes.size());
  for (size_t i = 0; i < notes.size(); ++i) {
    const Note& n = notes[i];
    const double t = map.Ms(n.tick);
    uint32_t bits = (n.frets & 0x1F) | (n.frets & 0x80 ? 0x20 : 0);
    if (n.hopo || n.tap) bits |= 0x40;  // the disc's notes in a tapping span carry the HOPO bit too
    double length;
    if (n.length > 0) {
      length = map.Ms(n.tick + n.length) - t;
    } else {
      length = map.BeatMs(n.tick) / 4;
      if (i + 1 < notes.size()) length = std::min(length, map.Ms(notes[i + 1].tick) - t - 1);
    }
    recs.push_back({Round(t), std::clamp<int64_t>(Round(length), 1, 0xFFFF), bits, 0});
  }
  for (size_t j = 0; j < recs.size(); ++j) {
    size_t end = j + 1;
    uint32_t frets = recs[j].bits & 0x1F;
    while (end < recs.size() && recs[end].t < recs[j].t + recs[j].length) frets |= recs[end++].bits & 0x1F;
    if (end - j < 2) continue;
    for (size_t k = j; k < end; ++k) recs[k].clear |= frets & ~recs[k].bits & 0x1F;
  }
  Section out;
  out.s.type = "gh5_instrument_note";
  out.s.size = 8;
  for (const Record& r : recs) {
    if (r.t < 0) continue;
    out.U32(uint32_t(r.t));
    out.U16(uint32_t(r.length));
    out.U8(r.bits);
    out.U8(0x1F & ~r.clear);
  }
  return std::move(out.s);
}

// The drums' notes as the game's: on Expert nine bytes, the normal kick with both kicks' bits and the second pedal's with
// its own only; in the other difficulties one kick's. Short, as the disc's.
CustomSection Drums(const std::vector<Note>& notes, const TempoMap& map, bool expert) {
  Section out;
  out.s.type = expert ? "gh6_expert_drum_note" : "gh5_instrument_note";
  out.s.size = expert ? 9 : 8;
  for (size_t i = 0; i < notes.size(); ++i) {
    const double t = map.Ms(notes[i].tick);
    uint32_t bits = notes[i].frets;
    if (expert) {
      if (bits & 0x20) bits |= 0x40;
    } else {
      bits &= ~0x40u;
    }
    if (!bits || Round(t) < 0) continue;
    double length = std::min(map.BeatMs(notes[i].tick) / 8, 100.0);
    if (i + 1 < notes.size()) length = std::min(length, map.Ms(notes[i + 1].tick) - t - 1);
    out.U32(uint32_t(Round(t)));
    out.U16(uint32_t(std::clamp<int64_t>(Round(length), 1, 100)));
    out.U8(bits);
    out.U8(0);               // the accents
    if (expert) out.U8(0);   // the ghost notes
  }
  return std::move(out.s);
}

CustomSection StarPower(const std::vector<std::pair<int64_t, int64_t>>& star, const TempoMap& map) {
  Section out;
  out.s.type = "gh5_star_note";
  out.s.size = 6;
  for (const auto& [tick, length] : star) {
    const int64_t t = Round(map.Ms(tick));
    if (t < 0) continue;
    out.U32(uint32_t(t));
    out.U16(uint32_t(std::clamp<int64_t>(Round(map.Ms(tick + length) - map.Ms(tick)), 0, 0xFFFF)));
  }
  return std::move(out.s);
}

// tap_spans: a run of tap notes is a span from the first's start to the last's end, before the note after it (which is
// no tap: the game takes every note of a span as one). An open note is never in one: the game draws an open tap with its
// missing picture's (a puff of smoke). It stays a HOPO.
CustomSection Tapping(const std::vector<Note>& notes, const TempoMap& map) {
  Section out;
  out.s.type = "gh5_tapping_note";
  out.s.size = 8;
  std::vector<const Note*> run;
  auto close = [&](const Note* after) {
    if (run.empty()) return;
    const double a = map.Ms(run.front()->tick);
    const Note& last = *run.back();
    double b = map.Ms(last.tick + std::max<int64_t>(last.length, map.resolution() / 4));
    if (after) b = std::max(a + 1.0, std::min(b, map.Ms(after->tick) - 2.0));
    if (a >= 0) {
      out.U32(uint32_t(Round(a)));
      out.U32(uint32_t(Round(b - a)));
    }
    run.clear();
  };
  for (const Note& n : notes) {
    const bool tap = n.tap && !(n.frets & 0x80);
    if (tap && (run.empty() || n.tick - run.back()->tick <= int64_t(map.resolution()) * 2)) {
      run.push_back(&n);
      continue;
    }
    close(&n);
    if (tap) run.push_back(&n);
  }
  close(nullptr);
  return std::move(out.s);
}

constexpr const char* kDiffs[] = {"easy", "medium", "hard", "expert"};
constexpr const char* kChartDiffs[] = {"Easy", "Medium", "Hard", "Expert"};

struct Converted {
  CustomSong song;
  uint32_t parts = 0;
  double guitar_rate = 0, bass_rate = 0, drums_rate = 0;  // the hardest difficulty's notes a second
  bool double_kick = false;                               // the drums have the second pedal's notes
  double vocals_rate = 0;                                 // the singer's notes a second of singing
  std::string vocals_why;                                 // why the song has no vocals
  bool own_face = false;                                  // the singer's face is Rock Band's own
  size_t notes_cut = 0;                                   // notes past kMaxTrackNotes left out (CapNotes)
  std::map<std::string, CustomSection> whole;             // the sections CapNotes cut, as they were
};

// E "section <name>" (or "[section <name>]"), its name, or nothing.
std::optional<std::string> SectionEvent(std::string_view value) {
  if (value.empty() || value[0] != 'E') return std::nullopt;
  value = Trim(value.substr(1));
  if (value.size() < 2 || value.front() != '"' || value.back() != '"') return std::nullopt;
  value = value.substr(1, value.size() - 2);
  if (value.size() >= 2 && value.front() == '[' && value.back() == ']') value = value.substr(1, value.size() - 2);
  constexpr std::string_view kSection = "section ";
  if (value.substr(0, kSection.size()) != kSection) return std::nullopt;
  std::string name(value.substr(kSection.size()));
  std::replace(name.begin(), name.end(), '_', ' ');
  return std::string(Trim(name));
}

// E "<text>"'s text, or nothing.
std::optional<std::string_view> TextEvent(std::string_view value) {
  if (value.empty() || value[0] != 'E') return std::nullopt;
  value = Trim(value.substr(1));
  if (value.size() < 2 || value.front() != '"' || value.back() != '"') return std::nullopt;
  return value.substr(1, value.size() - 2);
}

// The lyrics among the texts of a song's events: "lyric Hel-", and "phrase_end" the end of the one before. A "+"
// is the one before held on.
void AddLyric(std::vector<Source::Sung>& lyrics, int64_t tick, int64_t end, std::string_view text) {
  if (Trim(text) == "+") {
    if (!lyrics.empty()) lyrics.back().end = std::max(lyrics.back().end, end ? end : tick);
    return;
  }
  lyrics.push_back({tick, end, std::string(Trim(text))});
}
void LyricEvent(std::vector<Source::Sung>& lyrics, int64_t tick, std::string_view text) {
  constexpr std::string_view kLyric = "lyric ";
  if (text.substr(0, kLyric.size()) == kLyric) {
    AddLyric(lyrics, tick, 0, text.substr(kLyric.size()));
  } else if (text == "phrase_end" && !lyrics.empty() && !lyrics.back().end && tick > lyrics.back().tick) {
    lyrics.back().end = tick;
  }
}

// The singer's words and phrases among a song's event texts (a .chart's [Events], a .mid's EVENTS): "lyric Hel-",
// "phrase_start" and "phrase_end".
void LyricTexts(std::vector<std::pair<int64_t, std::string>> texts, Source& out) {
  std::stable_sort(texts.begin(), texts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  constexpr std::string_view kLyric = "lyric ";
  const bool phrases = out.sing.phrases.empty();  // a part's own 105 / 106 rule over these
  int64_t open = -1;
  for (const auto& [tick, text] : texts) {
    if (text.compare(0, kLyric.size(), kLyric) == 0) {
      out.sing.texts.emplace_back(tick, text.substr(kLyric.size()));
    } else if (phrases && text == "phrase_start") {
      if (open >= 0 && tick > open) out.sing.phrases.emplace_back(open, tick);
      open = tick;
    } else if (phrases && text == "phrase_end" && open >= 0) {
      if (tick > open) out.sing.phrases.emplace_back(open, tick);
      open = -1;
    }
  }
  if (open >= 0 && !out.sing.texts.empty() && out.sing.texts.back().first >= open) {
    out.sing.phrases.emplace_back(open, out.sing.texts.back().first + out.resolution);
  }
}

// The sources' numbers of song.ini: the natural HOPO's distance in ticks (else the file kind's own) and the longest
// sustain Clone Hero drops.
int HopoThreshold(const Ini& ini, int res, int otherwise) {
  if (const int hopo = Number(Get(ini, "hopo_frequency"), 0); hopo > 0) return hopo;
  if (const std::string e = LowerAscii(Get(ini, "eighthnote_hopo")); e == "1" || e == "true") return 1 + res / 2;
  return otherwise;
}
int64_t SustainCutoff(const Ini& ini, int64_t otherwise) {
  const int n = Number(Get(ini, "sustain_cutoff_threshold"), -1);
  return n >= 0 ? n : otherwise;
}

// The drums' lanes as the kit's pieces. Lane 0 the kick, 1 the snare, 2 to 4 yellow, blue and green (five lanes: orange
// and green 4 and 5), 32 the second kick. `cymbal` (a lane at a time) where the chart tells cymbals from toms; where it
// does not, the yellow is the hi-hat, the green a crash when it comes with a kick (else the floor tom) and the blue the
// ride when it keeps time (else a tom).
struct DrumLane {
  int64_t tick;
  int lane;
  bool cymbal;
};
std::vector<std::pair<int64_t, DrumPiece>> KitPieces(std::vector<DrumLane> lanes, bool told, bool five, int res) {
  std::stable_sort(lanes.begin(), lanes.end(), [](const DrumLane& a, const DrumLane& b) { return a.tick < b.tick; });
  std::set<int64_t> kicks;
  std::vector<int64_t> blues, yellows;
  for (const DrumLane& l : lanes) {
    if (l.lane == 0 || l.lane == 32) kicks.insert(l.tick);
    if (l.lane == 3) blues.push_back(l.tick);
    if (l.lane == 2) yellows.push_back(l.tick);
  }
  auto around = [&](const std::vector<int64_t>& v, int64_t tick) {  // in the two beats before and after
    return std::upper_bound(v.begin(), v.end(), tick + 2 * res) - std::lower_bound(v.begin(), v.end(), tick - 2 * res);
  };
  std::vector<std::pair<int64_t, DrumPiece>> out;
  for (const DrumLane& l : lanes) {
    DrumPiece p;
    switch (l.lane) {
      case 0: p = DrumPiece::kKick; break;
      case 32: p = DrumPiece::kKickLeft; break;
      case 1: p = DrumPiece::kSnare; break;
      case 2: p = five || !told || l.cymbal ? DrumPiece::kHat : DrumPiece::kTom1; break;
      case 3:
        if (five) {
          p = DrumPiece::kTom1;
        } else if (told) {
          p = l.cymbal ? DrumPiece::kRide : DrumPiece::kTom2;
        } else {
          p = around(blues, l.tick) >= 4 && around(yellows, l.tick) <= 1 ? DrumPiece::kRide : DrumPiece::kTom1;
        }
        break;
      case 4:
        if (five) {
          p = DrumPiece::kCrash;
        } else if (told) {
          p = l.cymbal ? DrumPiece::kCrash : DrumPiece::kFloorTom;
        } else {
          p = kicks.count(l.tick) ? DrumPiece::kCrash : DrumPiece::kFloorTom;
        }
        break;
      case 5: p = DrumPiece::kFloorTom; break;
      default: continue;
    }
    out.emplace_back(l.tick, p);
  }
  return out;
}

// A notes.chart's.
Source ChartSource(const Chart& chart, const Ini& ini) {
  Source out;
  out.song = chart.song;
  out.resolution = std::clamp(Number(Get(chart.song, "resolution"), 192), 1, 100000);
  static const std::vector<std::pair<int64_t, std::string>> kNone;
  auto track = [&](const std::string& name) -> const std::vector<std::pair<int64_t, std::string>>& {
    const auto it = chart.tracks.find(name);
    return it == chart.tracks.end() ? kNone : it->second;
  };
  int first = 120000;  // thousandths of a beat a minute
  std::vector<std::pair<int64_t, int>> tempos;
  for (const auto& [tick, value] : track("SyncTrack")) {
    const std::vector<std::string> p = Words(value);
    if (p.size() < 2) continue;
    if (p[0] == "B") {
      const int bpm = std::atoi(p[1].c_str());
      if (bpm <= 0) continue;
      if (tick == 0) {
        first = bpm;
      } else {
        tempos.emplace_back(tick, bpm);
      }
    } else if (p[0] == "TS") {
      const int power = p.size() > 2 ? std::clamp(std::atoi(p[2].c_str()), 0, 7) : 2;
      out.signatures.push_back({tick, std::clamp(std::atoi(p[1].c_str()), 1, 255), 1 << power});
    }
  }
  std::sort(tempos.begin(), tempos.end());
  out.tempos.push_back({0, 60000000.0, double(first)});
  for (const auto& [tick, bpm] : tempos) out.tempos.push_back({tick, 60000000.0, double(bpm)});

  const int threshold = HopoThreshold(ini, out.resolution, int(65.0 / 192 * out.resolution));
  const int64_t cutoff = SustainCutoff(ini, 0);
  auto read = [&](const char* name) {
    Part part;
    for (int d = 0; d < 4; ++d) {
      Track t = ReadTrack(track(std::string(kChartDiffs[d]) + name), threshold, cutoff);
      if (!t.notes.empty()) part[size_t(d)] = std::move(t);
    }
    return part;
  };
  out.guitar = read("Single");
  out.bass = read("DoubleBass");
  if (!Any(out.bass)) out.bass = read("DoubleRhythm");
  for (int d = 3; d >= 0 && out.hits.empty(); --d) {
    std::vector<DrumLane> lanes;
    std::set<std::pair<int64_t, int>> cymbals;
    bool five = false;
    for (const auto& [tick, value] : track(std::string(kChartDiffs[d]) + "Drums")) {
      const std::vector<std::string> p = Words(value);
      if (p.size() < 2 || p[0] != "N") continue;
      const int n = std::atoi(p[1].c_str());
      if (n >= 66 && n <= 68) cymbals.emplace(tick, n - 64);
      if (n == 5) five = true;
      if ((n >= 0 && n <= 5) || n == 32) lanes.push_back({tick, n, false});
    }
    for (DrumLane& l : lanes) l.cymbal = cymbals.count({l.tick, l.lane}) != 0;
    // A stray note 5 in a four-lane chart does not make it five.
    five = five && cymbals.empty() &&
           std::count_if(lanes.begin(), lanes.end(), [](const DrumLane& l) { return l.lane == 5; }) > 8;
    out.hits = KitPieces(std::move(lanes), !cymbals.empty(), five, out.resolution);
  }
  {
    int fifth = 0;
    bool told = false;  // cymbals told from toms: four lanes
    std::vector<std::pair<int64_t, int>> lanes[4];
    std::vector<std::pair<int64_t, int64_t>> star[4];
    for (int d = 0; d < 4; ++d) {
      for (const auto& [tick, value] : track(std::string(kChartDiffs[d]) + "Drums")) {
        const std::vector<std::string> p = Words(value);
        if (p.size() < 2) continue;
        const int n = std::atoi(p[1].c_str());
        if (p[0] == "N") {
          if ((n >= 0 && n <= 5) || n == 32) lanes[d].emplace_back(tick, n);
          if (n == 5) ++fifth;
          if (n >= 66 && n <= 68) told = true;
        } else if (p[0] == "S" && n == 2 && p.size() > 2) {
          star[d].emplace_back(tick, std::max<int64_t>(0, std::strtoll(p[2].c_str(), nullptr, 10)));
        }
      }
    }
    out.five_lanes = FiveLanes(ini, told ? 0 : fifth);
    for (int d = 0; d < 4; ++d) {
      Track t = DrumTrack(lanes[d], out.five_lanes);
      t.star = std::move(star[d]);
      if (!t.notes.empty()) out.drums[size_t(d)] = std::move(t);
    }
  }
  std::vector<std::pair<int64_t, std::string>> texts;
  for (const auto& [tick, value] : track("Events")) {
    if (std::optional<std::string> name = SectionEvent(value)) out.sections.emplace_back(tick, std::move(*name));
    if (std::optional<std::string_view> text = TextEvent(value)) {
      LyricEvent(out.lyrics, tick, *text);
      texts.emplace_back(tick, *text);
    }
  }
  std::stable_sort(out.lyrics.begin(), out.lyrics.end(), [](const auto& a, const auto& b) { return a.tick < b.tick; });
  LyricTexts(texts, out);
  return out;
}

// --- notes.mid ---------------------------------------------------------------------------------------------------------
// Rock Band's and Guitar Hero's MIDI as Clone Hero reads it (scan-chart's midi-file-parser.ts, MIT): a track a part,
// its notes by their number (a difficulty's green at 60, 72, 84, 96; the open note under it in a track that says
// ENHANCED_OPENS; force HOPO and force strum over its orange), and the modifiers that hold over the notes under them:
// 104 tap, Phase Shift's SysEx open and tap; 116 star power.

struct MidiEvent {
  int64_t tick = 0;
  uint8_t kind = 0;  // 0x90 a note on, 0x80 a note off, 0xF0 a SysEx, else a meta event's type
  uint8_t note = 0, channel = 0;
  std::span<const uint8_t> data;
};
using MidiTrack = std::vector<MidiEvent>;

std::vector<MidiTrack> ReadMidi(const Bytes& b, int& resolution) {
  auto u32 = [&](size_t at) { return uint32_t(b[at]) << 24 | b[at + 1] << 16 | b[at + 2] << 8 | b[at + 3]; };
  if (b.size() < 14 || std::memcmp(b.data(), "MThd", 4) != 0 || u32(4) < 6) throw std::runtime_error("not a MIDI file");
  const int division = b[12] << 8 | b[13];
  if (!division || division & 0x8000) throw std::runtime_error("a MIDI file without ticks a beat");
  resolution = division;
  std::vector<MidiTrack> out;
  for (size_t at = 8 + size_t(u32(4)); at + 8 <= b.size();) {
    const bool is_track = std::memcmp(b.data() + at, "MTrk", 4) == 0;
    const size_t begin = at + 8;
    const size_t end = std::min(b.size(), begin + size_t(u32(at + 4)));
    at = begin + size_t(u32(at + 4));
    if (!is_track) continue;
    MidiTrack track;
    size_t i = begin;
    bool whole = true;
    auto byte = [&]() -> uint8_t {
      if (i >= end) {
        whole = false;
        return 0;
      }
      return b[i++];
    };
    auto length = [&]() -> size_t {
      size_t v = 0;
      for (int n = 0; n < 4; ++n) {
        const uint8_t c = byte();
        v = v << 7 | (c & 0x7F);
        if (!(c & 0x80)) break;
      }
      return v;
    };
    auto block = [&]() -> std::span<const uint8_t> {
      const size_t n = length();
      if (!whole || n > end - i) {
        whole = false;
        return {};
      }
      const std::span<const uint8_t> d(b.data() + i, n);
      i += n;
      return d;
    };
    int64_t tick = 0;
    uint8_t status = 0;
    // A track cut short keeps what it had.
    while (whole && i < end) {
      tick += int64_t(length());
      const uint8_t first = byte();
      if (!whole) break;
      MidiEvent e;
      e.tick = tick;
      if (first == 0xFF) {
        e.kind = byte();
        e.data = block();
        if (!whole || e.kind == 0x2F) break;
        if (e.kind < 0x80) track.push_back(e);
        continue;
      }
      if (first == 0xF0 || first == 0xF7) {
        e.kind = 0xF0;
        e.data = block();
        if (whole) track.push_back(e);
        continue;
      }
      uint8_t a = first;
      if (first & 0x80) {
        status = first;
        a = byte();
      }
      if (status < 0x80 || status >= 0xF0) {
        whole = false;
        break;
      }
      const uint8_t type = status & 0xF0;
      const uint8_t v = type == 0xC0 || type == 0xD0 ? 0 : byte();
      if (!whole) break;
      if (type == 0x90 || type == 0x80) {
        e.kind = type == 0x90 && v ? 0x90 : 0x80;
        e.note = a & 0x7F;
        e.channel = status & 0x0F;
        track.push_back(e);
      }
    }
    out.push_back(std::move(track));
  }
  return out;
}

std::string MidiText(const MidiEvent& e) {
  return std::string(Trim(TextOf(Bytes(e.data.begin(), e.data.end()))));
}

// A part's track: its four difficulties.
Part ReadMidiPart(const MidiTrack& events, const Ini& ini, int res) {
  struct Span {
    int64_t tick, length;
  };
  constexpr int64_t kOpenEnd = -1;
  // The notes by number; past them Phase Shift's SysEx ones, by difficulty: open 128 + d, tap 132 + d.
  std::array<std::vector<Span>, 136> spans;
  std::array<std::vector<std::pair<uint8_t, size_t>>, 136> open;  // begun and not ended: (channel, its place in spans)
  auto begin = [&](int key, uint8_t channel, int64_t tick) {
    open[size_t(key)].emplace_back(channel, spans[size_t(key)].size());
    spans[size_t(key)].push_back({tick, kOpenEnd});
  };
  auto finish = [&](int key, uint8_t channel, int64_t tick) {
    auto& waiting = open[size_t(key)];
    for (size_t i = waiting.size(); i-- > 0;) {
      if (waiting[i].first != channel) continue;
      Span& s = spans[size_t(key)][waiting[i].second];
      s.length = tick - s.tick;
      waiting.erase(waiting.begin() + std::ptrdiff_t(i));
      return;
    }
  };
  bool enhanced_opens = false;
  for (const MidiEvent& e : events) {
    if (e.kind == 0x90) {
      const int d = (e.note - 59) / 12;
      const bool below = e.note >= 59 && e.note <= 95 && (e.note - 59) % 12 == 0 && d < 4;
      if (below && !enhanced_opens) continue;  // a hand's animation, not an open note
      begin(e.note, e.channel, e.tick);
    } else if (e.kind == 0x80) {
      finish(e.note, e.channel, e.tick);
    } else if (e.kind == 0xF0) {
      const std::span<const uint8_t> x = e.data;
      if (x.size() < 7 || x[0] != 'P' || x[1] != 'S' || x[2] || x[3] || (x[5] != 1 && x[5] != 4)) continue;
      for (int d = 0; d < 4; ++d) {
        if (x[4] != 0xFF && x[4] != d) continue;
        const int key = (x[5] == 1 ? 128 : 132) + d;
        x[6] == 1 ? begin(key, 1, e.tick) : finish(key, 1, e.tick);
      }
    } else if (e.kind == 0x01 || e.kind == 0x05) {
      const std::string t = MidiText(e);
      if (t == "ENHANCED_OPENS" || t == "[ENHANCED_OPENS]") enhanced_opens = true;
    }
  }
  for (std::vector<Span>& list : spans) std::erase_if(list, [](const Span& s) { return s.length < 0; });

  // Star power: 116; in an older file, the solos' 103.
  const std::string multiplier = Get(ini, "multiplier_note");
  const bool solos = Number(multiplier, 0) == 103 || (Number(multiplier, 0) != 116 && spans[116].empty() && spans[103].size() > 1);
  const std::vector<Span>& star = spans[solos ? 103 : 116];
  const int threshold = HopoThreshold(ini, res, 1 + res / 3);
  const int64_t cutoff = SustainCutoff(ini, res / 3 + 1);

  Part part;
  for (int d = 0; d < 4; ++d) {
    const int green = 60 + 12 * d;
    struct Group {
      uint32_t frets = 0;
      int64_t length = 0;
    };
    std::map<int64_t, Group> by;
    for (int f = -1; f < 5; ++f) {
      for (const Span& s : spans[size_t(green + f)]) {
        Group& g = by[s.tick];
        g.frets |= f < 0 ? 0x80u : 1u << f;
        g.length = std::max(g.length, s.length);
      }
    }
    if (by.empty()) continue;
    // Whether a modifier's span holds at a tick, the ticks in order.
    struct Held {
      const std::vector<Span>* list;
      size_t next = 0;
      int64_t until = -1, at = -1;
      bool At(int64_t tick) {
        for (; next < list->size() && (*list)[next].tick <= tick; ++next) {
          const Span& s = (*list)[next];
          if (s.length == 0) {
            at = std::max(at, s.tick);
          } else {
            until = std::max(until, s.tick + s.length);
          }
        }
        return tick < until || tick == at;
      }
    };
    for (const int key : {green + 5, green + 6, 104, 128 + d, 132 + d}) {
      std::stable_sort(spans[size_t(key)].begin(), spans[size_t(key)].end(),
                       [](const Span& a, const Span& b) { return a.tick < b.tick; });
    }
    Held hopo{&spans[size_t(green + 5)]}, strum{&spans[size_t(green + 6)]}, tap{&spans[104]},
        ps_open{&spans[size_t(128 + d)]}, ps_tap{&spans[size_t(132 + d)]};
    Track track;
    for (const Span& s : star) track.star.emplace_back(s.tick, s.length);
    track.notes.reserve(by.size());
    const Note* last = nullptr;
    for (const auto& [tick, g] : by) {
      Note n;
      n.tick = tick;
      n.frets = ps_open.At(tick) ? 0x80u : g.frets;
      n.length = g.length <= cutoff ? 0 : g.length;
      const bool chord = Count(n.frets) > 1;
      // As a .chart's, and a note of the chord before it is strummed (the older games').
      const bool natural = last && tick - last->tick <= threshold && !chord && last->frets != n.frets &&
                           !(Count(last->frets) > 1 && (n.frets & last->frets) == n.frets);
      const bool force_hopo = hopo.At(tick), force_strum = strum.At(tick);
      const bool tap_all = tap.At(tick), tap_ps = ps_tap.At(tick);
      n.tap = tap_all || tap_ps;
      n.hopo = force_hopo || (!force_strum && natural);
      track.notes.push_back(n);
      last = &track.notes.back();
    }
    part[size_t(d)] = std::move(track);
  }
  return part;
}

// A notes.mid's.
Source MidiSource(const Bytes& file, const Ini& ini) {
  Source out;
  const std::vector<MidiTrack> tracks = ReadMidi(file, out.resolution);
  // A track's part: the first of its names that is one (some files have a stray name before it).
  static constexpr const char* kNames[] = {"PART GUITAR", "T1 GEMS", "PART BASS", "PART RHYTHM", "PART DRUMS",
                                           "PART VOCALS", "HARM1",   "HARM2",     "HARM3",       "PART HARM2",
                                           "PART HARM3",  "VENUE",   "EVENTS",    "JOHN",        "PAUL",
                                           "GEORGE",      "RINGO"};
  std::map<std::string, const MidiTrack*> named;
  for (const MidiTrack& t : tracks) {
    for (const MidiEvent& e : t) {
      if (e.tick) break;
      if (e.kind != 0x03) continue;
      const std::string name = MidiText(e);
      if (std::find(std::begin(kNames), std::end(kNames), name) == std::end(kNames)) continue;
      named.emplace(name, &t);
      break;
    }
  }
  if (!tracks.empty()) {
    for (const MidiEvent& e : tracks.front()) {
      if (e.kind == 0x51 && e.data.size() >= 3) {
        const int us = e.data[0] << 16 | e.data[1] << 8 | e.data[2];
        if (us > 0) out.tempos.push_back({e.tick, double(us), 1000.0});
      } else if (e.kind == 0x58 && e.data.size() >= 2 && e.data[0]) {
        out.signatures.push_back({e.tick, e.data[0], 1 << std::min<int>(e.data[1], 7)});
      }
    }
  }
  auto part = [&](const char* name) {
    const auto it = named.find(name);
    return it == named.end() ? Part{} : ReadMidiPart(*it->second, ini, out.resolution);
  };
  out.guitar = part("PART GUITAR");
  if (!Any(out.guitar)) out.guitar = part("T1 GEMS");
  out.bass = part("PART BASS");
  if (!Any(out.bass)) out.bass = part("PART RHYTHM");
  auto any_note = [&](const char* name, int from, int to) {
    const auto it = named.find(name);
    return it != named.end() && std::any_of(it->second->begin(), it->second->end(), [&](const MidiEvent& e) {
             return e.kind == 0x90 && e.note >= from && e.note <= to;
           });
  };
  if (const auto it = named.find("PART DRUMS"); it != named.end()) {
    // Each difficulty's lanes from 60, 72, 84 and 96; 95 the second kick.
    std::vector<std::pair<int64_t, int>> lanes[4];
    std::vector<std::pair<int64_t, int64_t>> star, solos;
    int64_t star_begun = -1, solo_begun = -1;
    int fifth = 0;
    bool told = false;
    for (const MidiEvent& e : *it->second) {
      if (e.kind != 0x90 && e.kind != 0x80) continue;
      if (e.note == 116 || e.note == 103) {
        int64_t& begun = e.note == 116 ? star_begun : solo_begun;
        if (e.kind == 0x90) {
          begun = e.tick;
        } else if (begun >= 0) {
          (e.note == 116 ? star : solos).emplace_back(begun, e.tick - begun);
          begun = -1;
        }
      }
      if (e.kind != 0x90) continue;
      if (e.note >= 110 && e.note <= 112) told = true;
      if (e.note == 95) lanes[3].emplace_back(e.tick, 32);
      if (e.note < 60 || e.note > 101) continue;
      const int lane = (e.note - 60) % 12;
      if (lane > 5) continue;
      if (lane == 5) ++fifth;
      lanes[(e.note - 60) / 12].emplace_back(e.tick, lane);
    }
    // As the guitar's (ReadMidiPart): in an older file the solos' note is star power's.
    const int multiplier = Number(Get(ini, "multiplier_note"), 0);
    if (multiplier == 103 || (multiplier != 116 && star.empty() && solos.size() > 1)) star = solos;
    out.five_lanes = FiveLanes(ini, told ? 0 : fifth);
    for (int d = 0; d < 4; ++d) {
      Track t = DrumTrack(lanes[d], out.five_lanes);
      t.star = star;
      if (!t.notes.empty()) out.drums[size_t(d)] = std::move(t);
    }
  }
  if (const auto it = named.find("PART DRUMS"); Any(out.drums) && it != named.end()) {
    // Expert's lanes from 96 (95 the second kick); 110 to 112 over a lane make it a tom.
    std::vector<std::pair<int64_t, int64_t>> toms[3];
    int64_t begun[3] = {-1, -1, -1};
    std::vector<DrumLane> lanes;
    bool five = false;
    for (const MidiEvent& e : *it->second) {
      if (e.note >= 110 && e.note <= 112 && (e.kind == 0x90 || e.kind == 0x80)) {
        int64_t& b = begun[e.note - 110];
        if (e.kind == 0x90) {
          b = e.tick;
        } else if (b >= 0) {
          toms[e.note - 110].emplace_back(b, e.tick);
          b = -1;
        }
      }
      if (e.kind != 0x90 || e.note < 95 || e.note > 101) continue;
      if (e.note == 101) five = true;
      lanes.push_back({e.tick, e.note == 95 ? 32 : e.note - 96, true});
    }
    const bool told = !toms[0].empty() || !toms[1].empty() || !toms[2].empty() ||
                      LowerAscii(Get(ini, "pro_drums")) == "true" || Get(ini, "pro_drums") == "1";
    for (DrumLane& l : lanes) {
      if (l.lane < 2 || l.lane > 4) continue;
      for (const auto& [a, b] : toms[l.lane - 2]) l.cymbal &= !(l.tick >= a && l.tick < std::max(b, a + 1));
    }
    out.hits = KitPieces(std::move(lanes), told, five, out.resolution);
  }
  // The singer's part: PART VOCALS, else HARM1 (the first that has sung notes, else the first that has words).
  const MidiTrack* voice = nullptr;
  auto words = [](const MidiEvent& e) {
    if (e.kind != 0x01 && e.kind != 0x05) return false;
    const std::string t = MidiText(e);
    return !t.empty() && t[0] != '[';  // the band's: [play]
  };
  for (const bool sung : {true, false}) {
    for (const char* name : {"PART VOCALS", "HARM1"}) {
      const auto it = named.find(name);
      if (voice || it == named.end()) continue;
      if (sung ? any_note(name, 36, 84) : std::any_of(it->second->begin(), it->second->end(), words)) voice = it->second;
    }
  }
  // The others' voices, each lyric as long as its note.
  for (size_t v = 0; v < 2; ++v) {
    for (const char* name : {v ? "HARM3" : "HARM2", v ? "PART HARM3" : "PART HARM2"}) {
      const auto it = named.find(name);
      if (it == named.end() || !out.harmonies[v].empty()) continue;
      out.told = true;
      std::map<int64_t, int64_t> ends;
      std::array<int64_t, 128> begun;
      begun.fill(-1);
      for (const MidiEvent& e : *it->second) {
        if ((e.kind != 0x90 && e.kind != 0x80) || e.note < 36 || e.note > 84) continue;
        if (e.kind == 0x90) {
          begun[e.note] = e.tick;
        } else if (begun[e.note] >= 0) {
          ends[std::exchange(begun[e.note], -1)] = e.tick;
        }
      }
      for (const MidiEvent& e : *it->second) {
        if (!words(e)) continue;
        if (const auto end = ends.find(e.tick); end != ends.end()) AddLyric(out.harmonies[v], e.tick, end->second, MidiText(e));
      }
    }
  }
  for (const char* name :
       {"VENUE", "PART GUITAR", "PART BASS", "PART DRUMS", "PART VOCALS", "JOHN", "PAUL", "GEORGE", "RINGO"}) {
    const auto it = named.find(name);
    if (it == named.end()) continue;
    Source::Acts& acts = out.performance[name];
    std::array<int64_t, 128> begun;
    begun.fill(-1);
    const int most = std::string_view(name) == "VENUE" ? 127 : 59;  // the chart's own notes over it
    for (const MidiEvent& e : *it->second) {
      if ((e.kind == 0x90 || e.kind == 0x80) && e.note >= 24 && e.note <= most) {
        int64_t& from = begun[e.note];
        if (e.kind == 0x90) {
          if (from < 0) from = e.tick;
        } else if (from >= 0) {
          acts.notes.emplace_back(std::exchange(from, -1), e.tick, e.note);
        }
      } else if (e.kind == 0x01 || e.kind == 0x05) {
        const std::string whole = MidiText(e);
        std::string_view t = Trim(whole);
        if (t.size() >= 2 && t.front() == '[' && t.back() == ']') t = t.substr(1, t.size() - 2);
        acts.texts.emplace_back(e.tick, std::string(t));
      }
    }
    std::sort(acts.notes.begin(), acts.notes.end());
  }
  // Rock Band's marks of who sings along: 87 the guitarist, 85 the bassist, 86 the drummer.
  if (const auto it = named.find("VENUE"); it != named.end()) {
    static constexpr int kMarks[] = {87, 85, 86};
    for (size_t who = 0; who < 3; ++who) {
      int64_t begun = -1;
      for (const MidiEvent& e : *it->second) {
        if ((e.kind != 0x90 && e.kind != 0x80) || e.note != kMarks[who]) continue;
        if (e.kind == 0x90) {
          if (begun < 0) begun = e.tick;
        } else if (begun >= 0) {
          out.along[who].emplace_back(begun, e.tick);
          begun = -1;
        }
      }
    }
  }
  // Its notes, its phrases (105 and 106), its overdrive (116), and its lyrics, each as long as the note it starts with
  // (the mouth's and the show's).
  if (voice) {
    std::map<int64_t, int64_t> ends;  // a sung note's start: its end
    std::array<int64_t, 128> begun;
    begun.fill(-1);
    for (const MidiEvent& e : *voice) {
      if (e.kind != 0x90 && e.kind != 0x80) continue;
      if (e.kind == 0x90) {
        if (begun[e.note] < 0) begun[e.note] = e.tick;
        continue;
      }
      const int64_t from = begun[e.note];
      begun[e.note] = -1;
      if (from < 0) continue;
      if (e.note >= 36 && e.note <= 84) {
        ends[from] = e.tick;
        out.sing.notes.push_back({from, e.tick, e.note});
      } else if (e.note == 105 || e.note == 106) {
        out.sing.phrases.emplace_back(from, e.tick);
      } else if (e.note == 116) {
        out.sing.star.emplace_back(from, e.tick);
      }
    }
    std::sort(out.sing.notes.begin(), out.sing.notes.end(),
              [](const Source::SungNote& a, const Source::SungNote& b) { return a.tick < b.tick; });
    std::sort(out.sing.phrases.begin(), out.sing.phrases.end());
    std::sort(out.sing.star.begin(), out.sing.star.end());
    for (const MidiEvent& e : *voice) {
      if (!words(e)) continue;
      const std::string t = MidiText(e);
      out.sing.texts.emplace_back(e.tick, t);
      const auto end = ends.find(e.tick);
      AddLyric(out.lyrics, e.tick, end == ends.end() ? 0 : end->second, t);
    }
  }
  out.vocals = !out.sing.notes.empty();
  const bool vocals_lyrics = !out.lyrics.empty();
  std::vector<std::pair<int64_t, std::string>> texts;  // EVENTS's, for a part without words
  if (const auto it = named.find("EVENTS"); it != named.end()) {
    for (const MidiEvent& e : *it->second) {
      if (e.kind < 0x01 || e.kind > 0x07 || e.kind == 0x03) continue;
      std::string t = MidiText(e);
      if (!vocals_lyrics) LyricEvent(out.lyrics, e.tick, t);
      texts.emplace_back(e.tick, t.size() >= 2 && t.front() == '[' && t.back() == ']' ? t.substr(1, t.size() - 2) : t);
      if (t.size() >= 2 && t.front() == '[' && t.back() == ']') t = t.substr(1, t.size() - 2);
      const bool practice = t.rfind("prc_", 0) == 0;  // Rock Band's: [prc_verse_1a]
      if (!practice && t.rfind("section ", 0) != 0 && t.rfind("section_", 0) != 0) continue;
      std::string name = t.substr(practice ? 4 : 8);
      std::replace(name.begin(), name.end(), '_', ' ');
      name = std::string(Trim(name));
      if (practice && !name.empty()) name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
      out.sections.emplace_back(e.tick, std::move(name));
    }
  }
  if (out.sing.texts.empty()) LyricTexts(std::move(texts), out);
  return out;
}

// convert.
// `heard`: the drummer's hits heard in the audio (drum_hits.h), for a chart without drums. `faces`: Rock Band's own
// animation of the singer's face (rb_face.h), The Beatles' of each of them. `rock_band`: the song says who sings.
Converted Convert(const Source& source, const Ini& ini, const std::string& id, int64_t length_ms,
                  const std::vector<std::pair<double, DrumPiece>>* heard = nullptr,
                  const std::vector<RockBandFace>& faces = {}, bool rock_band = false) {
  const int res = source.resolution;
  // Where tick 0 is in the audio: song.ini's delay (ms), else the chart's Offset (seconds), both added to the notes'
  // times (measured on a song with an Offset of 0.31: its notes meet the audio's attacks 0.30 s later).
  double shift = std::atof(Get(ini, "delay").c_str());
  if (shift == 0.0) shift = std::atof(Get(source.song, "offset").c_str()) * 1000.0;
  if (!(std::fabs(shift) < 600000.0)) shift = 0.0;
  const TempoMap map(res, source.tempos, shift);
  const Part& guitar = source.guitar;
  const Part& bass = source.bass;

  Converted out;
  out.song.id = id;
  if (Any(guitar)) out.parts |= kChartGuitar;
  if (Any(bass)) out.parts |= kChartBass;
  if (Any(source.drums)) out.parts |= kChartDrums;
  int64_t last_tick = 0;
  for (const auto& [tick, text] : source.sing.texts) last_tick = std::max(last_tick, tick);
  for (const Part* p : {&guitar, &bass, &source.drums}) {
    for (const auto& t : *p) {
      if (t) last_tick = std::max(last_tick, t->notes.back().tick + t->notes.back().length);
    }
  }
  for (const auto& [name, part, rate] : {std::tuple{"guitar", &guitar, &out.guitar_rate},
                                         std::tuple{"bass", &bass, &out.bass_rate},
                                         std::tuple{"drums", &source.drums, &out.drums_rate}}) {
    for (int d = 0; d < 4; ++d) {
      // A difficulty the chart lacks plays its Expert (Gustavo), else the hardest.
      const Track* t = nullptr;
      for (int from : {d, 3, 2, 1, 0}) {
        if (!t && (*part)[size_t(from)]) t = &*(*part)[size_t(from)];
      }
      if (!t) continue;
      const std::string key = std::string(name) + kDiffs[d];
      out.song.sections[key + "starpower"] = StarPower(t->star, map);
      if (part == &source.drums) {
        out.song.sections[key + "instrument"] = Drums(t->notes, map, d == 3);
        if (d == 3) {
          out.double_kick = std::any_of(t->notes.begin(), t->notes.end(), [](const Note& n) { return n.frets & 0x40; });
        }
      } else {
        out.song.sections[key + "instrument"] = Instrument(t->notes, map);
        out.song.sections[key + "tapping"] = Tapping(t->notes, map);
      }
      if (d == 3) {
        const double span = (map.Ms(t->notes.back().tick) - map.Ms(t->notes.front().tick)) / 1000.0;
        *rate = span > 1.0 ? double(t->notes.size()) / span : 1.0;
      }
      out.notes_cut += CapNotes(out.song.sections, key, &out.whole);
    }
  }

  // The beats: to the audio's end, and three seconds past the last note.
  const double end_ms = std::max(double(length_ms), map.Ms(last_tick) + 3000.0);
  std::vector<uint32_t> beats;
  Section fretbar;
  fretbar.s.type = "gh5_fretbar_note";
  fretbar.s.size = 4;
  if (map.Ms(0) >= 1.0) beats.push_back(0);  // the audio starts before tick 0
  for (int64_t tick = 0; beats.size() < 100000; tick += res) {
    const double ms = map.Ms(tick);
    if (ms > end_ms) break;
    if (Round(ms) >= 0) beats.push_back(uint32_t(Round(ms)));
  }
  for (uint32_t t : beats) fretbar.U32(t);
  out.song.sections["fretbar"] = std::move(fretbar.s);

  Section timesig;
  timesig.s.type = "gh5_timesig_note";
  timesig.s.size = 6;
  std::vector<Signature> signatures = source.signatures;
  if (signatures.empty()) signatures.push_back({0, 4, 4});
  for (const Signature& s : signatures) {
    timesig.U32(uint32_t(std::max<int64_t>(0, Round(map.Ms(s.tick)))));
    timesig.U8(uint32_t(s.beats));
    timesig.U8(uint32_t(s.unit));
  }
  out.song.sections["timesig"] = std::move(timesig.s);

  Section markers;
  markers.s.type = "gh5_marker_note";
  markers.s.size = 8;
  for (const auto& [tick, name] : source.sections) {
    const int64_t t = Round(map.Ms(tick));
    if (name.empty() || t < 0) continue;
    const std::wstring w = WideOf(name);
    const std::u16string text(w.begin(), w.end());
    out.song.section_names.push_back(text);
    markers.U32(uint32_t(t));
    markers.U32(CustomMarkerKey(text));
  }
  out.song.sections["guitarmarkers"] = std::move(markers.s);

  // The singer's part.
  VocalSource voice;
  for (const Source::SungNote& n : source.sing.notes) voice.notes.push_back({map.Ms(n.tick), map.Ms(n.end), n.pitch});
  for (const auto& [tick, text] : source.sing.texts) voice.texts.push_back({map.Ms(tick), text});
  for (const auto& [a, b] : source.sing.phrases) voice.phrases.push_back({map.Ms(a), map.Ms(b)});
  for (const auto& [a, b] : source.sing.star) voice.star.push_back({map.Ms(a), map.Ms(b)});
  voice.beats = beats;
  const bool animated = voice.notes.empty() && JoinLyricFrames(voice.texts, voice.phrases);
  VocalChart sung = MakeVocalChart(voice);
  if (!sung.sections.empty()) out.parts |= kChartVocals;
  out.vocals_rate = sung.rate;
  out.vocals_why = sung.why;
  for (auto& [name, section] : sung.sections) out.song.sections[name] = std::move(section);

  // The singer's mouth. A phrase's end comes a while after its last syllable's.
  auto timed = [&](const std::vector<Source::Sung>& in, bool exact) {
    std::vector<Lyric> list;
    for (const Source::Sung& l : in) {
      Lyric y;
      y.start = map.Ms(l.tick);
      if (l.end) y.end = std::min(map.Ms(l.end), exact ? 1e9 : y.start + 1500.0);
      y.exact = exact;
      y.text = l.text;
      list.push_back(std::move(y));
    }
    return list;
  };
  std::vector<Lyric> lyrics;
  if (animated) {
    for (const VocalSource::Text& t : voice.texts) {
      Lyric y;
      y.start = t.t;
      y.text = t.text;
      y.exact = false;
      lyrics.push_back(std::move(y));
    }
  } else {
    lyrics = timed(source.lyrics, source.vocals);
  }

  // The show.
  ShowSong show;
  show.id = id;
  show.genre = Get(ini, "genre").empty() ? Get(source.song, "genre") : Get(ini, "genre");
  show.beats = beats;
  for (const auto& [tick, name] : source.sections) show.sections.emplace_back(map.Ms(tick), name);
  std::stable_sort(show.sections.begin(), show.sections.end(),
                   [](const auto& a, const auto& b) { return a.first < b.first; });
  for (size_t i = 0; i < lyrics.size(); ++i) {
    const double next = i + 1 < lyrics.size() ? lyrics[i + 1].start : 1e18;
    const double stop = lyrics[i].end > lyrics[i].start ? lyrics[i].end : lyrics[i].start + 800.0;
    show.sung.emplace_back(lyrics[i].start, std::min(stop, next));
  }
  // The singer's part's notes too: a lyric that is a whole line is sung for longer than one word.
  if (const auto it = out.song.sections.find("vocals"); it != out.song.sections.end() && it->second.size == 7) {
    const auto& d = it->second.data;  // a time, a length, a pitch
    for (size_t at = 0; at + 7 <= d.size(); at += 7) {
      const double t = double(uint32_t(d[at]) << 24 | uint32_t(d[at + 1]) << 16 | uint32_t(d[at + 2]) << 8 | d[at + 3]);
      show.sung.emplace_back(t, t + (d[at + 4] << 8 | d[at + 5]));
    }
  }
  std::sort(show.sung.begin(), show.sung.end());
  // The band's faces: the singer's, and those of the others who sing.
  constexpr size_t kSinger = 3;
  std::vector<FaceClip>& singer = out.song.faces[kSinger];
  std::array<std::vector<FaceClip>, 3> others;
  if (!faces.empty()) {
    singer = MakeRockBandFaceClips(faces, show.sung, &others);
    out.own_face = !singer.empty();
  }
  if (singer.empty()) singer = MakeFaceClips(lyrics, SingingForce(show));
  if (faces.size() < 2 || !out.own_face) {
    BackingSource backing;
    if (out.own_face) backing.singer = &faces.front();
    backing.lyrics = lyrics;
    for (size_t v = 0; v < 2; ++v) backing.harmonies[v] = timed(source.harmonies[v], true);
    for (size_t who = 0; who < 3; ++who) {
      for (const auto& [a, b] : source.along[who]) backing.along[who].emplace_back(map.Ms(a), map.Ms(b));
    }
    backing.told = rock_band || source.told;
    backing.choruses = SingAlongs(show);
    backing.force = SingingForce(show);
    others = BackingFaces(backing);
  }
  for (size_t who = 0; who < 3; ++who) out.song.faces[who] = std::move(others[who]);
  auto gems = [&](const Part& part) {
    std::vector<ShowSong::Gem> list;
    for (int d : {3, 2, 1, 0}) {
      if (!part[size_t(d)] || !list.empty()) continue;
      for (const Note& n : part[size_t(d)]->notes) list.push_back({map.Ms(n.tick), n.frets & 0x1F});
    }
    return list;
  };
  show.guitar = gems(guitar);
  show.bass = gems(bass);
  if (heard) {
    show.drums = *heard;
  } else {
    for (const auto& [tick, piece] : source.hits) show.drums.emplace_back(map.Ms(tick), piece);
  }
  for (size_t who = 0; who < 4; ++who) {
    for (const FaceClip& f : out.song.faces[who]) show.faces[who].emplace_back(f.start_ms, double(f.start_ms) + f.length_ms);
  }
  std::map<std::string, PerformanceTrack> tracks;
  for (const auto& [name, acts] : source.performance) {
    PerformanceTrack& t = tracks[name];
    for (const auto& [a, b, n] : acts.notes) t.notes.push_back({map.Ms(a), map.Ms(b), n});
    for (const auto& [a, text] : acts.texts) t.texts.emplace_back(map.Ms(a), text);
  }
  show.direction = RockBandDirection(tracks);
  out.song.show = MakeStageShow(show);
  return out;
}

// --- the audio --------------------------------------------------------------------------------------------------------

struct Audio {
  uint32_t rate = 0;
  uint64_t frames = 0;
  int channels = 0;  // the first file's
  float gain_db = 0;
  double lufs = loudness::Meter::kSilence;       // the integrated loudness of every stem summed
  double true_peak = loudness::Meter::kSilence;  // dBTP, before the gain
  std::vector<uint8_t> limit;                    // the limiter's envelope (loudness.h), empty: none
};

// The next frames of a file added to `out` (two channels), as many as `out` holds, times its weight.
void AddNext(AudioFile& audio, const SongFile& file, std::vector<float>& out) {
  const size_t frames = out.size() / 2;
  const float weight = file.weight_db <= -200.0f ? 0.0f : std::pow(10.0f, file.weight_db / 20.0f);
  if (file.mix.empty()) {
    std::vector<float> pcm(out.size());
    const size_t got = audio.ReadStereo(pcm.data(), frames);
    for (size_t i = 0; i < got * 2; ++i) out[i] += pcm[i] * weight;
    return;
  }
  const size_t channels = size_t(audio.channels());
  std::vector<float> data(frames * channels);
  const size_t got = audio.Read(data.data(), frames);
  for (const RockBandChannel& m : file.mix) {
    if (size_t(m.channel) >= channels) continue;
    for (size_t i = 0; i < got; ++i) {
      const float x = data[i * channels + size_t(m.channel)];
      out[i * 2] += x * m.left;
      out[i * 2 + 1] += x * m.right;
    }
  }
}

// The rate and length, and the gain that makes the song as loud as the game's own songs: its
// integrated loudness by BS.1770 (loudness.h), the whole song with every file summed as the game plays them, brought to
// kTargetLufs; when that gain takes its true peak over -1 dBTP, a limiter's envelope (the game applies it as it reads).
Audio MeasureAudio(const std::vector<SongFile>& song, bool measure_gain = true) {
  Audio a;
  std::vector<std::unique_ptr<AudioFile>> files;
  for (const SongFile& file : song) {
    std::unique_ptr<AudioFile> f = AudioFile::Open(file.span);
    if (!f) throw std::runtime_error(Utf8Of(file.span.path.filename()) + " could not be read");
    if (!a.rate) a.rate = f->rate(), a.channels = f->channels();
    if (f->rate() != a.rate) throw std::runtime_error("its audio files have different sample rates");
    a.frames = std::max<uint64_t>(a.frames, f->Frames());
    files.push_back(std::move(f));
  }
  if (!a.rate || !a.frames) throw std::runtime_error("its audio is empty");
  if (!measure_gain) return a;
  for (const std::unique_ptr<AudioFile>& f : files) {
    if (!f->Seek(0)) throw std::runtime_error("its audio could not be read from its start");
  }
  loudness::Meter meter(a.rate, 2);
  std::vector<float> mix;
  for (uint64_t done = 0; done < a.frames;) {
    const size_t n = size_t(std::min<uint64_t>(a.rate, a.frames - done));
    mix.assign(n * 2, 0.0f);
    for (size_t i = 0; i < files.size(); ++i) AddNext(*files[i], song[i], mix);
    meter.Add(mix.data(), n);
    done += n;
  }
  a.lufs = meter.Integrated();
  a.true_peak = meter.TruePeak();
  a.gain_db = float(loudness::GainFor(a.lufs));
  a.limit = loudness::LimiterEnvelope(meter.StepPeaks(), a.gain_db);
  return a;
}

// --- the library -----------------------------------------------------------------------------------------------------

// A song's block of library.txt: its lines in order.
struct Block {
  std::vector<std::pair<std::string, std::string>> lines;
  std::string Get(std::string_view key) const {
    for (const auto& [k, v] : lines) {
      if (k == key) return v;
    }
    return {};
  }
  void Add(const char* key, std::string value) { lines.emplace_back(key, std::move(value)); }
};

// The folder a block's song is in (a library of before the launcher made it: its audio's folder).
std::string FolderOf(const Block& b) {
  std::string folder = b.Get("folder");
  if (folder.empty()) {
    const std::string stem = b.Get("stem");
    const size_t bar = stem.find('|');
    if (bar != std::string::npos) folder = Utf8Of(PathOf(stem.substr(bar + 1)).parent_path());
  }
  return folder;
}

// A path as a key: in lower case, accented letters too.
std::wstring PathKey(const fs::path& p) {
  std::wstring w = p.lexically_normal().wstring();
  CharLowerBuffW(w.data(), DWORD(w.size()));
  return w;
}

// The launcher reads new library snapshots while the queue publishes them. Windows cannot replace the
// destination while the standard file stream holds it open. Parse the snapshot outside the lock.
std::mutex library_io;

std::vector<Block> ReadBlocks(const fs::path& path) {
  Bytes data;
  {
    std::unique_lock lock(library_io, std::defer_lock);
    if (path.filename() == L"library.txt") lock.lock();
    std::error_code ec;
    if (!fs::exists(path, ec)) return {};
    data = ReadBytes(path);
  }
  std::vector<Block> out;
  EachLine(TextOf(data), [&](std::string_view line) {
    if (line.empty() || line[0] == '#') return;
    if (line == "[song]") {
      out.emplace_back();
      return;
    }
    const size_t eq = line.find('=');
    if (out.empty() || eq == std::string_view::npos) return;
    out.back().Add(std::string(Trim(line.substr(0, eq))).c_str(), std::string(Trim(line.substr(eq + 1))));
  });
  std::erase_if(out, [](const Block& b) { return b.Get("id").empty(); });
  return out;
}

void WriteWhole(const fs::path& path, const void* data, size_t size) {
  fs::path temp = path;
  temp += L".new";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(static_cast<const char*>(data), std::streamsize(size));
    out.flush();
    if (!out) throw std::runtime_error("could not write " + Utf8Of(path));
  }
  for (int attempt = 0;; ++attempt) {
    DWORD error;
    {
      std::unique_lock lock(library_io, std::defer_lock);
      if (path.filename() == L"library.txt") lock.lock();
      if (MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return;
      error = GetLastError();
    }
    if (attempt == 9 || (error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION &&
                         error != ERROR_ACCESS_DENIED)) {
      throw std::runtime_error("could not write " + Utf8Of(path) + " (Windows error " + std::to_string(error) + ")");
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
}

std::string OneLine(std::string s) {
  for (char& c : s) {
    if (c == '\t' || c == '\r' || c == '\n') c = ' ';
  }
  return s;
}

// Every id a song has been given, by its chart's hash (<folder>\ids.txt, "<hash><tab><id>" a line), kept for good: a song
// taken out and put back, moved or renamed gets its id, and so its scores, again.
using Ids = std::map<std::string, std::string>;

void RememberId(Ids& ids, const std::string& chart, const std::string& id) {
  // An id names files: only what cannot leave their folder.
  if (chart.empty() || id.empty() || id.find_first_of("\\/:.*?\"<>|\t") != std::string::npos) return;
  ids[chart] = id;
}

Ids ReadIds(const fs::path& folder) {
  Ids ids;
  const fs::path path = folder / L"ids.txt";
  std::error_code ec;
  // Not there yet; a file that is there and cannot be read stops the scan, rather than being written over.
  if (fs::status(path, ec).type() == fs::file_type::not_found) return ids;
  EachLine(TextOf(ReadBytes(path)), [&](std::string_view line) {
    const size_t tab = line.find('\t');
    if (line.empty() || line[0] == '#' || tab == std::string_view::npos) return;
    RememberId(ids, std::string(line.substr(0, tab)), std::string(line.substr(tab + 1)));
  });
  return ids;
}

void WriteIds(const fs::path& folder, const Ids& ids) {
  std::string text = "# Every song's id ever given, by its chart's hash, so that a song put back keeps its scores.\n";
  for (const auto& [chart, id] : ids) text += chart + "\t" + id + "\n";
  WriteWhole(folder / L"ids.txt", text.data(), text.size());
}

// A path's parts (an ending separator's empty one left out).
std::vector<fs::path> PartsOf(const fs::path& path) {
  std::vector<fs::path> parts;
  for (const fs::path& part : path.lexically_normal()) {
    if (!part.empty()) parts.push_back(part);
  }
  return parts;
}

// --- the drummer's hits heard in the audio -----------------------------------------------------------------------------

// The key of a song's audio: its files' sizes and three samples of each (the start, the middle and the end, 64 KB each;
// a small file whole), and which are a drum kit's alone. Not their names or places, so that a song moved, renamed or put
// back has the same one. Two songs share it only if every file of one has the size and the sampled bytes of a file of
// the other. Empty when a file cannot be read.
std::string AudioKey(const std::vector<std::pair<bool, FileSpan>>& files) {
  constexpr size_t kSample = 64 * 1024;
  std::vector<uint64_t> each;
  std::vector<uint8_t> data(kSample);
  for (const auto& [kit, span] : files) {
    const std::unique_ptr<SpanFile> file = SpanFile::Open(span);
    if (!file) return {};
    const uint64_t size = file->size();
    uint64_t h = Fnv(kFnvStart, &size, sizeof size);
    h = Fnv(h, &kit, sizeof kit);
    auto sample = [&](uint64_t from, uint64_t length) {
      if (file->Seek(int64_t(from), SEEK_SET) != 0) return false;
      while (length) {
        const size_t want = size_t(std::min<uint64_t>(length, data.size()));
        if (file->Read(data.data(), want) != want) return false;
        h = Fnv(h, data.data(), want);
        length -= want;
      }
      return true;
    };
    const bool read = size <= kSample * 3 ? sample(0, size)
                                          : sample(0, kSample) && sample(size / 2 - kSample / 2, kSample) &&
                                                sample(size - kSample, kSample);
    if (!read) return {};
    each.push_back(h);
  }
  if (each.empty()) return {};
  std::sort(each.begin(), each.end());
  return Hex16(Fnv(kFnvStart, each.data(), each.size() * sizeof(uint64_t)));
}

// A record: <folder>\drums\<key>.txt, "method=" and "version=" (how its hits were made) and a line a hit, its time in
// milliseconds and its piece.
struct DrumRecord {
  std::string method;
  int version = 0;
  std::vector<std::pair<double, DrumPiece>> hits;
  bool stem = false;
  // What library.txt's drum_hits= says of the pak made with it.
  std::string Tag() const { return method + ":" + std::to_string(version); }
};

constexpr std::string_view kPieceLetters = "kKshrctmf";  // DrumPiece's values, in order

fs::path DrumRecordPath(const fs::path& folder, const std::string& key) {
  return folder / L"drums" / PathOf(key + ".txt");
}

// The record and whether its file exists, including a file that fails validation.
std::optional<DrumRecord> ReadDrumRecord(const fs::path& folder, const std::string& key, bool& there) {
  if (key.size() != 16 || key.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) {
    there = !key.empty();
    return std::nullopt;
  }
  const fs::path path = DrumRecordPath(folder, key);
  std::error_code ec;
  there = fs::status(path, ec).type() != fs::file_type::not_found;
  if (!there) return std::nullopt;
  DrumRecord record;
  bool valid = true;
  try {
    EachLine(TextOf(ReadBytes(path)), [&](std::string_view line) {
      if (line.empty() || line[0] == '#') return;
      if (line.starts_with("method=")) {
        record.method = std::string(line.substr(7));
      } else if (line == "source=stem") {
        record.stem = true;
      } else if (line.starts_with("version=")) {
        record.version = Number(std::string(line.substr(8)), 0);
      } else {
        const size_t space = line.find(' ');
        if (space == std::string_view::npos || space + 2 != line.size()) {
          valid = false;
          return;
        }
        const size_t piece = kPieceLetters.find(line[space + 1]);
        const std::string time(line.substr(0, space));
        char* end = nullptr;
        const double ms = std::strtod(time.c_str(), &end);
        if (time.empty() || *end || !std::isfinite(ms) || ms < 0 || ms > UINT32_MAX ||
            piece == std::string_view::npos ||
            (!record.hits.empty() && ms < record.hits.back().first)) {
          valid = false;
          return;
        }
        record.hits.emplace_back(ms, DrumPiece(piece));
      }
    });
  } catch (const std::exception&) {
    return std::nullopt;
  }
  if (!valid || (record.method != "plain" && record.method != "ai") || record.version <= 0) return std::nullopt;
  return record;
}

void WriteDrumRecord(const fs::path& folder, const std::string& key, const DrumRecord& record) {
  std::string text = "# The drummer's hits heard in a song's audio (milliseconds, piece). Kept for good.\n";
  text += "method=" + record.method + "\nversion=" + std::to_string(record.version) + "\n";
  if (record.stem) text += "source=stem\n";
  for (const auto& [ms, piece] : record.hits) {
    char line[48];
    std::snprintf(line, sizeof line, "%.2f %c\n", ms, kPieceLetters[size_t(piece)]);
    text += line;
  }
  static std::mutex mutex;  // two songs of the same audio
  const std::lock_guard lock(mutex);
  fs::create_directories(folder / L"drums");
  WriteWhole(DrumRecordPath(folder, key), text.data(), text.size());
}

// What a scan does about them.
struct DrumScan {
  fs::path folder;  // the library's
  CloneHeroDrums choice = CloneHeroDrums::kNone;
  bool again = false;
  const std::atomic<bool>* cancel = nullptr;
  DrumAi* ai = nullptr;

  bool Hears() const { return choice != CloneHeroDrums::kNone; }
  bool Wants(const DrumRecord& record, bool stem = false) const {
    if (stem || record.stem) return record.stem && record.version >= kDrumHitsVersion;
    return choice == CloneHeroDrums::kAi ? record.method == "ai" && record.version >= kDrumHitsAiVersion
                                        : record.method == "plain" && record.version >= kDrumHitsVersion;
  }
};

// The song list's bars (1 to 10): song.ini's difficulty (0 to 6), else by the notes a second.
int Rating(int diff, double rate) {
  if (diff >= 0) return std::clamp(1 + (diff * 3 + 1) / 2, 1, 10);
  return std::clamp(int(std::lround(rate)), 1, 10);
}

// A file as the stamps see it: its path, size and time (read once a scan).
struct FileStat {
  std::wstring key;
  uint64_t size = 0;
  int64_t time = 0;
};

FileStat StatFile(const fs::path& p) {
  std::error_code ec;
  FileStat s;
  s.key = PathKey(p);
  s.size = fs::file_size(p, ec);
  if (ec) s.size = uint64_t(-1);  // as std::filesystem gave it before (the stamps of the libraries of before)
  s.time = fs::last_write_time(p, ec).time_since_epoch().count();
  if (ec) s.time = std::filesystem::file_time_type::min().time_since_epoch().count();
  return s;
}

void Stamp(uint64_t& h, const FileStat& s) {
  h = Fnv(h, s.key.data(), s.key.size() * sizeof(wchar_t));
  h = Fnv(h, &s.size, sizeof s.size);
  h = Fnv(h, &s.time, sizeof s.time);
}

struct Cancelled {};

// A folder of one song (Clone Hero's or World Tour: Definitive Edition's), a .sng file, or a song of a Rock Band package or songs.dta (its folder: that file, and the song's name in it).
struct Work {
  fs::path folder;
  std::unordered_map<std::string, FileSpan> files;  // by name in lower case
  std::string playlist;
  const Block* old = nullptr;
  bool reuse = false;
  bool midi = false;  // its notes are a notes.mid's
  std::string id, hash, stamp;
  // Its notes: read in Look for their hash and let go, read again in Make (a library's charts are not all held at once:
  // 60 KB a song, 0.6 GB at 10,000 songs).
  Bytes chart;
  std::optional<FileSpan> chart_file;
  Ini ini;
  std::vector<std::pair<std::string, FileSpan>> stems;
  std::string audio_key;  // of a song without a drum chart
  std::string drum_note;
  std::optional<RockBandSong> rock_band;
  RockBandAudio audio;  // Rock Band's
  std::optional<WtdeSong> wtde;
  // The converter's version its songs are at now, and its audio's measure's.
  int Converter() const { return wtde ? kWtdeVersion : kConverterVersion; }
  int Measure() const { return wtde ? kWtdeMeasureVersion : kAudioMeasureVersion; }
  std::optional<Block> made;
  std::optional<CloneHeroLeftOut> out;
  // What changed since the last scan, from its files' sizes and times alone (Classify).
  std::vector<FileStat> stats;   // in the order of the stamp of before (LegacyStamp)
  std::vector<bool> of_chart;    // each one's part: the notes (and song.ini), else the audio; a package is both
  std::vector<bool> of_audio;
  std::string chart_stamp, audio_stamp;
  uint64_t audio_bytes = 0;      // the audio's files, for the time a scan takes
  CloneHeroReason reason = CloneHeroReason::kNew;
  bool changed = false;          // not as the last scan left it: reason says why
  bool same_files = false;       // its files as the library's block says (an older converter's or audio measure)
  bool reuse_audio = false;      // rebuilt, its audio's numbers taken from the block of before
  int converter_was = 0, rock_band_was = 0, measured_was = 0;  // what the block of before was made by (0: not known)
  bool notes_known = false;      // the block of before says, or its pak shows, that no note was left out (Classify)
  bool skip = false;             // a new song not chosen this time: left for the next scan
  std::string left_line;         // a song left out before, not chosen: its line of left_out.txt, kept

  void LeaveOut(std::string kind, std::string detail = {}) {
    CloneHeroLeftOut o;
    o.kind = std::move(kind);
    o.detail = std::move(detail);
    o.title = Plain(Get(ini, "name"));
    o.artist = Plain(Get(ini, "artist"));
    o.folder = folder;
    if (o.title.empty()) o.title = Utf8Of(folder.filename());
    out = std::move(o);
  }
};

// The stems that launchers up to 4.4.0 did not read: their songs played without them, and one that cannot be read does
// not leave its song out.
bool IsExtraStem(std::string_view stem) { return stem == "keys" || stem == "vocals_2"; }

const FileSpan* FileOf(const Work& w, const char* name) {
  const auto it = w.files.find(name);
  return it == w.files.end() ? nullptr : &it->second;
}

// The song's audio: every stem the game has a place for; a lone guitar.ogg is the whole song. Empty with `bad` the
// format of those that cannot be read.
std::vector<std::pair<std::string, FileSpan>> Stems(const Work& w, std::string& bad) {
  // Keep any future separated audio under launcher user data, outside the song folder, with basenames outside
  // this list and the game's stem list. Play the full song mix unless the player chose to generate the full set.
  static constexpr const char* kStems[] = {"song",    "guitar",  "bass",    "rhythm",  "drums", "drums_1", "drums_2",
                                           "drums_3", "drums_4", "vocals",  "vocals_1", "vocals_2", "keys", "crowd"};
  static constexpr const char* kKinds[] = {"ogg", "opus", "mp3", "wav"};
  static constexpr const char* kOther[] = {"flac", "m4a", "wma", "aac"};
  std::vector<std::pair<std::string, FileSpan>> out;
  for (const char* stem : kStems) {
    const FileSpan* found = nullptr;
    for (const char* ext : kKinds) {
      if (!found) found = FileOf(w, (std::string(stem) + "." + ext).c_str());
    }
    if (found) {
      out.emplace_back(stem, *found);
      continue;
    }
    for (const char* ext : kOther) {
      if (bad.empty() && !IsExtraStem(stem) && FileOf(w, (std::string(stem) + "." + ext).c_str())) bad = ext;
    }
  }
  if (!bad.empty()) return {};
  if (out.size() == 1 && !out[0].first.starts_with("drums")) out[0].first = "song";
  return out;
}

// The song's pak beside the library (its file line's host path: charts\<id>_song.pak.z, compressed, or
// charts\<id>_song.pak.xen, as scans before 2026-12-13 wrote it), without "charts\".
std::string PakFileOf(const Block& b) {
  const std::string file = b.Get("file");
  const size_t bar = file.find('|');
  if (bar == std::string::npos) return b.Get("id") + "_song.pak.xen";
  std::string host = file.substr(bar + 1, file.find('|', bar + 1) - bar - 1);
  if (host.starts_with("charts\\")) host.erase(0, 7);
  return host;
}

// The pak with every note of a song that has more in a part than the game's arrays hold (its file_full line:
// charts\<id>_full_song.pak.z|<size>), without "charts\"; empty for the others.
std::string WholePakFileOf(const Block& b) {
  std::string host = b.Get("file_full");
  host.erase(std::min(host.find('|'), host.size()));
  if (host.starts_with("charts\\")) host.erase(0, 7);
  return host;
}

// Whether a file of charts\ is a song's pak (either kind).
bool IsPakName(const std::string& lower) {
  return lower.ends_with("_song.pak.xen") || lower.ends_with("_song.pak.z");
}

// The pak as the game reads it from charts\ (src/clonehero_songs.cpp, PackedReader): "GXZ1", the pak's size (32 bits,
// little-endian), then the pak in raw deflate. A song's pak is mostly its singer's mouth (.ska): 503 KB become 215
// (zlib 6 on 455 paks). Empty when it does not get smaller.
Bytes PackPak(const Bytes& pak) {
  const Bytes z = gh::Deflate(pak);
  if (z.empty() || z.size() + 8 >= pak.size()) return {};
  Bytes out{'G', 'X', 'Z', '1'};
  for (int i = 0; i < 4; ++i) out.push_back(uint8_t(pak.size() >> (8 * i)));
  out.insert(out.end(), z.begin(), z.end());
  return out;
}

// A song's pak written in charts\, compressed (`<name>_song.pak.z`; the game inflates it when it opens it) or, when that
// is not smaller, as it is (`<name>_song.pak.xen`); the other kind of before taken away. Its place beside library.txt,
// then, compressed, the pak's own size (the game lists it without opening it).
std::string WritePak(const fs::path& charts, const std::string& name, const Bytes& pak) {
  const Bytes packed = PackPak(pak);
  const std::string raw_name = name + "_song.pak.xen", packed_name = name + "_song.pak.z";
  if (packed.empty()) WriteWhole(charts / PathOf(raw_name), pak.data(), pak.size());
  else WriteWhole(charts / PathOf(packed_name), packed.data(), packed.size());
  std::error_code ec;
  fs::remove(charts / PathOf(packed.empty() ? packed_name : raw_name), ec);
  return "charts\\" + (packed.empty() ? raw_name : packed_name + "|" + std::to_string(pak.size()));
}

// Whether a pak of charts\ ends a part at the game's limit: of a scan before the converter wrote the whole chart beside
// it, which only said so in its log. A section of the .note is its name, its count, its elements' type and their size;
// a guitar's, a bass's or drums' notes at exactly kMaxTrackNotes were cut.
bool CutAtLimit(const fs::path& path) {
  Bytes pak;
  try {
    pak = ReadBytes(path);
  } catch (const std::exception&) {
    return false;
  }
  if (pak.size() > 8 && std::memcmp(pak.data(), "GXZ1", 4) == 0) pak = gh::InflateRaw(std::span(pak).subspan(8));
  static const std::set<uint32_t> kInstruments = [] {
    std::set<uint32_t> keys;
    for (const char* part : {"guitar", "bass", "drums"}) {
      for (const char* diff : kDiffs) keys.insert(gh::Key(std::string(part) + diff + "instrument"));
    }
    return keys;
  }();
  for (size_t at = 0; at + 16 <= pak.size(); ++at) {  // a section starts anywhere: elements of 6 or 7 bytes before it
    if (pak[at + 7] == uint8_t(kMaxTrackNotes) && gh::BE32(pak, at + 4) == kMaxTrackNotes &&
        kInstruments.count(gh::BE32(pak, at))) {
      return true;
    }
  }
  return false;
}

// The stamp a scan by converter `converter` (and, for a Rock Band song, its reader `rock_band`) wrote: the versions,
// then every file's path, size and time. A song converted before 2026-12-17 has no line saying its converter: it is the
// version whose stamp is its own.
std::string LegacyStamp(const Work& w, int converter, int rock_band) {
  uint64_t h = kFnvStart;
  h = Fnv(h, &converter, sizeof converter);
  if (w.rock_band) h = Fnv(h, &rock_band, sizeof rock_band);
  for (const FileStat& s : w.stats) Stamp(h, s);
  return Hex16(h);
}

// The stamp of one part of the song's files (its notes', or its audio's).
std::string PartStamp(const Work& w, const std::vector<bool>& part) {
  uint64_t h = kFnvStart;
  for (size_t i = 0; i < w.stats.size(); ++i) {
    if (part[i]) Stamp(h, w.stats[i]);
  }
  return Hex16(h);
}

// A file of the song for its stamp: of its notes, of its audio, or (a package, a .sng) of both.
void AddStat(Work& w, const fs::path& path, bool chart, bool audio) {
  w.stats.push_back(StatFile(path));
  w.of_chart.push_back(chart);
  w.of_audio.push_back(audio);
  if (audio && !chart && w.stats.back().size != uint64_t(-1)) w.audio_bytes += w.stats.back().size;
}

// A line of a block set (added, or the first of its key changed).
void SetLine(Block& b, const char* key, std::string value) {
  for (auto& [k, v] : b.lines) {
    if (k == key) {
      v = std::move(value);
      return;
    }
  }
  b.Add(key, std::move(value));
}

// Whether the block has its audio's numbers: its length and its loudness's gain (a WT:DE song's volume).
bool AudioMeasured(const Block& b) {
  return Number(b.Get("rate"), 0) > 0 && Number(b.Get("frames"), 0) > 0 &&
         (!b.Get("gain_db").empty() || !b.Get("volume_db").empty());
}

// The parts' lines of a song whose files are as its block says.
void SetVersions(Block& b, const Work& w, int converter, int rock_band, int measured) {
  SetLine(b, "chart_files", w.chart_stamp);
  SetLine(b, "audio_files", w.audio_stamp);
  SetLine(b, "converter", std::to_string(converter));
  if (w.rock_band) SetLine(b, "rock_band", std::to_string(rock_band));
  if (w.notes_known && b.Get("notes_past").empty()) SetLine(b, "notes_past", "0");
  SetLine(b, "audio_measure", std::to_string(measured));
}

// left_out.txt's songs by their folder: the line, and the stamp of their files when they were left out (none before
// 2026-12-17).
struct LeftBefore {
  std::string line, stamp;
};
using LeftOuts = std::unordered_map<std::wstring, LeftBefore>;

std::string LeftStamp(const Work& w) { return w.chart_stamp + "/" + w.audio_stamp; }

// The key of the song's audio: its stems', or (Rock Band's) its package's part that holds it.
bool HasDrumStem(const Block& b) {
  return b.Get("drum_stem") == "1" || std::any_of(b.lines.begin(), b.lines.end(), [](const auto& line) {
    return (line.first == "stem" || line.first == "mix") && line.second.starts_with("drums");
  });
}

std::string AudioKeyOf(const Work& w) {
  std::vector<std::pair<bool, FileSpan>> files;
  if (w.rock_band) {
    if (!w.audio.file.empty()) {
      files.push_back({false, {w.audio.file, w.audio.parts, {}}});
    } else if (w.old) {  // not looked for again: as the library has it
      FileSpan span{PathOf(w.old->Get("package")), {}, {}};
      const std::string extents = w.old->Get("extents");
      for (const char* at = extents.c_str(); *at;) {
        char* end = nullptr;
        FilePart part;
        part.offset = std::strtoull(at, &end, 10);
        if (end == at || *end != '+') break;
        part.size = std::strtoull(end + 1, &end, 10);
        span.parts.push_back(part);
        at = *end == ',' ? end + 1 : end;
      }
      files.push_back({false, std::move(span)});
    }
  } else {
    // Without the extra stems: a song's record of before is found.
    const bool several = std::count_if(w.stems.begin(), w.stems.end(), [](const auto& s) { return !IsExtraStem(s.first); }) > 1;
    for (const auto& [name, span] : w.stems) {
      if (!IsExtraStem(name)) files.push_back({several && name.starts_with("drums"), span});
    }
  }
  return AudioKey(files);
}

// The files the drummer's hits are heard in: the drum kit's stems when the song has them, else all of it (not a Rock
// Band song's crowd).
std::vector<SongFile> DrumFiles(const Work& w, bool& isolated) {
  if (w.rock_band) {
    const FileSpan span{w.audio.file, w.audio.parts, {}};
    SongFile kit{span, {}};
    for (const auto& [stem, list] : w.rock_band->mixes) {
      if (stem.starts_with("drums")) kit.mix.insert(kit.mix.end(), list.begin(), list.end());
    }
    isolated = !kit.mix.empty();
    if (isolated) return {kit};
    const auto all = w.rock_band->mixes.find("preview");
    if (all == w.rock_band->mixes.end() || all->second.empty()) return {};
    return {{span, all->second}};
  }
  std::vector<SongFile> all, kit;
  for (const auto& [name, span] : w.stems) {
    all.push_back({span, {}});
    if (name.starts_with("drums")) kit.push_back({span, {}});
  }
  isolated = !kit.empty();
  return isolated ? kit : all;
}

// Rebuild if the record and the pak disagree, or a requested attempt is due.
bool NeedsDrums(Work& w, const DrumScan& drums) {
  if (w.wtde) return false;  // its drummer plays the song's own notes, when it has them
  if (uint32_t(Number(w.old->Get("parts"), 0)) & kChartDrums) return false;
  w.audio_key = w.old->Get("audio_key");
  if (w.audio_key.empty()) w.audio_key = AudioKeyOf(w);
  w.drum_note = w.old->Get("drum_note");
  bool there = false;
  const auto record = w.audio_key.empty() ? std::nullopt : ReadDrumRecord(drums.folder, w.audio_key, there);
  const bool attempt = drums.Hears() && (drums.again ? !record || !drums.Wants(*record, HasDrumStem(*w.old)) || !w.drum_note.empty()
                                                    : !there && w.drum_note.empty());
  const std::string actual = record ? record->Tag() : std::string{};
  const bool damaged = there && !record && w.drum_note.empty();
  const bool sourced_stem = record && record->stem;
  if (attempt || damaged || actual != w.old->Get("drum_hits") || sourced_stem != (w.old->Get("drum_source") == "stem"))
    w.reuse = false;
  return !w.reuse;
}

// Use a valid record unless regeneration is requested for a different method or version.
bool Drummer(Work& w, const DrumScan& drums, DrumRecord& out) {
  if (w.audio_key.empty()) w.audio_key = AudioKeyOf(w);
  bool there = false;
  auto record = w.audio_key.empty() ? std::nullopt : ReadDrumRecord(drums.folder, w.audio_key, there);
  bool isolated = false;
  const std::vector<SongFile> files = DrumFiles(w, isolated);
  auto keep_old = [&] {
    if (!record) return false;
    out = std::move(*record);
    return true;
  };
  if (record && (!drums.again || !drums.Hears() || drums.Wants(*record, isolated))) {
    if ((drums.Hears() && drums.Wants(*record, isolated)) || (w.old && w.old->Get("drum_hits") != record->Tag())) {
      w.drum_note.clear();
    }
    return keep_old();
  }
  if (there && !record && (!drums.again || !drums.Hears())) {
    if (w.drum_note.empty()) w.drum_note = "record unreadable";
    return false;
  }
  if (!drums.Hears() || (!drums.again && !w.drum_note.empty())) return false;

  if (w.audio_key.size() != 16 || w.audio_key.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
    w.audio_key = AudioKeyOf(w);
  if (w.audio_key.empty()) {
    w.drum_note = "audio unreadable: could not identify the audio";
    return keep_old();
  }
  if (files.empty()) {
    w.drum_note = "audio unreadable: no audio to analyse";
    return keep_old();
  }
  std::string error;
  if (!isolated && drums.ai && !drums.ai->Available(error)) {
    w.drum_note = std::move(error);
    return keep_old();
  }
  auto hits = HearDrums(files, drums.cancel, error, isolated ? nullptr : drums.ai);
  if (!hits) {
    if (drums.cancel && drums.cancel->load()) return false;
    w.drum_note = error.starts_with("AI ") ? std::move(error) : "audio unreadable: " + error;
    return keep_old();
  }
  if (drums.cancel && *drums.cancel) return false;
  const bool ai = !isolated && drums.choice == CloneHeroDrums::kAi;
  out = {ai ? "ai" : "plain", ai ? kDrumHitsAiVersion : kDrumHitsVersion, std::move(*hits), isolated};
  WriteDrumRecord(drums.folder, w.audio_key, out);
  w.drum_note.clear();
  return true;
}

// First: what is there (its files' sizes and times, no file read but song.ini with `ini`).
void LookHead(Work& w, bool ini) {
  if (w.rock_band) {
    const RockBandSong& song = *w.rock_band;
    w.midi = true;
    AddStat(w, song.package, true, true);
    for (const std::optional<RockBandFile>* f : {&song.notes, &song.audio, &song.face}) {
      if (*f && !(*f)->loose.empty()) AddStat(w, (*f)->loose, f != &song.audio, f == &song.audio);
    }
    return;
  }
  if (w.wtde) {
    if (w.wtde->pak.empty()) {
      w.LeaveOut("chart", "no Content\\a" + w.wtde->checksum + "_song.pak.xen");
      return;
    }
    if (!w.wtde->HasMusic()) {
      w.LeaveOut("audio");
      return;
    }
    w.chart_file = FileSpan{w.wtde->pak, {}, {}};
    AddStat(w, w.wtde->pak, true, false);
    if (const FileSpan* p = FileOf(w, "song.ini")) AddStat(w, p->path, true, false);
    for (const WtdeSong::Bank& bank : w.wtde->banks) AddStat(w, bank.file, false, true);
    // Only some seconds of its music are read (MeasureWtdeLoudness): about 6 MB of a song's.
    w.audio_bytes = std::min<uint64_t>(w.audio_bytes, 6 << 20);
    return;
  }
  const FileSpan* chart = FileOf(w, "notes.chart");
  if (!chart) chart = FileOf(w, "notes.mid"), w.midi = true;
  if (ini) {
    if (const FileSpan* p = FileOf(w, "song.ini")) {
      try {
        w.ini = ReadIni(*p);
      } catch (const std::exception&) {
      }
    }
  }
  std::string bad;
  w.stems = Stems(w, bad);
  if (w.stems.empty()) {
    w.LeaveOut(bad.empty() ? "audio" : "format", bad);
    return;
  }
  w.chart_file = *chart;
  const bool sng = !chart->parts.empty();  // a .sng: one file holds the notes and the audio
  AddStat(w, chart->path, true, sng);
  if (const FileSpan* p = FileOf(w, "song.ini")) AddStat(w, p->path, true, sng);
  for (const auto& [name, p] : w.stems) {
    AddStat(w, p.path, sng, true);
    if (sng) {
      for (const FilePart& part : p.parts) w.audio_bytes += part.size;
    }
  }
}

// Whether a song has more notes in a part than the game's arrays hold and its whole chart is not beside the other one:
// its file is gone, or an earlier launcher converted it. A pak without the notes_past line is read once (the next
// library says it); one of less than four minutes is not (8,191 notes would be 34 a second all along).
bool NeedsWholeChart(Work& w, const fs::path& charts) {
  if (w.wtde) return false;  // its own converter cuts them, and writes no second chart
  const Block& o = *w.old;
  if (const std::string past = o.Get("notes_past"); !past.empty()) {
    w.notes_known = true;
    std::error_code ec;
    return past != "0" && !fs::is_regular_file(charts / PathOf(WholePakFileOf(o)), ec);
  }
  w.notes_known = Number(o.Get("duration"), 0) < 240 || !CutAtLimit(charts / PathOf(PakFileOf(o)));
  return !w.notes_known;
}

// Then: whether it changed since the last scan and why. `left`: the songs left out before.
void Classify(Work& w, const fs::path& charts, const DrumScan& drums, const LeftOuts& left) {
  w.chart_stamp = PartStamp(w, w.of_chart);
  w.audio_stamp = PartStamp(w, w.of_audio);
  w.stamp = LegacyStamp(w, w.Converter(), kRockBandVersion);
  w.changed = true;
  if (!w.old) {
    const auto it = left.find(PathKey(w.folder));
    const bool before = it != left.end() && (it->second.stamp.empty() || it->second.stamp == LeftStamp(w));
    w.reason = before ? CloneHeroReason::kLeftOut : CloneHeroReason::kNew;
    if (before) w.left_line = it->second.line;
    return;
  }
  const Block& o = *w.old;
  if (w.rock_band && w.audio_bytes == 0) {  // its audio's size in the package, as the last scan found it
    const std::string extents = o.Get("extents");
    for (size_t at = 0; at < extents.size();) {
      const size_t plus = extents.find('+', at);
      if (plus == std::string::npos) break;
      w.audio_bytes += std::strtoull(extents.c_str() + plus + 1, nullptr, 10);
      at = extents.find(',', plus);
      if (at == std::string::npos) break;
      ++at;
    }
  }
  int converter = Number(o.Get("converter"), 0), rock_band = Number(o.Get("rock_band"), 0);
  const std::string was = o.Get("stamp");
  if (converter) {
    w.same_files = LegacyStamp(w, converter, rock_band) == was;
  } else {
    for (int c = kConverterVersion; c >= 1 && !w.same_files; --c) {
      for (int r = w.rock_band ? kRockBandVersion : 0; r >= (w.rock_band ? 1 : 0) && !w.same_files; --r) {
        if (LegacyStamp(w, c, r) == was) w.same_files = true, converter = c, rock_band = r;
      }
    }
  }
  const int measured = Number(o.Get("audio_measure"), converter >= kFirstConverterMeasured ? 1 : 0);
  w.converter_was = converter, w.rock_band_was = rock_band, w.measured_was = measured;
  std::error_code ec;
  const bool pak = fs::file_size(charts / PathOf(PakFileOf(o)), ec) && !ec;
  const std::string audio_was = o.Get("audio_files");
  const bool same_audio = w.same_files || (!audio_was.empty() && audio_was == w.audio_stamp);
  if (!w.same_files) {
    w.reason = same_audio ? CloneHeroReason::kChart : CloneHeroReason::kAudio;
  } else if (!pak) {
    w.reason = CloneHeroReason::kChart;
  } else if (NeedsWholeChart(w, charts)) {  // before the converter's: chosen without asking (OnByDefault)
    w.reason = CloneHeroReason::kLongChart;
  } else if (converter < w.Converter() || (w.rock_band && rock_band < kRockBandVersion)) {
    w.reason = CloneHeroReason::kConverter;
  } else if (measured < w.Measure()) {
    w.reason = CloneHeroReason::kMeasure;
  } else {
    w.reuse = true;
    w.hash = o.Get("chart");
    if (!NeedsDrums(w, drums)) {
      w.changed = false;
      return;
    }
    w.reason = CloneHeroReason::kChart;  // its drummer's hits: the notes made again
  }
  // The audio's numbers of before serve a rebuild of the notes: the same audio (measured as the block says).
  w.reuse_audio = (w.reason == CloneHeroReason::kChart || w.reason == CloneHeroReason::kConverter ||
                   w.reason == CloneHeroReason::kLongChart) && same_audio && AudioMeasured(o);
}

// A song left as it is this time (not chosen, or the scan cancelled before it): its block of before, the parts' lines
// added when its files are as the block says.
void KeepAsItWas(Work& w) {
  w.reuse = true;
  w.hash = w.old->Get("chart");
  w.made = *w.old;
  if (w.same_files) SetVersions(*w.made, w, w.converter_was, w.rock_band_was, w.measured_was);
}

// Then, for a song to convert: its notes read for their hash (the id and the duplicates), let go.
void ReadHash(Work& w) {
  if (w.rock_band) {
    const RockBandSong& song = *w.rock_band;
    try {
      w.audio = FindRockBandAudio(song);
      if (w.audio.encrypted) {
        w.LeaveOut("encrypted");
        return;
      }
    } catch (const std::exception& e) {
      w.LeaveOut("audio", e.what());
      return;
    }
    try {
      w.chart = ReadRockBandNotes(song);
    } catch (const std::exception& e) {
      w.LeaveOut("chart", e.what());
      return;
    }
  } else {
    try {
      w.chart = ReadSpan(*w.chart_file, size_t(256) << 20);  // a WT:DE song's: its pak
    } catch (const std::exception& e) {
      w.LeaveOut("chart", e.what());
      return;
    }
  }
  w.hash = Hex16(Fnv(kFnvStart, w.chart.data(), w.chart.size()));
  Bytes().swap(w.chart);  // its memory let go (= {} would keep the capacity)
}

// Parts of a file as the library writes them.
std::string Extents(const std::vector<FilePart>& parts) {
  std::string s;
  for (const FilePart& p : parts) s += (s.empty() ? "" : ",") + std::to_string(p.offset) + "+" + std::to_string(p.size);
  return s;
}

// A Rock Band song's own lines: its audio, in the package.
void AddRockBand(Block& b, const Work& w, int channels) {
  const RockBandSong& song = *w.rock_band;
  std::error_code ec;
  b.Add("source", "rockband");
  if (!song.singer.empty()) b.Add("singer", song.singer);
  b.Add("package", Utf8Of(w.audio.file));
  b.Add("package_size", std::to_string(fs::file_size(w.audio.file, ec)));
  b.Add("extents", Extents(w.audio.parts));
  for (const auto& [stem, list] : song.mixes) {
    std::string mix;
    for (const RockBandChannel& m : list) {
      if (m.channel >= channels) continue;
      char text[64];
      std::snprintf(text, sizeof text, "%s%d:%.4f:%.4f", mix.empty() ? "" : ",", m.channel, double(m.left), double(m.right));
      mix += text;
    }
    if (!mix.empty()) b.Add("mix", stem + "|" + mix);
  }
}

// A song's pak written beside the library (WritePak). Its line file=: the game's name for it, then its place there.
std::string WritePakFile(const fs::path& charts, const std::string& id, const Bytes& pak) {
  return "data\\songs\\" + id + "_song.pak.xen|" + WritePak(charts, id, pak);
}

// The four digits of a year in `s`, or nothing.
std::string YearOf(const std::string& s) {
  for (size_t i = 0; i + 4 <= s.size(); ++i) {
    if (std::all_of(s.begin() + i, s.begin() + i + 4, [](char ch) { return ch >= '0' && ch <= '9'; })) return s.substr(i, 4);
  }
  return {};
}

// The game's own files the songs of World Tour: Definitive Edition are converted with, read by the first of a scan.
std::mutex g_game_data_mutex;
fs::path g_game_data;  // ReserveCloneHeroIds
struct WtdeTools {
  const WtSongConverter& Converter() {
    std::lock_guard lock(mutex);
    if (!converter && error.empty()) {
      fs::path data;
      {
        std::lock_guard data_lock(g_game_data_mutex);
        data = g_game_data;
      }
      try {
        if (data.empty()) throw std::runtime_error("the game's files are not chosen yet");
        converter = std::make_unique<WtSongConverter>(data);
      } catch (const std::exception& e) {
        error = e.what();
      }
    }
    if (!converter) throw std::runtime_error(error);
    return *converter;
  }

 private:
  std::mutex mutex;
  std::unique_ptr<WtSongConverter> converter;
  std::string error;
};

// Make, for a song of World Tour: Definitive Edition: the game reads its banks where they are.
void MakeWtde(Work& w, const fs::path& charts, WtdeTools& tools, bool analyze) {
  const WtdeSong& song = *w.wtde;
  Block b;
  b.Add("id", w.id);
  std::string title = Plain(song.Info("title"));
  if (title.empty()) title = Utf8Of(w.folder.filename());
  std::vector<std::pair<const WtdeSong::Bank*, WtdeBank>> banks;
  try {
    for (const WtdeSong::Bank& bank : song.banks) banks.emplace_back(&bank, ReadWtdeBank(bank.file));
  } catch (const std::exception& e) {
    w.LeaveOut("format", e.what());
    return;
  }
  uint64_t frames = 0;
  uint32_t rate = 1;
  for (const auto& [bank, is] : banks) {
    if (bank->suffix == "1") frames = is.frames, rate = is.rate;
  }
  const int seconds = int(frames / rate);
  if (analyze) {
    b.Add("stamp", w.stamp);
    b.Add("parts", std::to_string(kChartGuitar | kChartBass | kChartDrums));
    b.Add("duration", std::to_string(seconds));
    b.Add("source", "wtde");
    b.Add("folder", Utf8Of(w.folder));
    w.made = std::move(b);
    return;
  }
  WtdeChart c;
  try {
    // Read again (ReadHash let it go), and checked: a chart changed between the two reads is the scan's next.
    const Bytes pak = ReadSpan(*w.chart_file, size_t(256) << 20);
    if (Hex16(Fnv(kFnvStart, pak.data(), pak.size())) != w.hash) throw std::runtime_error("it changed while it was read");
    c = MakeWtdeChart(tools.Converter(), song, pak, w.id);
  } catch (const std::exception& e) {
    w.LeaveOut("chart", e.what());
    return;
  }
  if (!(c.parts & (kChartGuitar | kChartBass | kChartDrums))) {
    w.LeaveOut("part");
    return;
  }
  Log("clone hero: %s: World Tour: Definitive Edition's: %s, %d animations (%d unreadable), %d clips (%d without their "
      "animations), %d loops (%d of another game's, replaced)%s", Utf8Of(w.folder).c_str(),
      c.own_show ? "its own show" : "no show, one made", c.anims, c.lost_anims, c.clips, c.lost_clips, c.loops + c.other_loops, c.other_loops,
      c.notes_cut ? (", " + std::to_string(c.notes_cut) + " notes past the game's most left out").c_str() : "");
  std::string volume, loudness;
  if (w.reuse_audio) {
    volume = w.old->Get("volume_db"), loudness = w.old->Get("loudness");
  } else {
    char text[32];
    try {
      const double lufs = MeasureWtdeLoudness(song);
      // The game plays the banks as they are: a quiet song is not raised far, there is no limiter to hold its peaks.
      constexpr double kMostRaised = 6.0;
      std::snprintf(text, sizeof text, "%.1f", std::min(loudness::GainFor(lufs), kMostRaised));
      volume = text;
      std::snprintf(text, sizeof text, "%.2f", lufs);
      loudness = text;
    } catch (const std::exception& e) {
      Log("clone hero: %s: its loudness not measured: %s", Utf8Of(w.folder).c_str(), e.what());
      std::snprintf(text, sizeof text, "%.1f", std::clamp(std::atof(song.Info("volume").c_str()), -30.0, 6.0));
      volume = text;
    }
  }
  const std::string file = WritePakFile(charts, w.id, c.pak);
  const int guitar = c.parts & kChartGuitar ? Rating(-1, c.guitar_rate) : 0;
  const int bass = c.parts & kChartBass ? Rating(-1, c.bass_rate) : 0;
  const int drums = c.parts & kChartDrums ? Rating(-1, c.drums_rate / 2) : 0;
  b.Add("source", "wtde");
  b.Add("title", OneLine(title));
  b.Add("artist", OneLine(Plain(Get(w.ini, "artist"))));
  b.Add("album", OneLine(Plain(Get(w.ini, "album"))));
  b.Add("charter", OneLine(Plain(Get(w.ini, "charter"))));
  b.Add("playlist", OneLine(w.playlist));
  b.Add("year", YearOf(song.Info("year")));
  b.Add("genre", OneLine(Plain(Get(w.ini, "genre"))));
  b.Add("duration", std::to_string(std::max(seconds, int(c.last_ms / 1000))));
  b.Add("level", "-1");
  b.Add("parts", std::to_string(c.parts));
  b.Add("guitar", std::to_string(guitar));
  b.Add("bass", std::to_string(bass));
  b.Add("vocals", std::to_string(c.parts & kChartVocals ? Rating(-1, c.vocals_rate) : 0));
  b.Add("band", std::to_string(std::max({guitar, bass, drums})));
  if (drums) {
    b.Add("drums", std::to_string(drums));
    b.Add("drum_lanes", "5");
    if (c.double_kick) b.Add("double_kick", "1");
  }
  if (LowerAscii(song.Info("singer")) == "female") b.Add("singer", "female");
  b.Add("rate", std::to_string(rate));
  b.Add("frames", std::to_string(frames));
  b.Add("volume_db", volume);
  if (!loudness.empty()) b.Add("loudness", loudness);
  // Its entry in its own game's list.
  if (const std::string s = OneLine(song.Info("countoff")); !s.empty()) b.Add("countoff", s);
  if (const double speed = std::atof(song.Info("vocalsscrollspeed").c_str()); speed >= 0.5 && speed <= 3.0) {
    b.Add("vocals_scroll_speed", OneLine(song.Info("vocalsscrollspeed")));
  }
  for (const auto& [line, low, high] : {std::tuple{"thin_8", "low8bars", "high8bars"}, std::tuple{"thin_16", "low16bars", "high16bars"}}) {
    const int from = Number(song.Info(low), -1), to = Number(song.Info(high), -1);
    if (from >= 0 && to > 0) b.Add(line, std::to_string(from) + " " + std::to_string(to));
  }
  b.Add("folder", Utf8Of(w.folder));
  b.Add("chart", w.hash);
  b.Add("stamp", w.stamp);
  SetVersions(b, w, w.Converter(), 0, w.reuse_audio ? w.measured_was : w.Measure());
  b.Add("file", file);
  for (const auto& [bank, is] : banks) {
    b.Add("bank", bank->suffix + "|" + Utf8Of(bank->file) + "|" + std::to_string(is.size) +
                      (is.encrypted.empty() ? "" : "|" + is.encrypted));
  }
  w.made = std::move(b);
}

// The extra stems of another sample rate than the song's other files left out, instead of the song.
void LeaveOtherRates(Work& w) {
  const auto extra = [](const auto& s) { return IsExtraStem(s.first); };
  if (w.stems.empty() || extra(w.stems[0]) || std::none_of(w.stems.begin(), w.stems.end(), extra)) return;
  const auto rate = [](const FileSpan& span) {
    const std::unique_ptr<AudioFile> file = AudioFile::Open(span);
    return file ? file->rate() : 0;
  };
  const uint32_t first = rate(w.stems[0].second);
  std::erase_if(w.stems, [&](const auto& s) {
    if (!extra(s) || rate(s.second) == first) return false;
    Log("clone hero: %s: its %s has another sample rate: left out", Utf8Of(w.folder).c_str(), s.first.c_str());
    return true;
  });
}

// Then: its chart converted and its audio measured.
void Make(Work& w, const fs::path& charts, const DrumScan& scan, WtdeTools& tools, bool analyze = false) {
  if (w.reuse) {
    if (!w.made) w.made = *w.old;
    if (!w.audio_key.empty() && w.old->Get("audio_key").empty()) w.made->Add("audio_key", w.audio_key);
    if (w.same_files) SetVersions(*w.made, w, w.converter_was, w.rock_band_was, w.measured_was);
    return;
  }
  if (w.wtde) {
    MakeWtde(w, charts, tools, analyze);
    return;
  }
  Source source;
  try {
    // Read again (Look let it go), and checked: a chart changed between the two reads is the scan's next.
    if (w.rock_band) w.chart = ReadRockBandNotes(*w.rock_band);
    else if (w.chart_file) w.chart = ReadSpan(*w.chart_file, size_t(256) << 20);
    if (Hex16(Fnv(kFnvStart, w.chart.data(), w.chart.size())) != w.hash) throw std::runtime_error("it changed while it was read");
    source = w.midi ? MidiSource(w.chart, w.ini) : ChartSource(ReadChart(TextOf(w.chart)), w.ini);
    Bytes().swap(w.chart);  // its memory let go (= {} would keep the capacity)
  } catch (const std::exception& e) {
    w.LeaveOut("chart", e.what());
    return;
  }
  // A song without a song.ini: the chart's own names (Clone Hero reads both).
  auto named = [&](const char* ini_key, const char* chart_key) {
    std::string s = Plain(Get(w.ini, ini_key));
    return s.empty() ? Plain(Get(source.song, chart_key)) : s;
  };
  std::string title = named("name", "name");
  if (title.empty()) title = Utf8Of(w.folder.extension() == ".sng" ? w.folder.stem() : w.folder.filename());
  Audio audio;
  try {
    std::vector<SongFile> files;
    LeaveOtherRates(w);
    const bool bass = std::any_of(w.stems.begin(), w.stems.end(), [](const auto& s) { return s.first == "bass"; });
    for (const auto& [name, span] : w.stems) {
      // A song of one file plays it as its band's track (Make: "song"); the crowd is read for the length only.
      const double weight = w.stems.size() == 1 ? 0.0 : loudness::StemWeightDb(name, bass);
      files.push_back({span, {}, std::isinf(weight) ? -200.0f : float(weight)});
    }
    if (w.rock_band) {
      const auto all = w.rock_band->mixes.find("preview");  // everything but the crowd
      if (all == w.rock_band->mixes.end()) throw std::runtime_error("its package does not say where its audio plays");
      files.push_back({{w.audio.file, w.audio.parts, {}}, all->second});
    }
    if (w.reuse_audio && !analyze) {
      // As the last scan measured it: no audio file read (a Rock Band song's channels from its header, once).
      audio.rate = uint32_t(Number(w.old->Get("rate"), 0));
      audio.frames = std::strtoull(w.old->Get("frames").c_str(), nullptr, 10);
      audio.channels = Number(w.old->Get("channels"), 0);
      if (w.rock_band && !audio.channels) audio.channels = MeasureAudio(files, false).channels;
    } else {
      audio = MeasureAudio(files, !analyze);
    }
  } catch (const std::exception& e) {
    w.LeaveOut("format", e.what());
    return;
  }
  if (analyze) {
    uint32_t parts = 0;
    if (Any(source.guitar)) parts |= kChartGuitar;
    if (Any(source.bass)) parts |= kChartBass;
    if (Any(source.drums)) parts |= kChartDrums;
    if (!parts) {
      w.LeaveOut("part");
      return;
    }
    Block b;
    b.Add("id", w.id);
    b.Add("stamp", w.stamp);
    b.Add("parts", std::to_string(parts));
    b.Add("duration", std::to_string(audio.frames / audio.rate));
    b.Add("folder", Utf8Of(w.folder));
    if (!(parts & kChartDrums)) {
      if (w.audio_key.empty()) w.audio_key = AudioKeyOf(w);
      b.Add("audio_key", w.audio_key);
      if (w.old && w.old->Get("audio_key") == w.audio_key) b.Add("drum_note", w.old->Get("drum_note"));
    }
    if (w.rock_band) AddRockBand(b, w, audio.channels);
    for (const auto& [name, span] : w.stems) b.Add("stem", name + "|" + Utf8Of(span.path));
    w.made = std::move(b);
    return;
  }
  // A chart without drums: the drummer plays what is heard.
  DrumRecord drummer;
  bool heard = false;
  if (!Any(source.drums) && (Any(source.guitar) || Any(source.bass))) {
    try {
      heard = Drummer(w, scan, drummer);
    } catch (const std::exception& e) {
      w.LeaveOut("chart", e.what());
      return;
    }
    if (scan.cancel && *scan.cancel) return;
  }
  Converted c;
  Bytes pak, whole;  // `whole`: with the notes past the game's arrays, for a song that has them
  try {
    std::vector<RockBandFace> faces;
    if (w.rock_band) faces = ReadRockBandFaces(ReadRockBandFace(*w.rock_band));
    c = Convert(source, w.ini, w.id, int64_t(audio.frames * 1000 / audio.rate), heard ? &drummer.hits : nullptr, faces,
                w.rock_band.has_value());
    if (!faces.empty() && !c.own_face) {
      Log("clone hero: %s: Rock Band's face animation does not follow its singing: one from the lyrics",
          Utf8Of(w.folder).c_str());
    }
    if (c.notes_cut) {
      Log("clone hero: %s: %d notes past the game's %d a part: a second chart has them",
          Utf8Of(w.folder).c_str(), int(c.notes_cut), int(kMaxTrackNotes));
    }
    if (c.parts & (kChartGuitar | kChartBass | kChartDrums)) pak = CustomSongPak(c.song);
    if (c.notes_cut && !pak.empty()) {
      for (auto& [name, section] : c.whole) c.song.sections[name] = std::move(section);
      whole = CustomSongPak(c.song);
    }
  } catch (const std::exception& e) {
    w.LeaveOut("chart", e.what());
    return;
  }
  if (pak.empty()) {
    w.LeaveOut("part");
    return;
  }
  const std::string file = WritePakFile(charts, w.id, pak);
  const std::string file_full = whole.empty() ? std::string() : WritePak(charts, w.id + "_full", whole);

  std::string year = YearOf(Get(w.ini, "year"));
  if (year.empty()) year = YearOf(Get(source.song, "year"));
  const int seconds = int(audio.frames / audio.rate);
  int preview = Number(Get(w.ini, "preview_start_time"), -1);
  if (preview < 0 || preview >= seconds * 1000) preview = seconds * 300;  // none: at three tenths of the song
  const int level = Number(Get(w.ini, "diff_guitar"), -1);
  const int guitar = c.parts & kChartGuitar ? Rating(level, c.guitar_rate) : 0;
  int bass_level = Number(Get(w.ini, "diff_bass"), -1);
  if (bass_level < 0) bass_level = Number(Get(w.ini, "diff_rhythm"), -1);
  const int bass = c.parts & kChartBass ? Rating(bass_level, c.bass_rate) : 0;
  const int drums = c.parts & kChartDrums ? Rating(Number(Get(w.ini, "diff_drums"), -1), c.drums_rate / 2) : 0;
  const int vocals = c.parts & kChartVocals ? Rating(Number(Get(w.ini, "diff_vocals"), -1), c.vocals_rate) : 0;
  const int band_level = Number(Get(w.ini, "diff_band"), -1);
  char gain[32];
  std::snprintf(gain, sizeof gain, "%.1f", audio.gain_db);

  Block b;
  b.Add("id", w.id);
  b.Add("title", OneLine(title));
  b.Add("artist", OneLine(named("artist", "artist")));
  b.Add("album", OneLine(named("album", "album")));
  b.Add("charter", OneLine(named(Get(w.ini, "charter").empty() ? "frets" : "charter", "charter")));
  b.Add("playlist", OneLine(w.playlist));
  b.Add("year", year);
  b.Add("genre", OneLine(named("genre", "genre")));
  b.Add("duration", std::to_string(seconds));
  b.Add("level", std::to_string(level));
  b.Add("parts", std::to_string(c.parts));
  b.Add("guitar", std::to_string(guitar));
  b.Add("bass", std::to_string(bass));
  b.Add("vocals", std::to_string(vocals));
  if (c.vocals_why == "alphabet") b.Add("vocals_note", c.vocals_why);
  b.Add("band", std::to_string(band_level >= 0 ? Rating(band_level, 0) : std::max({guitar, bass, drums})));
  if (drums) {
    b.Add("drums", std::to_string(drums));
    b.Add("drum_lanes", source.five_lanes ? "5" : "4");
    if (c.double_kick) b.Add("double_kick", "1");
  }
  if (!w.audio_key.empty()) b.Add("audio_key", w.audio_key);
  if (heard) {
    b.Add("drum_hits", drummer.Tag());
    if (drummer.stem) b.Add("drum_source", "stem");
  }
  if (!w.drum_note.empty()) b.Add("drum_note", OneLine(w.drum_note));
  b.Add("preview_start", std::to_string(preview));
  b.Add("rate", std::to_string(audio.rate));
  b.Add("frames", std::to_string(audio.frames));
  if (audio.channels) b.Add("channels", std::to_string(audio.channels));
  if (w.reuse_audio) {
    b.Add("gain_db", w.old->Get("gain_db"));
    if (const std::string l = w.old->Get("loudness"); !l.empty()) b.Add("loudness", l);
    if (const std::string l = w.old->Get("limit"); !l.empty()) b.Add("limit", l);
  } else {
    b.Add("gain_db", gain);
    char lufs[64];
    std::snprintf(lufs, sizeof lufs, "%.2f %.2f", audio.lufs, audio.true_peak);
    b.Add("loudness", lufs);  // integrated LUFS and true peak (dBTP) before the gain: for the record
    if (!audio.limit.empty()) b.Add("limit", loudness::EnvelopeToText(audio.limit));
  }
  b.Add("folder", Utf8Of(w.folder));
  b.Add("chart", w.hash);
  b.Add("stamp", w.stamp);
  b.Add("notes_past", std::to_string(c.notes_cut));  // before SetVersions, which says 0 where nothing does
  SetVersions(b, w, kConverterVersion, kRockBandVersion, w.reuse_audio ? w.measured_was : kAudioMeasureVersion);
  b.Add("file", file);
  if (!file_full.empty()) b.Add("file_full", file_full);  // what the game plays; `file` is for one of before
  for (const auto& [name, span] : w.stems) {
    const std::string playback = w.stems.size() == 1 ? "song" : name;
    if (playback != name) b.Add("drum_stem", "1");
    b.Add("stem", playback + "|" + Utf8Of(span.path));
    if (!span.parts.empty()) {  // inside a .sng
      std::string mask;
      for (const uint8_t m : span.mask) mask += "0123456789abcdef"[m >> 4], mask += "0123456789abcdef"[m & 15];
      b.Add("stem_part", playback + "|" + Extents(span.parts) + "|" + mask);
    }
  }
  if (w.rock_band) AddRockBand(b, w, audio.channels);
  w.made = std::move(b);
}

// The QBKeys of the disc's song names (ReserveCloneHeroIds).
std::mutex g_disc_mutex;
std::vector<uint32_t> g_disc_keys;
bool g_disc_read = false;

// The processor's hardware threads (1 when Windows does not say).
unsigned HardwareThreads() { return std::max(1u, std::thread::hardware_concurrency()); }

// The scan's threads: the processor's but one (for the launcher's window), at most 16 (each holds a song's chart and
// pak: ~15 MB). A processor of 4 threads gets 3; one of 24, 16.
unsigned ScanThreads() { return std::clamp(HardwareThreads() - 1, 1u, 16u); }

// `each` over every item on several threads; `cancel` stops it (Cancelled thrown), a first exception too. Never more
// threads than the processor has, one left for the launcher's window (the scan asks for 6: a processor of 4 threads
// gets 3, one of 2 gets 1).
template <typename F>
void Parallel(size_t count, const std::atomic<bool>* cancel, F&& each,
              unsigned threads = std::clamp(HardwareThreads() / 2, 1u, 6u), bool low_priority = false) {
  threads = std::clamp(threads, 1u, std::max(1u, HardwareThreads() - 1));
  std::atomic<size_t> next{0};
  std::atomic<bool> stop{false};
  std::exception_ptr failed;
  std::mutex mutex;
  auto run = [&] {
    if (low_priority) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
      const size_t i = next++;
      if (i >= count || stop || (cancel && *cancel)) return;
      try {
        each(i);
      } catch (...) {
        std::lock_guard lock(mutex);
        if (!failed) failed = std::current_exception();
        stop = true;
      }
    }
  };
  std::vector<std::jthread> pool;
  for (unsigned t = 0; t < threads && t < count; ++t) pool.emplace_back(run);
  for (std::jthread& t : pool) t.join();
  if (failed) std::rethrow_exception(failed);
  if (cancel && *cancel) throw Cancelled{};
}

// Whether a file may be a Rock Band package: most have no extension, some one of their makers' ("rb3con").
bool MayBePackage(const std::string& name, const fs::directory_entry& file) {
  static const std::set<std::string> kOther{"ogg", "opus", "mp3", "wav", "flac", "m4a", "ini", "chart", "mid", "midi", "png", "jpg",
                                            "jpeg", "bmp", "gif", "webp", "mp4", "webm", "avi", "mkv", "mpg", "txt", "rtf", "md",
                                            "pdf", "doc", "zip", "rar", "7z", "xml", "json", "html", "url", "lnk", "db", "dat",
                                            "exe", "dll", "bat", "rpp", "bak", "psd", "svg", "srt", "log", "header", "xen", "dta",
                                            "mogg", "milo_xbox", "png_xbox"};
  const size_t dot = name.rfind('.');
  if (dot != std::string::npos && kOther.count(name.substr(dot + 1))) return false;
  std::error_code ec;
  const uintmax_t size = file.file_size(ec);
  return !ec && size > 0x10000;
}

// A WT:DE song of `w`'s folder, whose song.ini names its files; its texts by Clone Hero's keys.
bool FindWtde(Work& w) {
  const FileSpan* ini = FileOf(w, "song.ini");
  if (!ini) return false;
  try {
    w.wtde = ReadWtdeSong(w.folder, TextOf(ReadSpan(*ini, size_t(1) << 20)));
  } catch (const std::exception&) {
    return false;
  }
  if (!w.wtde) return false;
  w.ini["name"] = w.wtde->Info("title");
  for (const char* key : {"artist", "year", "genre", "album"}) {
    if (const std::string text = w.wtde->Info(key); !text.empty()) w.ini[key] = text;
  }
  if (LowerAscii(w.wtde->author) != "ghsdk") w.ini["charter"] = w.wtde->author;  // the program's own name
  return true;
}

// Every folder under `root` with a chart, every song of a Rock Band package or songs.dta and every .sng file.
// `categories`: World Tour: Definitive Edition's categories found, their names by their checksum.
void Find(const fs::path& root, std::vector<Work>& works, std::set<std::wstring>& seen, const std::atomic<bool>* cancel,
          const fs::path& only = {}, std::map<std::string, std::string>* categories = nullptr) {
  std::vector<fs::path> pending{root};
  while (!pending.empty()) {
    if (cancel && *cancel) throw Cancelled{};
    const fs::path dir = std::move(pending.back());
    pending.pop_back();
    if (!seen.insert(PathKey(dir)).second) continue;  // a folder inside another of the player's
    std::error_code ec;
    Work w;
    w.folder = dir;
    std::optional<fs::path> content;  // a WT:DE song's files, not looked into for more songs
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
      std::error_code e;
      // A junction or a link is not followed: it could lead back up.
      const DWORD attributes = GetFileAttributesW(it->path().c_str());
      if (attributes == INVALID_FILE_ATTRIBUTES) continue;
      if (attributes & FILE_ATTRIBUTE_DIRECTORY) {
        if (!only.empty() || attributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        if (LowerAscii(Utf8Of(it->path().filename())) == "content") content = it->path();
        else pending.push_back(it->path());
        continue;
      }
      const std::string name = LowerAscii(Utf8Of(it->path().filename()));
      if (!only.empty() && PathKey(only) != PathKey(dir) && PathKey(it->path()) != PathKey(only)) continue;
      if (name.size() > 4 && name.substr(name.size() - 4) == ".sng") {
        Work sng;
        sng.folder = it->path();
        if (std::optional<SngFile> file = ReadSng(it->path()); file && (file->files.count("notes.chart") || file->files.count("notes.mid"))) {
          const fs::path relative = dir.lexically_relative(root);
          if (!relative.empty() && relative != ".") sng.playlist = Utf8Of(*relative.begin());
          sng.ini.insert(file->metadata.begin(), file->metadata.end());
          for (auto& [inside, span] : file->files) sng.files.emplace(inside, std::move(span));
        } else {
          sng.LeaveOut("sng");
          sng.out->title = Utf8Of(it->path().stem());
        }
        works.push_back(std::move(sng));
        continue;
      }
      if ((only.empty() || PathKey(only) != PathKey(dir)) && (name == "songs.dta" || MayBePackage(name, *it))) {
        for (RockBandSong& song : ReadRockBandPackage(it->path())) {
          Work r;
          r.folder = it->path() / PathOf(song.key);
          r.playlist = song.game;
          r.ini.insert(song.ini.begin(), song.ini.end());
          r.rock_band = std::move(song);
          works.push_back(std::move(r));
        }
      }
      if (categories && name == "category.ini") {
        try {
          if (auto c = ReadWtdeCategory(TextOf(ReadSpan({it->path(), {}, {}}, size_t(1) << 20)))) categories->insert(std::move(*c));
        } catch (const std::exception&) {
        }
      }
      w.files.emplace(name, FileSpan{it->path(), {}, {}});
    }
    const bool chart = w.files.count("notes.chart") || w.files.count("notes.mid");
    const bool here = only.empty() || PathKey(only) == PathKey(dir);
    const bool wtde = here && !chart && FindWtde(w);
    if (content && !wtde) pending.push_back(*content);
    if (here && (chart || wtde)) {
      // The pack it is in: the folder of the root above it.
      const fs::path relative = dir.lexically_relative(root);
      if (std::distance(relative.begin(), relative.end()) > 1) w.playlist = Utf8Of(*relative.begin());
      works.push_back(std::move(w));
    }
  }
}

// A line of left_out.txt: why, where, the names, the detail, and the stamp of its files (Classify: the next scan does
// not try it again unless they change or the player asks).
void AddLeftOut(std::string& text, const CloneHeroLeftOut& o, const std::string& stamp) {
  text += OneLine(o.kind) + "\t" + OneLine(Utf8Of(o.folder)) + "\t" + OneLine(o.title) + "\t" + OneLine(o.artist) + "\t" +
          OneLine(o.detail) + "\t" + stamp + "\n";
}

// song.ini's place of the song in its playlist, as the library has it: made again at each scan, converted or not.
void SetPlaylistLines(Block& b, const Ini& ini) {
  std::erase_if(b.lines, [](const auto& line) {
    return line.first == "playlist_tag" || line.first == "sub_playlist" || line.first == "track";
  });
  if (const std::string tag = OneLine(Plain(Get(ini, "playlist"))); !tag.empty()) b.Add("playlist_tag", tag);
  if (const std::string sub = OneLine(Plain(Get(ini, "sub_playlist"))); !sub.empty()) b.Add("sub_playlist", sub);
  // 16000: Clone Hero's "no number".
  if (const int track = Number(Get(ini, "playlist_track"), 0); track > 0 && track != 16000) {
    b.Add("track", std::to_string(track));
  }
}

std::vector<PlaylistSong> PlaylistSongsOf(const std::vector<const Block*>& blocks) {
  std::vector<PlaylistSong> songs;
  songs.reserve(blocks.size());
  for (const Block* b : blocks) {
    songs.push_back({PathOf(FolderOf(*b)), b->Get("source") == "rockband", b->Get("playlist_tag"), b->Get("sub_playlist")});
  }
  return songs;
}

constexpr const char* kLibraryHead =
    "# Clone Hero songs, written by the launcher (Custom > Songs); the game reads it at its start.\n"
    "# list= is the song's playlist and those inside it, track= its place in it.\n";

// library.txt, each song's list made again (the chosen folders and the playlists' names may have changed).
std::string LibraryText(const std::vector<const Block*>& blocks, const std::vector<fs::path>& roots,
                        PlaylistNames names) {
  const std::vector<PlaylistPlace> places = PlacePlaylists(PlaylistSongsOf(blocks), roots);
  AdoptFolderNames(names, places);
  std::string text = kLibraryHead;
  for (size_t i = 0; i < blocks.size(); ++i) {
    text += "[song]\n";
    for (const auto& [k, v] : blocks[i]->lines) {
      if (k != "list") text += k + "=" + v + "\n";
    }
    std::string list;
    for (const std::string& name : ShownPlaylist(places[i], names)) list += (list.empty() ? "" : "|") + name;
    if (!list.empty()) text += "list=" + OneLine(list) + "\n";
    text += "\n";
  }
  return text;
}

// list_names.txt's lines: "playlist:" and a playlist's key, or (before 2026-12-15) a list's folder ("|*" after a chosen
// one's: its songs directly in it), and the name given.
struct ListName {
  std::string of, name;
};
constexpr std::string_view kPlaylistLine = "playlist:";

std::vector<ListName> ReadListNames(const fs::path& folder) {
  std::vector<ListName> names;
  const fs::path path = folder / L"list_names.txt";
  std::error_code ec;
  if (fs::status(path, ec).type() == fs::file_type::not_found) return names;
  EachLine(TextOf(ReadBytes(path)), [&](std::string_view line) {
    const size_t tab = line.find('\t');
    if (line.empty() || line[0] == '#' || tab == std::string_view::npos || tab == 0 || tab + 1 >= line.size()) return;
    names.push_back({std::string(line.substr(0, tab)), std::string(line.substr(tab + 1))});
  });
  return names;
}

bool Under(const std::wstring& folder, const std::wstring& root) { return FolderUnder(folder, root); }

}  // namespace

std::string SearchText(std::string_view text) {
  std::wstring w = WideOf(text);
  if (w.empty()) return {};
  // Letters apart from their accents (NFD), the accents dropped.
  std::wstring apart(w.size() * 4 + 16, L'\0');
  const int n = NormalizeString(NormalizationD, w.data(), int(w.size()), apart.data(), int(apart.size()));
  if (n > 0) {
    apart.resize(size_t(n));
    w = std::move(apart);
  }
  std::erase_if(w, [](wchar_t c) { return c >= 0x0300 && c <= 0x036F; });
  CharLowerBuffW(w.data(), DWORD(w.size()));
  return NarrowOf(w);
}

fs::path CloneHeroFolder(const fs::path& exe_dir) { return GameUserDataFolder(exe_dir) / L"clonehero"; }

namespace {

// singers.txt: the songs whose singer the player chose, by id.
std::map<std::string, std::string> ReadSingers(const fs::path& folder) {
  std::map<std::string, std::string> out;
  std::error_code ec;
  if (!fs::exists(folder / L"singers.txt", ec)) return out;
  EachLine(TextOf(ReadBytes(folder / L"singers.txt")), [&](std::string_view line) {
    const size_t eq = line.find('=');
    if (eq == std::string_view::npos) return;
    const std::string_view id = Trim(line.substr(0, eq)), sex = Trim(line.substr(eq + 1));
    if (!id.empty() && (sex == "male" || sex == "female")) out[std::string(id)] = std::string(sex);
  });
  return out;
}

}  // namespace

bool SetCloneHeroSinger(const fs::path& folder, const std::string& id, bool female) {
  try {
    std::map<std::string, std::string> singers = ReadSingers(folder);
    singers[id] = female ? "female" : "male";
    std::string text;
    for (const auto& [song, sex] : singers) text += song + "=" + sex + "\n";
    std::error_code ec;
    fs::create_directories(folder, ec);
    WriteWhole(folder / L"singers.txt", text.data(), text.size());
    return true;
  } catch (const std::exception& e) {
    Log("clone hero: the singer not saved: %s", e.what());
    return false;
  }
}

namespace {

CloneHeroDrummer DrummerOf(const Block& b, uint32_t parts) {
  if (parts & kChartDrums) return CloneHeroDrummer::kChart;
  const std::string hits = b.Get("drum_hits");  // DrumRecord::Tag
  if (hits.empty()) return CloneHeroDrummer::kNone;
  if (b.Get("drum_source") == "stem") return CloneHeroDrummer::kStem;
  if (!hits.starts_with("ai:")) return CloneHeroDrummer::kPlain;
  return Number(hits.substr(3), 0) >= kDrumHitsAiVersion ? CloneHeroDrummer::kAi : CloneHeroDrummer::kAiOlder;
}

}  // namespace

CloneHeroLibrary ReadCloneHeroLibrary(const fs::path& folder) {
  CloneHeroLibrary out;
  try {
    const std::map<std::string, std::string> singers = ReadSingers(folder);
    for (const Block& b : ReadBlocks(folder / L"library.txt")) {
      CloneHeroSong s;
      s.id = b.Get("id");
      const auto chosen = singers.find(s.id);
      s.female = (chosen != singers.end() ? chosen->second : b.Get("singer")) == "female";
      s.drum_note = b.Get("drum_note");
      s.title = b.Get("title");
      s.artist = b.Get("artist");
      s.album = b.Get("album");
      s.charter = b.Get("charter");
      s.genre = b.Get("genre");
      s.year = b.Get("year");
      if (s.year == "0") s.year.clear();
      s.duration = Number(b.Get("duration"), 0);
      s.level = Number(b.Get("level"), -1);
      s.parts = uint32_t(Number(b.Get("parts"), Number(b.Get("guitar"), 0) > 0 ? int(kChartGuitar) : 0));
      static constexpr const char* kLevels[] = {"guitar", "bass", "drums", "vocals"};
      for (size_t p = 0; p < std::size(kLevels); ++p) {
        if (s.parts & (1u << p)) s.levels[p] = Number(b.Get(kLevels[p]), 0);
      }
      s.track = Number(b.Get("track"), 0);
      s.playlist = b.Get("playlist_tag");
      s.sub_playlist = b.Get("sub_playlist");
      s.drummer = DrummerOf(b, s.parts);
      s.folder = PathOf(FolderOf(b));
      s.package = PathOf(b.Get("package"));
      s.wtde = b.Get("source") == "wtde";
      s.search = SearchText(s.title + "\n" + s.artist + "\n" + s.album + "\n" + s.charter);
      out.songs.push_back(std::move(s));
    }
    std::error_code ec;
    if (fs::exists(folder / L"left_out.txt", ec)) {
      EachLine(TextOf(ReadBytes(folder / L"left_out.txt")), [&](std::string_view line) {
        std::vector<std::string> f;
        for (size_t at = 0; at <= line.size();) {
          size_t end = line.find('\t', at);
          if (end == std::string_view::npos) end = line.size();
          f.emplace_back(line.substr(at, end - at));
          at = end + 1;
        }
        if (f.size() < 3) return;
        f.resize(5);
        out.left_out.push_back({f[0], f[4], f[2], f[3], PathOf(f[1])});
      });
    }
  } catch (const std::exception&) {
  }
  std::stable_sort(out.songs.begin(), out.songs.end(),
                   [](const CloneHeroSong& a, const CloneHeroSong& b) { return a.search < b.search; });
  std::stable_sort(out.left_out.begin(), out.left_out.end(), [](const CloneHeroLeftOut& a, const CloneHeroLeftOut& b) {
    return SearchText(a.title) < SearchText(b.title);
  });
  return out;
}

namespace {

unsigned DrumWorkers() {
  const unsigned typical = std::clamp(HardwareThreads() / 2, 1u, 6u);
#ifdef _WIN32
  MEMORYSTATUSEX memory{};
  memory.dwLength = sizeof memory;
  if (!GlobalMemoryStatusEx(&memory)) return 1;
#else
  struct {
    unsigned long long ullAvailPhys = 0;
  } memory;
  std::ifstream info("/proc/meminfo");
  for (std::string line; std::getline(info, line);) {
    if (line.starts_with("MemAvailable:")) memory.ullAvailPhys = std::strtoull(line.c_str() + 13, nullptr, 10) << 10;
  }
  if (!memory.ullAvailPhys) return 1;
#endif
  return std::min(typical, unsigned(std::clamp(memory.ullAvailPhys / (300ull << 20), 1ull, 6ull)));
}

std::optional<Work> FindSong(const Block& block, const std::atomic<bool>* cancel) {
  const fs::path path = PathOf(FolderOf(block));
  if (path.empty()) return std::nullopt;
  std::error_code ec;
  const bool loose = fs::is_directory(path, ec);
  const fs::path file = block.Get("source") == "rockband" ? path.parent_path() : path;
  std::vector<Work> works;
  std::set<std::wstring> seen;
  Find(loose ? path : file.parent_path(), works, seen, cancel, file);
  for (Work& w : works) {
    if (!w.out && PathKey(w.folder) == PathKey(path)) return std::move(w);
  }
  return std::nullopt;
}

}  // namespace

struct DrumSamples {
  std::vector<std::vector<SongFile>> songs;
};

namespace {

// What `works` (a folder's, read and not written) or, with none, the library's `songs` hold, and the songs to hear.
void SummarizeSongs(const std::vector<Work>& works, const std::vector<const Block*>& songs, const fs::path& folder,
                    SongAnalysis& analysis, const std::atomic<bool>* cancel) {
  CloneHeroResult& result = analysis.scan;
  for (const Work& w : works) {
    if (!w.out) continue;
    ++analysis.exclusions[w.out->kind];
    ++result.left_out;
  }
  const size_t wanted = DrumWorkers();  // a song each
  auto kept = std::make_shared<DrumSamples>();
  std::vector<std::vector<SongFile>>& samples = kept->songs;
  auto add = [&](const Block& b, const Work* w) {
    if (cancel && *cancel) throw Cancelled{};
    const fs::path path = PathOf(FolderOf(b));
    ++result.songs;
    // A WT:DE song has its own drummer, or none: nothing is heard in its audio.
    const bool charted = (Number(b.Get("parts"), 0) & kChartDrums) != 0 || b.Get("source") == "wtde";
    const bool stem = HasDrumStem(b);
    analysis.stems += stem;
    if (charted) {
      ++analysis.charted;
      return;
    }
    bool there = false;
    const auto record = ReadDrumRecord(folder, b.Get("audio_key"), there);
    analysis.records += record.has_value();
    const int duration = std::max(1, Number(b.Get("duration"), 0));
    analysis.candidates.push_back({b.Get("id"), b.Get("stamp"), path, duration, stem, record.has_value(),
                                   (there && !record) || !b.Get("drum_note").empty(),
                                   record ? record->method : "", record ? record->version : 0,
                                   record && record->stem});
    if (samples.size() >= wanted || stem || duration < 20) return;
    try {
      std::optional<Work> found;
      if (!w || w->reuse) {
        found = FindSong(b, cancel);
        if (!found) return;
        if (found->rock_band) found->audio = FindRockBandAudio(*found->rock_band);
        else {
          std::string bad;
          found->stems = Stems(*found, bad);
        }
        w = &*found;
      }
      bool isolated = false;
      auto files = DrumFiles(*w, isolated);
      if (!isolated && !files.empty()) samples.push_back(std::move(files));
    } catch (const std::exception&) {
      // A bad sample cannot prevent the folder from being added.
    }
  };

  for (const Block* b : songs) add(*b, nullptr);
  for (const Work& w : works) {
    if (w.made) add(*w.made, &w);
  }
  analysis.samples = std::move(kept);
}

#ifndef _WIN32
std::string ProcessorName() {
  std::ifstream info("/proc/cpuinfo");
  for (std::string line; std::getline(info, line);) {
    if (line.starts_with("model name")) return std::string(Trim(std::string_view(line).substr(line.find(':') + 1)));
  }
  return {};
}
#endif

// What the kept rates are of: the processor, the graphics card the AI runs on and the detectors.
std::string DrumRatesKey() {
  std::string processor;
#ifdef _WIN32
  wchar_t name[128] = {};
  DWORD size = sizeof name;
  if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString",
                   RRF_RT_REG_SZ, nullptr, name, &size) == ERROR_SUCCESS) {
    processor = Plain(NarrowOf(name));
  }
#else
  processor = Plain(ProcessorName());
#endif
  return OneLine(processor + ", " + std::to_string(HardwareThreads()) + " threads; " + DrumAiAdapter() + "; plain " +
                 std::to_string(kDrumHitsVersion) + ", ai " + std::to_string(kDrumHitsAiVersion));
}

// Once heard, a song's audio is read again for its loudness and its chart is made again: about this much of the time
// hearing it without the AI takes (12 songs).
constexpr double kRemake = 1.2;

// Starting values: measured on a processor of 6 workers and an RTX 4070 Ti.
DrumRates StartingRates(bool gpu) {
  const double scale = 6.0 / DrumWorkers();
  DrumRates rates;
  rates.gpu = gpu;
  const double remake = 0.0469 / 60 * scale * kRemake;
  rates.plain = 0.0469 / 60 * scale + remake;
  rates.ai = (gpu ? 0.0337 / 60 : 0.2606 / 60 * scale) + remake;
  return rates;
}

void WriteDrumRates(const fs::path& folder, const DrumRates& rates) {
  char numbers[128];
  std::snprintf(numbers, sizeof numbers, "plain=%.9f\nai=%.9f\ngpu=%d\n", rates.plain, rates.ai, int(rates.gpu));
  const std::string text = "# How fast this PC hears a song's drums (seconds a second of audio), for the time the launcher says.\n[song]\nid=@rates\nof=" +
                           DrumRatesKey() + "\n" + numbers;
  fs::create_directories(folder);
  WriteWhole(folder / L"drum_rates.txt", text.data(), text.size());
}

}  // namespace

DrumRates ReadDrumRates(const fs::path& folder) {
  try {
    for (const Block& b : ReadBlocks(folder / L"drum_rates.txt")) {
      DrumRates rates;
      rates.plain = std::strtod(b.Get("plain").c_str(), nullptr);
      rates.ai = std::strtod(b.Get("ai").c_str(), nullptr);
      rates.gpu = b.Get("gpu") == "1";
      rates.measured = true;
      if (b.Get("of") == DrumRatesKey() && std::isfinite(rates.plain) && std::isfinite(rates.ai) && rates.plain > 0 &&
          rates.ai > 0) {
        return rates;
      }
    }
  } catch (const std::exception&) {
  }
  return StartingRates(true);
}

DrumRates MeasureDrumRates(const fs::path& folder, const std::shared_ptr<const DrumSamples>& samples,
                           const std::atomic<bool>& cancel) {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  DrumRates rates = ReadDrumRates(folder);
  DrumAi ai;
  const bool available = ai.Available(rates.ai_error);
  const bool gpu = available && ai.UsesGpu();
  if (rates.measured && (!available || rates.gpu == gpu)) return rates;
  const std::string error = rates.ai_error;
  rates = StartingRates(gpu);
  rates.ai_error = error;
  if (!samples || samples->songs.empty()) return rates;
  const unsigned workers = DrumWorkers();
  double hearing = 0;  // without the AI, what the rest is reckoned from
  auto measure = [&](DrumAi* model, double& rate) {
    using Clock = std::chrono::steady_clock;
    constexpr int seconds = 24;
    std::atomic<int> measured{0};
    const auto start = Clock::now();
    Parallel(samples->songs.size(), &cancel, [&](size_t i) {
      std::string reason;
      if (HearDrums(samples->songs[i], &cancel, reason, model, seconds)) measured += seconds;
      else if (model && !reason.empty()) Log("drum AI calibration: %s", reason.c_str());
    }, workers, true);
    if (!measured) return false;
    const double sampled = std::chrono::duration<double>(Clock::now() - start).count() / measured;
    // A short sample includes startup and may underfill the workers.
    const double heard = sampled * samples->songs.size() / workers;
    if (!model) hearing = heard;
    rate = 0.25 * rate + 0.75 * (heard + hearing * kRemake);
    return true;
  };
  try {
    bool whole = measure(nullptr, rates.plain);
    if (available) {
      // The first inference initializes provider resources. Keep its one-off cost out of the per-song rate.
      std::string reason;
      HearDrums(samples->songs.front(), &cancel, reason, &ai, 1);
      whole = ai.Available(rates.ai_error) && measure(&ai, rates.ai) && whole;
      rates.gpu = rates.ai_error.empty() && ai.UsesGpu();
    }
    if (whole && available) {
      rates.measured = true;
      WriteDrumRates(folder, rates);
    }
  } catch (const Cancelled&) {
  } catch (const std::exception& e) {
    Log("drum speed: not measured: %s", e.what());
  }
  return rates;
}

namespace {

// --- how fast this PC converts: scan_rates.txt ----------------------------------------------------------

// A drive's rates: wall seconds a song's notes take (read and converted), and wall seconds a megabyte of audio takes to
// read and measure, both with the scan's threads at work.
struct DriveRates {
  double chart = 0, audio = 0;
  bool measured = false;
};

// The drive a folder is on: its volume's serial number (a drive's letter can change), and whether it is a hard disk.
struct Drive {
  std::string key;
  bool spinning = false;
};

#ifdef _WIN32
Drive DriveOf(const fs::path& dir) {
  Drive d;
  wchar_t volume[MAX_PATH] = {};
  if (!GetVolumePathNameW(dir.c_str(), volume, MAX_PATH)) return d;
  DWORD serial = 0;
  if (GetVolumeInformationW(volume, nullptr, 0, &serial, nullptr, nullptr, nullptr, 0)) d.key = Hex16(serial).substr(8);
  // Whether reading it seeks (a hard disk): asked of its volume, "\\.\E:".
  std::wstring device = volume;
  while (!device.empty() && device.back() == L'\\') device.pop_back();
  if (device.size() == 2 && device[1] == L':') {
    const HANDLE h = CreateFileW((L"\\\\.\\" + device).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                 OPEN_EXISTING, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
      STORAGE_PROPERTY_QUERY query{StorageDeviceSeekPenaltyProperty, PropertyStandardQuery, {}};
      DEVICE_SEEK_PENALTY_DESCRIPTOR seek{};
      DWORD got = 0;
      if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof query, &seek, sizeof seek, &got, nullptr) &&
          got >= sizeof seek) {
        d.spinning = seek.IncursSeekPenalty != FALSE;
      }
      CloseHandle(h);
    }
  }
  return d;
}
#else
Drive DriveOf(const fs::path& dir) {
  Drive d;
  struct stat info{};
  if (stat(dir.c_str(), &info) != 0) return d;
  const std::string number = std::to_string(major(info.st_dev)) + ":" + std::to_string(minor(info.st_dev));
  d.key = "dev " + number;
  // A partition has it in its disk's folder; a file system without a block device of its own (Btrfs) says nothing.
  const fs::path device = "/sys/dev/block/" + number;
  for (const char* place : {"queue/rotational", "../queue/rotational"}) {
    int spinning = 0;
    if (std::ifstream(fs::weakly_canonical(device) / place) >> spinning) {
      d.spinning = spinning == 1;
      break;
    }
  }
  return d;
}
#endif

// What the kept rates are of: the processor and its threads.
std::string ScanRatesKey() {
  std::string processor;
#ifdef _WIN32
  wchar_t name[128] = {};
  DWORD size = sizeof name;
  if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString",
                   RRF_RT_REG_SZ, nullptr, name, &size) == ERROR_SUCCESS) {
    processor = Plain(NarrowOf(name));
  }
#else
  processor = Plain(ProcessorName());
#endif
  return OneLine(processor + ", " + std::to_string(HardwareThreads()) + " threads");
}

// Before a scan has measured a drive: measured on an i7-13700K (16 scan threads):
// 1,996 songs' notes, and 30-36 songs' audio from a hard disk (32 MB/s) and from an SSD.
DriveRates StartingDriveRates(const Drive& d) {
  const double scale = 16.0 / ScanThreads();  // the measure's threads against this PC's
  DriveRates r;
  r.chart = (d.spinning ? 0.020 : 0.008) * scale;
  r.audio = d.spinning ? 0.034 : 0.014 * scale;  // a hard disk reads as fast with fewer threads
  return r;
}

using ScanRates = std::map<std::string, DriveRates>;  // by Drive::key

ScanRates ReadScanRates(const fs::path& folder) {
  ScanRates rates;
  try {
    const std::string of = ScanRatesKey();
    for (const Block& b : ReadBlocks(folder / L"scan_rates.txt")) {
      if (b.Get("of") != of) continue;
      DriveRates r;
      r.chart = std::strtod(b.Get("chart").c_str(), nullptr);
      r.audio = std::strtod(b.Get("audio").c_str(), nullptr);
      r.measured = true;
      if (std::isfinite(r.chart) && std::isfinite(r.audio) && r.chart > 0 && r.audio > 0) rates[b.Get("drive")] = r;
    }
  } catch (const std::exception&) {
  }
  return rates;
}

void WriteScanRates(const fs::path& folder, const ScanRates& rates) {
  std::string text = "# How fast this PC converts the songs of each drive (wall seconds a song's notes and a MB of its audio), for the time the launcher says.\n";
  for (const auto& [drive, r] : rates) {
    if (!r.measured) continue;
    char numbers[128];
    std::snprintf(numbers, sizeof numbers, "chart=%.6f\naudio=%.6f\n", r.chart, r.audio);
    text += "[song]\nid=@rates\nof=" + ScanRatesKey() + "\ndrive=" + drive + "\n" + numbers + "\n";
  }
  fs::create_directories(folder);
  WriteWhole(folder / L"scan_rates.txt", text.data(), text.size());
}

// The song's audio is read when it is converted (not a rebuild of its notes alone).
bool ReadsAudio(const Work& w) { return !w.reuse_audio; }

double Predicted(const Work& w, const DriveRates& r) {
  return r.chart + (ReadsAudio(w) ? double(w.audio_bytes) / (1 << 20) * r.audio : 0.0);
}

// --- the scan ---------------------------------------------------------------------------------------------------------

// left_out.txt's lines of songs that are not under `only`.
std::string LeftOutElsewhere(const fs::path& folder, const std::wstring& only) {
  std::string text;
  std::error_code ec;
  if (!fs::exists(folder / L"left_out.txt", ec)) return text;
  EachLine(TextOf(ReadBytes(folder / L"left_out.txt")), [&](std::string_view line) {
    const size_t from = line.find('\t');
    if (from == std::string_view::npos) return;
    const size_t to = std::min(line.find('\t', from + 1), line.size());
    if (!Under(PathKey(PathOf(std::string(line.substr(from + 1, to - from - 1)))), only)) text += std::string(line) + "\n";
  });
  return text;
}

// left_out.txt's songs by their folder.
LeftOuts ReadLeftOuts(const fs::path& folder) {
  LeftOuts out;
  std::error_code ec;
  if (!fs::exists(folder / L"left_out.txt", ec)) return out;
  EachLine(TextOf(ReadBytes(folder / L"left_out.txt")), [&](std::string_view line) {
    std::vector<std::string_view> f;
    for (size_t at = 0; at <= line.size();) {
      size_t end = line.find('\t', at);
      if (end == std::string_view::npos) end = line.size();
      f.push_back(line.substr(at, end - at));
      at = end + 1;
    }
    if (f.size() < 2) return;
    out[PathKey(PathOf(std::string(f[1])))] = {std::string(line), f.size() >= 6 ? std::string(f[5]) : std::string()};
  });
  return out;
}

// What a scan and a survey both do first: the songs found, and the library's.
struct Found {
  std::vector<Block> before;
  std::vector<const Block*> elsewhere;  // the songs of the folders not read now
  std::unordered_map<std::wstring, const Block*> by_folder;
  std::vector<Work> works;
  std::vector<std::wstring> missing;    // chosen folders not there now
  std::vector<std::wstring> read;       // those read
  std::vector<Drive> drives;            // each work's (Work::drive)
  std::vector<int> drive_of;            // by work
  LeftOuts left;
  std::map<std::string, std::string> categories;  // WT:DE's, their names by their checksum
};

void FindSongs(Found& f, const std::vector<fs::path>& roots, const fs::path& folder, const fs::path& only,
               const std::atomic<bool>* cancel, CloneHeroResult& result) {
  f.before = ReadBlocks(folder / L"library.txt");
  f.left = ReadLeftOuts(folder);
  fs::path one = only;
  one.make_preferred();
  const std::wstring only_key = PathKey(one);
  for (const Block& b : f.before) {
    const std::wstring key = PathKey(PathOf(FolderOf(b)));
    if (!only.empty() && !Under(key, only_key)) f.elsewhere.push_back(&b);
    else f.by_folder.emplace(key, &b);
  }
  std::set<std::wstring> seen;
  for (fs::path root : only.empty() ? roots : std::vector<fs::path>{one}) {
    root.make_preferred();
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
      result.missing.push_back(Utf8Of(root));
      f.missing.push_back(PathKey(root));
      continue;
    }
    Find(root, f.works, seen, cancel, {}, &f.categories);
    f.read.push_back(PathKey(root));
    f.drives.push_back(DriveOf(root));
    f.drive_of.resize(f.works.size(), int(f.drives.size()) - 1);
  }
  // Sorted by folder, each work's drive with it.
  std::vector<size_t> order(f.works.size());
  std::iota(order.begin(), order.end(), size_t(0));
  std::vector<std::wstring> keys(f.works.size());
  for (size_t i = 0; i < f.works.size(); ++i) keys[i] = PathKey(f.works[i].folder);
  std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return keys[a] < keys[b]; });
  std::vector<Work> sorted;
  std::vector<int> drive_of;
  sorted.reserve(f.works.size());
  for (const size_t i : order) {
    sorted.push_back(std::move(f.works[i]));
    drive_of.push_back(f.drive_of[i]);
  }
  f.works = std::move(sorted);
  f.drive_of = std::move(drive_of);
  for (Work& w : f.works) {
    if (w.wtde) {  // the playlist: its category's name
      const auto category = f.categories.find(LowerAscii(w.wtde->Info("gamecategory")));
      if (category != f.categories.end()) w.ini["playlist"] = category->second;
    }
    if (auto it = f.by_folder.find(PathKey(w.folder)); it != f.by_folder.end()) w.old = it->second;
  }
}

// The library's songs whose folder was read and is not there now.
std::vector<const Block*> GoneSongs(const Found& f) {
  std::set<std::wstring> found;
  for (const Work& w : f.works) found.insert(PathKey(w.folder));
  std::vector<const Block*> gone;
  for (const auto& [key, b] : f.by_folder) {
    if (found.count(key)) continue;
    if (std::any_of(f.missing.begin(), f.missing.end(), [&](const std::wstring& root) { return Under(key, root); })) continue;
    gone.push_back(b);
  }
  return gone;
}

// `only`: the one folder read; the library's songs outside it stay. `analysis`: nothing is written, the songs are only
// looked at (under `only`). `choice`: the songs converted; without one, everything that changed.
CloneHeroResult ScanSongs(const std::vector<fs::path>& roots, const fs::path& folder, const CloneHeroScan& how,
                          SongAnalysis* analysis = nullptr) {
  CloneHeroResult result;
  const std::atomic<bool>* cancel = how.cancel;
  using Clock = std::chrono::steady_clock;
  const Clock::time_point start = Clock::now();
  CloneHeroProgress shown;
  std::mutex shown_mutex;
  auto tell = [&] {
    if (how.progress) how.progress(shown);
  };
  try {
    if (analysis) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    tell();
    const fs::path charts = folder / L"charts";
    if (!analysis) fs::create_directories(charts);
    Found f;
    FindSongs(f, roots, folder, how.only, cancel, result);
    std::vector<Work>& works = f.works;
    const fs::path& only = how.only;
    const std::wstring only_key = [&] {
      fs::path one = only;
      one.make_preferred();
      return PathKey(one);
    }();

    // What changed: the files' sizes and times.
    shown.phase = 1;
    shown.total = int(works.size());
    tell();
    std::optional<DrumAi> ai;
    if (how.drums == CloneHeroDrums::kAi) ai.emplace();
    const DrumScan drums{folder, how.drums, how.drum_again, cancel, ai ? &*ai : nullptr};
    WtdeTools tools;
    std::atomic<int> looked{0};
    Parallel(works.size(), cancel, [&](size_t i) {
      Work& w = works[i];
      if (!w.out) LookHead(w, true);
      if (!w.out) Classify(w, charts, drums, f.left);
      const int n = ++looked;
      if (how.progress && (n % 16 == 0 || n == shown.total)) {
        std::lock_guard lock(shown_mutex);
        shown.done = std::max(shown.done, n);
        const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
        shown.seconds_left = n >= 32 ? elapsed / n * (shown.total - n) : -1;
        tell();
      }
    }, ScanThreads(), analysis != nullptr);

    // What is converted now: everything changed, or what was chosen (the rest as it was, the new songs left for later).
    const CloneHeroChoice* choice = analysis ? nullptr : how.choice;
    auto chosen = [&](const Work& w) {
      if (!choice) return true;
      if (w.old && choice->again.count(w.old->Get("id"))) return true;
      return choice->folders.count(CloneHeroFolderKey(w.folder)) > 0;
    };
    for (Work& w : works) {
      if (w.out) continue;
      if (choice && w.old) {
        if (const auto it = choice->again.find(w.old->Get("id")); it != choice->again.end()) {
          // Converted again whatever changed: the notes (the audio's numbers kept), or everything.
          w.changed = true;
          w.reuse = false;
          if (!w.same_files && w.reason == CloneHeroReason::kAudio) continue;
          w.reason = it->second ? CloneHeroReason::kAudio : CloneHeroReason::kChart;
          w.reuse_audio = !it->second && AudioMeasured(*w.old) &&
                          (w.same_files || w.old->Get("audio_files") == w.audio_stamp);
          continue;
        }
      }
      if (!w.changed || chosen(w)) continue;
      if (w.old) KeepAsItWas(w);
      else if (!w.left_line.empty()) w.skip = true;  // left out as before: its line kept
      else w.skip = true;
    }

    // The songs converted: their notes read for their hashes.
    std::vector<size_t> todo;
    for (size_t i = 0; i < works.size(); ++i) {
      const Work& w = works[i];
      if (!w.out && !w.skip && w.changed && !w.made) todo.push_back(i);
    }
    ScanRates rates = ReadScanRates(folder);
    std::vector<double> predicted(works.size(), 0.0);
    double predicted_total = 0;
    for (const size_t i : todo) {
      const Drive& d = f.drives[size_t(f.drive_of[i])];
      const auto r = rates.find(d.key);
      predicted[i] = Predicted(works[i], r != rates.end() ? r->second : StartingDriveRates(d));
      predicted_total += predicted[i];
    }
    shown.phase = 2;
    shown.done = 0;
    shown.total = int(todo.size());
    shown.seconds_left = predicted_total;
    tell();
    const Clock::time_point converting = Clock::now();
    double predicted_done = 0;
    std::vector<double> took(works.size(), 0.0);  // each song's own time (its thread's), for the rates
    // A song's hash is a tenth of its time, its conversion the rest (for the time left).
    auto credit = [&](size_t i, double share) {
      std::lock_guard lock(shown_mutex);
      predicted_done += predicted[i] * share;
      const double elapsed = std::chrono::duration<double>(Clock::now() - converting).count();
      const double remaining = std::max(0.0, predicted_total - predicted_done);
      // The prediction until a tenth is done, then what this run's speed says.
      const double weight = predicted_total > 0 ? std::min(1.0, predicted_done / (predicted_total * 0.1)) : 1.0;
      const double ratio = predicted_done > 0 ? elapsed / predicted_done : 1.0;
      shown.seconds_left = remaining * (weight * ratio + (1.0 - weight));
    };
    Parallel(todo.size(), cancel, [&](size_t k) {
      const size_t i = todo[k];
      const Clock::time_point t = Clock::now();
      ReadHash(works[i]);
      took[i] += std::chrono::duration<double>(Clock::now() - t).count();
      credit(i, 0.1);
    }, ScanThreads(), analysis != nullptr);

    // The ids: the song's of before in the same folder; else the one its chart has had (moved, renamed, or taken out and
    // put back: ids.txt, and the library before); else the chart's hash. The same chart twice is one song.
    Ids ids = ReadIds(folder);
    for (const Block& b : f.before) RememberId(ids, b.Get("chart"), b.Get("id"));
    std::unordered_map<std::string, fs::path> by_hash;
    for (const Block* b : f.elsewhere) {
      if (const std::string hash = b->Get("chart"); !hash.empty()) by_hash.emplace(hash, PathOf(FolderOf(*b)));
    }
    for (Work& w : works) {
      if (w.out || w.skip) continue;
      if (auto [it, fresh] = by_hash.emplace(w.hash, w.folder); !fresh) {
        w.reuse = false;
        w.made.reset();
        w.LeaveOut("duplicate", Utf8Of(it->second));
      }
    }
    std::unordered_set<std::string> taken;
    // The game knows a song by its id's QBKey (32 bits): two ids of one key would be one song there, the second
    // unreachable and their scores mixed (at 100,000 songs about one such pair is expected). A new id is also kept off
    // the keys of the downloaded and imported songs' names, dlc1 to dlc2999.
    std::unordered_set<uint32_t> keys;
    for (int n = 1; n < 3000; ++n) keys.insert(gh::Key("dlc" + std::to_string(n)));
    {
      std::lock_guard lock(g_disc_mutex);  // the disc's own songs (ReserveCloneHeroIds)
      keys.insert(g_disc_keys.begin(), g_disc_keys.end());
    }
    for (const Block* b : f.elsewhere) {
      taken.insert(b->Get("id"));
      keys.insert(gh::Key(b->Get("id")));
    }
    // The songs in their folders of before first: another's chart cannot take their id, and theirs is kept.
    for (Work& w : works) {
      if (w.out || w.skip || !w.old) continue;
      w.id = w.old->Get("id");
      taken.insert(w.id);
      keys.insert(gh::Key(w.id));
    }
    auto available = [&](const std::string& id) { return !taken.count(id) && !keys.count(gh::Key(id)); };
    for (Work& w : works) {
      if (w.out || w.skip || !w.id.empty()) continue;
      if (auto it = ids.find(w.hash); it != ids.end() && available(it->second)) w.id = it->second;
      if (w.id.empty()) w.id = "ch_" + w.hash;
      for (int n = 2; !available(w.id); ++n) w.id = "ch_" + w.hash + "_" + std::to_string(n);
      taken.insert(w.id);
      keys.insert(gh::Key(w.id));
    }

    // Converted; the songs not to convert as they are. A cancel keeps what is done (the rest as it was).
    bool cancelled = false;
    std::vector<size_t> rest;
    for (size_t i = 0; i < works.size(); ++i) {
      if (!works[i].out && !works[i].skip && (!works[i].changed || works[i].made)) rest.push_back(i);
    }
    for (const size_t i : rest) {
      Make(works[i], charts, drums, tools, analysis != nullptr);
      if (works[i].made) SetPlaylistLines(*works[i].made, works[i].ini);
    }
    std::atomic<int> done{0};
    try {
      Parallel(todo.size(), cancel, [&](size_t k) {
        const size_t i = todo[k];
        if (!works[i].out) {
          const Clock::time_point t = Clock::now();
          Make(works[i], charts, drums, tools, analysis != nullptr);
          took[i] += std::chrono::duration<double>(Clock::now() - t).count();
        }
        if (works[i].made) SetPlaylistLines(*works[i].made, works[i].ini);
        credit(i, 0.9);
        const int n = ++done;
        if (how.progress) {
          std::lock_guard lock(shown_mutex);
          shown.done = std::max(shown.done, n);
          tell();
        }
      }, ScanThreads(), analysis != nullptr);
    } catch (const Cancelled&) {
      if (analysis) throw;
      cancelled = true;
      for (const size_t i : todo) {
        Work& w = works[i];
        if (w.made || w.out) continue;
        if (w.old) KeepAsItWas(w);
        else w.skip = true;
      }
    }

    if (analysis) {
      SummarizeSongs(works, {}, folder, *analysis, cancel);
      result.songs = analysis->scan.songs;
      result.left_out = analysis->scan.left_out;
      result.ok = true;
      return result;
    }

    // This PC's speed, measured on the songs of each drive (enough of each kind to say it): the conversion's wall time
    // shared among the songs by their own times (threads that wait at the end are not counted as work).
    if (!cancelled) {
      const double wall = std::chrono::duration<double>(Clock::now() - converting).count();
      double all_time = 0;
      for (const size_t i : todo) all_time += took[i];
      bool any = false;
      for (size_t d = 0; all_time > 0 && d < f.drives.size(); ++d) {
        double chart_wall = 0, audio_wall = 0, megabytes = 0;
        int charts_n = 0, audio_n = 0;
        for (const size_t i : todo) {
          const Work& w = works[i];
          if (f.drive_of[i] != int(d) || w.out || !w.made) continue;
          const double share = wall * took[i] / all_time;
          if (ReadsAudio(w)) audio_wall += share, megabytes += double(w.audio_bytes) / (1 << 20), ++audio_n;
          else chart_wall += share, ++charts_n;
        }
        const Drive& drive = f.drives[d];
        if (drive.key.empty()) continue;
        DriveRates r = rates.count(drive.key) ? rates[drive.key] : StartingDriveRates(drive);
        const bool was_measured = r.measured;
        auto blend = [&](double& kept, double measured) { kept = was_measured ? 0.5 * kept + 0.5 * measured : measured; };
        bool changed = false;
        if (charts_n >= 8) blend(r.chart, chart_wall / charts_n), changed = true;
        if (audio_n >= 8 && megabytes > 16) {
          blend(r.audio, std::max(0.0, audio_wall - r.chart * audio_n) / megabytes), changed = true;
        }
        if (!changed) continue;
        r.measured = true;
        rates[drive.key] = r;
        any = true;
      }
      if (any) {
        try {
          WriteScanRates(folder, rates);
        } catch (const std::exception&) {
        }
      }
    }

    std::vector<const Block*> library = f.elsewhere;
    std::set<std::string> files;
    auto keep_whole = [&](const Block& b) {
      if (const std::string whole = WholePakFileOf(b); !whole.empty()) files.insert(LowerAscii(whole));
    };
    for (const Block* b : library) files.insert(LowerAscii(PakFileOf(*b))), keep_whole(*b);
    std::string left = only.empty() ? std::string() : LeftOutElsewhere(folder, only_key);
    for (Work& w : works) {
      if (w.skip) {
        if (!w.left_line.empty()) left += w.left_line + "\n";
        else if (w.changed) ++result.pending;
      } else if (w.out) {
        AddLeftOut(left, *w.out, w.chart_stamp.empty() ? std::string() : LeftStamp(w));
        ++result.left_out;
      } else if (w.made) {
        library.push_back(&*w.made);
        files.insert(LowerAscii(PakFileOf(*w.made)));
        keep_whole(*w.made);
        RememberId(ids, w.made->Get("chart"), w.made->Get("id"));
        if (!w.reuse) ++result.converted;
        else if (w.changed) ++result.pending;
      }
    }
    // A folder that is not there now (a drive not connected): its songs stay. A song gone and not chosen: it stays too.
    std::vector<const Block*> keep;
    for (const Block& b : f.before) {
      const std::wstring key = PathKey(PathOf(FolderOf(b)));
      if (!only.empty() && !Under(key, only_key)) continue;
      if (std::any_of(f.missing.begin(), f.missing.end(), [&](const std::wstring& root) { return Under(key, root); })) {
        keep.push_back(&b);
      }
    }
    if (choice) {
      for (const Block* b : GoneSongs(f)) {
        if (!choice->folders.count(CloneHeroFolderKey(PathOf(FolderOf(*b))))) keep.push_back(b), ++result.pending;
      }
    }
    for (const Block* b : keep) {
      if (files.insert(LowerAscii(PakFileOf(*b))).second) library.push_back(b);
      keep_whole(*b);
    }
    result.songs = int(library.size());
    result.cancelled = cancelled;
    const std::string text = LibraryText(library, roots, ReadPlaylistNames(folder));
    WriteIds(folder, ids);  // before the library: whatever happens then, the ids are kept
    WriteWhole(folder / L"library.txt", text.data(), text.size());
    WriteWhole(folder / L"left_out.txt", left.data(), left.size());
    // The charts of songs that are gone.
    std::error_code ec;
    std::vector<fs::path> stale;
    for (fs::directory_iterator it(charts, ec), end; !ec && it != end; it.increment(ec)) {
      const std::string name = LowerAscii(Utf8Of(it->path().filename()));
      if (IsPakName(name) && !files.count(name)) stale.push_back(it->path());
    }
    for (const fs::path& p : stale) fs::remove(p, ec);
    result.ok = true;
    if (cancelled) result.error = "cancelled";
  } catch (const Cancelled&) {
    result.error = "cancelled";
  } catch (const std::exception& e) {
    result.error = e.what();
  }
  return result;
}

}  // namespace

CloneHeroResult ScanCloneHero(const std::vector<fs::path>& roots, const fs::path& folder, CloneHeroDrums choice,
                              const std::function<void(int, int)>& progress, const std::atomic<bool>* cancel,
                              bool drum_again, const fs::path& only) {
  CloneHeroScan how;
  how.drums = choice;
  how.drum_again = drum_again;
  how.only = only;
  how.cancel = cancel;
  if (progress) how.progress = [progress](const CloneHeroProgress& p) { progress(p.phase == 2 ? p.done : 0, p.phase == 2 ? p.total : 0); };
  return ScanSongs(roots, folder, how);
}

CloneHeroResult ScanCloneHero(const std::vector<fs::path>& roots, const fs::path& folder, const CloneHeroScan& how) {
  return ScanSongs(roots, folder, how);
}

std::string CloneHeroVersions() {
  std::string out;
  for (const int v : {kConverterVersion, kRockBandVersion, kWtdeVersion, kAudioMeasureVersion, kWtdeMeasureVersion}) {
    out += (out.empty() ? "" : ".") + std::to_string(v);
  }
  return out;
}

CloneHeroSurvey SurveyCloneHero(const std::vector<fs::path>& roots, const fs::path& folder,
                                const std::atomic<bool>& cancel, const fs::path& only) {
  CloneHeroSurvey survey;
  // In the background, its reading of the disk too: the folders of a large library on a hard disk take a while.
  struct Background {
    Background() { SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN); }
    ~Background() { SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END); }
  } background;
  try {
    CloneHeroResult scan;
    Found f;
    FindSongs(f, roots, folder, only, &cancel, scan);
    survey.missing = scan.missing;
    const fs::path charts = folder / L"charts";
    const DrumScan drums{folder, CloneHeroDrums::kNone, false, &cancel, nullptr};
    Parallel(f.works.size(), &cancel, [&](size_t i) {
      Work& w = f.works[i];
      if (!w.out) LookHead(w, false);
      if (!w.out) Classify(w, charts, drums, f.left);
    }, ScanThreads(), true);
    // A new Rock Band song's audio: its package's share.
    std::map<std::wstring, std::pair<uint64_t, int>> packages;
    for (const Work& w : f.works) {
      if (w.rock_band && !w.stats.empty() && w.stats[0].size != uint64_t(-1)) {
        auto& [size, songs] = packages[w.stats[0].key];
        size = w.stats[0].size;
        ++songs;
      }
    }
    const ScanRates rates = ReadScanRates(folder);
    survey.rates_measured = true;
    auto rates_of = [&](int drive) {
      const Drive& d = f.drives[size_t(drive)];
      const auto r = rates.find(d.key);
      if (r != rates.end()) return r->second;
      survey.rates_measured = false;
      return StartingDriveRates(d);
    };
    for (size_t i = 0; i < f.works.size(); ++i) {
      Work& w = f.works[i];
      if (w.out) continue;
      ++survey.songs;
      if (!w.changed) continue;
      if (w.rock_band && !w.audio_bytes && !w.stats.empty()) {
        const auto& [size, songs] = packages[w.stats[0].key];
        w.audio_bytes = size / uint64_t(std::max(1, songs));
      }
      CloneHeroPending p;
      p.reason = w.reason;
      p.folder = w.folder;
      p.rock_band = w.rock_band.has_value();
      p.audio_bytes = w.audio_bytes;
      if (w.old) {
        p.id = w.old->Get("id");
        p.title = w.old->Get("title");
        p.artist = w.old->Get("artist");
      }
      if (p.title.empty()) p.title = Utf8Of(w.rock_band ? fs::path(w.rock_band->key) : w.folder.filename());
      p.seconds = Predicted(w, rates_of(f.drive_of[i]));
      survey.pending.push_back(std::move(p));
    }
    for (const Block* b : GoneSongs(f)) {
      CloneHeroPending p;
      p.reason = CloneHeroReason::kGone;
      p.id = b->Get("id");
      p.title = b->Get("title");
      p.artist = b->Get("artist");
      p.folder = PathOf(FolderOf(*b));
      p.rock_band = b->Get("source") == "rockband";
      survey.pending.push_back(std::move(p));
    }
    survey.ok = true;
  } catch (const Cancelled&) {
    survey.error = "cancelled";
  } catch (const std::exception& e) {
    survey.error = e.what();
  }
  return survey;
}

SongAnalysis AnalyzeCloneHeroFolder(const std::vector<fs::path>& roots, const fs::path& folder, const fs::path& scope,
                                    const std::function<void(int, int)>& progress, const std::atomic<bool>& cancel) {
  SongAnalysis analysis;
  CloneHeroScan how;
  how.only = scope;
  how.cancel = &cancel;
  if (progress) how.progress = [progress](const CloneHeroProgress& p) { progress(p.phase == 2 ? p.done : 0, p.phase == 2 ? p.total : 0); };
  analysis.scan = ScanSongs(roots, folder, how, &analysis);
  return analysis;
}

SongAnalysis AnalyzeCloneHeroLibrary(const fs::path& folder, const std::set<std::string>& ids,
                                     const std::atomic<bool>& cancel) {
  SongAnalysis analysis;
  try {
    const std::vector<Block> library = ReadBlocks(folder / L"library.txt");
    std::vector<const Block*> songs;
    for (const Block& b : library) {
      if (ids.empty() || ids.count(b.Get("id"))) songs.push_back(&b);
    }
    SummarizeSongs({}, songs, folder, analysis, &cancel);
    analysis.scan.ok = true;
  } catch (const Cancelled&) {
    analysis.scan.error = "cancelled";
  } catch (const std::exception& e) {
    analysis.scan.error = e.what();
  }
  return analysis;
}

CloneHeroChanges CountCloneHeroChanges(const std::vector<fs::path>& roots, const fs::path& folder,
                                       const std::atomic<bool>& cancel) {
  CloneHeroChanges changes;
  // The whole thread in the background, its reading of the disk too: a large library on a hard disk takes a while.
  struct Background {
    Background() { SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN); }
    ~Background() { SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END); }
  } background;
  try {
    std::vector<Work> works;
    std::set<std::wstring> seen;
    std::vector<std::wstring> read;
    for (fs::path root : roots) {
      root.make_preferred();
      std::error_code ec;
      if (!fs::is_directory(root, ec)) continue;
      Find(root, works, seen, &cancel);
      read.push_back(PathKey(root));
    }
    std::set<std::wstring> found;
    for (const Work& w : works) found.insert(PathKey(w.folder));
    const CloneHeroLibrary library = ReadCloneHeroLibrary(folder);
    std::set<std::wstring> known;
    for (const CloneHeroLeftOut& o : library.left_out) known.insert(PathKey(o.folder));
    for (const CloneHeroSong& s : library.songs) {
      const std::wstring key = PathKey(s.folder);
      known.insert(key);
      const bool here = std::any_of(read.begin(), read.end(), [&](const std::wstring& root) { return Under(key, root); });
      if (here && !found.count(key)) ++changes.gone;
    }
    for (const std::wstring& key : found) changes.added += !known.count(key);
  } catch (const std::exception&) {
    return {};
  } catch (const Cancelled&) {
    return {};
  }
  return changes;
}

bool CloneHeroHasPlaylists(const fs::path& folder) {
  std::ifstream in(folder / L"library.txt", std::ios::binary);
  std::string head(std::string_view(kLibraryHead).size(), '\0');
  if (!in) return true;  // no library yet: nothing to make again
  in.read(head.data(), std::streamsize(head.size()));
  return head == kLibraryHead;
}

bool DrumCandidate::Matches(CloneHeroDrums choice) const {
  if (!record) return false;
  if (stem || sourced_stem) return sourced_stem && version >= kDrumHitsVersion;
  return choice == CloneHeroDrums::kAi ? method == "ai" && version >= kDrumHitsAiVersion
                                      : method == "plain" && version >= kDrumHitsVersion;
}

void SaveDrumQueue(const fs::path& folder, const DrumQueue& queue) {
  fs::create_directories(folder);
  std::string text = "[song]\nid=@queue\nchoice=" + std::to_string(int(queue.choice)) +
                     "\npaused=" + std::to_string(queue.paused) + "\ncancelled=" + std::to_string(queue.cancelled) +
                     "\ndone=" + std::to_string(queue.done) + "\nfailed=" + std::to_string(queue.failed) +
                     "\nrate=" + std::to_string(queue.rate) + "\n";
  for (const DrumCandidate& job : queue.pending) {
    text += "\n[song]\nid=" + OneLine(job.id) + "\nstamp=" + OneLine(job.stamp) +
            "\nfolder=" + OneLine(Utf8Of(job.folder)) + "\nseconds=" + std::to_string(job.seconds) +
            "\nstem=" + std::to_string(job.stem) + "\nmethod=" + std::to_string(int(job.choice == CloneHeroDrums::kNone ? queue.choice : job.choice)) + "\n";
  }
  WriteWhole(folder / L"generation.txt", text.data(), text.size());
}

DrumQueue ReadDrumQueue(const fs::path& folder) {
  DrumQueue queue;
  const auto blocks = ReadBlocks(folder / L"generation.txt");
  if (blocks.empty()) return queue;
  const Block& header = blocks.front();
  const int choice = Number(header.Get("choice"), 0);
  if (header.Get("id") != "@queue" || (choice != int(CloneHeroDrums::kPlain) && choice != int(CloneHeroDrums::kAi)))
    return queue;
  queue.choice = CloneHeroDrums(choice);
  queue.paused = header.Get("paused") == "1";
  queue.cancelled = header.Get("cancelled") == "1";
  queue.done = std::max(0, Number(header.Get("done"), 0));
  queue.failed = std::clamp(Number(header.Get("failed"), 0), 0, queue.done);
  queue.rate = std::strtod(header.Get("rate").c_str(), nullptr);
  if (!std::isfinite(queue.rate) || queue.rate < 0) queue.rate = 0;
  std::unordered_set<std::string> ids;
  for (size_t i = 1; i < blocks.size(); ++i) {
    const Block& b = blocks[i];
    DrumCandidate job;
    job.id = b.Get("id");
    job.stamp = b.Get("stamp");
    job.folder = PathOf(b.Get("folder"));
    job.seconds = std::clamp(Number(b.Get("seconds"), 1), 1, 86400);
    job.stem = b.Get("stem") == "1";
    const int method = Number(b.Get("method"), choice);
    job.choice = method == int(CloneHeroDrums::kAi) ? CloneHeroDrums::kAi : CloneHeroDrums::kPlain;
    if (!job.stamp.empty() && !job.folder.empty() && ids.insert(job.id).second)
      queue.pending.push_back(std::move(job));
  }
  return queue;
}

void GenerateDrumQueue(const fs::path& folder, DrumQueue& queue, const std::atomic<bool>& cancel,
                       const std::function<void(int, int, int, double)>& progress) {
  if (queue.paused || queue.pending.empty() || cancel) return;
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  const fs::path library = folder / L"library.txt";
  const auto blocks = ReadBlocks(library);
  auto serialize = [](const Block& b) {
    std::string text = "[song]\n";
    for (const auto& [key, value] : b.lines) text += key + "=" + value + "\n";
    text += "\n";
    return text;
  };
  std::vector<std::string> serialized;
  serialized.reserve(blocks.size());
  size_t library_size = 0;
  for (const Block& b : blocks) {
    serialized.push_back(serialize(b));
    library_size += serialized.back().size();
  }
  const auto& original = blocks;  // workers read the start of this run
  std::unordered_map<std::string, size_t> indices;
  for (size_t i = 0; i < blocks.size(); ++i) indices.emplace(blocks[i].Get("id"), i);
  const auto jobs = queue.pending;
  int remaining = 0;
  for (const auto& job : jobs) remaining += job.seconds;
  const auto start = std::chrono::steady_clock::now();
  int processed_seconds = 0;
  const int initial_done = queue.done;
  const double initial_rate = queue.rate;
  std::optional<DrumAi> ai;
  if (std::any_of(jobs.begin(), jobs.end(), [&](const DrumCandidate& job) {
        return (job.choice == CloneHeroDrums::kNone ? queue.choice : job.choice) == CloneHeroDrums::kAi;
      })) ai.emplace();
  std::mutex publish;
  std::array<std::mutex, 67> by_audio;
  const auto& lookup = indices;
  // library.txt and generation.txt are written whole: at most every kWriteEvery, and at the end (each song's record and
  // pak are written at once: a run stopped meanwhile finds them and does not hear the songs again). At 10,000 songs a
  // write a song was 7 MB a song.
  constexpr auto kWriteEvery = std::chrono::seconds(15);
  auto written = std::chrono::steady_clock::now();
  bool library_dirty = false, queue_dirty = false;
  auto write_library = [&] {
    std::string text = kLibraryHead;
    text.reserve(text.size() + library_size);
    for (const std::string& block : serialized) text += block;
    WriteWhole(library, text.data(), text.size());
    library_dirty = false;
  };

  try {
    WtdeTools tools;
    Parallel(jobs.size(), &cancel, [&](size_t i) {
      const DrumCandidate& job = jobs[i];
      const CloneHeroDrums choice = job.choice == CloneHeroDrums::kNone ? queue.choice : job.choice;
      const DrumScan scan{folder, choice, true, &cancel, choice == CloneHeroDrums::kAi ? &*ai : nullptr};
      const auto pos = lookup.find(job.id);
      const Block* old = pos == lookup.end() ? nullptr : &original[pos->second];
      std::optional<Block> updated;
      bool failed = false;
      if (old && old->Get("stamp") == job.stamp && PathKey(PathOf(FolderOf(*old))) == PathKey(job.folder) &&
          !(Number(old->Get("parts"), 0) & kChartDrums)) {
        Ids checked;
        RememberId(checked, "chart", job.id);
        if (checked.empty()) throw std::runtime_error("invalid song id in the drum queue");
        const fs::path charts = folder / L"charts";
        std::string reason;
        auto work = FindSong(*old, &cancel);
        if (work) {
          work->old = old;
          work->id = job.id;
          work->playlist = old->Get("playlist");
          const std::string key = old->Get("audio_key");
          const std::lock_guard lock(by_audio[std::hash<std::string>{}(key.empty() ? job.id : key) % by_audio.size()]);
          if (cancel) return;
          LookHead(*work, true);
          if (!work->out) Classify(*work, charts, scan, {});
          if (!work->out && work->same_files) {
            // Its drummer's hits put in its notes: those made again, its audio's numbers as they were.
            work->changed = true;
            work->reuse = false;
            work->reuse_audio = AudioMeasured(*old);
            ReadHash(*work);
          }
          if (!work->out && work->same_files) {
            Make(*work, charts, scan, tools);
            updated = std::move(work->made);
            if (updated) SetPlaylistLines(*updated, work->ini);
          }
          if (work->out) reason = work->out->detail;
        }
        if (cancel) return;
        if (!updated) {
          updated = *old;
          std::erase_if(updated->lines, [](const auto& line) { return line.first == "drum_note"; });
          updated->Add("drum_note", OneLine("audio unreadable: " + (reason.empty() ?
                       std::string("the song is unavailable or changed; scan again") : reason)));
        } else if (!old->Get("list").empty() && updated->Get("list").empty()) {
          updated->Add("list", old->Get("list"));
        }
        failed = !updated->Get("drum_note").empty() || updated->Get("drum_hits").empty();
      }
      const std::lock_guard lock(publish);
      if (cancel) return;
      if (updated) {
        std::string& entry = serialized[pos->second];
        library_size -= entry.size();
        entry = serialize(*updated);
        library_size += entry.size();
        library_dirty = true;
      }
      ++queue.done;
      queue.failed += failed;
      remaining -= job.seconds;
      if (!failed && updated) processed_seconds += job.seconds;
      if (processed_seconds > 0) {
        const double rate = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() /
                            processed_seconds;
        const int completed = queue.done - initial_done;
        queue.rate = initial_rate > 0 && initial_done > 0
                         ? (initial_rate * initial_done + rate * completed) / queue.done : rate;
      }
      std::erase_if(queue.pending, [&](const DrumCandidate& item) { return item.id == job.id; });
      queue_dirty = true;
      const auto now = std::chrono::steady_clock::now();
      if (now - written >= kWriteEvery || queue.pending.empty()) {
        if (library_dirty) write_library();
        SaveDrumQueue(folder, queue);
        queue_dirty = false;
        written = now;
      }
      if (progress) progress(queue.done, queue.failed, remaining, queue.rate);
    }, std::min<unsigned>(DrumWorkers(), unsigned(jobs.size())), true);
  } catch (const Cancelled&) {
  } catch (...) {
    const std::lock_guard lock(publish);
    if (library_dirty) write_library();
    if (queue_dirty) SaveDrumQueue(folder, queue);
    throw;
  }
  // What was done since the last write (cancelled or paused), written now.
  const std::lock_guard lock(publish);
  // A run of some length says this PC's speed better than the sheet's short samples: kept for the next one's time.
  const bool one_way = std::all_of(jobs.begin(), jobs.end(), [&](const DrumCandidate& job) {
    return !job.stem && (job.choice == CloneHeroDrums::kNone ? queue.choice : job.choice) == queue.choice;
  });
  if (one_way && queue.done - initial_done >= 25 && processed_seconds > 0) {
    DrumRates rates = ReadDrumRates(folder);
    if (rates.measured) {
      const double rate = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() / processed_seconds;
      (queue.choice == CloneHeroDrums::kAi ? rates.ai : rates.plain) = rate;
      try {
        WriteDrumRates(folder, rates);
      } catch (const std::exception&) {
      }
    }
  }
  if (library_dirty) write_library();
  if (queue_dirty) SaveDrumQueue(folder, queue);
}

CloneHeroPlace PlaceCloneHeroSong(const fs::path& folder, bool rock_band, const std::vector<fs::path>& roots) {
  CloneHeroPlace place;
  const std::vector<fs::path> song = PartsOf(folder);
  // The song's own parts at the end: its folder or .sng file, or the package and its name in it.
  const size_t own = rock_band ? 2 : 1;
  for (size_t r = 0; r < roots.size(); ++r) {
    const std::vector<fs::path> root = PartsOf(roots[r]);
    if (root.empty() || root.size() > song.size() ||
        !std::equal(root.begin(), root.end(), song.begin(),
                    [](const fs::path& a, const fs::path& b) { return PathKey(a) == PathKey(b); })) {
      continue;
    }
    place.root = int(r);
    for (size_t i = root.size(); i + own < song.size(); ++i) place.folders.push_back(Utf8Of(song[i]));
    break;
  }
  return place;
}

std::wstring CloneHeroFolderKey(const fs::path& dir) {
  return TrimmedFolderKey(PathKey(dir));
}

PlaylistNames ReadPlaylistNames(const fs::path& folder) {
  PlaylistNames names;
  try {
    for (const ListName& n : ReadListNames(folder)) {
      if (n.of.starts_with(kPlaylistLine)) names.given[n.of.substr(kPlaylistLine.size())] = n.name;
      else if (n.of.ends_with("|*")) names.given.emplace(kNoPlaylist, n.name);
      else names.by_folder[CloneHeroFolderKey(PathOf(n.of))] = n.name;
    }
  } catch (const std::exception&) {
  }
  return names;
}

bool RenamePlaylist(const fs::path& folder, const std::string& key, const std::string& name,
                    const std::vector<fs::path>& roots) {
  try {
    std::vector<ListName> all = ReadListNames(folder);  // a file there that cannot be read is not written over
    const std::vector<Block> blocks = ReadBlocks(folder / L"library.txt");
    std::vector<const Block*> library;
    for (const Block& b : blocks) library.push_back(&b);
    std::string given = OneLine(name);
    std::erase(given, '|');
    const std::string line = std::string(kPlaylistLine) + key;
    std::erase_if(all, [&](const ListName& n) { return n.of == line || (key == kNoPlaylist && n.of.ends_with("|*")); });
    // A name its folder was given before the playlists: this one's takes its place.
    std::set<std::wstring> folders;
    for (const PlaylistPlace& place : PlacePlaylists(PlaylistSongsOf(library), roots)) {
      for (size_t n = 1; n <= place.names.size(); ++n) {
        if (!place.folders[n - 1].empty() && PlaylistKey(std::span(place.names).first(n)) == key) {
          folders.insert(CloneHeroFolderKey(place.folders[n - 1]));
        }
      }
    }
    std::erase_if(all, [&](const ListName& n) {
      return !n.of.starts_with(kPlaylistLine) && folders.count(CloneHeroFolderKey(PathOf(n.of))) > 0;
    });
    if (!given.empty()) all.push_back({line, given});
    std::string text = "# The names given to the playlists (Custom > Songs), by the playlist's own. Kept for good.\n";
    for (const ListName& n : all) text += n.of + "\t" + n.name + "\n";
    fs::create_directories(folder);
    WriteWhole(folder / L"list_names.txt", text.data(), text.size());
    if (library.empty()) return true;
    const std::string written = LibraryText(library, roots, ReadPlaylistNames(folder));
    WriteWhole(folder / L"library.txt", written.data(), written.size());
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

CloneHeroOverlap FindCloneHeroOverlap(const fs::path& folder, const std::vector<fs::path>& chosen) {
  const std::vector<fs::path> parts = PartsOf(folder);
  auto same = [](const fs::path& a, const fs::path& b) { return PathKey(a) == PathKey(b); };
  CloneHeroOverlap found;
  for (size_t i = 0; i < chosen.size(); ++i) {
    const std::vector<fs::path> other = PartsOf(chosen[i]);
    if (parts.empty() || other.empty()) continue;
    const size_t both = std::min(parts.size(), other.size());
    if (!std::equal(parts.begin(), parts.begin() + std::ptrdiff_t(both), other.begin(), same)) continue;
    const auto kind = parts.size() == other.size() ? CloneHeroOverlap::kSame
                      : parts.size() > other.size() ? CloneHeroOverlap::kInside
                                                    : CloneHeroOverlap::kHolds;
    // The folder itself said before one that holds it, and that before one inside it.
    if (found.kind == CloneHeroOverlap::kNone || kind < found.kind) found = {kind, int(i)};
  }
  return found;
}

std::vector<std::string> CloneHeroRootNames(const std::vector<fs::path>& roots) {
  std::vector<std::string> names;
  for (const fs::path& root : roots) {
    const std::vector<fs::path> parts = PartsOf(root);
    std::string name = parts.empty() ? Utf8Of(root) : Utf8Of(parts.back());
    // A whole drive ("D:\\"): its letter.
    if (!parts.empty() && root.has_root_name() && parts.back() == root.root_directory()) name = Utf8Of(root.root_name());
    names.push_back(std::move(name));
  }
  return names;
}

void ReserveCloneHeroIds(const fs::path& game_files) {
  if (!game_files.empty()) {
    std::lock_guard lock(g_game_data_mutex);
    g_game_data = game_files / L"data";
  }
  std::lock_guard lock(g_disc_mutex);
  if (g_disc_read || game_files.empty()) return;
  g_disc_read = true;
  static constexpr std::string_view kEnd = "_song.pak.xen";
  std::error_code ec;
  for (fs::directory_iterator it(game_files / L"data" / L"compressed" / L"SONGS", ec), end; !ec && it != end;
       it.increment(ec)) {
    const std::string name = Utf8Of(it->path().filename());
    if (name.size() <= kEnd.size()) continue;
    std::string tail = name.substr(name.size() - kEnd.size());
    std::transform(tail.begin(), tail.end(), tail.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (tail == kEnd) g_disc_keys.push_back(gh::Key(name.substr(0, name.size() - kEnd.size())));
  }
  Log("clone hero: %d song names of the disc kept off the new ids", int(g_disc_keys.size()));
}

void RemoveCloneHero(const fs::path& folder) {
  std::error_code ec;
  // The songs' ids are remembered first (ids.txt stays): put back, they keep their scores.
  try {
    Ids ids = ReadIds(folder);
    for (const Block& b : ReadBlocks(folder / L"library.txt")) RememberId(ids, b.Get("chart"), b.Get("id"));
    if (!ids.empty()) WriteIds(folder, ids);
  } catch (const std::exception&) {
  }
  fs::remove(folder / L"library.txt", ec);
  fs::remove(folder / L"left_out.txt", ec);
  // Only what a scan writes there, by name.
  std::vector<fs::path> charts;
  for (fs::directory_iterator it(folder / L"charts", ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = LowerAscii(Utf8Of(it->path().filename()));
    if (name.rfind("ch_", 0) == 0 && IsPakName(name)) charts.push_back(it->path());
  }
  for (const fs::path& p : charts) fs::remove(p, ec);
  fs::remove(folder / L"charts", ec);  // only when empty
}

}  // namespace launcher
