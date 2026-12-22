// rb_face.h.

#include "rb_face.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

#include "gh_formats.h"

namespace launcher {
namespace {

using Bytes = std::vector<uint8_t>;
using Face = FaceFrame;

// --- the file ---------------------------------------------------------------------------------------------------------

uint32_t Little(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
uint32_t Big(const uint8_t* p) { return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

// A milo's blocks put together: a mark, where the first starts, how many, the largest, then each one's size. The mark
// says how they are packed: as they are, raw deflate, or raw deflate after its inflated size (a block with the size's
// bit 24 set, as it is).
Bytes Unpacked(std::span<const uint8_t> milo) {
  constexpr size_t kMost = size_t(64) << 20;
  if (milo.size() < 16) return {};
  const uint32_t mark = Little(&milo[0]);
  const size_t count = Little(&milo[8]);
  size_t at = Little(&milo[4]);
  if (count > 4096 || milo.size() < 16 + 4 * count) return {};
  Bytes out;
  for (size_t i = 0; i < count; ++i) {
    uint32_t size = Little(&milo[16 + 4 * i]);
    bool packed = true;
    size_t skip = 0;
    if (mark == 0xCABEDEAF) {
      packed = false;
    } else if (mark == 0xCDBEDEAF) {
      packed = !(size & 0x1000000);
      size &= 0xFFFFFF;
      skip = packed ? 4 : 0;
    } else if (mark != 0xCBBEDEAF) {
      return {};
    }
    if (at > milo.size() || size > milo.size() - at || size < skip) return {};
    const std::span<const uint8_t> block = milo.subspan(at + skip, size - skip);
    if (packed) {
      const Bytes part = gh::InflateRaw(block);
      out.insert(out.end(), part.begin(), part.end());
    } else {
      out.insert(out.end(), block.begin(), block.end());
    }
    if (out.size() > kMost) return {};
    at += size;
  }
  return out;
}

// The CharLipSync's data at `at`: a count of shapes, their names (a length, the text), the frames, their bytes, then each
// frame: a count and that many pairs. False: it is not one. `at` ends after it.
bool ReadFace(const Bytes& b, size_t& at, RockBandFace& out) {
  size_t p = at;
  const auto left = [&] { return b.size() - p; };
  if (left() < 8) return false;
  const uint32_t shapes = Big(&b[p]);
  p += 4;
  if (shapes < 5 || shapes > 200) return false;
  out = {};
  for (uint32_t i = 0; i < shapes; ++i) {
    if (left() < 4) return false;
    const uint32_t n = Big(&b[p]);
    p += 4;
    if (n < 2 || n > 64 || left() < n) return false;
    for (uint32_t c = 0; c < n; ++c) {
      if (b[p + c] <= ' ' || b[p + c] >= 0x7F) return false;
    }
    out.shapes.emplace_back(reinterpret_cast<const char*>(&b[p]), n);
    p += n;
  }
  if (left() < 8) return false;
  const uint32_t frames = Big(&b[p]), bytes = Big(&b[p + 4]);
  p += 8;
  if (frames < 30 || frames > 30 * 3600 || bytes < frames || bytes > left()) return false;
  const size_t end = p + bytes;
  out.frames.resize(frames);
  for (auto& frame : out.frames) {
    if (p >= end) return false;
    const size_t n = b[p++];
    if (2 * n > end - p) return false;
    for (size_t i = 0; i < n; ++i, p += 2) {
      if (b[p] >= shapes) return false;
      frame.emplace_back(b[p], b[p + 1]);
    }
  }
  if (p != end) return false;
  at = p;
  return true;
}

// --- the shapes -------------------------------------------------------------------------------------------------------

struct Pose {
  float v[30][6];
};
#include "rb_poses.inc"

enum class Kind { kMouth, kCloses, kBrows, kLids };
struct Part {
  std::string_view name;  // a shape's, or the start of it
  const Pose* pose;
  float amount;
  Kind kind = Kind::kMouth;
};
constexpr float kMouthAmount = 1.12f;  // a fit is flatter than what it was made from
constexpr Part kParts[] = {
    {"Cage_lo", &kRbCageLow, 1},     {"Cage_hi", &kRbCageHigh, 1},     {"Oat_lo", &kRbOatLow, 1},
    {"Oat_hi", &kRbOatHigh, 1},      {"Size_lo", &kRbSizeLow, 1},      {"Size_hi", &kRbSizeHigh, 1},
    {"Ox_lo", &kRbOxLow, 1},         {"Ox_hi", &kRbOxHigh, 1},         {"Earth_lo", &kRbEarthLow, 1},
    {"Earth_hi", &kRbEarthHigh, 1},  {"Told_lo", &kRbToldLow, 1},      {"Told_hi", &kRbToldHigh, 1},
    {"Eat_lo", &kRbEatLow, 1},       {"Eat_hi", &kRbEatHigh, 1},       {"Roar_lo", &kRbRoarLow, 1},
    {"Roar_hi", &kRbRoarHigh, 1},    {"Church_lo", &kRbChurchLow, 1},  {"Church_hi", &kRbChurchHigh, 1},
    {"New_lo", &kRbNewLow, 1},       {"New_hi", &kRbNewHigh, 1},       {"Wet_lo", &kRbWetLow, 1},
    {"Wet_hi", &kRbWetHigh, 1},      {"Though_lo", &kRbThoughLow, 1},  {"Though_hi", &kRbThoughHigh, 1},
    {"If_lo", &kRbIfLow, 1},         {"If_hi", &kRbIfHigh, 1},         {"Bump_lo", &kRbBumpLow, 1, Kind::kCloses},
    {"Bump_hi", &kRbBumpHigh, 1},    {"Fave_lo", &kRbFaveLow, 1, Kind::kCloses},
    {"Fave_hi", &kRbFaveHigh, 1, Kind::kCloses},
    {"Blink", &kRbBlink, 1, Kind::kLids},
    {"Squint", &kRbSquint, 1, Kind::kLids},
    {"Wide_eyed", &kRbWideEyes, 1, Kind::kLids},
    {"Brow_up", &kRbBrowUp, 1, Kind::kBrows},
    {"Brow_down", &kRbBrowDown, 1, Kind::kBrows},
    {"Brow_aggressive", &kRbBrowAngry, 1, Kind::kBrows},
    {"Brow_pouty", &kRbBrowPouty, 1, Kind::kBrows},
    {"Brow_dramatic", &kRbBrowUp, 0.6f, Kind::kBrows},
    {"Brow_dramatic", &kRbBrowPouty, 0.5f, Kind::kBrows},
    {"Brow_openmouthed", &kRbBrowUp, 0.8f, Kind::kBrows},
    // The Beatles' controls, the two sides' as one.
    {"jaw_open", &kRbOxLow, 0.9f},
    {"r_open_pucker", &kRbPucker, 0.5f},
    {"l_open_pucker", &kRbPucker, 0.5f},
    {"r_mouth_pucker", &kRbPucker, 0.5f},
    {"l_mouth_pucker", &kRbPucker, 0.5f},
    {"r_smile_", &kRbSmile, 0.5f},
    {"l_smile_", &kRbSmile, 0.5f},
    {"r_lip_pull", &kRbSmile, 0.35f},
    {"l_lip_pull", &kRbSmile, 0.35f},
    {"r_frown", &kRbFrown, 0.5f},
    {"l_frown", &kRbFrown, 0.5f},
    {"r_uplip_up", &kRbLipUp, 0.5f},
    {"l_uplip_up", &kRbLipUp, 0.5f},
    {"r_sneer_narrow", &kRbLipUp, 0.4f},
    {"l_sneer_narrow", &kRbLipUp, 0.4f},
    {"r_lolip_dn", &kRbLowLipDown, 0.5f},
    {"l_lolip_dn", &kRbLowLipDown, 0.5f},
    {"r_lolip_up", &kRbLowLipUp, 0.5f, Kind::kCloses},
    {"l_lolip_up", &kRbLowLipUp, 0.5f, Kind::kCloses},
    {"m_lips_close", &kRbBumpLow, 1, Kind::kCloses},
    {"r_lids", &kRbBlink, 0.5f, Kind::kLids},
    {"l_lids", &kRbBlink, 0.5f, Kind::kLids},
    {"r_squint", &kRbSquint, 0.5f, Kind::kLids},
    {"l_squint", &kRbSquint, 0.5f, Kind::kLids},
    {"m_brow_up", &kRbBrowPouty, 0.6f, Kind::kBrows},
    {"r_brow_up", &kRbBrowUp, 0.4f, Kind::kBrows},
    {"l_brow_up", &kRbBrowUp, 0.4f, Kind::kBrows},
    {"m_brow_dn", &kRbBrowAngry, 0.6f, Kind::kBrows},
    {"r_brow_dn", &kRbBrowDown, 0.4f, Kind::kBrows},
    {"l_brow_dn", &kRbBrowDown, 0.4f, Kind::kBrows},
};
// The whole expressions (exp_rocker_teethgrit_happy_01), by a word of their name.
constexpr Part kExpressions[] = {
    {"teethgrit", &kRbEatLow, 0.5f},          {"teethgrit", &kRbSmile, 0.8f},
    {"teethgrit", &kRbSquint, 0.6f, Kind::kLids},
    {"bassface", &kRbPucker, 0.5f},           {"bassface", &kRbBrowDown, 0.5f, Kind::kBrows},
    {"aggressive", &kRbBrowAngry, 0.7f, Kind::kBrows},
    {"smile", &kRbSmile, 1},                  {"happy", &kRbSmile, 0.5f},
    {"happy", &kRbBrowUp, 0.4f, Kind::kBrows},
    {"snear", &kRbLipUp, 0.8f},               {"snear", &kRbBrowAngry, 0.6f, Kind::kBrows},
    {"roar", &kRbIfHigh, 1},                  {"roar", &kRbBrowAngry, 0.8f, Kind::kBrows},
    {"shout", &kRbIfHigh, 0.9f},              {"shout", &kRbBrowAngry, 0.5f, Kind::kBrows},
    {"oohface", &kRbWetLow, 1},               {"oohface", &kRbBrowUp, 0.5f, Kind::kBrows},
    {"slackjawed", &kRbOxLow, 0.4f},          {"mouthopen", &kRbOxLow, 0.5f},
    {"tongueout", &kRbOxLow, 0.5f},           {"pouty", &kRbPucker, 0.8f},
    {"pouty", &kRbBrowPouty, 0.7f, Kind::kBrows},
    {"soloface", &kRbEatLow, 0.3f},           {"soloface", &kRbSquint, 0.8f, Kind::kLids},
    {"pained", &kRbBrowPouty, 0.5f, Kind::kBrows},
    {"eyesclosed", &kRbBlink, 1, Kind::kLids},
};

constexpr float kClosed = 0.34f;  // the upper lids' turn (66 and 67) with the eyes closed

// The lips apart, in meters (70 the lower one, 71 the upper one; x is up).
float Opening(const Face& f) { return f.v[8][3] - f.v[7][3]; }

// An animation as the game's face, a frame at a time.
struct Track {
  std::vector<Face> frames;
  std::vector<float> opening, mouth;  // the lips apart; how much the mouth does
};

// `eyes`: the frames ahead the lids and the brows are taken from, round the end: another's, who sings the same.
Track TrackOf(const RockBandFace& face, size_t eyes = 0) {
  struct Use {
    uint8_t shape;
    const Part* part;
  };
  std::vector<Use> uses;
  for (size_t i = 0; i < face.shapes.size(); ++i) {
    std::string_view name = face.shapes[i];
    if (!name.empty() && name[0] == '!') name.remove_prefix(1);
    if (name.starts_with("exp_")) {
      for (const Part& p : kExpressions) {
        if (name.find(p.name) != name.npos) uses.push_back({uint8_t(i), &p});
      }
    } else {
      for (const Part& p : kParts) {
        if (p.name == name || (p.name.ends_with("_smile_") && name.starts_with(p.name))) uses.push_back({uint8_t(i), &p});
      }
    }
  }
  Track out;
  const size_t n = face.frames.size(), shapes = face.shapes.size();
  out.frames.resize(n);
  std::vector<uint8_t> weights(n * shapes);
  for (size_t t = 0; t < n; ++t) {
    if (t) std::copy_n(&weights[(t - 1) * shapes], shapes, &weights[t * shapes]);
    for (const auto& [shape, w] : face.frames[t]) weights[t * shapes + shape] = w;
  }
  for (size_t t = 0; t < n; ++t) {
    auto weight = [&](const Use& u) {
      const bool mouth = u.part->kind == Kind::kMouth || u.part->kind == Kind::kCloses;
      return float(weights[(mouth ? t : (t + eyes) % n) * shapes + u.shape]) / 255.0f * u.part->amount;
    };
    Face &f = out.frames[t], closes{};
    float mouth = 0, lids = 0, lids_scale = 1;
    for (const Use& u : uses) {
      if (u.part->kind == Kind::kLids) lids += std::max(0.0f, weight(u) * -u.part->pose->v[3][2]);
    }
    // Two shapes on the lids close them once.
    if (lids > kClosed) lids_scale = kClosed / lids;
    for (const Use& u : uses) {
      const Kind kind = u.part->kind;
      float w = weight(u);
      if (w == 0) continue;
      if (kind == Kind::kMouth || kind == Kind::kCloses) mouth += w, w *= kMouthAmount;
      if (kind == Kind::kLids) w *= lids_scale;
      Face& to = kind == Kind::kCloses ? closes : f;
      for (int b = 0; b < 30; ++b) {
        for (int c = 0; c < 6; ++c) to.v[b][c] += w * u.part->pose->v[b][c];
      }
    }
    // A closed mouth is closed and no more: the lips a little pressed.
    constexpr float kPressed = -0.0035f;
    float part = 1;
    const float open = Opening(f), close = Opening(closes);
    if (close < 0 && open + close < kPressed) part = std::clamp((kPressed - open) / close, 0.0f, 1.0f);
    for (int b = 0; b < 30; ++b) {
      for (int c = 0; c < 6; ++c) f.v[b][c] += part * closes.v[b][c];
    }
    // The mouth's shapes move the lids a little too.
    for (int lid : {3, 4}) f.v[lid][2] = std::max(f.v[lid][2], -kClosed);
    out.opening.push_back(Opening(f));
    out.mouth.push_back(mouth);
  }
  return out;
}

constexpr double kFrameMs = 1000.0 / 30;
size_t FrameAt(double ms, size_t frames) { return size_t(std::clamp(ms / kFrameMs, 0.0, double(frames))); }

// How well a mouth's opening goes with the singing, the mouth up to 150 ms ahead of it: their correlation.
double Follows(const Track& t, const std::vector<std::pair<double, double>>& sung) {
  const size_t n = t.opening.size();
  std::vector<float> voice(n, 0.0f);
  for (const auto& [a, b] : sung) std::fill(voice.begin() + std::ptrdiff_t(FrameAt(a, n)), voice.begin() + std::ptrdiff_t(std::max(FrameAt(a, n), FrameAt(b, n))), 1.0f);
  double best = -1;
  for (size_t ahead = 0; ahead <= 5 && ahead + 2 < n; ++ahead) {
    double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
    const size_t m = n - ahead;
    for (size_t i = 0; i < m; ++i) {
      const double x = t.opening[i], y = voice[i + ahead];
      sx += x, sy += y, sxx += x * x, syy += y * y, sxy += x * y;
    }
    const double d = std::sqrt(std::max(0.0, sxx * double(m) - sx * sx) * std::max(0.0, syy * double(m) - sy * sy));
    if (d > 0) best = std::max(best, (sxy * double(m) - sx * sy) / d);
  }
  return best;
}

// The controls of The Beatles' faces have no captured face to learn from: their mouths opened as the others'.
void Level(Track& t, const std::vector<std::pair<double, double>>& sung) {
  std::vector<float> open;
  for (const auto& [a, b] : sung) {
    for (size_t i = FrameAt(a, t.opening.size()); i < FrameAt(b, t.opening.size()); ++i) {
      if (t.opening[i] > 0.001f) open.push_back(t.opening[i]);
    }
  }
  if (open.size() < 300) return;
  const auto at = open.begin() + std::ptrdiff_t(open.size() * 9 / 10);
  std::nth_element(open.begin(), at, open.end());
  const float scale = std::clamp(0.027f / *at, 0.6f, 1.8f);
  for (size_t i = 0; i < t.frames.size(); ++i) {
    for (int b = 0; b < 30; ++b) {
      const int bone = 63 + b;
      const bool mouth = bone == 63 || (bone >= 68 && bone <= 71) || (bone >= 77 && bone <= 78) || bone >= 83;
      if (!mouth || t.opening[i] <= 0) continue;
      for (int c = 0; c < 6; ++c) t.frames[i].v[b][c] *= scale;
    }
  }
}

// Eyes that stay open for long blink: most of The Beatles' singers have no lids of their own.
void Blink(Track& t) {
  constexpr float kDown[] = {0.5f, 1, 1, 0.7f, 0.35f};
  constexpr size_t kLongest = 7 * 30;
  uint32_t seed = uint32_t(t.frames.size()) * 2654435761u + 11u;
  auto wait = [&] {  // 2 to 5 seconds
    seed = seed * 1664525u + 1013904223u;
    return size_t(60 + (seed >> 16) % 90);
  };
  const size_t n = t.frames.size();
  size_t open = 0;
  for (size_t i = 0; i <= n; ++i) {
    if (i < n && t.frames[i].v[3][2] > -0.6f * kClosed) continue;
    if (i - open > kLongest) {
      for (size_t k = open + wait(); k + 45 < i; k += wait()) {
        for (size_t j = 0; j < std::size(kDown); ++j) {
          Face& f = t.frames[k + j];
          for (int b = 0; b < 30; ++b) {
            for (int c = 0; c < 6; ++c) f.v[b][c] += kDown[j] * kRbBlink.v[b][c];
          }
          for (int lid : {3, 4}) f.v[lid][2] = std::max(f.v[lid][2], -kClosed);
        }
      }
    }
    open = i + 1;
  }
}

// The animations of the stretches where the mouth does something (`moves` of a frame), five seconds of nothing between
// two of them; a long one cut where it does the least. The game's own idle face shows in between.
template <typename Moves>
std::vector<FaceClip> ClipsOf(Track& face, const Moves& moves) {
  constexpr size_t kGap = 150, kLead = 15, kTail = 24, kLongest = 45 * 30, kShortest = 25 * 30, kFade = 9;
  const size_t n = face.frames.size();
  std::vector<FaceClip> out;
  for (size_t i = 0; i < n;) {
    if (!moves(i)) {
      ++i;
      continue;
    }
    size_t last = i;
    for (size_t k = i; k < n && k - last < kGap; ++k) {
      if (moves(k)) last = k;
    }
    const size_t from = i > kLead ? i - kLead : 0, to = std::min(n, last + kTail);
    for (size_t k = 0; k < kFade && from + k < to; ++k) {
      for (Face* f : {&face.frames[from + k], &face.frames[to - 1 - k]}) {
        for (auto& bone : f->v) {
          for (float& x : bone) x *= float(k) / float(kFade);
        }
      }
    }
    for (size_t a = from; a + 2 < to;) {
      size_t b = to;
      if (b - a > kLongest) {
        b = a + kShortest;
        for (size_t k = b; k < a + kLongest; ++k) {
          if (face.mouth[k] < face.mouth[b]) b = k;
        }
      }
      // Two clips share the frame between them.
      out.push_back(FaceClipOf(uint32_t(std::llround(double(a) * kFrameMs)),
                               std::span<const Face>(face.frames).subspan(a, std::min(b + 1, to) - a)));
      a = b;
    }
    i = std::max(to, last + 1);
  }
  return out;
}

// `t`'s face from frame `a` to `b` put into `face`, eased in and out.
void Put(Track& face, const Track& t, size_t a, size_t b) {
  constexpr size_t kEase = 5;
  b = std::min({b, face.frames.size(), t.frames.size()});
  for (size_t k = a; k < b; ++k) {
    const float in = std::min(1.0f, float(std::min(k - a, b - 1 - k) + 1) / float(kEase + 1));
    for (int bone = 0; bone < 30; ++bone) {
      for (int c = 0; c < 6; ++c) {
        float& x = face.frames[k].v[bone][c];
        x += (t.frames[k].v[bone][c] - x) * in;
      }
    }
    face.opening[k] = Opening(face.frames[k]);
    face.mouth[k] = t.mouth[k];
  }
}
Track Still(size_t frames) { return {std::vector<Face>(frames), std::vector<float>(frames), std::vector<float>(frames)}; }

// Another of the band's, who only shows an animation while singing: the rest is the faces' the show gives.
std::vector<FaceClip> SungClipsOf(Track& face) {
  constexpr float kSings = 0.003f;
  std::vector<FaceClip> out;
  if (std::count_if(face.opening.begin(), face.opening.end(), [](float x) { return x > 2 * kSings; }) < 6) return out;
  return ClipsOf(face, [&](size_t k) { return face.opening[k] > kSings; });
}

// The Beatles who are not singing the lead, each in his place: Paul the bassist, Ringo the drummer, George the guitarist
// or John; with Paul at the microphone John has the bass.
std::array<std::vector<FaceClip>, 3> OthersOf(const std::vector<RockBandFace>& faces, const std::vector<Track>& tracks,
                                              const std::vector<size_t>& leads) {
  const size_t none = faces.size();
  auto who = [&](std::string_view name) {
    for (size_t i = 0; i < faces.size(); ++i) {
      if (faces[i].name == name) return i;
    }
    return none;
  };
  const size_t john = who("john"), paul = who("paul"), george = who("george"), ringo = who("ringo");
  std::array<std::vector<FaceClip>, 3> out;
  for (size_t place = 0; place < 3; ++place) {
    auto in = [&](size_t lead) {
      if (place == 2) return lead == ringo ? none : ringo;
      if (place == 1) return lead == paul ? john : paul;
      return lead == george ? john : george;
    };
    Track face = Still(leads.size());
    for (size_t a = 0; a < leads.size();) {
      size_t b = a + 1;
      while (b < leads.size() && leads[b] == leads[a]) ++b;
      if (const size_t i = in(leads[a]); i != none) Put(face, tracks[i], a, b);
      a = b;
    }
    Blink(face);
    out[place] = SungClipsOf(face);
  }
  return out;
}

}  // namespace

std::vector<RockBandFace> ReadRockBandFaces(std::span<const uint8_t> milo) {
  const Bytes b = Unpacked(milo);
  std::vector<RockBandFace> out;
  RockBandFace face;
  std::string name;  // the last one before the data: "paul.lipsync"
  constexpr std::string_view kName = ".lipsync";
  for (size_t at = 0; at + 12 <= b.size() && out.size() < 8;) {
    if (b[at] == '.' && std::equal(kName.begin(), kName.end(), b.begin() + std::ptrdiff_t(at))) {
      size_t from = at;
      while (from > 0 && at - from < 32 && b[from - 1] >= 'a' && b[from - 1] <= 'z') --from;
      name.assign(b.begin() + std::ptrdiff_t(from), b.begin() + std::ptrdiff_t(at));
    }
    // A count of shapes is a small number, and so is the first name's length.
    if (b[at] == 0 && b[at + 1] == 0 && b[at + 2] == 0 && b[at + 4] == 0 && b[at + 5] == 0 && b[at + 6] == 0 &&
        ReadFace(b, at, face)) {
      face.name = name;
      out.push_back(std::move(face));
    } else {
      ++at;
    }
  }
  return out;
}

std::vector<FaceClip> MakeRockBandFaceClips(const std::vector<RockBandFace>& faces,
                                            const std::vector<std::pair<double, double>>& sung,
                                            std::array<std::vector<FaceClip>, 3>* others) {
  constexpr double kGoes = 0.35;  // of 171 songs the least is 0.56, but one of 0.13 that is not its song's
  std::vector<Track> tracks;
  for (const RockBandFace& f : faces) {
    Track t = TrackOf(f);
    if (std::find(f.shapes.begin(), f.shapes.end(), "jaw_open") != f.shapes.end()) Level(t, sung);
    tracks.push_back(std::move(t));
  }
  if (tracks.empty()) return {};
  // Of several, whoever sings: each sung stretch to the mouth that moves the most in it, the last one's unless another
  // moves clearly more.
  size_t best = 0;
  double follows = sung.empty() ? 1 : -1;
  for (size_t i = 0; i < tracks.size() && !sung.empty(); ++i) {
    const double f = Follows(tracks[i], sung);
    if (f > follows) follows = f, best = i;
  }
  Track face = tracks[best];
  std::vector<size_t> leads(face.frames.size(), best);  // whose the singer's face is, a frame at a time
  if (tracks.size() > 1) {
    size_t now = best;
    for (size_t i = 0; i < sung.size();) {
      size_t stop = i + 1;
      while (stop < sung.size() && sung[stop].first - sung[stop - 1].second < 700) ++stop;
      const double from = sung[i].first - 500, to = sung[stop - 1].second + 500;
      std::vector<double> moves;
      for (const Track& t : tracks) {
        double sum = 0;
        for (size_t k = FrameAt(from, t.opening.size()); k < FrameAt(to, t.opening.size()); ++k) sum += std::max(0.0f, t.opening[k]);
        moves.push_back(sum);
      }
      const size_t most = size_t(std::max_element(moves.begin(), moves.end()) - moves.begin());
      if (moves[most] > 1.3 * moves[now]) now = most;
      const double next = stop < sung.size() ? sung[stop].first - 500 : 1e12;
      const Track& t = tracks[now];
      const size_t n = std::min(face.frames.size(), t.frames.size());
      for (size_t k = FrameAt(from, n); k < FrameAt(next, n); ++k) {
        face.frames[k] = t.frames[k];
        face.opening[k] = t.opening[k];
        face.mouth[k] = t.mouth[k];
        leads[k] = now;
      }
      i = stop;
    }
    if (!sung.empty()) follows = Follows(face, sung);
  }
  if (follows < kGoes) return {};
  Blink(face);
  if (others && faces.size() > 1) *others = OthersOf(faces, tracks, leads);
  return ClipsOf(face, [&](size_t k) { return face.mouth[k] >= 0.06f; });
}

std::vector<FaceClip> MakeBackingFaceClips(const std::vector<BackingPart>& parts, size_t place) {
  // Who sings the same is a frame or two behind, with a mouth a little smaller and eyes of their own.
  static constexpr float kAmount[] = {0.95f, 0.88f, 0.82f};
  static constexpr size_t kEyes[] = {30 * 37, 30 * 71, 30 * 109};
  static constexpr uint32_t kBehind[] = {35, 60, 80};
  constexpr double kBefore = 420, kAfter = 450;
  place = std::min<size_t>(place, 2);
  std::vector<std::pair<const RockBandFace*, Track>> tracks;
  size_t frames = 0;
  for (const BackingPart& p : parts) {
    if (p.face->frames.empty()) continue;
    if (std::none_of(tracks.begin(), tracks.end(), [&](const auto& t) { return t.first == p.face; })) {
      tracks.emplace_back(p.face, TrackOf(*p.face, kEyes[place]));
    }
    frames = std::max(frames, p.face->frames.size());
  }
  if (!frames) return {};
  Track face = Still(frames);
  for (const BackingPart& p : parts) {
    for (const auto& [from, t] : tracks) {
      if (from == p.face) Put(face, t, FrameAt(p.from - kBefore, frames), FrameAt(p.to + kAfter, frames));
    }
  }
  for (size_t k = 0; k < frames; ++k) {
    for (int b = 0; b < 30; ++b) {
      if (b == 3 || b == 4) continue;  // the lids
      for (float& x : face.frames[k].v[b]) x *= kAmount[place];
    }
    face.opening[k] *= kAmount[place];
  }
  std::vector<FaceClip> out = SungClipsOf(face);
  for (FaceClip& c : out) c.start_ms += kBehind[place];
  return out;
}

}  // namespace launcher
