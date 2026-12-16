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
  void Lights();
  std::vector<size_t> CutBeats();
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
  if (!voice.empty()) note(std::max(2.0, voice.front().first - 300), kSingerSpotOn);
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

// The beats the cameras cut at. The band changes what it does on a cut, as in every one of the game's songs (a loop starts
// over without a blend): the cuts where the singer puts the microphone down and takes it up again, and where the guitar
// and the bass begin, are made sure of.
std::vector<size_t> Show::CutBeats() {
  std::vector<size_t> at;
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
  if (at.empty()) return at;

  const auto time = [&](size_t b) { return b == at.front() ? 0.0 : double(song.beats[b]); };
  std::vector<size_t> kept;
  // The cut in a window, its first or its last one; without one, a beat of it.
  const auto cut_in = [&](double low, double high, bool first, size_t& cut) {
    bool found = false;
    for (size_t b : at) {
      if (time(b) < low || time(b) > high) continue;
      if (!found || !first) cut = b;
      found = true;
    }
    for (size_t b = 0; !found && b + 1 < song.beats.size(); ++b) {
      const size_t beat = first ? b : song.beats.size() - 2 - b;
      if (beat <= at.front() || song.beats[beat] < low || song.beats[beat] > high) continue;
      cut = beat;
      found = true;
    }
    if (!found) return false;
    kept.push_back(cut);
    const auto place = std::lower_bound(at.begin(), at.end(), cut);
    if (place == at.end() || *place != cut) at.insert(place, cut);
    return true;
  };
  std::vector<std::pair<size_t, size_t>> pauses;
  constexpr size_t kNone = ~size_t(0);
  for (size_t i = 0; i <= voice.size() && !voice.empty(); ++i) {
    const double a = i ? voice[i - 1].second : 0.0, b = i < voice.size() ? voice[i].first : end;
    if (b - a < kPause) continue;
    size_t from = at.front(), to = kNone;
    if (i && !cut_in(a + 100, a + 1800, true, from)) continue;
    if (i < voice.size() && !cut_in(std::max(b - 2500, time(from) + 2000), b + 150, false, to)) continue;
    pauses.emplace_back(from, to);
  }
  if (voice.empty()) pauses.emplace_back(at.front(), kNone);
  size_t begins[2] = {at.front(), at.front()};
  const auto* gems = &song.guitar;
  for (size_t who = 0; who < 2; ++who) {
    gems = who && !song.bass.empty() ? &song.bass : &song.guitar;
    if (gems->empty() || gems->front().t < 1500) continue;
    const double t = gems->front().t;
    if (!cut_in(std::max(t - 2500, 1000.0), t + 150, false, begins[who])) begins[who] = at.front();
  }
  // No shot of an instant beside those.
  std::sort(kept.begin(), kept.end());
  std::erase_if(at, [&](size_t b) {
    return b != at.front() && !std::binary_search(kept.begin(), kept.end(), b) &&
           std::any_of(kept.begin(), kept.end(), [&](size_t k) { return std::fabs(time(k) - time(b)) < 700; });
  });
  for (const auto& [from, to] : pauses) {
    silent.emplace_back(uint32_t(time(from)), to == kNone ? ~0u : uint32_t(time(to)));
  }
  for (size_t who = 0; who < 2; ++who) playing[who] = uint32_t(time(begins[who]));
  return at;
}

// The shots (CameraCuts_NoteMapping), each about as often as the game's songs take it (11,348 cuts); the singer's only
// while there is singing.
void Show::Cameras() {
  enum Who { kGuitarist, kSinger, kBassist, kDrummer, kStage };
  const bool drummer = !song.drums.empty();
  const std::vector<size_t> at = CutBeats();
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
    const size_t g = size_t(group(span->part));
    for (size_t who = 0; who < 3; ++who) {
      const BandLoop* loop = plays[who][g];
      if (who < 2 && cut.t < playing[who]) loop = who ? &kBassWaits : &kGuitarWaits;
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
        std::string_view face = FaceOf(style, parts[i].second, who, random);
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
          if (t <= from) face = f;
        }
        if (face != now) change(who, from, now = face);
        for (const auto& [t, f] : plan) {
          if (t > from && t < to - 1000 && f != now) change(who, t, now = f);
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
