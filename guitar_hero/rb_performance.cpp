// rb_performance.h.

#include "rb_performance.h"

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace launcher {
namespace {

const PerformanceTrack* Find(const std::map<std::string, PerformanceTrack>& tracks, const char* name) {
  const auto it = tracks.find(name);
  return it == tracks.end() ? nullptr : &it->second;
}

// A bit a member, as Direction::Cut::who.
constexpr uint8_t kGuitarist = 1, kBassist = 2, kDrummer = 4, kSinger = 8;

// The cuts: 60 alone or with who is in the shot (61 the bassist, 62 the drummer, 63 the guitarist, 64 the singer), and
// what is wanted of it (71 only from afar, 72 only close, 73 not close); and the ones directed by name.
void Cuts(const PerformanceTrack& venue, Direction& out) {
  using Cut = Direction::Cut;
  static constexpr uint8_t kWho[] = {kBassist, kDrummer, kGuitarist, kSinger};
  for (size_t i = 0; i < venue.notes.size();) {
    Cut c;
    c.t = venue.notes[i].from;
    bool cut = false;
    for (; i < venue.notes.size() && venue.notes[i].from - c.t < 5; ++i) {
      const int n = venue.notes[i].number;
      cut |= n >= 60 && n <= 64;
      if (n >= 61 && n <= 64) c.who |= kWho[n - 61];
      if (n == 71) c.size = Cut::kFar;
      if (n == 72) c.size = Cut::kClose;
      if (n == 73) c.size = Cut::kNotClose;
    }
    if (cut) out.cuts.push_back(c);
  }
  constexpr std::string_view kDirected = "do_directed_cut directed_";
  static constexpr std::pair<std::string_view, uint8_t> kNames[] = {
      {"vocals", kSinger},   {"guitar", kGuitarist}, {"bass", kBassist}, {"drums", kDrummer},
      {"duo_guitar", kSinger | kGuitarist}, {"duo_bass", kSinger | kBassist}, {"duo_drums", kSinger | kDrummer},
      {"duo_gb", kGuitarist | kBassist}};
  for (const auto& [t, text] : venue.texts) {
    if (!text.starts_with(kDirected)) continue;
    const std::string_view name = std::string_view(text).substr(kDirected.size());
    Cut c;
    c.t = t;
    c.directed = true;
    for (const auto& [start, who] : kNames) {
      if (name.starts_with(start)) c.who = who;
    }
    c.crowd = name.starts_with("crowd") || name == "stagedive";
    for (const std::string_view end : {"_cls", "_cam", "_kd", "_pnt"}) {
      if (name.ends_with(end) && c.who) c.size = Cut::kClose;
    }
    if (name.ends_with("_lt") || name.starts_with("bre")) c.size = Cut::kFar;
    out.cuts.push_back(c);
  }
  std::stable_sort(out.cuts.begin(), out.cuts.end(), [](const Cut& a, const Cut& b) { return a.t < b.t; });
}

void Lights(const PerformanceTrack& venue, Direction& out) {
  for (const auto& [t, text] : venue.texts) {
    if (text == "verse" || text == "chorus") {
      out.lights.emplace_back(t, text);
    } else if (text.starts_with("lighting")) {
      const size_t a = text.find('('), b = text.find(')');
      if (a != text.npos && b != text.npos && b > a) out.lights.emplace_back(t, text.substr(a, b - a));
    } else if (text.starts_with("bonusfx")) {
      out.pyro.push_back(t);
    }
  }
  // 48 the next of the light's pictures; 37 to 40 the spots: the bassist's, the drummer's, the guitarist's, the singer's.
  static constexpr size_t kSpot[] = {1, 2, 0, 3};
  for (const PerformanceTrack::Note& n : venue.notes) {
    if (n.number == 48) out.lights.emplace_back(n.from, "next");
    if (n.number >= 37 && n.number <= 40) out.spots[kSpot[n.number - 37]].emplace_back(n.from, n.to);
  }
  std::stable_sort(out.lights.begin(), out.lights.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
}

void States(const PerformanceTrack& part, std::vector<std::pair<double, Direction::State>>& out) {
  using State = Direction::State;
  for (const auto& [t, text] : part.texts) {
    if (text.starts_with("idle")) out.emplace_back(t, State::kIdle);
    if (text == "mellow") out.emplace_back(t, State::kMellow);
    if (text == "play") out.emplace_back(t, State::kPlay);
    if (text == "intense") out.emplace_back(t, State::kIntense);
    if (text == "play_solo") out.emplace_back(t, State::kSolo);
  }
}

// The left hand: 40 by the nut to 59 up the neck, and the fret each is, from the 28 songs both games have (5,600 of the
// guitar's places, 5,000 of the bass's).
void Hand(const PerformanceTrack& part, size_t who, std::vector<std::pair<double, int>>& out) {
  static constexpr int kFret[2][20] = {{1, 2, 3, 4, 4, 5, 5, 6, 7, 7, 8, 9, 10, 11, 11, 12, 13, 15, 15, 17},
                                       {1, 1, 2, 2, 3, 3, 5, 5, 5, 6, 6, 7, 7, 7, 8, 8, 8, 9, 9, 10}};
  // Clone Hero's open notes of the easy part are in the same place.
  for (const auto& [t, text] : part.texts) {
    if (text == "ENHANCED_OPENS") return;
  }
  for (const PerformanceTrack::Note& n : part.notes) {
    if (n.number >= 40 && n.number <= 59) out.emplace_back(n.from, kFret[who][n.number - 40]);
  }
}

// The drummer's strokes (24 to 51) as the game's notes of the kit: a left hand's, a right's 30 above.
void Strokes(const PerformanceTrack& part, std::vector<std::pair<double, uint32_t>>& out) {
  std::vector<std::pair<double, double>> open;  // the hi-hat's pedal up
  for (const PerformanceTrack::Note& n : part.notes) {
    if (n.number == 25) open.emplace_back(n.from, n.to);
  }
  size_t at = 0;
  for (const PerformanceTrack::Note& n : part.notes) {
    while (at < open.size() && open[at].second <= n.from + 5) ++at;
    const uint32_t up = at < open.size() && open[at].first <= n.from + 20 ? 1 : 0;
    uint32_t note = 0;
    switch (n.number) {
      case 24: note = 30; break;
      case 26: case 28: note = 5; break;
      case 27: case 29: note = 35; break;
      case 30: note = 9 + up; break;
      case 31: note = 39 + up; break;
      case 32: case 42: note = 42; break;
      case 43: note = 12; break;
      case 34: case 35: note = 14; break;  // the crash on the left
      case 36: case 37: note = 44; break;
      case 44: case 45: note = 15; break;  // on the right
      case 38: case 39: note = 45; break;
      case 46: note = 4; break;
      case 47: note = 34; break;
      case 48: note = 3; break;
      case 49: note = 33; break;
      case 50: note = 2; break;
      case 51: note = 32; break;
      default: continue;
    }
    out.emplace_back(n.from, note);
  }
}

}  // namespace

Direction RockBandDirection(const std::map<std::string, PerformanceTrack>& tracks) {
  Direction out;
  if (const PerformanceTrack* venue = Find(tracks, "VENUE")) {
    Cuts(*venue, out);
    Lights(*venue, out);
  }
  static constexpr const char* kParts[] = {"PART GUITAR", "PART BASS", "PART DRUMS", "PART VOCALS"};
  for (size_t who = 0; who < 4; ++who) {
    if (const PerformanceTrack* part = Find(tracks, kParts[who])) States(*part, out.states[who]);
  }
  // The Beatles have a track each: George the guitarist, else John; Paul the bassist; Ringo. The first that says enough.
  constexpr size_t kEnough = 12;
  for (const char* name : {"GEORGE", "JOHN", "PART GUITAR"}) {
    const PerformanceTrack* part = Find(tracks, name);
    if (!part || out.hands[0].size() >= kEnough) continue;
    out.hands[0].clear();
    Hand(*part, 0, out.hands[0]);
  }
  for (const char* name : {"PAUL", "PART BASS"}) {
    const PerformanceTrack* part = Find(tracks, name);
    if (!part || out.hands[1].size() >= kEnough) continue;
    out.hands[1].clear();
    Hand(*part, 1, out.hands[1]);
  }
  for (const char* name : {"RINGO", "PART DRUMS"}) {
    const PerformanceTrack* part = Find(tracks, name);
    if (!part || out.strokes.size() >= kEnough) continue;
    out.strokes.clear();
    Strokes(*part, out.strokes);
  }
  return out;
}

}  // namespace launcher
