// stage_show.h.

#include "stage_show.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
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

struct Show {
  const ShowSong& song;
  Random random;
  StageShow out;
  std::vector<Span> spans;
  double end = 0;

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
  bool Sung(double from, double to) const {
    for (const auto& [a, b] : song.sung) {
      if (a >= to) break;
      if (b + 400 > from) return true;
    }
    return false;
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
  void Lights();
  void Cameras();
  void Hands();
  void Drummer();
  void Crowd();
  void Band();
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

// --- the lights -------------------------------------------------------------------------------------------------------

// The light show's notes (LightShow_NoteMapping): the moods, the next of the mood's pictures, the spots.
constexpr uint32_t kResolution = 73, kFalling = 74, kClimax = 75, kTension = 76, kRising = 77, kExposition = 78,
                   kPrelude = 79, kStrobe = 81, kFlare = 82, kBlackout = 83, kIntroMood = 84, kPicture = 58,
                   kByLength = 107, kGuitarSpotOn = 95, kGuitarSpotOff = 94, kSingerSpotOn = 97;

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

void Show::Lights() {
  struct Light {
    double t;
    int order;
    uint32_t note;
    double length;
  };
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
  if (!song.sung.empty()) note(std::max(2.0, song.sung.front().first - 300), kSingerSpotOn);
  std::stable_sort(all.begin(), all.end(), [](const Light& a, const Light& b) {
    const int64_t x = std::llround(a.t), y = std::llround(b.t);
    return x != y ? x < y : a.order < b.order;
  });
  for (const Light& l : all) {
    out.lights.push_back(uint32_t(std::max<int64_t>(0, std::llround(l.t))));
    out.lights.push_back(Word(l.note, l.length));
  }
}

// --- the cameras ------------------------------------------------------------------------------------------------------

// The shots (CameraCuts_NoteMapping), each about as often as the game's songs take it (11,348 cuts).
void Show::Cameras() {
  enum Who { kGuitarist, kSinger, kBassist, kDrummer, kStage };
  const bool drummer = !song.drums.empty(), singer = !song.sung.empty();
  std::vector<size_t> at;  // the beats cut at
  // Every part starts with a cut; inside, every two to eight beats, from 1.2 to 6 seconds.
  for (size_t i = 0; i < spans.size(); ++i) {
    size_t b = i ? BeatAt(spans[i].start) : 0;
    const size_t stop = std::min(i + 1 < spans.size() ? BeatAt(spans[i].end) : song.beats.size(), song.beats.size() - 1);
    const Part part = spans[i].part;
    const bool lively = part == Part::kChorus || part == Part::kSolo || part == Part::kBreakdown;
    while (b < stop) {
      at.push_back(b);
      size_t n = lively ? random.Of<size_t>({{2u, 4}, {3u, 1}, {4u, 9}, {6u, 2}, {8u, 2}})
                        : random.Of<size_t>({{2u, 2}, {4u, 9}, {6u, 2}, {8u, 5}});
      while (b + n < stop && song.beats[b + n] - song.beats[b] < 1200) n *= 2;
      while (n > 1 && song.beats[std::min(b + n, stop)] - song.beats[b] > 6000) n /= 2;
      if (b + n >= stop || song.beats[stop] - song.beats[b + n] < 1000) break;
      b += n;
    }
  }
  std::sort(at.begin(), at.end());
  at.erase(std::unique(at.begin(), at.end()), at.end());
  Who before = kStage;
  uint32_t last = 0;
  for (size_t i = 0; i < at.size(); ++i) {
    const uint32_t t = i ? song.beats[at[i]] : 0;
    const uint32_t stop = i + 1 < at.size() ? song.beats[at[i + 1]] : song.beats.back();
    if (stop <= t) continue;
    const Span* span = &spans.front();
    for (const Span& s : spans) {
      if (s.start <= double(t) + 100) span = &s;
    }
    const bool sings = Sung(t, stop);
    Who who = kStage;
    uint32_t shot = 28;
    for (int tries = 0; i && tries < 12; ++tries) {
      if (span->part == Part::kSolo && !sings) {
        who = random.Of<Who>({{kGuitarist, 40}, {kStage, 28}, {kDrummer, drummer ? 17u : 6u}, {kBassist, 10}, {kSinger, 4}});
      } else if (sings) {
        who = random.Of<Who>({{kSinger, 29}, {kStage, 27}, {kGuitarist, 18}, {kDrummer, drummer ? 15u : 5u}, {kBassist, 12}});
      } else {
        who = random.Of<Who>(
            {{kStage, 30}, {kGuitarist, 26}, {kDrummer, drummer ? 20u : 7u}, {kBassist, 15}, {kSinger, singer ? 9u : 4u}});
      }
      switch (who) {
        case kGuitarist: shot = random.Of<uint32_t>({{10u, 36}, {8u, 23}, {11u, 10}, {69u, 7}, {9u, 4}}); break;
        case kSinger: shot = random.Of<uint32_t>({{15u, 41}, {13u, 30}, {16u, 8}, {14u, 4}}); break;
        case kBassist: shot = random.Of<uint32_t>({{20u, 50}, {18u, 25}, {21u, 12}, {19u, 5}}); break;
        case kDrummer: shot = random.Of<uint32_t>({{25u, 45}, {23u, 30}, {26u, 24}, {24u, 6}}); break;
        case kStage:
          shot = random.Of<uint32_t>(
              {{43u, 20}, {28u, 16}, {29u, 16}, {30u, 15}, {61u, 14}, {60u, 12}, {31u, 11}, {48u, 7}});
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
  hand(song.guitar.empty() ? song.bass : song.guitar, 110, 126, {124.5, 121.5, 119.5, 117.5, 115.5});
  hand(song.bass.empty() ? song.guitar : song.bass, 88, 102, {101, 99, 98, 96, 94});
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
  for (size_t i = 0; i < song.drums.size();) {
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

// The band's loops, by the genre: families of the game's own captures, each with slow, middle and fast ones that the
// game chooses among by the song's tempo. A man's and a woman's.
using Loop = std::array<const char*, 2>;
constexpr Loop kMetal[] = {{"l_guit_matt_stillborn", "l_guit_matt_stillborn_f"},
                           {"l_guit_sonny_stillborn", "l_guit_sonny_stillborn_f"},
                           {"l_guit_tara_4horsemen", "l_guit_tara_4horsemen_f"},
                           {"l_guit_ivy_bleedme", "l_guit_ivy_bleedme_f"},
                           {"l_guit_scott_stillborn", "l_guit_scott_stillborn_f"},
                           {"l_guit_chris_stillborn", "l_guit_chris_stillborn_f"},
                           {"l_guit_ivy_4horsemen", "l_guit_ivy_4horsemen_f"}};
constexpr Loop kPunk[] = {{"l_guit_dan_damnit", "l_guit_dan_damnit_f"},
                          {"l_guit_sam_dammit", "l_guit_sam_dammit_f"},
                          {"l_guit_davidicus_damnit", "l_guit_davdics_damnit_f"},
                          {"l_guit_chrisvance_damnit", "l_guit_chrisv_damnit_f"}};
constexpr Loop kRock[] = {{"l_guit_matt_bulls", "l_guit_matt_bulls_f"},
                          {"l_guit_sonny_bulls", "l_guit_sonny_bulls_f"},
                          {"l_guit_joer_areyou", "l_guit_joer_areyou_f"},
                          {"l_guit_joes_areyou", "l_guit_joes_areyou_f"},
                          {"l_guit_scott_strnglhld", "l_guit_scott_strnglhld_f"},
                          {"l_guit_joer_hot", "l_guit_joer_hot_f"}};
constexpr Loop kPop[] = {{"l_guit_dan_joker", "l_guit_dan_joker_f"},
                         {"l_guit_sam_joker", "l_guit_sam_joker_f"},
                         {"l_guit_davidicus_joker", "l_guit_davdics_joker_f"},
                         {"l_guit_chrisvance_joker", "l_guit_chrisv_joker_f"},
                         {"l_guit_jeffs_lowkey", "l_guit_jeffs_lowkey_f"},
                         {"l_guit_adam_lowkey", "l_guit_adam_lowkey_f"}};
constexpr Loop kSingMetal[] = {{"l_sing_rob_stillborn", "l_sing_rob_stillborn_f"},
                               {"l_sing_randy_stillborn", "l_sing_randy_stillborn_f"},
                               {"l_sing_patrick_walk", "l_sing_patrick_walk_f"},
                               {"l_sing_rob_bulls", "l_sing_rob_bulls_f"}};
constexpr Loop kSingPunk[] = {{"l_sing_josh_dammit", "l_sing_josh_dammit_f"},
                              {"l_sing_adam_dammit", "l_sing_adam_dammit_f"},
                              {"l_sing_rockg_damnit", "l_sing_rockg_damnit_f"}};
constexpr Loop kSingRock[] = {{"l_sing_joeh_areyou", "l_sing_joeh_areyou_f"},
                              {"l_sing_rockg_bulls", "l_sing_rockg_bulls_f"},
                              {"l_sing_patrick_bulls", "l_sing_patrick_bulls_f"},
                              {"l_sing_joeh_hot", "l_sing_joeh_hot_f"},
                              {"l_sing_jason_walk", "l_sing_jason_walk_f"}};
constexpr Loop kSingPop[] = {{"l_sing_josh_joker", "l_sing_josh_joker_f"},
                             {"l_sing_jason_joker", "l_sing_jason_joker_f"},
                             {"l_sing_patrick_joker", "l_sing_patrick_joker_f"},
                             {"l_sing_adam_joker", "l_sing_adam_joker_f"},
                             {"l_sing_jeffs_lowkey", "l_sing_jeffs_lowkey_f"},
                             {"l_sing_amanda_today_m", "l_sing_amanda_today"}};
constexpr Loop kSilent[] = {{"l_sing_adam_nsjoker", "l_sing_adam_nsjoker_f"},
                            {"l_sing_amanda_nonsing_m", "l_sing_amanda_nonsing"},
                            {"l_sing_amanda_nonsing2_m", "l_sing_amanda_nonsing2"}};

enum class Style { kMetal, kPunk, kRock, kPop };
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

void Show::Band() {
  const Style style = StyleOf(song.genre);
  constexpr size_t kAny = ~size_t(0);
  auto set = [&](size_t who, const auto& loops, size_t but) {
    size_t n = random.Below(uint32_t(std::size(loops)));
    if (n == but) n = (n + 1) % std::size(loops);
    for (size_t sex = 0; sex < 2; ++sex) out.loops[who][sex] = std::string(loops[n][sex]) + "_anims";
    return n;
  };
  auto guitars = [&](const auto& loops) { set(1, loops, set(0, loops, kAny)); };
  const bool sings = !song.sung.empty();
  if (!sings) set(2, kSilent, kAny);
  switch (style) {
    case Style::kMetal:
      guitars(kMetal);
      if (sings) set(2, kSingMetal, kAny);
      break;
    case Style::kPunk:
      guitars(kPunk);
      if (sings) set(2, kSingPunk, kAny);
      break;
    case Style::kRock:
      guitars(kRock);
      if (sings) set(2, kSingRock, kAny);
      break;
    case Style::kPop:
      guitars(kPop);
      if (sings) set(2, kSingPop, kAny);
      break;
  }
  // Hard faces for the hard songs, and the hand that holds the camera moves a little.
  std::vector<ShowEvent> begin;
  if (style != Style::kPop) {
    for (const char* who : {"drummer", "bassist", "vocalist", "guitarist"}) {
      ShowEvent e;
      e.script = "Band_ChangeFacialAnims";
      e.params = {{"name", who, 0}, {"fa_type", "_rocking", 0}};
      begin.push_back(std::move(e));
    }
  }
  ShowEvent hand;
  hand.script = "SetSongHandCamParams";
  hand.params = {{"amplitudeposition", "", 0.3f}, {"amplituderotation", "", -0.3f}};
  begin.push_back(std::move(hand));
  out.events.insert(out.events.begin(), begin.begin(), begin.end());
}

}  // namespace

StageShow MakeStageShow(const ShowSong& song) {
  Show show(song);
  if (song.beats.size() >= 8) {
    show.Parts();
    show.Lights();
    show.Cameras();
    show.Hands();
    show.Drummer();
    show.Crowd();
    show.Band();
  }
  return std::move(show.out);
}

}  // namespace launcher
