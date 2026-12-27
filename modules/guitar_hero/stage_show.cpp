// stage_show.h.

#include "stage_show.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <optional>
#include <string_view>

namespace launcher {
namespace {

// Numbers that are the same for the same song.
class Random {
 public:
  explicit Random(const std::string& seed) {
    for (char c : seed) s_ = (s_ ^ uint8_t(c)) * 16777619u;
  }
  uint32_t Below(uint32_t n) {
    s_ = s_ * 1664525u + 1013904223u;
    return uint32_t(uint64_t(s_) * n >> 32);
  }
  bool Chance(uint32_t percent) { return Below(100) < percent; }
  // One of `list`'s values, each as likely as its weight.
  template <typename T>
  T Of(std::initializer_list<std::pair<T, uint32_t>> list) {
    uint32_t sum = 0;
    for (const auto& x : list) sum += x.second;
    uint32_t at = Below(std::max(sum, 1u));
    for (const auto& x : list) {
      if (at < x.second) return x.first;
      at -= x.second;
    }
    return list.begin()->first;
  }

 private:
  uint32_t s_ = 2166136261u;
};

std::string Lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
bool Has(const std::string& s, std::initializer_list<std::string_view> words) {
  return std::any_of(words.begin(), words.end(), [&](std::string_view w) { return s.find(w) != std::string::npos; });
}

uint32_t Word(uint32_t note, double length) {
  return 100u << 24 | note << 16 | uint32_t(std::clamp(length, 1.0, 65535.0));
}

// --- the song's parts -------------------------------------------------------------------------------------------------

enum class Part { kQuiet, kIntro, kVerse, kPre, kChorus, kBridge, kSolo, kBreakdown, kInterlude, kOutro };

struct Span {
  double start, end;
  Part part;
};

// What a section's name says it is, in English or Spanish; false: nothing known.
bool PartOf(const std::string& name, Part& part) {
  const std::string s = Lower(name);
  struct Row {
    Part part;
    std::initializer_list<std::string_view> words;
  };
  static const Row kRows[] = {
      {Part::kSolo, {"solo", "lead", "shred"}},
      {Part::kPre, {"pre-ch", "pre ch", "prech", "pre-hook", "pre hook", "pre-co", "pre co", "preco", "build"}},
      {Part::kChorus, {"chorus", "coro", "estribillo", "hook", "refrain"}},
      {Part::kVerse, {"verse", "verso", "estrofa", "strophe", "couplet"}},
      {Part::kBridge, {"bridge", "puente", "middle"}},
      {Part::kBreakdown, {"breakdown", "djent", "thall", "break", "mosh"}},
      {Part::kIntro, {"intro", "start", "inicio", "entrada"}},
      {Part::kOutro, {"outro", "ending", "final", "coda", "salida"}},
      {Part::kInterlude, {"interlud", "instrumental", "riff", "jam", "ambient", "clean"}},
  };
  for (const Row& r : kRows) {
    if (Has(s, r.words)) {
      part = r.part;
      return true;
    }
  }
  return false;
}

// A pause in the singing this long takes the microphone down; a shorter one does not (as the game's songs: of 221 from
// 2 to 4 seconds, 8). A breath under the second is none.
constexpr double kPause = 4000, kBreath = 1200;

struct Show {
  const ShowSong& song;
  Random random;
  StageShow out;
  std::vector<Span> spans;
  double end = 0;
  std::vector<std::pair<double, double>> voice;  // the stretches sung, a breath inside them
  std::vector<std::pair<uint32_t, uint32_t>> silent;  // from a cut to another: the microphone down
  uint32_t playing[2] = {0, 0};  // the cut from which the guitarist and the bassist play

  explicit Show(const ShowSong& s) : song(s), random(s.id) {}

  // The beat at or after a time, and how long one lasts there.
  size_t BeatAt(double t) const {
    return size_t(std::lower_bound(song.beats.begin(), song.beats.end(), t - 60,
                                   [](uint32_t b, double x) { return double(b) < x; }) -
                  song.beats.begin());
  }
  double BeatMs(double t) const {
    const size_t n = song.beats.size();
    if (n < 2) return 500;
    const size_t i = std::min(BeatAt(t), n - 2);
    return std::clamp(double(song.beats[i + 1]) - song.beats[i], 120.0, 4000.0);
  }
  // Whether a shot is the singer's: sung from near its start to near its end, and most of it.
  bool Sung(double from, double to) const {
    double all = 0, first = 1e18, last = -1e18;
    for (const auto& [a, b] : voice) {
      if (b <= from) continue;
      if (a >= to) break;
      all += std::min(b, to) - std::max(a, from);
      first = std::min(first, std::max(a, from));
      last = std::max(last, std::min(b, to));
    }
    return all >= 0.6 * (to - from) && first - from <= kBreath && to - last <= kBreath;
  }
  // The guitar's notes a second.
  double Busy(double from, double to) const {
    const auto at = [&](double t) {
      return std::lower_bound(song.guitar.begin(), song.guitar.end(), t,
                              [](const ShowSong::Gem& g, double x) { return g.t < x; });
    };
    return to > from + 1 ? double(at(to) - at(from)) * 1000.0 / (to - from) : 0.0;
  }

  void Parts();
  void Voice();
  Part PartAt(double t) const {
    Part part = spans.front().part;
    for (const Span& s : spans) {
      if (s.start <= t + 100) part = s.part;
    }
    return part;
  }
  // What the song says a member does at a time; nothing when it does not.
  std::optional<Direction::State> StateAt(size_t who, double t) const {
    std::optional<Direction::State> state;
    for (const auto& [from, s] : song.direction.states[who]) {
      if (from <= t) state = s;
    }
    return state;
  }
  // The part a member plays as: the song's, or what its state says.
  Part PartFor(size_t who, double t, Part part) const {
    const std::optional<Direction::State> state = StateAt(who, t);
    if (state == Direction::State::kMellow) return Part::kQuiet;
    if (state == Direction::State::kIntense && part != Part::kSolo && part != Part::kBreakdown) return Part::kChorus;
    if (state == Direction::State::kSolo) return Part::kSolo;
    return part;
  }

