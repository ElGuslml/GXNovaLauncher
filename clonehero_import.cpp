// clonehero_import.h. The chart's conversion follows GHWoRRecomp's local_docs/evidence/132_clonehero/ch_chart.py, each
// function naming its Python twin; the song's pak is written by song_import.cpp's CustomSongPak.

#include "clonehero_import.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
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
#include "gh_formats.h"
#include "rockband_import.h"
#include "sng_file.h"
#include "song_import.h"

#pragma clang fp contract(off)

namespace launcher {
namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

// A change in the conversion converts every song again at the next scan.
constexpr int kConverterVersion = 6;
// The same for Rock Band's songs only.
constexpr int kRockBandVersion = 1;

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
  std::vector<Sung> lyrics;  // in order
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
  for (const auto& [tick, value] : track("Events")) {
    if (std::optional<std::string> name = SectionEvent(value)) out.sections.emplace_back(tick, std::move(*name));
    if (std::optional<std::string_view> text = TextEvent(value)) LyricEvent(out.lyrics, tick, *text);
  }
  std::stable_sort(out.lyrics.begin(), out.lyrics.end(), [](const auto& a, const auto& b) { return a.tick < b.tick; });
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
  static constexpr const char* kNames[] = {"PART GUITAR", "T1 GEMS", "PART BASS", "PART RHYTHM", "PART DRUMS", "PART VOCALS", "EVENTS"};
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
  out.vocals = any_note("PART VOCALS", 36, 84);
  // The lyrics: PART VOCALS's, each as long as the note it starts with; else EVENTS's, as a .chart's.
  if (const auto it = named.find("PART VOCALS"); it != named.end()) {
    std::map<int64_t, int64_t> ends;  // a sung note's start: its end
    int64_t begun[128];
    std::fill(std::begin(begun), std::end(begun), -1);
    for (const MidiEvent& e : *it->second) {
      if (e.note < 36 || e.note > 84 || (e.kind != 0x90 && e.kind != 0x80)) continue;
      if (e.kind == 0x90) {
        begun[e.note] = e.tick;
      } else if (begun[e.note] >= 0) {
        ends[begun[e.note]] = e.tick;
        begun[e.note] = -1;
      }
    }
    for (const MidiEvent& e : *it->second) {
      if (e.kind != 0x01 && e.kind != 0x05) continue;
      const std::string t = MidiText(e);
      if (t.empty() || t[0] == '[') continue;  // the band's: [play]
      const auto end = ends.find(e.tick);
      AddLyric(out.lyrics, e.tick, end == ends.end() ? 0 : end->second, t);
    }
  }
  const bool vocals_lyrics = !out.lyrics.empty();
  if (const auto it = named.find("EVENTS"); it != named.end()) {
    for (const MidiEvent& e : *it->second) {
      if (e.kind < 0x01 || e.kind > 0x07 || e.kind == 0x03) continue;
      std::string t = MidiText(e);
      if (!vocals_lyrics) LyricEvent(out.lyrics, e.tick, t);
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
  return out;
}

// convert.
Converted Convert(const Source& source, const Ini& ini, const std::string& id, int64_t length_ms) {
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
  if (source.vocals) out.parts |= kChartVocals;
  int64_t last_tick = 0;
  for (const Part* p : {&guitar, &bass, &source.drums}) {
    for (const auto& t : *p) {
      if (t) last_tick = std::max(last_tick, t->notes.back().tick + t->notes.back().length);
    }
  }
  for (const auto& [name, part, rate] : {std::tuple{"guitar", &guitar, &out.guitar_rate},
                                         std::tuple{"bass", &bass, &out.bass_rate},
                                         std::tuple{"drums", &source.drums, &out.drums_rate}}) {
    for (int d = 0; d < 4; ++d) {
      // A difficulty the chart lacks plays its Expert (Gustavo, GHWoRRecomp's local_docs/132), else the hardest.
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

  // The singer's mouth. A phrase's end comes a while after its last syllable's.
  std::vector<Lyric> lyrics;
  for (const Source::Sung& l : source.lyrics) {
    Lyric y;
    y.start = map.Ms(l.tick);
    if (l.end) y.end = std::min(map.Ms(l.end), source.vocals ? 1e9 : y.start + 1500.0);
    y.text = l.text;
    lyrics.push_back(std::move(y));
  }
  out.song.faces = MakeFaceClips(lyrics);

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
  for (const auto& [tick, piece] : source.hits) show.drums.emplace_back(map.Ms(tick), piece);
  out.song.show = MakeStageShow(show);
  return out;
}

// --- the audio --------------------------------------------------------------------------------------------------------

// A file of a song's audio: in two channels as it is, or (Rock Band's) its channels played as `mix` says.
struct SongFile {
  FileSpan span;
  std::vector<RockBandChannel> mix;
};

struct Audio {
  uint32_t rate = 0;
  uint64_t frames = 0;
  int channels = 0;  // the first file's
  float gain_db = 0;
};

// Frames from `first` on added to `out` (two channels).
void AddAudio(AudioFile& audio, const SongFile& file, uint64_t first, std::vector<float>& out) {
  if (!audio.Seek(first)) return;
  const size_t frames = out.size() / 2;
  if (file.mix.empty()) {
    std::vector<float> pcm(out.size());
    const size_t got = audio.ReadStereo(pcm.data(), frames);
    for (size_t i = 0; i < got * 2; ++i) out[i] += pcm[i];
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

// The rate and length, and the gain that makes the song as loud as the game's own: as GHWoRRecomp's
// src/clonehero_audio.cpp measures a song whose library gives no gain (Loudness, kTargetLoudnessDb): the files decoded
// at 20 places, half a second each, summed; the median RMS of the half-seconds at least 0.3 of the loudest.
Audio MeasureAudio(const std::vector<SongFile>& song) {
  constexpr float kTargetDb = -18.0f;
  constexpr int kWindows = 20;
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
  const uint32_t window = a.rate / 2;
  if (a.frames < uint64_t(window) * 2) return a;
  std::vector<double> rms;
  std::vector<float> mix(size_t(window) * 2);
  for (int w = 0; w < kWindows; ++w) {
    std::fill(mix.begin(), mix.end(), 0.0f);
    const uint64_t first = (a.frames - window) * uint64_t(w + 1) / (kWindows + 1);
    for (size_t i = 0; i < files.size(); ++i) AddAudio(*files[i], song[i], first, mix);
    double sum = 0;
    for (float s : mix) sum += double(s) * s;
    rms.push_back(std::sqrt(sum / double(mix.size())));
  }
  const double loudest = *std::max_element(rms.begin(), rms.end());
  std::vector<double> loud;
  for (double r : rms) {
    if (r >= loudest * 0.3) loud.push_back(r);
  }
  std::sort(loud.begin(), loud.end());
  const double median = loud[loud.size() / 2];
  if (median > 1e-6) a.gain_db = std::clamp(kTargetDb - float(20.0 * std::log10(median)), -30.0f, 6.0f);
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

std::vector<Block> ReadBlocks(const fs::path& path) {
  std::vector<Block> out;
  std::error_code ec;
  if (!fs::exists(path, ec)) return out;
  EachLine(TextOf(ReadBytes(path)), [&](std::string_view line) {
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
  if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
    throw std::runtime_error("could not write " + Utf8Of(path));
  }
}

std::string OneLine(std::string s) {
  for (char& c : s) {
    if (c == '\t' || c == '\r' || c == '\n') c = ' ';
  }
  return s;
}

// The song list's bars (1 to 10): song.ini's difficulty (0 to 6), else by the notes a second.
int Rating(int diff, double rate) {
  if (diff >= 0) return std::clamp(1 + (diff * 3 + 1) / 2, 1, 10);
  return std::clamp(int(std::lround(rate)), 1, 10);
}

struct Cancelled {};

// A folder of one song, a .sng file, or a song of a Rock Band package or songs.dta (its folder: that file, and the song's name in it).
struct Work {
  fs::path folder;
  std::unordered_map<std::string, FileSpan> files;  // by name in lower case
  std::string playlist;
  const Block* old = nullptr;
  bool reuse = false;
  bool midi = false;  // its notes are a notes.mid's
  std::string id, hash, stamp;
  Bytes chart;
  Ini ini;
  std::vector<std::pair<std::string, FileSpan>> stems;
  std::optional<RockBandSong> rock_band;
  RockBandAudio audio;  // Rock Band's
  std::optional<Block> made;
  std::optional<CloneHeroLeftOut> out;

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

const FileSpan* FileOf(const Work& w, const char* name) {
  const auto it = w.files.find(name);
  return it == w.files.end() ? nullptr : &it->second;
}

// The song's audio: every stem the game has a place for; a lone guitar.ogg is the whole song. Empty with `bad` the
// format of those that cannot be read.
std::vector<std::pair<std::string, FileSpan>> Stems(const Work& w, std::string& bad) {
  static constexpr const char* kStems[] = {"song",    "guitar",  "bass",    "rhythm",  "drums", "drums_1", "drums_2",
                                           "drums_3", "drums_4", "vocals",  "vocals_1", "crowd"};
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
      if (bad.empty() && FileOf(w, (std::string(stem) + "." + ext).c_str())) bad = ext;
    }
  }
  if (!bad.empty()) return {};
  if (out.size() == 1) out[0].first = "song";
  return out;
}

void StampFile(uint64_t& h, const fs::path& p) {
  std::error_code ec;
  const std::wstring key = PathKey(p);
  const uint64_t size = fs::file_size(p, ec);
  const int64_t time = fs::last_write_time(p, ec).time_since_epoch().count();
  h = Fnv(h, key.data(), key.size() * sizeof(wchar_t));
  h = Fnv(h, &size, sizeof size);
  h = Fnv(h, &time, sizeof time);
}

// Whether the song is as the last scan left it.
bool Unchanged(Work& w, uint64_t stamp, const fs::path& charts) {
  w.stamp = Hex16(stamp);
  std::error_code ec;
  if (!w.old || w.old->Get("stamp") != w.stamp || !fs::file_size(charts / PathOf(w.old->Get("id") + "_song.pak.xen"), ec) || ec) {
    return false;
  }
  w.reuse = true;
  w.hash = w.old->Get("chart");
  return true;
}

// Look, for a song of a Rock Band package.
void LookRockBand(Work& w, const fs::path& charts) {
  const RockBandSong& song = *w.rock_band;
  uint64_t h = kFnvStart;
  h = Fnv(h, &kConverterVersion, sizeof kConverterVersion);
  h = Fnv(h, &kRockBandVersion, sizeof kRockBandVersion);
  StampFile(h, song.package);
  for (const std::optional<RockBandFile>* f : {&song.notes, &song.audio}) {
    if (*f && !(*f)->loose.empty()) StampFile(h, (*f)->loose);
  }
  if (Unchanged(w, h, charts)) return;
  w.midi = true;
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
  w.hash = Hex16(Fnv(kFnvStart, w.chart.data(), w.chart.size()));
}

// First: what is there, whether it changed since the last scan, its chart's hash.
void Look(Work& w, const fs::path& charts) {
  if (w.rock_band) {
    LookRockBand(w, charts);
    return;
  }
  if (const FileSpan* p = FileOf(w, "song.ini")) {
    try {
      w.ini = ReadIni(*p);
    } catch (const std::exception&) {
    }
  }
  const FileSpan* chart = FileOf(w, "notes.chart");
  if (!chart) chart = FileOf(w, "notes.mid"), w.midi = true;
  std::string bad;
  w.stems = Stems(w, bad);
  if (w.stems.empty()) {
    w.LeaveOut(bad.empty() ? "audio" : "format", bad);
    return;
  }
  uint64_t h = kFnvStart;
  h = Fnv(h, &kConverterVersion, sizeof kConverterVersion);
  StampFile(h, chart->path);
  if (const FileSpan* p = FileOf(w, "song.ini")) StampFile(h, p->path);
  for (const auto& [name, p] : w.stems) StampFile(h, p.path);
  if (Unchanged(w, h, charts)) return;
  try {
    w.chart = ReadSpan(*chart, size_t(256) << 20);
  } catch (const std::exception& e) {
    w.LeaveOut("chart", e.what());
    return;
  }
  w.hash = Hex16(Fnv(kFnvStart, w.chart.data(), w.chart.size()));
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

// Then: its chart converted and its audio measured.
void Make(Work& w, const fs::path& charts) {
  if (w.reuse) {
    w.made = *w.old;
    return;
  }
  Source source;
  try {
    source = w.midi ? MidiSource(w.chart, w.ini) : ChartSource(ReadChart(TextOf(w.chart)), w.ini);
    w.chart = {};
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
    for (const auto& [name, span] : w.stems) files.push_back({span, {}});
    if (w.rock_band) {
      const auto all = w.rock_band->mixes.find("preview");  // everything but the crowd
      if (all == w.rock_band->mixes.end()) throw std::runtime_error("its package does not say where its audio plays");
      files.push_back({{w.audio.file, w.audio.parts, {}}, all->second});
    }
    audio = MeasureAudio(files);
  } catch (const std::exception& e) {
    w.LeaveOut("format", e.what());
    return;
  }
  Converted c;
  Bytes pak;
  try {
    c = Convert(source, w.ini, w.id, int64_t(audio.frames * 1000 / audio.rate));
    if (c.parts & (kChartGuitar | kChartBass | kChartDrums)) pak = CustomSongPak(c.song);
  } catch (const std::exception& e) {
    w.LeaveOut("chart", e.what());
    return;
  }
  if (pak.empty()) {
    w.LeaveOut("part");
    return;
  }
  const std::string file = w.id + "_song.pak.xen";
  WriteWhole(charts / PathOf(file), pak.data(), pak.size());

  std::string year;
  for (const std::string& s : {Get(w.ini, "year"), Get(source.song, "year")}) {
    for (size_t i = 0; year.empty() && i + 4 <= s.size(); ++i) {
      if (std::all_of(s.begin() + i, s.begin() + i + 4, [](char ch) { return ch >= '0' && ch <= '9'; })) year = s.substr(i, 4);
    }
  }
  const int seconds = int(audio.frames / audio.rate);
  int preview = Number(Get(w.ini, "preview_start_time"), -1);
  if (preview < 0 || preview >= seconds * 1000) preview = seconds * 300;  // none: at three tenths of the song
  const int level = Number(Get(w.ini, "diff_guitar"), -1);
  const int guitar = c.parts & kChartGuitar ? Rating(level, c.guitar_rate) : 0;
  int bass_level = Number(Get(w.ini, "diff_bass"), -1);
  if (bass_level < 0) bass_level = Number(Get(w.ini, "diff_rhythm"), -1);
  const int bass = c.parts & kChartBass ? Rating(bass_level, c.bass_rate) : 0;
  const int drums = c.parts & kChartDrums ? Rating(Number(Get(w.ini, "diff_drums"), -1), c.drums_rate / 2) : 0;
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
  b.Add("band", std::to_string(band_level >= 0 ? Rating(band_level, 0) : std::max({guitar, bass, drums})));
  if (drums) {
    b.Add("drums", std::to_string(drums));
    b.Add("drum_lanes", source.five_lanes ? "5" : "4");
    if (c.double_kick) b.Add("double_kick", "1");
  }
  b.Add("preview_start", std::to_string(preview));
  b.Add("rate", std::to_string(audio.rate));
  b.Add("frames", std::to_string(audio.frames));
  b.Add("gain_db", gain);
  b.Add("folder", Utf8Of(w.folder));
  b.Add("chart", w.hash);
  b.Add("stamp", w.stamp);
  b.Add("file", "data\\songs\\" + file + "|charts\\" + file);  // its place beside library.txt
  for (const auto& [name, span] : w.stems) {
    b.Add("stem", name + "|" + Utf8Of(span.path));
    if (!span.parts.empty()) {  // inside a .sng
      std::string mask;
      for (const uint8_t m : span.mask) mask += "0123456789abcdef"[m >> 4], mask += "0123456789abcdef"[m & 15];
      b.Add("stem_part", name + "|" + Extents(span.parts) + "|" + mask);
    }
  }
  if (w.rock_band) AddRockBand(b, w, audio.channels);
  w.made = std::move(b);
}

// `each` over every item on several threads; `cancel` stops it (Cancelled thrown), a first exception too.
template <typename F>
void Parallel(size_t count, const std::atomic<bool>* cancel, F&& each) {
  const unsigned threads = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u);
  std::atomic<size_t> next{0};
  std::atomic<bool> stop{false};
  std::exception_ptr failed;
  std::mutex mutex;
  auto run = [&] {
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
  std::vector<std::thread> pool;
  for (unsigned t = 0; t < threads && t < count; ++t) pool.emplace_back(run);
  for (std::thread& t : pool) t.join();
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

// Every folder under `root` with a chart, every song of a Rock Band package or songs.dta and every .sng file.
void Find(const fs::path& root, std::vector<Work>& works, std::set<std::wstring>& seen, const std::atomic<bool>* cancel) {
  std::vector<fs::path> pending{root};
  while (!pending.empty()) {
    if (cancel && *cancel) throw Cancelled{};
    const fs::path dir = std::move(pending.back());
    pending.pop_back();
    if (!seen.insert(PathKey(dir)).second) continue;  // a folder inside another of the player's
    std::error_code ec;
    Work w;
    w.folder = dir;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
      std::error_code e;
      // A junction or a link is not followed: it could lead back up.
      const DWORD attributes = GetFileAttributesW(it->path().c_str());
      if (attributes == INVALID_FILE_ATTRIBUTES) continue;
      if (attributes & FILE_ATTRIBUTE_DIRECTORY) {
        if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT)) pending.push_back(it->path());
        continue;
      }
      const std::string name = LowerAscii(Utf8Of(it->path().filename()));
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
      if (name == "songs.dta" || MayBePackage(name, *it)) {
        for (RockBandSong& song : ReadRockBandPackage(it->path())) {
          Work r;
          r.folder = it->path() / PathOf(song.key);
          r.playlist = song.game;
          r.ini.insert(song.ini.begin(), song.ini.end());
          r.rock_band = std::move(song);
          works.push_back(std::move(r));
        }
      }
      w.files.emplace(name, FileSpan{it->path(), {}, {}});
    }
    if (w.files.count("notes.chart") || w.files.count("notes.mid")) {
      // The pack it is in: the folder of the root above it.
      const fs::path relative = dir.lexically_relative(root);
      if (std::distance(relative.begin(), relative.end()) > 1) w.playlist = Utf8Of(*relative.begin());
      works.push_back(std::move(w));
    }
  }
}

void AddLeftOut(std::string& text, const CloneHeroLeftOut& o) {
  text += OneLine(o.kind) + "\t" + OneLine(Utf8Of(o.folder)) + "\t" + OneLine(o.title) + "\t" + OneLine(o.artist) + "\t" +
          OneLine(o.detail) + "\n";
}

bool Under(const std::wstring& folder, const std::wstring& root) {
  return folder.size() >= root.size() && folder.compare(0, root.size(), root) == 0 &&
         (folder.size() == root.size() || root.back() == L'\\' || folder[root.size()] == L'\\');
}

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

CloneHeroLibrary ReadCloneHeroLibrary(const fs::path& folder) {
  CloneHeroLibrary out;
  try {
    for (const Block& b : ReadBlocks(folder / L"library.txt")) {
      CloneHeroSong s;
      s.id = b.Get("id");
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
      s.folder = PathOf(FolderOf(b));
      s.package = PathOf(b.Get("package"));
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

CloneHeroResult ScanCloneHero(const std::vector<fs::path>& roots, const fs::path& folder,
                              const std::function<void(int done, int total)>& progress,
                              const std::atomic<bool>* cancel) {
  CloneHeroResult result;
  try {
    if (progress) progress(0, 0);
    const fs::path charts = folder / L"charts";
    fs::create_directories(charts);
    const std::vector<Block> before = ReadBlocks(folder / L"library.txt");
    std::unordered_map<std::wstring, const Block*> by_folder;
    for (const Block& b : before) by_folder.emplace(PathKey(PathOf(FolderOf(b))), &b);

    std::vector<Work> works;
    std::set<std::wstring> seen;
    std::vector<std::wstring> missing;
    for (fs::path root : roots) {
      root.make_preferred();
      std::error_code ec;
      if (!fs::is_directory(root, ec)) {
        result.missing.push_back(Utf8Of(root));
        missing.push_back(PathKey(root));
        continue;
      }
      Find(root, works, seen, cancel);
    }
    std::sort(works.begin(), works.end(), [](const Work& a, const Work& b) { return PathKey(a.folder) < PathKey(b.folder); });
    for (Work& w : works) {
      if (auto it = by_folder.find(PathKey(w.folder)); it != by_folder.end()) w.old = it->second;
    }
    const int total = int(works.size());
    Parallel(works.size(), cancel, [&](size_t i) {
      if (!works[i].out) Look(works[i], charts);
    });

    // The ids: the song's of before in the same folder; else the one whose chart is the same and whose folder is gone
    // (moved or renamed); else the chart's hash. The same chart twice is one song.
    std::unordered_map<std::string, const Work*> by_hash;
    std::unordered_set<std::string> taken;
    std::unordered_set<const Block*> kept;
    for (const Work& w : works) {
      if (w.old) kept.insert(w.old);
    }
    for (Work& w : works) {
      if (w.out) continue;
      if (auto [it, fresh] = by_hash.emplace(w.hash, &w); !fresh) {
        w.reuse = false;
        w.LeaveOut("duplicate", Utf8Of(it->second->folder));
        continue;
      }
      if (w.old) {
        w.id = w.old->Get("id");
      } else {
        for (const Block& b : before) {
          if (b.Get("chart") == w.hash && !kept.count(&b)) {
            w.id = b.Get("id");
            kept.insert(&b);
            break;
          }
        }
      }
      if (w.id.empty()) w.id = "ch_" + w.hash;
      while (!taken.insert(w.id).second) w.id = "ch_" + w.hash + "_" + std::to_string(taken.size());
    }

    std::atomic<int> done{0};
    Parallel(works.size(), cancel, [&](size_t i) {
      if (!works[i].out) Make(works[i], charts);
      const int n = ++done;
      if (progress) progress(n, total);
    });

    std::string text =
        "# Clone Hero songs, written by the launcher (Custom > Songs); the game reads it at its start.\n";
    std::string left;
    std::set<std::string> files;
    auto add = [&](const Block& b) {
      text += "[song]\n";
      for (const auto& [k, v] : b.lines) text += k + "=" + v + "\n";
      text += "\n";
      files.insert(LowerAscii(b.Get("id") + "_song.pak.xen"));
      ++result.songs;
    };
    for (const Work& w : works) {
      if (w.out) {
        AddLeftOut(left, *w.out);
        ++result.left_out;
      } else if (w.made) {
        add(*w.made);
        if (!w.reuse) ++result.converted;
      }
    }
    // A folder that is not there now (a drive not connected): its songs stay.
    for (const Block& b : before) {
      const std::wstring key = PathKey(PathOf(FolderOf(b)));
      if (!std::any_of(missing.begin(), missing.end(), [&](const std::wstring& root) { return Under(key, root); })) continue;
      if (files.count(LowerAscii(b.Get("id") + "_song.pak.xen"))) continue;
      add(b);
    }
    WriteWhole(folder / L"library.txt", text.data(), text.size());
    WriteWhole(folder / L"left_out.txt", left.data(), left.size());
    // The charts of songs that are gone.
    std::error_code ec;
    std::vector<fs::path> stale;
    for (fs::directory_iterator it(charts, ec), end; !ec && it != end; it.increment(ec)) {
      const std::string name = LowerAscii(Utf8Of(it->path().filename()));
      if (name.size() > 13 && name.substr(name.size() - 13) == "_song.pak.xen" && !files.count(name)) stale.push_back(it->path());
    }
    for (const fs::path& p : stale) fs::remove(p, ec);
    result.ok = true;
  } catch (const Cancelled&) {
    result.error = "cancelled";
  } catch (const std::exception& e) {
    result.error = e.what();
  }
  return result;
}

void RemoveCloneHero(const fs::path& folder) {
  std::error_code ec;
  fs::remove(folder / L"library.txt", ec);
  fs::remove(folder / L"left_out.txt", ec);
  // Only what a scan writes there, by name.
  std::vector<fs::path> charts;
  for (fs::directory_iterator it(folder / L"charts", ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = LowerAscii(Utf8Of(it->path().filename()));
    if (name.rfind("ch_", 0) == 0 && name.find("_song.pak.xen") != std::string::npos) charts.push_back(it->path());
  }
  for (const fs::path& p : charts) fs::remove(p, ec);
  fs::remove(folder / L"charts", ec);  // only when empty
}

}  // namespace launcher