  void Lights();
  bool DirectedLights();
  std::vector<double> CutTimes();
  std::vector<double> DirectedCuts();
  uint32_t DirectedShot(const Direction::Cut& cut, bool sings, bool sung);
  void Cameras();
  void Hands();
  void Drummer();
  void Crowd();
  void Band();
  void Faces();
};

void Show::Parts() {
  end = double(song.beats.back());
  std::vector<std::pair<double, std::string>> marks;
  for (const auto& m : song.sections) {
    if (m.first >= 0 && m.first < end && (marks.empty() || m.first > marks.back().first + 1500)) marks.push_back(m);
  }
  if (marks.size() < 3) {  // a chart without sections: one every 32 beats
    marks.clear();
    for (size_t i = 0; i + 8 < song.beats.size(); i += 32) marks.emplace_back(double(song.beats[i]), "");
  }
  if (marks.empty()) marks.emplace_back(0.0, "");
  if (marks.front().first > 0) marks.insert(marks.begin(), {0.0, "intro"});
  // A part whose name says nothing goes by how busy the guitar is in it.
  std::vector<double> busy;
  for (size_t i = 0; i < marks.size(); ++i) {
    busy.push_back(Busy(marks[i].first, i + 1 < marks.size() ? marks[i + 1].first : end));
  }
  std::vector<double> sorted = busy;
  std::sort(sorted.begin(), sorted.end());
  const double middle = std::max(sorted[sorted.size() / 2], 0.1);
  for (size_t i = 0; i < marks.size(); ++i) {
    const double stop = i + 1 < marks.size() ? marks[i + 1].first : end;
    Part part = Part::kVerse;
    if (!PartOf(marks[i].second, part)) {
      if (i == 0) {
        part = Part::kIntro;
      } else if (i + 1 == marks.size()) {
        part = Part::kOutro;
      } else if (busy[i] > middle * 1.25) {
        part = Part::kChorus;
      } else if (busy[i] < middle * 0.5) {
        part = Part::kQuiet;
      } else {
        part = i % 2 ? Part::kVerse : Part::kBridge;
      }
    }
    spans.push_back({marks[i].first, stop, part});
  }
}

void Show::Voice() {
  std::vector<std::pair<double, double>> all = song.sung;
  std::sort(all.begin(), all.end());
  for (const auto& [a, b] : all) {
    if (b <= a) continue;
    if (!voice.empty() && a - voice.back().second < kBreath) {
      voice.back().second = std::max(voice.back().second, b);
    } else {
      voice.emplace_back(a, b);
    }
  }
}

// --- the lights -------------------------------------------------------------------------------------------------------

// The light show's notes (LightShow_NoteMapping): the moods, the next of the mood's pictures, the spots.
constexpr uint32_t kResolution = 73, kFalling = 74, kClimax = 75, kTension = 76, kRising = 77, kExposition = 78,
                   kPrelude = 79, kStrobe = 81, kFlare = 82, kBlackout = 83, kIntroMood = 84, kPicture = 58,
                   kByLength = 107, kGuitarSpotOn = 95, kGuitarSpotOff = 94, kSingerSpotOn = 97, kSilhouette = 71;

uint32_t MoodOf(Part part, Random& random) {
  switch (part) {
    case Part::kQuiet: return random.Of<uint32_t>({{kFalling, 2}, {kPrelude, 2}});
    case Part::kIntro: return random.Of<uint32_t>({{kPrelude, 4}, {kTension, 2}, {kExposition, 2}});
    case Part::kVerse: return random.Of<uint32_t>({{kExposition, 12}, {kPrelude, 3}, {kRising, 2}, {kFalling, 1}});
    case Part::kPre: return random.Of<uint32_t>({{kRising, 2}, {kTension, 2}});
    case Part::kChorus: return random.Of<uint32_t>({{kClimax, 9}, {kRising, 1}});
    case Part::kBridge: return random.Of<uint32_t>({{kTension, 4}, {kRising, 3}, {kFalling, 2}, {kPrelude, 1}});
    case Part::kSolo: return random.Of<uint32_t>({{kRising, 3}, {kClimax, 3}, {kTension, 2}});
    case Part::kBreakdown: return random.Of<uint32_t>({{kTension, 3}, {kRising, 1}});
    case Part::kInterlude: return random.Of<uint32_t>({{kExposition, 4}, {kPrelude, 2}, {kTension, 1}});
    case Part::kOutro: return random.Of<uint32_t>({{kResolution, 3}, {kClimax, 1}});
  }
  return kExposition;
}

struct Light {
  double t;
  int order;
  uint32_t note;
  double length;
};
void WriteLights(std::vector<Light> all, std::vector<uint32_t>& out) {
  std::stable_sort(all.begin(), all.end(), [](const Light& a, const Light& b) {
    const int64_t x = std::llround(a.t), y = std::llround(b.t);
    return x != y ? x < y : a.order < b.order;
  });
  for (const Light& l : all) {
    out.push_back(uint32_t(std::max<int64_t>(0, std::llround(l.t))));
    out.push_back(Word(l.note, l.length));
  }
}

// Rock Band's lights as the game's moods, their pictures changed where the song says or on the beat. False: the song has
// none of its own.
bool Show::DirectedLights() {
  const Direction& d = song.direction;
  if (std::count_if(d.lights.begin(), d.lights.end(), [](const auto& l) { return l.second[0] == '('; }) < 4) return false;
  std::vector<Light> all;
  auto mood = [&](double t, uint32_t note) { all.push_back({t, 0, note, 100}); };
  auto note = [&](double t, uint32_t n, double length = 100) { all.push_back({t, 1, n, length}); };
  mood(0, kIntroMood);
  all.push_back({0, 1, kByLength, 100});
  mood(1, kBlackout);

  std::vector<std::pair<double, std::string>> lights;  // "=" and the section: its own
  std::vector<double> nexts;
  std::string section;
  for (const auto& [t, name] : d.lights) {
    if (t >= end) break;
    if (name == "next") {
      nexts.push_back(t);
    } else if (name[0] == '(') {
      lights.emplace_back(std::max(t, 2.0), name.size() > 1 ? name.substr(1) : "=" + section);
    } else {
      section = name;
      if (!lights.empty() && lights.back().second[0] == '=') lights.emplace_back(std::max(t, 2.0), "=" + section);
    }
  }
  if (lights.empty()) return false;
  // Dark for four seconds at the most.
  if (lights.front().first > 4000) lights.insert(lights.begin(), {4000.0, "="});

  uint32_t steady = kPrelude;  // the last mood that is not a moment's
  auto pictures = [&](double from, double to, uint32_t m, bool told, bool fast) {
    const double beat = BeatMs(from);
    const bool calm = m == kPrelude || m == kResolution || m == kFalling || m == kSilhouette;
    const double length = calm ? beat * 0.9 : beat * 0.12;
    const auto a = std::lower_bound(nexts.begin(), nexts.end(), from), b = std::lower_bound(nexts.begin(), nexts.end(), to);
    if (told && double(b - a) * 8 * beat >= to - from) {
      for (auto t = a; t != b; ++t) note(*t, kPicture, length);
      return;
    }
    const size_t every = (beat < 340 ? 2u : 1u) * (calm ? 2u : 1u), stop = std::min(BeatAt(to), song.beats.size());
    for (size_t i = BeatAt(from), k = 0; i < stop; ++i, ++k) {
      if (k % every) continue;
      note(song.beats[i], kPicture, length);
      if (fast || (!calm && beat > 800)) note(song.beats[i] + beat / 2, kPicture, beat * 0.12);
    }
  };
  for (size_t i = 0; i < lights.size(); ++i) {
    const double from = lights[i].first, to = i + 1 < lights.size() ? lights[i + 1].first : end;
    const std::string& name = lights[i].second;
    if (to <= from + 1) continue;
    const double beat = BeatMs(from);
    const Part part = PartAt(from);
    const bool high = part == Part::kChorus || part == Part::kSolo;
    auto is = [&](std::string_view s) { return name.starts_with(s); };
    // Rock Band's dark and its strobe still show the band; the game's are no longer than a moment.
    const double moment = std::min({to, from + std::max(8 * beat, 2000.0), from + 6000});
    if (is("blackout")) {
      mood(from, kBlackout);
      if (to - moment > beat) {
        mood(moment, kSilhouette);
        pictures(moment, to, kSilhouette, true, false);
      }
    } else if (is("flare")) {
      mood(from, kFlare);
      if (to - from > 2 * beat) {
        mood(from + beat, steady);
        pictures(from + beat, to, steady, true, false);
      }
    } else if (is("strobe")) {
      mood(from, kStrobe);
      const double step = is("strobe_slow") ? std::max(beat / 4, 90.0) : std::max(beat / 8, 45.0);
      for (double t = from; t < moment - 10; t += step) note(t, kPicture, 40);
      if (to - moment > beat) {
        mood(moment, kTension);
        pictures(moment, to, kTension, false, true);
      }
    } else {
      uint32_t m = steady;
      if (name == "=chorus") m = kClimax;
      else if (name == "=verse" && !high) m = kExposition;
      else if (name[0] == '=') m = MoodOf(part, random);
      else if (is("manual_cool")) m = high ? kRising : kExposition;
      else if (is("manual_warm") || is("searchlights")) m = high ? kClimax : kRising;
      else if (is("dischord")) m = kTension;
      else if (is("stomp") || is("harmony") || is("frenzy") || is("bre")) m = kClimax;
      else if (is("loop_cool")) m = kPrelude;
      else if (is("loop_warm") || is("sweep")) m = kExposition;
      else if (is("silhouettes")) m = kSilhouette;
      mood(from, m);
      pictures(from, to, m, name[0] == '=' || is("manual") || is("dischord") || is("stomp"), is("frenzy") || is("bre"));
      if (m != kSilhouette) steady = m;
    }
  }

  // The spots; the singer's on from the first word, as in the game's songs.
  static constexpr uint32_t kOn[] = {kGuitarSpotOn, 93, 91};
  for (size_t who = 0; who < 3; ++who) {
    for (const auto& [a, b] : d.spots[who]) {
      note(std::max(a, 2.0), kOn[who]);
      note(std::max(b - 20, a + 10), kOn[who] - 1);
    }
  }
  if (!voice.empty()) note(std::max(2.0, voice.front().first - 300), kSingerSpotOn);
  // The pyro where the song has it; else as the choruses begin.
  for (double t : d.pyro) note(std::max(t, 2.0), random.Of<uint32_t>({{37u, 2}, {35u, 3}, {34u, 1}, {23u, 1}, {27u, 1}}));
  for (const Span& s : spans) {
    if (d.pyro.empty() && s.part == Part::kChorus) {
      note(std::max(s.start, 2.0), random.Of<uint32_t>({{35u, 3}, {34u, 1}, {22u, 1}}));
    }
  }
  WriteLights(std::move(all), out.lights);
  return true;
}

void Show::Lights() {
  if (DirectedLights()) return;
  std::vector<Light> all;
  auto mood = [&](double t, uint32_t note) { all.push_back({t, 0, note, 100}); };
  auto note = [&](double t, uint32_t n, double length = 100) { all.push_back({t, 1, n, length}); };
  // As most of the game's songs begin: a picture changes in its note's length; the stage dark until the first note.
  mood(0, kIntroMood);
  all.push_back({0, 1, kByLength, 100});
  mood(1, kBlackout);
  const double first = song.guitar.empty() ? 0.0 : std::clamp(song.guitar.front().t, 0.0, 4000.0);
  const size_t choruses =
      size_t(std::count_if(spans.begin(), spans.end(), [](const Span& s) { return s.part == Part::kChorus; }));
  size_t chorus = 0;
  for (size_t i = 0; i < spans.size(); ++i) {
    const Span& s = spans[i];
    const double start = std::max({s.start, i == 0 ? first : 0.0, 2.0});
    if (start >= s.end) continue;
    const uint32_t m = MoodOf(s.part, random);
    const double beat = BeatMs(start);
    double from = start;
    // A flash into some choruses; a bar of strobe into a breakdown.
    if (s.part == Part::kChorus && s.end - start > 6 * beat && random.Chance(40)) {
      mood(start, kFlare);
      from = start + beat;
    } else if (s.part == Part::kBreakdown && s.end - start > 12 * beat) {
      mood(start, kStrobe);
      from = start + 4 * beat;
      for (double t = start; t < from - 10; t += std::max(beat / 8, 45.0)) note(t, kPicture, 40);
    }
    mood(from, m);
    // The pictures: one a beat; every other beat when it is fast or the mood calm, two a beat when it is slow.
    const bool calm = m == kPrelude || m == kResolution || m == kFalling;
    const size_t every = (beat < 340 ? 2u : 1u) * (calm ? 2u : 1u);
    const size_t stop = std::min(BeatAt(s.end), song.beats.size());
    for (size_t b = BeatAt(from), k = 0; b < stop; ++b, ++k) {
      if (k % every) continue;
      const double t = song.beats[b];
      note(t, kPicture, calm ? beat * 0.9 : beat * 0.12);
      if (!calm && beat > 800) note(t + beat / 2, kPicture, beat * 0.12);
    }
    if (s.part == Part::kSolo) {
      note(start, kGuitarSpotOn);
      note(s.end - 20, kGuitarSpotOff);
    }
    // The pyro: the front's as a chorus begins, the sides' and the back's halfway; everything in the last one.
    if (s.part == Part::kChorus) {
      ++chorus;
      if (chorus == choruses && choruses > 1) {
        for (uint32_t p : {37u, 35u, 34u, 22u}) note(from, p);
      } else {
        note(from, random.Of<uint32_t>({{35u, 3}, {34u, 1}, {22u, 1}}));
      }
      const double half = start + std::floor((s.end - start) / beat / 2) * beat;
      if (half > start + 6 * beat) note(half, random.Of<uint32_t>({{27u, 3}, {23u, 3}, {31u, 1}}));
    } else if (s.part == Part::kBreakdown || (s.part == Part::kSolo && random.Chance(60))) {
      note(from, random.Of<uint32_t>({{23u, 2}, {27u, 2}, {31u, 1}}));
    }
  }
  if (!voice.empty()) note(std::max(2.0, voice.front().first - 300), kSingerSpotOn);
  WriteLights(std::move(all), out.lights);
}

// --- the cameras ------------------------------------------------------------------------------------------------------

// The song's own cuts, none of an instant; where it holds a shot for over eight seconds, others inside.
std::vector<double> Show::DirectedCuts() {
  if (song.direction.cuts.size() < 10) return {};
  std::vector<double> at{0.0};
  bool directed = false;
  // Others from the last cut to near `t`, while it is far.
  auto fill = [&](double t) {
    while (t - at.back() > 8000) {
      const size_t from = BeatAt(at.back());
      size_t b = from + random.Of<size_t>({{4u, 5}, {6u, 2}, {8u, 3}});
      while (b > from + 1 && (b >= song.beats.size() || song.beats[b] - at.back() > 6000)) --b;
      while (b < song.beats.size() && song.beats[b] - at.back() < 2000) ++b;
      if (b >= song.beats.size() || t - song.beats[b] < 1000) break;
      at.push_back(song.beats[b]);
    }
  };
  for (const Direction::Cut& c : song.direction.cuts) {
    const double t = double(std::llround(c.t));
    if (t < 1200 || t > end - 1000) continue;
    if (t - at.back() < 450) {
      // Of two together the one made for the moment.
      if (c.directed && !directed && at.size() > 1) at.back() = t, directed = true;
      continue;
    }
    fill(t);
    at.push_back(t);
    directed = c.directed;
  }
  fill(end);
  return at;
}

// The times the cameras cut at. The band changes what it does on a cut, as in every one of the game's songs (a loop starts
// over without a blend): the cuts where the singer puts the microphone down and takes it up again, and where the guitar
// and the bass begin, are made sure of.
std::vector<double> Show::CutTimes() {
  std::vector<double> at = DirectedCuts();
  const bool own = !at.empty();
  std::vector<size_t> beats;
  // Every part starts with a cut; inside, every two to eight beats, from 1.2 to 6 seconds.
  for (size_t i = 0; i < spans.size() && !own; ++i) {
    size_t b = i ? BeatAt(spans[i].start) : 0;
    const size_t stop = std::min(i + 1 < spans.size() ? BeatAt(spans[i].end) : song.beats.size(), song.beats.size() - 1);
    const Part part = spans[i].part;
    const bool lively = part == Part::kChorus || part == Part::kSolo || part == Part::kBreakdown;
    while (b < stop) {
      beats.push_back(b);
      size_t n = lively ? random.Of<size_t>({{2u, 4}, {3u, 1}, {4u, 9}, {6u, 2}, {8u, 2}})
                        : random.Of<size_t>({{2u, 2}, {4u, 9}, {6u, 2}, {8u, 5}});
      while (b + n < stop && song.beats[b + n] - song.beats[b] < 1200) n *= 2;
      while (n > 1 && song.beats[std::min(b + n, stop)] - song.beats[b] > 6000) n /= 2;
      if (b + n >= stop || song.beats[stop] - song.beats[b + n] < 1000) break;
      b += n;
    }
  }
  std::sort(beats.begin(), beats.end());
  beats.erase(std::unique(beats.begin(), beats.end()), beats.end());
  for (size_t b : beats) at.push_back(b == beats.front() ? 0.0 : double(song.beats[b]));
  if (at.empty()) return at;

  std::vector<double> kept;
  // The cut in a window, its first or its last one; without one, a beat of it.
  const auto cut_in = [&](double low, double high, bool first, double& cut) {
    bool found = false;
    for (double b : at) {
      if (b < low || b > high) continue;
      if (!found || !first) cut = b;
      found = true;
    }
    for (size_t b = 0; !found && b + 1 < song.beats.size(); ++b) {
      const size_t beat = first ? b : song.beats.size() - 2 - b;
      if (!beat || song.beats[beat] < low || song.beats[beat] > high) continue;
      cut = song.beats[beat];
      found = true;
    }
    if (!found) return false;
    kept.push_back(cut);
    const auto place = std::lower_bound(at.begin(), at.end(), cut);
    if (place == at.end() || *place != cut) at.insert(place, cut);
    return true;
  };
  std::vector<std::pair<double, double>> pauses;
  constexpr double kNone = 1e18;
  for (size_t i = 0; i <= voice.size() && !voice.empty(); ++i) {
    const double a = i ? voice[i - 1].second : 0.0, b = i < voice.size() ? voice[i].first : end;
    if (b - a < kPause) continue;
    double from = 0, to = kNone;
    if (i && !cut_in(a + 100, a + 1800, true, from)) continue;
    if (i < voice.size() && !cut_in(std::max(b - 2500, from + 2000), b + 150, false, to)) continue;
    pauses.emplace_back(from, to);
  }
  if (voice.empty()) pauses.emplace_back(0.0, kNone);
  double begins[2] = {0, 0};
  const auto* gems = &song.guitar;
  for (size_t who = 0; who < 2; ++who) {
    gems = who && !song.bass.empty() ? &song.bass : &song.guitar;
    if (gems->empty() || gems->front().t < 1500) continue;
    const double t = gems->front().t;
    if (!cut_in(std::max(t - 2500, 1000.0), t + 150, false, begins[who])) begins[who] = 0;
  }
  // No shot of an instant beside those.
  std::sort(kept.begin(), kept.end());
  std::erase_if(at, [&](double b) {
    return b != 0 && !std::binary_search(kept.begin(), kept.end(), b) &&
           std::any_of(kept.begin(), kept.end(), [&](double k) { return std::fabs(k - b) < 700; });
  });
  for (const auto& [from, to] : pauses) {
    silent.emplace_back(uint32_t(from), to == kNone ? ~0u : uint32_t(to));
  }
  for (size_t who = 0; who < 2; ++who) playing[who] = uint32_t(begins[who]);
  return at;
}

// The shot of a cut of the song's own. `sings`: the singer does for most of it; `sung`: in some of it. The singer is not
// shown silent.
uint32_t Show::DirectedShot(const Direction::Cut& cut, bool sings, bool sung) {
  using Cut = Direction::Cut;
  if (cut.crowd) return 43;
  constexpr uint8_t kGuitarist = 1, kBassist = 2, kDrummer = 4, kSinger = 8;
  const uint8_t who = sung ? cut.who : uint8_t(cut.who & ~kSinger);
  const bool afar = cut.size == Cut::kFar, close = cut.size == Cut::kClose;
  const uint32_t may = cut.size == Cut::kNotClose ? 0 : 1;  // a close shot
  switch (who) {
    case kGuitarist:
      if (afar) return 9;
      return close ? random.Of<uint32_t>({{8u, 3}, {69u, 1}, {10u, 1}})
                   : random.Of<uint32_t>({{10u, 36}, {8u, 23 * may}, {11u, 10}, {69u, 7 * may}, {9u, 4}});
    case kBassist:
      if (afar) return 19;
      return close ? random.Of<uint32_t>({{18u, 3}, {20u, 1}})
                   : random.Of<uint32_t>({{20u, 50}, {18u, 25 * may}, {21u, 12}, {19u, 5}});
    case kDrummer:
      if (afar) return 24;
      return close ? random.Of<uint32_t>({{23u, 3}, {25u, 1}})
                   : random.Of<uint32_t>({{25u, 45}, {23u, 30 * may}, {26u, 24}, {24u, 6}});
    case kSinger:
      if (afar) return 14;
      return close ? random.Of<uint32_t>({{13u, 3}, {15u, 1}})
                   : random.Of<uint32_t>({{15u, 41}, {13u, 30 * may}, {16u, 8}, {14u, 4}});
    case kGuitarist | kBassist: return random.Of<uint32_t>({{60u, 3}, {29u, 2}});
    case kGuitarist | kSinger: return random.Of<uint32_t>({{60u, 3}, {29u, 2}, {61u, sings ? 2u : 0u}});
    case kBassist | kSinger: return random.Of<uint32_t>({{61u, sings ? 3u : 0u}, {29u, 2}, {31u, 1}});
    default:
      if (afar) return random.Of<uint32_t>({{28u, 3}, {30u, 2}, {48u, 1}});
      return random.Of<uint32_t>({{43u, who ? 0u : 20u}, {28u, 16}, {29u, 16}, {30u, 15}, {61u, sings ? 14u : 0u},
                                  {60u, 12}, {31u, 11}, {48u, 7}});
  }
}

// The shots (CameraCuts_NoteMapping), each about as often as the game's songs take it (11,348 cuts); the singer's only
// while there is singing.
void Show::Cameras() {
  enum Who { kGuitarist, kSinger, kBassist, kDrummer, kStage };
  const bool drummer = !song.drums.empty();
  const std::vector<double> at = CutTimes();
  const std::vector<Direction::Cut>& own = song.direction.cuts;
  Who before = kStage;
  uint32_t last = 0;
  for (size_t i = 0; i < at.size(); ++i) {
    const uint32_t t = uint32_t(at[i]);
    const uint32_t stop = i + 1 < at.size() ? uint32_t(at[i + 1]) : song.beats.back();
    if (stop <= t) continue;
    const Span* span = &spans.front();
    for (const Span& s : spans) {
      if (s.start <= double(t) + 100) span = &s;
    }
    const bool sings = Sung(t, stop);
    Who who = kStage;
    uint32_t shot = 28;
    const Direction::Cut* told = nullptr;
    for (const Direction::Cut& c : own) {
      if (std::llround(c.t) == int64_t(t) && (!told || c.directed)) told = &c;
    }
    if (i && told) {
      const bool sung = std::any_of(voice.begin(), voice.end(), [&](const auto& v) {
        return std::min(v.second, double(stop)) - std::max(v.first, double(t)) > 250;
      });
      for (int tries = 0; tries < 5; ++tries) {
        Direction::Cut cut = *told;
        if (tries > 1) cut.size = Direction::Cut::kAny;  // the same shot again is no cut
        shot = DirectedShot(cut, sings, sung);
        if (shot != last) break;
      }
    }
    for (int tries = 0; i && !told && tries < 12; ++tries) {
      if (span->part == Part::kSolo && !sings) {
        who = random.Of<Who>({{kGuitarist, 42}, {kStage, 30}, {kDrummer, drummer ? 17u : 6u}, {kBassist, 11}});
      } else if (sings) {
        who = random.Of<Who>({{kSinger, 34}, {kStage, 26}, {kGuitarist, 16}, {kDrummer, drummer ? 13u : 5u}, {kBassist, 11}});
      } else {
        who = random.Of<Who>({{kStage, 34}, {kGuitarist, 29}, {kDrummer, drummer ? 20u : 7u}, {kBassist, 17}});
      }
      switch (who) {
        case kGuitarist: shot = random.Of<uint32_t>({{10u, 36}, {8u, 23}, {11u, 10}, {69u, 7}, {9u, 4}}); break;
        case kSinger: shot = random.Of<uint32_t>({{15u, 41}, {13u, 30}, {16u, 8}, {14u, 4}}); break;
        case kBassist: shot = random.Of<uint32_t>({{20u, 50}, {18u, 25}, {21u, 12}, {19u, 5}}); break;
        case kDrummer: shot = random.Of<uint32_t>({{25u, 45}, {23u, 30}, {26u, 24}, {24u, 6}}); break;
        case kStage:
          // 61 is across the stage from the singer.
          shot = random.Of<uint32_t>({{43u, 20}, {28u, 16}, {29u, 16}, {30u, 15}, {61u, sings ? 14u : 0u}, {60u, 12},
                                      {31u, 11}, {48u, 7}});
          break;
      }
      if (shot != last && (who != before || random.Chance(25))) break;
    }
    out.cuts.push_back({t, std::min<uint32_t>(stop - t, 0xFFFF), shot});
    // A zoom in some of them: a quick one after the cut, or a slow one through a long shot.
    auto zoom = [&](const char* type, float frames, uint32_t after) {
      ShowEvent e;
      e.t = t + after;
      e.script = "CameraCutsEffect_FOVPulse";
      e.params = {{"type", type, 0}, {"time", "", frames}};
      out.events.push_back(std::move(e));
    };
    const bool starts = std::fabs(double(t) - span->start) < 300 &&
                        (span->part == Part::kChorus || span->part == Part::kSolo || span->part == Part::kBreakdown);
    if (starts || random.Chance(9)) {
      zoom(random.Chance(85) ? "zoom_in_quick_small" : "zoom_out_quick_small", 10, 200);
    } else if (stop - t > 3500 && random.Chance(22)) {
      zoom(random.Chance(70) ? "zoom_in_slow_large" : "zoom_out_slow_large", 50, 133);
    }
    before = who;
    last = shot;
  }
}

// --- the hands --------------------------------------------------------------------------------------------------------

// A hand's place on the neck at a change of frets: the green near the nut (the highest note), the orange up the neck,
// and the whole hand further up in a solo.
void Show::Hands() {
  struct Place {
    uint32_t t, note;
  };
  std::vector<Place> all;
  auto hand = [&](const std::vector<ShowSong::Gem>& gems, int low, int high, const std::array<double, 5>& lanes) {
    double last_t = -1e9;
    int last = 0, shift = 0;
    uint32_t frets = ~0u;
    size_t span = 0, shifted = ~size_t(0);
    for (const ShowSong::Gem& g : gems) {
      if (g.t < 0 || g.frets == frets || g.t < last_t + 140) continue;
      while (span + 1 < spans.size() && spans[span + 1].start <= g.t + 100) ++span;
      if (span != shifted) {
        shifted = span;
        shift = spans[span].part == Part::kSolo ? -3 - int(random.Below(3)) : 1 - int(random.Below(4));
      }
      double sum = 0;
      int n = 0;
      for (int f = 0; f < 5; ++f) {
        if (g.frets >> f & 1) sum += lanes[size_t(f)], ++n;
      }
      const int place = n ? std::clamp(int(std::lround(sum / n + (n > 1 ? 1 : 0))) + shift, low, high) : high;
      frets = g.frets;
      if (place == last) continue;
      all.push_back({uint32_t(std::llround(g.t)), uint32_t(place)});
      last = place;
      last_t = g.t;
    }
  };
  // The song's own, when it goes on for most of what is played: the first fret is the highest note.
  auto own = [&](size_t who, const std::vector<ShowSong::Gem>& gems, int first, int low) {
    const auto& places = song.direction.hands[who];
    if (gems.empty() || places.size() < 12 ||
        places.back().first - places.front().first < 0.6 * (gems.back().t - gems.front().t)) {
      return false;
    }
    int last = 0;
    for (const auto& [t, fret] : places) {
      const int place = std::max(first + 1 - fret, low);
      if (t < 0 || place == last) continue;
      all.push_back({uint32_t(std::llround(t)), uint32_t(last = place)});
    }
    return true;
  };
  const auto& guitar = song.guitar.empty() ? song.bass : song.guitar;
  const auto& bass = song.bass.empty() ? song.guitar : song.bass;
  if (!own(0, guitar, 126, 110)) hand(guitar, 110, 126, {124.5, 121.5, 119.5, 117.5, 115.5});
  if (!own(1, bass, 102, 88)) hand(bass, 88, 102, {101, 99, 98, 96, 94});
  std::stable_sort(all.begin(), all.end(), [](const Place& a, const Place& b) { return a.t < b.t; });
  for (const Place& p : all) {
    out.hands.push_back(p.t);
    out.hands.push_back(Word(p.note, 60));
  }
}

// --- the drummer ------------------------------------------------------------------------------------------------------

// The kit's notes: a left hand's or foot's, its right 30 above; each with the drummer's own 56 above it.
void Show::Drummer() {
  struct Hit {
    uint32_t t, note;
  };
  std::vector<Hit> all;
  auto add = [&](double t, uint32_t note) {
    if (t < 0) return;
    const uint32_t ms = uint32_t(std::llround(t));
    all.push_back({ms, note});
    all.push_back({ms, note + 56});
  };
  constexpr uint32_t kRight = 30;
  auto left = [](DrumPiece p, size_t n) -> uint32_t {
    switch (p) {
      case DrumPiece::kSnare: return 5;
      case DrumPiece::kHat: return 9;
      case DrumPiece::kRide: return 12;
      case DrumPiece::kCrash: return n % 3 == 2 ? 14 : 15;
      case DrumPiece::kTom1: return 4;
      case DrumPiece::kTom2: return 3;
      default: return 2;
    }
  };
  // Which of two pieces the left hand takes.
  auto rank = [](DrumPiece p) {
    switch (p) {
      case DrumPiece::kSnare: return 0;
      case DrumPiece::kTom1: return 1;
      case DrumPiece::kTom2: return 2;
      case DrumPiece::kFloorTom: return 3;
      default: return 4;
    }
  };
  double kick = -1e9, hand_t = -1e9;
  bool left_foot = false, left_hand = false;
  size_t crashes = 0;
  // The song's own strokes, when they are most of the chart's.
  const auto& strokes = song.direction.strokes;
  const bool own = !song.drums.empty() && strokes.size() * 2 >= song.drums.size();
  for (size_t i = 0; i < strokes.size() && own; ++i) add(strokes[i].first, strokes[i].second);
  for (size_t i = 0; i < song.drums.size() && !own;) {
    size_t stop = i + 1;
    while (stop < song.drums.size() && song.drums[stop].first - song.drums[i].first < 12) ++stop;
    const double t = song.drums[i].first;
    std::vector<DrumPiece> hands;
    bool right_kick = false, left_kick = false;
    for (size_t k = i; k < stop; ++k) {
      const DrumPiece p = song.drums[k].second;
      if (p == DrumPiece::kKick) {
        right_kick = true;
      } else if (p == DrumPiece::kKickLeft) {
        left_kick = true;
      } else if (std::find(hands.begin(), hands.end(), p) == hands.end()) {
        hands.push_back(p);
      }
    }
    if (right_kick || left_kick) {  // two feet when it is fast
      left_foot = left_kick || (t - kick < 170 && !left_foot);
      add(t, left_foot ? 0 : kRight);
      kick = t;
    }
    std::sort(hands.begin(), hands.end(), [&](DrumPiece a, DrumPiece b) { return rank(a) < rank(b); });
    if (hands.size() > 2) hands.erase(hands.begin() + 1, hands.end() - 1);
    for (DrumPiece p : hands) crashes += p == DrumPiece::kCrash;
    if (hands.size() == 2) {
      add(t, left(hands[0], crashes));
      add(t, left(hands[1], crashes) + kRight);
      left_hand = false;
      hand_t = t;
    } else if (hands.size() == 1) {
      left_hand = t - hand_t < 150 ? !left_hand : hands[0] == DrumPiece::kSnare;
      add(t, left(hands[0], crashes) + (left_hand ? 0 : kRight));
      hand_t = t;
    }
    i = stop;
  }
  std::stable_sort(all.begin(), all.end(),
                   [](const Hit& a, const Hit& b) { return a.t != b.t ? a.t < b.t : a.note < b.note; });
  for (size_t i = 0; i < all.size(); ++i) {
    if (i && all[i].t == all[i - 1].t && all[i].note == all[i - 1].note) continue;
    out.drums.push_back(all[i].t);
    out.drums.push_back(Word(all[i].note, 48));
  }
}

// --- the crowd --------------------------------------------------------------------------------------------------------

void Show::Crowd() {
  constexpr uint32_t kCheer = 82, kEnd = 84, kWhistle = 85, kSurge = 87, kSwell = 88, kLong = 89;
  std::vector<std::pair<uint32_t, uint32_t>> all;
  auto add = [&](double t, uint32_t n) { all.emplace_back(uint32_t(std::max<int64_t>(0, std::llround(t))), n); };
  add(song.guitar.empty() ? 0 : song.guitar.front().t, kCheer);
  for (size_t i = 1; i < spans.size(); ++i) {
    const Span& s = spans[i];
    if (s.part == Part::kChorus) add(s.start, random.Of<uint32_t>({{kSurge, 3}, {kSwell, 2}}));
    if (s.part == Part::kSolo) add(s.start, kSwell);
    if (s.end - s.start > 15000 && random.Chance(45)) {
      add((s.start + s.end) / 2, random.Of<uint32_t>({{kWhistle, 3}, {kLong, 2}}));
    }
  }
  add(song.guitar.empty() ? end : song.guitar.back().t, kEnd);
  std::stable_sort(all.begin(), all.end());
  for (const auto& [t, n] : all) {
    out.crowd.push_back(t);
    out.crowd.push_back(Word(n, 100));
  }
}

// --- the band ---------------------------------------------------------------------------------------------------------

enum class Style { kMetal, kPunk, kRock, kPop };

// A loop the band moves by: a man's, a woman's, the style and the tempo it was captured to.
struct BandLoop {
  const char *male, *female;
  Style style;
  int tempo;
};

#include "band_loops.inc"

// Standing with the instrument, before it plays.
constexpr BandLoop kGuitarWaits = {"guit_greg_notempo_02", "guit_greg_notempo_02_f", Style::kRock, 0};
constexpr BandLoop kBassWaits = {"guit_greg_notempo_01", "guit_greg_notempo_01_f", Style::kRock, 0};

// The tempo of the loops for a song's, in its lively parts and in its calm ones: the game's songs' commonest (a fast
// song's calm loops go at half of it).
int LoopTempo(double bpm, bool lively) {
  if (bpm < 88) return 75;
  if (bpm < 112) return 100;
  if (bpm < 130) return lively ? 120 : 100;
  if (bpm < 178) return lively ? 120 : 75;
  if (bpm < 206) return lively ? 120 : 100;
  return 120;
}

Style StyleOf(const std::string& genre) {
  const std::string g = Lower(genre);
  if (Has(g, {"metal", "djent", "djazz", "core", "thall", "grind", "doom", "sludge"})) return Style::kMetal;
  if (Has(g, {"punk", "ska", "emo"})) return Style::kPunk;
  if (Has(g, {"pop", "cumbia", "regional", "bachata", "country", "folk", "acoustic", "reggae", "hip", "rap", "trap",
              "latin", "salsa", "infantil", "soul", "r&b", "jazz", "blues", "ballad", "electr", "dance", "disco",
              "mariachi", "norte", "banda", "ranchera", "new wave", "indie", "medley"})) {
    return Style::kPop;
  }
  return Style::kRock;
}

// What each of the band does, changed on the cameras' cuts as the game's songs do it: a loop for the verses, one for the
// choruses, one for the calm parts and one for solos and breakdowns, each member's own; the singer's with the microphone
// down where nothing is sung for a while.
void Show::Band() {
  const Style style = StyleOf(song.genre);
  const double bpm = song.beats.size() > 1
                         ? 60000.0 * double(song.beats.size() - 1) / std::max(1.0, double(song.beats.back()) - song.beats.front())
                         : 120.0;
  enum Group { kVerses, kChoruses, kCalm, kSolos, kGroups };
  const auto group = [](Part part) {
    switch (part) {
      case Part::kChorus: return kChoruses;
      case Part::kQuiet: case Part::kPre: case Part::kBridge: return kCalm;
      case Part::kSolo: case Part::kBreakdown: return kSolos;
      default: return kVerses;
    }
  };
  // One of a table's loops: the style's, the nearest tempo's, none of `taken` while there is another.
  const auto choose = [&](const auto& table, int tempo, const std::vector<const BandLoop*>& taken) {
    std::vector<const BandLoop*> best;
    int least = 1 << 30;
    for (const BandLoop& l : table) {
      const int cost = (l.style == style ? 0 : 1000) + std::abs(l.tempo - tempo) +
                       (std::find(taken.begin(), taken.end(), &l) != taken.end() ? 100000 : 0);
      if (cost > least) continue;
      if (cost < least) best.clear();
      least = cost;
      best.push_back(&l);
    }
    return best[random.Below(uint32_t(best.size()))];
  };
  std::array<std::array<const BandLoop*, kGroups>, 3> plays{};
  std::array<const BandLoop*, kGroups> quiet{};
  std::vector<const BandLoop*> guitars, sung, down;
  for (int g = 0; g < kGroups; ++g) {
    const int tempo = LoopTempo(bpm, g == kChoruses || g == kSolos);
    for (size_t who = 0; who < 2; ++who) guitars.push_back(plays[who][size_t(g)] = choose(kGuitarLoops, tempo, guitars));
    // The singer needs fewer: a solo is not sung, or as a chorus is.
    if (g == kSolos) {
      plays[2][size_t(g)] = plays[2][kChoruses];
    } else {
      sung.push_back(plays[2][size_t(g)] = choose(kSingLoops, tempo, sung));
    }
    // The microphone down: one for the verses and the calm parts, one for the others.
    if (g < 2) down.push_back(quiet[size_t(g)] = choose(kNoSingLoops, tempo, down));
  }
  quiet[kCalm] = quiet[kVerses];
  quiet[kSolos] = quiet[kChoruses];

  static constexpr const char* kNames[] = {"guitarist", "bassist", "vocalist"};
  std::array<const BandLoop*, 3> now{};
  for (const StageShow::Cut& cut : out.cuts) {
    const Span* span = &spans.front();
    for (const Span& s : spans) {
      if (s.start <= double(cut.t) + 750) span = &s;
    }
    const double middle = cut.t + std::min(cut.length / 2.0, 1500.0);
    for (size_t who = 0; who < 3; ++who) {
      const size_t member = who == 2 ? 3 : who;
      const size_t g = size_t(group(PartFor(member, middle, span->part)));
      const BandLoop* loop = plays[who][g];
      // At rest for the whole shot.
      const bool rests = StateAt(member, middle) == Direction::State::kIdle &&
                         StateAt(member, double(cut.t) + cut.length) == Direction::State::kIdle;
      if (who < 2 && (cut.t < playing[who] || rests)) loop = who ? &kBassWaits : &kGuitarWaits;
      if (who == 2) {
        for (const auto& [from, to] : silent) {
          if (cut.t >= from && cut.t < to) loop = quiet[g];
        }
      }
      if (loop == now[who]) continue;
      now[who] = loop;
      ShowEvent e;
      e.t = cut.t;
      e.script = "band_playloop";
      e.params = {{"name", kNames[who], 0}, {"male", loop->male, 0}, {"female", loop->female, 0}};
      out.events.push_back(std::move(e));
      for (size_t sex = 0; sex < 2; ++sex) {
        std::vector<std::string>& list = out.loops[who][sex];
        const std::string name = sex ? loop->female : loop->male;
        if (std::find(list.begin(), list.end(), name) == list.end()) list.push_back(name);
      }
    }
  }
  // The hand that holds the camera moves a little.
  ShowEvent hand;
  hand.script = "SetSongHandCamParams";
  hand.params = {{"amplitudeposition", "", 0.3f}, {"amplituderotation", "", -0.3f}};
  out.events.insert(out.events.begin(), std::move(hand));
}

// --- the faces --------------------------------------------------------------------------------------------------------

// The game's sets of faces (facial_anims_<sex>_rocker<set>), what each is as its animations have it: "" at ease;
// _rocking the four hard ones in turn; _hrock2 a frown; _hrock4 a hard frown, the eyes shut most of the time; _hrock5
// the teeth clenched; _hrock6 a frown with the mouth open; _happy a smile; _eyesclosed the eyes shut.
enum Member { kGuitarist, kBassist, kDrummer, kSinger, kMembers };

std::string_view FaceOf(Style style, Part part, int who, Random& random) {
  using S = std::string_view;
  const bool hard = style == Style::kMetal || style == Style::kPunk;
  switch (part) {
    case Part::kSolo:
      if (who == kGuitarist) {
        if (hard) return random.Of<S>({{"_hrock5", 4}, {"_hrock4", 3}, {"_hrock2", 1}});
        if (style == Style::kRock) return random.Of<S>({{"_hrock5", 3}, {"_hrock4", 2}, {"_eyesclosed", 2}, {"_hrock2", 1}});
        return random.Of<S>({{"_eyesclosed", 3}, {"_hrock5", 1}, {"_happy", 2}});
      }
      if (who == kSinger) return style == Style::kPop ? "_happy" : random.Of<S>({{"_rocking", 2}, {"_hrock2", 1}});
      return style == Style::kPop ? random.Of<S>({{"_happy", 1}, {"", 1}}) : random.Of<S>({{"_rocking", 3}, {"_hrock2", 1}});
    case Part::kBreakdown:
      if (style == Style::kPop) return random.Of<S>({{"", 1}, {"_hrock2", 1}});
      return random.Of<S>({{"_hrock6", 2}, {"_hrock5", 2}, {"_rocking", 1}});
    case Part::kChorus:
      if (hard) return random.Of<S>({{"_rocking", 3}, {"_hrock6", 2}, {"_hrock2", who == kDrummer ? 0u : 1u}});
      if (style == Style::kRock) return random.Of<S>({{"_rocking", 3}, {"_hrock6", 1}, {"_happy", 2}});
      return random.Of<S>({{"_happy", 4}, {"", 1}});
    case Part::kQuiet: case Part::kBridge: case Part::kInterlude:
      if (hard) return random.Of<S>({{"_hrock2", 2}, {"", 2}, {"_eyesclosed", who == kDrummer ? 0u : 1u}});
      return random.Of<S>({{"", 4}, {"_eyesclosed", who == kDrummer ? 0u : 2u}});
    case Part::kPre:
      return hard ? random.Of<S>({{"_hrock2", 2}, {"_rocking", 2}}) : random.Of<S>({{"", 2}, {"_hrock2", style == Style::kRock ? 1u : 0u}});
    default:  // the verses and the song's ends
      if (hard) return "_rocking";
      if (style == Style::kRock) return random.Of<S>({{"_rocking", 4}, {"", 1}});
      return random.Of<S>({{"", 4}, {"_happy", 1}});
  }
}

// Each of the band's face, changed with the song's parts on the cameras' cuts, as the game's songs change it, and in a
// solo every few seconds the guitarist's. The eyes are not shut for long. Only while they do not sing: the change stops
// the animation that sings.
void Show::Faces() {
  const Style style = StyleOf(song.genre);
  static constexpr const char* kNames[] = {"guitarist", "bassist", "drummer", "vocalist"};
  auto change = [&](int who, double t, std::string_view face) {
    ShowEvent e;
    e.t = uint32_t(std::max(t, 0.0));
    e.script = "Band_ChangeFacialAnims";
    e.params = {{"name", kNames[who], 0}};
    if (!face.empty()) e.params.push_back({"fa_type", std::string(face), 0, true});
    out.events.push_back(std::move(e));
  };
  // The parts from the cuts they show on.
  std::vector<std::pair<double, Part>> parts{{0.0, spans.front().part}};
  size_t at = 0;
  for (const StageShow::Cut& cut : out.cuts) {
    size_t now = at;
    while (now + 1 < spans.size() && spans[now + 1].start <= double(cut.t) + 750) ++now;
    if (now == at) continue;
    at = now;
    if (cut.t < 1500) {
      parts.back().second = spans[now].part;
    } else {
      parts.emplace_back(cut.t, spans[now].part);
    }
  }
  for (int who = 0; who < kMembers; ++who) {
    std::vector<std::pair<double, std::string_view>> plan;
    const double waits = who == kGuitarist || who == kBassist ? double(playing[who]) : 0;
    for (size_t i = 0; i < parts.size(); ++i) {
      const double stop = i + 1 < parts.size() ? parts[i + 1].first : end;
      double t = parts[i].first;
      if (t + 1 < waits) {  // the instrument at rest
        plan.emplace_back(t, "");
        if (stop <= waits) continue;
        t = waits;
      }
      while (t < stop) {
        std::string_view face;
        if (StateAt(size_t(who), t + 750) != Direction::State::kIdle) {
          face = FaceOf(style, PartFor(size_t(who), t + 750, parts[i].second), who, random);
        }
        const bool shut = face == "_eyesclosed";
        if (shut && !plan.empty() && plan.back().second == face) {
          face = style == Style::kPop ? "" : "_hrock2";
        }
        plan.emplace_back(t, face);
        double held = 1e9;
        if (face == "_eyesclosed") held = 3500 + random.Below(3500);
        else if (parts[i].second == Part::kSolo && who == kGuitarist) held = 6000 + random.Below(6000);
        else if (face == "_hrock4") held = 8000 + random.Below(4000);
        else if (face != "_rocking") held = 14000 + random.Below(12000);
        if (t + held + 2500 > stop) break;
        const size_t beat = BeatAt(t + held);
        if (beat >= song.beats.size() || double(song.beats[beat]) <= t) break;
        t = double(song.beats[beat]);
      }
    }
    // What the plan has, where no animation of their own plays.
    const auto& faces = song.faces[size_t(who)];
    std::string_view now;
    double from = 0;
    for (size_t i = 0; i <= faces.size(); ++i) {
      const double to = i < faces.size() ? faces[i].first : end;
      if (to - from > 1500) {
        std::string_view face;
        for (const auto& [t, f] : plan) {
          if (t <= from + (from > 0 ? 1200 : 0)) face = f;
        }
        if (face != now) change(who, from, now = face);
        for (size_t k = 0; k < plan.size(); ++k) {
          const auto& [t, f] = plan[k];
          const bool brief = k + 1 < plan.size() && plan[k + 1].first - t < 1500;
          if (t > from + (from > 0 ? 1200 : 0) && t < to - 1000 && f != now && !brief) change(who, t, now = f);
        }
      }
      if (i < faces.size()) from = std::max(from, faces[i].second + 150);
    }
  }
}

}  // namespace

std::vector<std::pair<double, float>> SingingForce(const ShowSong& song) {
  const Style style = StyleOf(song.genre);
  const float base = style == Style::kMetal || style == Style::kPunk ? 0.85f : style == Style::kRock ? 0.7f : 0.4f;
  std::vector<std::pair<double, float>> out{{0, base}};
  for (const auto& [t, name] : song.sections) {
    Part part = Part::kVerse;
    PartOf(name, part);
    float f = base;
    if (part == Part::kChorus || part == Part::kBreakdown) f += 0.15f;
    if (part == Part::kPre || part == Part::kBridge || part == Part::kIntro) f -= 0.1f;
    if (part == Part::kInterlude || Has(Lower(name), {"quiet", "soft", "calm", "acoustic", "whisper"})) f -= 0.3f;
    out.emplace_back(t, std::clamp(f, 0.0f, 1.0f));
  }
  return out;
}

std::vector<std::pair<double, double>> SingAlongs(const ShowSong& song) {
  std::vector<std::pair<double, double>> out;
  if (StyleOf(song.genre) == Style::kMetal) return out;
  for (size_t i = 0; i < song.sections.size(); ++i) {
    Part part = Part::kVerse;
    if (!PartOf(song.sections[i].second, part) || part != Part::kChorus) continue;
    out.emplace_back(song.sections[i].first, i + 1 < song.sections.size() ? song.sections[i + 1].first : song.sections[i].first + 40000);
  }
  return out;
}

StageShow MakeStageShow(const ShowSong& song) {
  Show show(song);
  if (song.beats.size() >= 8) {
    show.Parts();
    show.Voice();
    show.Lights();
    show.Cameras();
    show.Hands();
    show.Drummer();
    show.Crowd();
    show.Band();
    show.Faces();
    std::stable_sort(show.out.events.begin(), show.out.events.end(),
                     [](const ShowEvent& a, const ShowEvent& b) { return a.t < b.t; });
  }
  return std::move(show.out);
}

}  // namespace launcher
