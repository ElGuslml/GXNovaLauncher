// The highway's scene (highway_render.h): the game's sprites at a moment of the preview's loop.
//
// Places and sizes are the game's (guitar_highway.qb's setup_highway and setup_button_up_models, guitar_tweaks.qb's
// highway_guitar1, guitar_events.qb's particles), in its 1280 x 720 space with the highway's middle at x = 0; the rows
// are linear in time (highway.h's Shape). What the C code adds, measured in its frames: a note is hit when its gem is
// 0.015 s before the strike line; a beat line and a sustain's end sit as much before a gem of their time, and a sustain
// starts 0.034 s behind its own gem.

#include <algorithm>
#include <cmath>

#include "highway_render.h"

namespace launcher::highway {

// --- The projection (highway.h) ---

namespace {

double Exponent(double f, double e) { return e * std::log(f) / (e - 1.0); }

// The places of `count` rows, the first `rows` of them the highway's.
std::vector<double> Places(double f, double e, int rows, int count) {
  std::vector<double> place(size_t(count) + 1);
  double h = 1.0, sum = 0.0, whole = 1.0;
  for (int i = 0; i <= count; ++i) {
    place[size_t(i)] = sum;
    if (i == rows) whole = sum;
    sum += h;
    h = std::pow(h * f, e);
  }
  for (double& p : place) p /= whole;
  return place;
}

}  // namespace

double PlaceAt(const std::vector<double>& place, double row) {
  const int rows = int(place.size()) - 1;
  row = std::clamp(row, 0.0, double(rows));
  const int whole = std::min(int(row), rows - 1);
  return place[size_t(whole)] + (place[size_t(whole) + 1] - place[size_t(whole)]) * (row - whole);
}

namespace {

Shape MakeShape(double p, double k) {
  const game::HighwayAssets& a = game::kHighwayAssets;
  Shape s;
  s.length = k;
  const double a0 = Exponent(a.perspective_fact, a.perspective_exp);
  const double ak = a0 * p * std::pow(a.perspective_exp, a.rows * (1.0 - k));
  const double e = std::pow(a.perspective_exp, k);
  const double f = std::exp(ak * (e - 1.0) / e);
  s.place = Places(f, e, a.rows, a.rows);
  s.height = k == 1.0 ? a.height : a.height / (1.0 - PlaceAt(s.place, a.rows * (1.0 - 1.0 / k)));
  const double sqrt_r = std::exp(a0 * (std::pow(a.perspective_exp, a.rows) - 1.0) / 2.0);
  const double top_at_far = std::min<double>(a.bottom_width, a.top_width * std::pow(sqrt_r, 1.0 - p));
  s.top_width = top_at_far + (a.bottom_width - top_at_far) * (a.height - s.height) / a.height;
  return s;
}

}  // namespace

// The shape for a look, cached (some thousands of powers a change).
const Shape& ShapeFor(const Look& look) {
  static Shape shape;
  static double p = -1.0, k = -1.0, scale = -1.0;
  if (look.perspective != p || look.length != k || look.scale != scale) {
    p = look.perspective;
    k = look.length;
    scale = look.scale;
    // The length that fits, as the game finds it: the far end, with the scale, no higher than highest_top.
    const game::HighwayAssets& a = game::kHighwayAssets;
    const double anchor = a.scale_anchor > 0.0f ? a.scale_anchor : a.playline;
    const double larger = std::max(1.0, scale);
    const double room = (anchor - (anchor - a.playline) * larger - a.highest_top) / larger;
    double length = k;
    shape = MakeShape(p, length);
    while (length > 1.0 + 1e-9 && shape.height > room) {
      length = std::max(1.0, length - 0.05);
      shape = MakeShape(p, length);
    }
    // The last row's share of the highway against the console's: how fast the notes reach the strike line (the same
    // for every length).
    if (p != 1.0) {
      const game::HighwayAssets& g = game::kHighwayAssets;
      const auto last_row = [&](const Shape& s) { return s.place[size_t(g.rows)] - s.place[size_t(g.rows) - 1]; };
      shape.strike_speed = last_row(MakeShape(p, 1.0)) / last_row(MakeShape(1.0, 1.0));
    }
    const double a0 = Exponent(a.perspective_fact, a.perspective_exp);
    const double e = std::pow(a.perspective_exp, shape.length);
    const double ak = a0 * p * std::pow(a.perspective_exp, a.rows * (1.0 - shape.length));
    shape.below = Places(std::exp(ak * (e - 1.0) / e), e, a.rows, a.rows + a.rows / 4);
  }
  return shape;
}

// --- The scene ---

// The textures, in highway_render.cpp's list (kTextureNames).
enum Tex : int16_t {
  kSurface, kString, kRail, kLineSmall, kLineMedium, kLineLarge,
  kCupBase1, kCupBase2, kCupBase3, kCupHook1, kCupHook2, kCupHook3, kCupRing1, kCupRing2, kCupRing3,
  kRing1, kRing2, kRing3, kDownBase1, kDownBase2, kDownBase3, kDownGlow1, kDownGlow2, kDownGlow3,
  kCapBase1, kCapBase2, kCapBase3, kCapCollar1, kCapCollar2, kCapCollar3, kCapGlow1, kCapGlow2, kCapGlow3, kNeck,
  kGemBase, kGemCollar, kGemCap, kGemShine, kGemHalo, kTapCollar,
  kStarBase, kStarCollar, kStarCap, kStarShine,
  kOpenBase, kOpenCollar, kOpenShine,
  kBar, kBarWide, kFlame, kHold, kSpark, kWaveRing, kWave, kSideGlow,
};

namespace {

constexpr double kPi = 3.14159265358979323846;

// --- The loop: eight beats at 120 BPM four times. Plain notes; hammer-ons, taps and open notes; the first again as a
// star phrase; and again in Star Power.
enum class Kind : uint8_t { kPlain, kHopo, kTap, kOpen };
struct Note {
  double time;
  uint8_t lanes;  // a bit a lane, green the lowest
  double sustain;
  Kind kind = Kind::kPlain;
  bool star = false;
};
constexpr uint8_t G = 1, R = 2, Y = 4, B = 8, O = 16;
constexpr double kStarPowerFrom = 12.0;
constexpr Note kLoop[] = {
    {0.0, G, 0}, {0.5, R, 0}, {1.0, Y, 0}, {1.25, B, 0}, {1.5, O, 0}, {2.0, Y, 0.75}, {3.0, R | B, 0}, {3.5, G, 0},
    {4.0, G, 0}, {4.125, R, 0, Kind::kHopo}, {4.25, Y, 0, Kind::kHopo}, {4.5, B, 0, Kind::kHopo},
    {5.0, O, 0, Kind::kTap}, {5.125, Y, 0, Kind::kTap}, {5.25, G, 0, Kind::kTap},
    {6.0, 0, 0, Kind::kOpen}, {6.5, 0, 0.5, Kind::kOpen}, {7.0, G | R | Y, 0}, {7.5, O, 0.375},
    {8.0, G, 0, Kind::kPlain, true}, {8.5, R, 0, Kind::kPlain, true}, {9.0, Y, 0, Kind::kPlain, true},
    {9.25, B, 0, Kind::kPlain, true}, {9.5, O, 0, Kind::kPlain, true}, {10.0, Y, 0.75, Kind::kPlain, true},
    {11.0, R | B, 0, Kind::kPlain, true}, {11.5, G, 0, Kind::kPlain, true},
    {12.0, G, 0}, {12.5, R, 0}, {13.0, Y, 0}, {13.25, B, 0}, {13.5, O, 0}, {14.0, Y, 0.75}, {15.0, R | B, 0},
    {15.5, G, 0},
};
constexpr double kBeat = 0.5;
// Seconds before the strike line: a gem when it is hit, a line on the beat, a sustain's two ends.
constexpr double kGemEarly = 0.0146, kLineEarly = 0.0293, kTailEarly = 0.0293, kHeadEarly = 0.0483;

// A buttons' shape is the lane's: the outer ones, the next and the middle; the right side mirrored.
constexpr int kButtonShape[5] = {0, 1, 2, 1, 0};

double SmoothStep(double x) {
  x = std::clamp(x, 0.0, 1.0);
  return x * x * (3.0 - 2.0 * x);
}

// A number of 0-1 that stays the same for the same spark.
double Chance(uint32_t seed) {
  seed = (seed ^ 61) ^ (seed >> 16);
  seed *= 9;
  seed ^= seed >> 4;
  seed *= 0x27D4EB2D;
  seed ^= seed >> 15;
  return double(seed & 0xFFFFFF) / double(0x1000000);
}

std::array<float, 4> Rgba(const Color& c, float a = 1.0f) { return {c[0], c[1], c[2], a}; }
constexpr std::array<float, 4> kWhite{1, 1, 1, 1};
constexpr std::array<float, 4> kNone{0, 0, 0, 0};

// A part of a texture: a sheet's cell, or all of it.
struct Cell {
  double u0 = 0, v0 = 0, u1 = 1, v1 = 1;
};

class Builder {
 public:
  Builder(Scene& out, const View& view, const Look& look, const NoteColors& colors, const Effects& effects)
      : out_(out), view_(view), colors_(colors), effects_(effects), look_(look), shape_(ShapeFor(look)) {
    const game::HighwayAssets& a = game::kHighwayAssets;
    s_ = look.scale;
    lanes_ = look.scale * look.width;
    const double anchor = a.scale_anchor > 0.0f ? a.scale_anchor : a.playline;
    // The game's setup_highway rounds both to whole pixels.
    line_ = std::round(anchor + (a.playline - anchor) * s_);
    height_ = std::round(shape_.height) * s_;
    far_ = line_ - height_;
    far_width_ = shape_.top_width * lanes_;
    near_width_ = a.bottom_width * lanes_;
    rows_ = a.rows;
    crossing_ = a.crossing_time * shape_.length * (look.keep_speed ? shape_.strike_speed : 1.0);
    fade_ = 30.0 * s_;
  }

  void Build(double time, double scroll);

 private:
  double PlaceOf(double row) const { return PlaceAt(row > rows_ ? shape_.below : shape_.place, row); }
  // Where a moment `ahead` seconds from now is, `early` before the strike line.
  double RowIn(double ahead, double early) const { return rows_ * (1.0 - (ahead + early) / crossing_); }
  double YOf(double row) const { return far_ + height_ * PlaceOf(row); }
  double WidthAt(double y) const { return far_width_ + (near_width_ - far_width_) * (y - far_) / height_; }
  double RowOf(double y) const {
    const double place = (y - far_) / height_;
    const auto& t = shape_.below;
    const auto it = std::upper_bound(t.begin(), t.end(), place);
    if (it == t.begin()) return 0.0;
    if (it == t.end()) return double(t.size() - 1);
    const size_t i = size_t(it - t.begin()) - 1;
    return double(i) + (place - t[i]) / (t[i + 1] - t[i]);
  }
  double LaneX(int lane, double y) const { return (lane - 2) * 0.2 * WidthAt(y); }
  float FadeAt(double y) const { return float(SmoothStep((y - far_) / fade_)); }

  // --- Drawing: a batch, then its vertices, in the game's units.
  Batch& Begin(Shade shade, bool add, std::array<int16_t, 3> texture, std::array<float, 4> c0 = kWhite,
               std::array<float, 4> c1 = kWhite, std::array<float, 4> c2 = kWhite) {
    Batch b;
    b.shade = shade;
    b.add = add;
    b.texture = texture;
    b.color = {c0, c1, c2};
    b.first = uint32_t(out_.vertices.size());
    out_.batches.push_back(b);
    return out_.batches.back();
  }
  Vertex At(double x, double y, double u, double v, const std::array<float, 4>& c) const {
    return {view_.center + float(x) * view_.zoom, (float(y) - view_.top) * view_.zoom, float(u), float(v),
            c[0], c[1], c[2], c[3]};
  }
  void Quad(const Vertex& a, const Vertex& b, const Vertex& c, const Vertex& d) {
    for (const Vertex* v : {&a, &b, &c, &a, &c, &d}) out_.vertices.push_back(*v);
    out_.batches.back().count += 6;
  }
  static Cell SheetCell(int64_t frame, int across, int down) {
    const int n = int(((frame % (across * down)) + across * down) % (across * down));
    const double w = 1.0 / across, h = 1.0 / down;
    return {(n % across) * w, (n / across) * h, (n % across + 1) * w, (n / across + 1) * h};
  }
  // Upright, a sheet's cell in it; its alpha the fade at its top and bottom when `fades`.
  void Upright(double x0, double y0, double x1, double y1, const Cell& c = {}, std::array<float, 4> color = kWhite,
               bool fades = false) {
    std::array<float, 4> top = color, bottom = color;
    if (fades) top[3] *= FadeAt(y0), bottom[3] *= FadeAt(y1);
    Quad(At(x0, y0, c.u0, c.v0, top), At(x0, y1, c.u0, c.v1, bottom), At(x1, y1, c.u1, c.v1, bottom),
         At(x1, y0, c.u1, c.v0, top));
  }
  // A particle's: its texture lies on its side.
  void Particle(double x, double y, double w, double h, const std::array<float, 4>& c) {
    Quad(At(x - w / 2, y - h / 2, 0, 0, c), At(x - w / 2, y + h / 2, 1, 0, c), At(x + w / 2, y + h / 2, 1, 1, c),
         At(x + w / 2, y - h / 2, 0, 1, c));
  }

  void Surface(double scroll);
  void Strings();
  void Rails();
  void StarPowerGlow(double time, bool rails);
  void Lines(double time);
  void Buttons(bool raised);
  void Sustains(double time, bool open);
  void Gems(double time);
  void HitEffects(double time);
  void Button(int lane, bool raised);
  void ReadButtons(double time);
  // The loop's notes around `time`, each with its own time.
  template <typename F>
  void EachNote(double from, double to, F&& f) const {
    for (double base = std::floor(from / kSceneLoop) * kSceneLoop; base <= to; base += kSceneLoop) {
      for (const Note& n : kLoop) {
        const double when = base + n.time;
        if (when >= from && when <= to) f(n, when);
      }
    }
  }
  static bool StarPower(double time) {
    return time - std::floor(time / kSceneLoop) * kSceneLoop >= kStarPowerFrom;
  }

  Scene& out_;
  const View& view_;
  const NoteColors& colors_;
  const Effects& effects_;
  const Look& look_;
  const Shape& shape_;
  double s_ = 1, lanes_ = 1, line_ = 655, height_ = 350, far_ = 305, far_width_ = 160, near_width_ = 512;
  double rows_ = 1024, crossing_ = 1.5, fade_ = 30;
  bool star_power_ = false;
  struct {
    bool pressed = false, open = false;
    double rise = 0;  // of the console's 20
  } button_[5];
};

void Builder::Surface(double scroll) {
  const game::HighwayAssets& a = game::kHighwayAssets;
  const float tint = look_.dark ? 0.0f : look_.brightness;
  std::array<float, 4> color{tint, tint, tint, look_.opacity};
  if (star_power_) color[0] = 64.0f / 255.0f, color[1] = color[2] = look_.dark ? 0.0f : 1.0f;
  Begin(Shade::kSurface, false, {kSurface, -1, -1});
  constexpr int kRows = 50, kColumns = 8;
  const double bottom = 720.0, tiles = double(a.tiling) * shape_.length;
  for (int i = 0; i < kRows; ++i) {
    const double y0 = far_ + (bottom - far_) * i / kRows, y1 = far_ + (bottom - far_) * (i + 1) / kRows;
    const double v0 = tiles * RowOf(y0) / rows_ + scroll, v1 = tiles * RowOf(y1) / rows_ + scroll;
    std::array<float, 4> c0 = color, c1 = color;
    c0[3] *= FadeAt(y0), c1[3] *= FadeAt(y1);
    for (int c = 0; c < kColumns; ++c) {
      const double f0 = double(c) / kColumns, f1 = double(c + 1) / kColumns;
      Quad(At(WidthAt(y0) * (f0 - 0.5), y0, f0, v0, c0), At(WidthAt(y1) * (f0 - 0.5), y1, f0, v1, c1),
           At(WidthAt(y1) * (f1 - 0.5), y1, f1, v1, c1), At(WidthAt(y0) * (f1 - 0.5), y0, f1, v0, c0));
    }
  }
}

void Builder::Strings() {
  constexpr float kGrey = 200.0f / 255.0f;
  const std::array<float, 4> c{kGrey, kGrey, kGrey, kGrey};
  const double half = 10.4 * lanes_, tall = 384.0 * s_;
  Begin(Shade::kSprite, false, {kString, -1, -1});
  for (int lane = 4; lane >= 0; --lane) {
    const double angle = std::atan2(LaneX(lane, line_) - LaneX(lane, far_), height_);
    const double cx = std::cos(angle), sx = std::sin(angle), x = LaneX(lane, line_);
    // From its foot at the button, along the lane.
    const double tx = x - sx * tall, ty = line_ - cx * tall;
    Quad(At(tx - cx * half, ty + sx * half, 0, 0, c), At(x - cx * half, line_ + sx * half, 0, 1, c),
         At(x + cx * half, line_ - sx * half, 1, 1, c), At(tx + cx * half, ty - sx * half, 1, 0, c));
  }
}

void Builder::Rails() {
  const double slope = (near_width_ - far_width_) / 2.0;
  const double angle = std::atan2(slope, height_), cx = std::cos(angle), sx = std::sin(angle);
  const double wide = 40.96 * s_, tall = 512.0 * std::hypot(height_, slope) / std::hypot(350.0, 176.0);
  const double foot = far_ + 1.25 * height_, edge = WidthAt(foot) / 2.0;
  Begin(Shade::kSprite, false, {kRail, -1, -1});
  for (int side = 1; side >= -1; side -= 2) {
    // Its inner edge along the side line, 1 px (the right one) or 2 px over it.
    const double over = side > 0 ? 1.0 : 2.0;
    const double ix = side * (edge - cx * over), iy = foot + sx * over;
    const double ox = ix + side * cx * wide, oy = iy - sx * wide;
    const double ux = side * sx * tall, uy = cx * tall;
    Quad(At(ix - ux, iy - uy, 1, 0, kWhite), At(ix, iy, 1, 1, kWhite), At(ox, oy, 0, 1, kWhite),
         At(ox - ux, oy - uy, 0, 0, kWhite));
  }
}

// Star Power's light (guitar_starpower.qb's Create_Highway_Star_Power_Effect and pulse_SP_color): one down the middle,
// under the buttons, and one over each rail, both between a low and a high every half second. The stars that fly off as
// it starts are left out.
void Builder::StarPowerGlow(double time, bool rails) {
  if (!star_power_) return;
  const double since = time - std::floor(time / kSceneLoop) * kSceneLoop - kStarPowerFrom;
  using Rgb = std::array<float, 4>;
  const auto mix = [](const Rgb& a, const Rgb& b, double f) {
    Rgb c;
    for (size_t i = 0; i < 4; ++i) c[i] = float(a[i] + (b[i] - a[i]) * std::clamp(f, 0.0, 1.0));
    return c;
  };
  // From `start` to the low, to the high and back, half a second each.
  constexpr double kPulseFrom = 1.25;
  const auto pulse = [&](const Rgb& start, const Rgb& low, const Rgb& high) {
    const double t = std::max(0.0, since - kPulseFrom) * 2.0;
    if (t < 1.0) return mix(start, low, t);
    const int half = int(t);
    return half % 2 ? mix(low, high, t - half) : mix(high, low, t - half);
  };
  if (!rails) {
    constexpr Rgb kStart{0, 0.784f, 1, 0.502f};
    const Rgb c = since < kPulseFrom ? mix({0, 1, 1, 0}, kStart, (since - 0.25) * 2.0)
                                     : pulse(kStart, {0, 0.784f, 1, 0.125f}, {0, 1, 1, 0.251f});
    const double half = 128.0 * lanes_, top = 0.9 * height_;
    Begin(Shade::kSprite, true, {kSideGlow, -1, -1});
    Upright(-half, top, half, top + 307.2 * s_, {}, c);
    return;
  }
  if (since < kPulseFrom) return;
  const Rgb c = pulse({0, 0, 1, 0}, {0, 1, 1, 0.251f}, {0, 1, 1, 1});
  // Along the rail, from 1.4 of the highway's height above its foot.
  const double angle = std::atan2((near_width_ - far_width_) / 2.0, height_), cx = std::cos(angle), sx = std::sin(angle);
  const double foot = far_ + 1.25 * height_, up = 1.4 * height_, half = 16.0 * s_, tall = 512.0 * s_;
  Begin(Shade::kSprite, true, {kSideGlow, -1, -1});
  for (int side = 1; side >= -1; side -= 2) {
    const double x = side * (WidthAt(foot) / 2.0 - sx * up), y = foot - cx * up;
    const double ix = x - side * cx * half, iy = y + sx * half, ox = x + side * cx * half, oy = y - sx * half;
    const double dx = side * sx * tall, dy = cx * tall;
    Quad(At(ix, iy, 1, 0, c), At(ix + dx, iy + dy, 1, 1, c), At(ox + dx, oy + dy, 0, 1, c), At(ox, oy, 0, 0, c));
  }
}

void Builder::Lines(double time) {
  const double half_beat = kBeat / 2.0;
  for (int64_t n = int64_t(std::floor((time - crossing_ * 0.25) / half_beat)); double(n) * half_beat < time + crossing_;
       ++n) {
    const double row = RowIn(double(n) * half_beat - time, kLineEarly);
    if (row < 0.0 || row >= double(shape_.below.size() - 1)) continue;
    const double y = YOf(row), width = WidthAt(y);
    const double thick = 0.03 * width / look_.width;
    const int in_bar = int(((n % 8) + 8) % 8);
    const int16_t texture = in_bar == 0 ? kLineLarge : in_bar % 2 == 0 ? kLineMedium : kLineSmall;
    Begin(Shade::kSprite, false, {texture, -1, -1});
    Upright(-width / 2, y - thick, width / 2, y, {}, kWhite, true);
  }
}

// The buttons a hit leaves: up 20 px and down again in 0.1 s, up while a note is held, then down until the next note.
void Builder::ReadButtons(double time) {
  const Note* last = nullptr;
  double when = -1e9;
  EachNote(time - 4.0, time, [&](const Note& n, double at) {
    if (at >= when) last = &n, when = at;
  });
  if (!last) return;
  const double since = time - when;
  const double held = last->kind == Kind::kOpen ? 0.0 : last->sustain;  // an open note holds none up
  const double rise = since < held ? 1.0 : std::max(0.0, 1.0 - (since - held) / 0.1);
  for (int lane = 0; lane < 5; ++lane) {
    const bool open = last->kind == Kind::kOpen;
    if (!open && !(last->lanes >> lane & 1)) continue;
    button_[lane].pressed = !open;
    button_[lane].open = open;
    button_[lane].rise = rise;
  }
}

void Builder::Button(int lane, bool raised) {
  const auto& b = button_[lane];
  const int16_t k = int16_t(kButtonShape[lane]);
  const double x = LaneX(lane, line_), half = 51.2 * lanes_, tall = 51.2 * lanes_;
  const double rise = raised ? 20.0 * lanes_ * b.rise : 0.0;
  const Cell cell = lane > 2 ? Cell{1, 0, 0, 1} : Cell{};
  const auto dark = Rgba(colors_.button[size_t(lane)]), lit = Rgba(colors_.lit[size_t(lane)]);
  Begin(Shade::kThreePass, false, {int16_t(kCupBase1 + k), int16_t(kCupHook1 + k), int16_t(kCupRing1 + k)}, kWhite,
        kWhite, dark);
  Upright(x - half, line_ - tall, x + half, line_, cell);
  Begin(Shade::kSprite, false, {kNeck, -1, -1});
  const double foot = line_ - 5.0 * lanes_;
  Upright(x - half / 2, foot - 16.0 * lanes_ - rise, x + half / 2, foot, cell);
  if (b.pressed && !raised) {
    Begin(Shade::kThreePass, false, {int16_t(kDownBase1 + k), int16_t(kCupRing1 + k), int16_t(kDownGlow1 + k)}, kWhite,
          dark, lit);
  } else {
    const auto glow = !raised ? kNone : b.open ? Rgba(colors_.lit[NoteColors::kOpen]) : lit;
    Begin(Shade::kThreePass, false, {int16_t(kCapBase1 + k), int16_t(kCapCollar1 + k), int16_t(kCapGlow1 + k)}, kWhite,
          raised && b.open ? Rgba(colors_.button[NoteColors::kOpen]) : dark, glow);
  }
  Upright(x - half, line_ - tall - rise, x + half, line_ - rise, cell);
  Begin(Shade::kSprite, false, {int16_t(kRing1 + k), -1, -1}, dark);
  Upright(x - half, line_ - tall, x + half, line_, cell);
}

void Builder::Buttons(bool raised) {
  for (int lane = 0; lane < 5; ++lane) {
    if ((button_[lane].rise > 0.0) == raised) Button(lane, raised);
  }
}

void Builder::Sustains(double time, bool open) {
  EachNote(time - 4.0, time + crossing_, [&](const Note& n, double when) {
    if (n.sustain <= 0.0 || (n.kind == Kind::kOpen) != open) return;
    const bool held = time >= when;
    const double end = when + n.sustain;
    if (time >= end) return;
    const double from = std::max(0.0, RowIn(end - time, kTailEarly));
    const double to = held ? RowIn(0.0, kTailEarly) : RowIn(when - time, kHeadEarly);
    if (to <= from) return;
    const bool star = star_power_;
    // Steps of 8 rows, as the game's: the texture's four quarters, then its last row.
    constexpr double kStep = 8.0;
    struct Step {
      double y, v;
    };
    std::vector<Step> steps;
    steps.push_back({YOf(from), 0.0});
    for (double row = (std::floor(from / kStep) + 1.0) * kStep; row < to; row += kStep) {
      steps.push_back({YOf(row), std::min(1.0, (row - from) / (kStep * 4.0))});
    }
    steps.push_back({YOf(to), std::min(1.0, (to - from) / (kStep * 4.0))});
    const double ratio = open ? 0.625 : 0.0625;  // of the highway's width
    for (int lane = 0; lane < (open ? 1 : 5); ++lane) {
      if (!open && !(n.lanes >> lane & 1)) continue;
      const size_t c = open ? size_t(NoteColors::kOpen) : size_t(lane);
      Color color = star ? colors_.star_sustain : colors_.gem[c];
      if (open && !star) color = {color[0] * 1.6f, color[1] * 1.6f, color[2] * 1.6f};
      auto strip = [&](double wide, auto&& u, auto&& vertex) {
        for (size_t i = 0; i + 1 < steps.size(); ++i) {
          const double y0 = steps[i].y, y1 = steps[i + 1].y;
          const double x0 = open ? 0.0 : LaneX(lane, y0), x1 = open ? 0.0 : LaneX(lane, y1);
          const double h0 = WidthAt(y0) * ratio * wide / 2, h1 = WidthAt(y1) * ratio * wide / 2;
          Quad(At(x0 - h0, y0, u(-1), steps[i].v, vertex(i)), At(x1 - h1, y1, u(-1), steps[i + 1].v, vertex(i + 1)),
               At(x1 + h1, y1, u(1), steps[i + 1].v, vertex(i + 1)), At(x0 + h0, y0, u(1), steps[i].v, vertex(i)));
        }
      };
      Begin(Shade::kSprite, open, {open ? kBarWide : kBar, -1, -1}, Rgba(color));
      strip(1.0, [](int side) { return side < 0 ? 0.0 : 1.0; }, [&](size_t i) {
        return std::array<float, 4>{1, 1, 1, FadeAt(steps[i].y)};
      });
      if (!held) continue;
      // Held, a glow around it.
      Begin(Shade::kGlow, true, {-1, -1, -1});
      const Color light = open ? (star ? Color{0.5f, 1, 1} : Color{1, 0.7f, 1}) : color;
      const float most = open ? 0.9f : 1.0f;
      strip(open ? 1.0 : 3.0, [](int side) { return double(side); }, [&](size_t i) {
        return std::array<float, 4>{light[0], light[1], light[2],
                                    float(std::min(1.0, double(i) * 0.2)) * most * FadeAt(steps[i].y)};
      });
    }
  });
}

void Builder::Gems(double time) {
  struct Shown {
    const Note* note;
    double row;
  };
  std::vector<Shown> shown;
  EachNote(time, time + crossing_, [&](const Note& n, double when) {
    const double row = RowIn(when - time, kGemEarly);
    if (row >= 0.0) shown.push_back({&n, row});
  });
  std::sort(shown.begin(), shown.end(), [](const Shown& a, const Shown& b) { return a.row < b.row; });
  const auto shine = int64_t(std::floor(time * 15.0));
  for (const Shown& g : shown) {
    const double y = YOf(g.row);
    if (g.note->kind == Kind::kOpen) {
      const double half = 0.52 * WidthAt(y), tall = half / 4.0;
      Begin(Shade::kThreePass, false, {kOpenBase, kOpenCollar, -1}, Rgba(colors_.rim[NoteColors::kOpen]),
            Rgba(star_power_ ? colors_.star_power : colors_.gem[NoteColors::kOpen]), kNone);
      Upright(-half, y - tall, half, y, {}, kWhite, true);
      Begin(Shade::kSprite, true, {kOpenShine, -1, -1});
      Upright(-half, y - tall, half, y, SheetCell(shine, 2, 8), kWhite, true);
      continue;
    }
    for (int lane = 4; lane >= 0; --lane) {
      if (!(g.note->lanes >> lane & 1)) continue;
      const double x = LaneX(lane, y), half = 0.13 * WidthAt(y);
      const double tall = g.note->star ? half : 2.0 * half;
      const double y0 = y - 0.875 * tall, y1 = y0 + tall;
      const auto color = Rgba(star_power_ ? colors_.star_power : colors_.gem[size_t(lane)]);
      const auto rim = Rgba(star_power_ ? Color{1, 1, 1} : colors_.rim[size_t(lane)]);
      if (g.note->star) {
        const Cell cell = SheetCell(shine, 4, 4);
        // The cap is one picture, not a sheet: the shader takes its place from the cell's.
        Begin(Shade::kStar, false, {kStarBase, kStarCollar, kStarCap}, Rgba(colors_.star_rim), color,
              {float(cell.u0), float(cell.v0), 4.0f, 4.0f});
        Upright(x - half, y0, x + half, y1, cell, kWhite, true);
        Begin(Shade::kSprite, true, {kStarShine, -1, -1}, {1, 1, 1, 0.75f});
        Upright(x - half, y0, x + half, y1, cell, kWhite, true);
        continue;
      }
      if (g.note->kind == Kind::kTap) {
        Begin(Shade::kThreePass, false, {kGemBase, kTapCollar, kGemCap}, rim, kNone, kWhite);
        Upright(x - half, y0, x + half, y1, {}, kWhite, true);
        Begin(Shade::kSprite, true, {kTapCollar, -1, -1}, color);
        Upright(x - half, y0, x + half, y1, {}, kWhite, true);
        continue;
      }
      Begin(Shade::kThreePass, false, {kGemBase, kGemCollar, kGemCap}, rim, color, kWhite);
      Upright(x - half, y0, x + half, y1, {}, kWhite, true);
      Begin(Shade::kSprite, true, {kGemShine, -1, -1}, {1, 1, 1, 0.5f});
      Upright(x - half, y0, x + half, y1, SheetCell(shine, 4, 4), kWhite, true);
      if (g.note->kind == Kind::kHopo) {
        // Its halo, stirred by a volume of noise that moves with time (the shader's third colour).
        Begin(Shade::kFire, true, {kGemHalo, -1, -1}, {2, 1.7f, 1, 1}, {0.1f, 0.5f, 0.1f, 0},
              {0.051f, 0.05f, 0.03f, float(std::fmod(time, 1000.0))});
        Upright(x - half, y0, x + half, y1, {}, kWhite, true);
      }
    }
  }
}

// One of the engine's 2D particle systems: a spark at once and every `rate` seconds while it emits, each going its way
// from a point near the system's, a step every 60th of a second, falling, its size and colour going from one to the
// other.
struct Sparks {
  double rate, life, emits;            // seconds; how long it emits
  double start_radius, radius;         // from the system's point, along its way
  double spread;                       // degrees around straight up
  double velocity, fall;               // pixels a step; what each second adds to the downward one
  double w0, h0, w1, h1;               // pixels
  std::array<float, 4> from, to;       // 0-1
};

void Builder::HitEffects(double time) {
  auto sparks = [&](const Sparks& p, int16_t texture, double x, double y, double since, uint32_t seed, double size) {
    bool begun = false;
    if (since < 0.0) return;
    const int last = int(std::min(since, p.emits) / p.rate);
    for (int i = std::max(0, int((since - p.life) / p.rate)); i <= last; ++i) {
      const double age = since - i * p.rate;
      if (age < 0.0 || age >= p.life) continue;
      const uint32_t id = seed * 131 + uint32_t(i) * 7;
      const double way = (Chance(id) - 0.5) * p.spread * kPi / 180.0;
      const double step = age * 60.0, out = p.start_radius + Chance(id + 1) * p.radius + p.velocity * step;
      const double f = age / p.life, w = p.w0 + (p.w1 - p.w0) * f, h = p.h0 + (p.h1 - p.h0) * f;
      std::array<float, 4> c;
      for (size_t k = 0; k < 4; ++k) c[k] = float(p.from[k] + (p.to[k] - p.from[k]) * f);
      if (!begun) Begin(Shade::kSprite, true, {texture, -1, -1});
      begun = true;
      const double drop = p.fall / 60.0 * step * std::max(0.0, step - 1.0) / 2.0;
      Particle(x + std::sin(way) * out * size, y + (drop - std::cos(way) * out) * size, w * size, h * size, c);
    }
  };
  EachNote(time - 2.0, time, [&](const Note& n, double when) {
    const double since = time - when;
    const bool star = StarPower(when);
    const uint32_t seed = uint32_t(int64_t(when * 64.0));
    if (n.kind == Kind::kOpen) {
      // Two pictures as wide as the highway and wider, short and then taller (guitarevent_kick_drum_hit_note).
      const double y = line_ - 25.0 * s_, wide = 512.0 * lanes_, tall = s_;
      const std::array<float, 4> a0 = star ? std::array<float, 4>{0.784f, 1, 1, 1} : std::array<float, 4>{1, 0.502f, 0, 1};
      const std::array<float, 4> a1 = star ? std::array<float, 4>{0, 0.502f, 0.502f, 0} : kNone;
      const std::array<float, 4> b0 = star ? a0 : std::array<float, 4>{1, 0.784f, 0.502f, 1};
      const std::array<float, 4> b1 = star ? a1 : std::array<float, 4>{1, 0.392f, 0, 0};
      // From 0.075 s after the hit, gone 11 frames after it.
      constexpr double kFrom = 0.075, kShown = 0.19;
      if (effects_.open_note && since < kShown) {
        sparks({1.0, 0.1, 0.0, 0, 0, 0, 0.25, 0, wide, 64 * tall, wide * 1.4375, 96 * tall, a0,
                {(a0[0] + a1[0]) / 2, (a0[1] + a1[1]) / 2, (a0[2] + a1[2]) / 2, (a0[3] + a1[3]) / 2}},
               kWaveRing, 0, y, since - kFrom, seed, 1.0);
        sparks({1.0, 0.1, 0.0, 0, 0, 0, 0.25, 0, wide, 76.8 * tall, wide, 166.4 * tall, b0,
                {(b0[0] + b1[0]) / 2, (b0[1] + b1[1]) / 2, (b0[2] + b1[2]) / 2, (b0[3] + b1[3]) / 2}},
               kWave, 0, y, since - kFrom, seed, 1.0);
      }
      if (n.sustain > 0.0 && effects_.sustain) {
        const std::array<float, 4> c0 = star ? std::array<float, 4>{0.502f, 1, 1, 1} : std::array<float, 4>{1, 0.502f, 1, 1};
        const std::array<float, 4> c1 = star ? std::array<float, 4>{0, 0.502f, 0.502f, 0} : std::array<float, 4>{1, 0, 1, 0};
        sparks({0.1, 0.2, n.sustain, 0, 0, 0, 0.25, 0, wide, 76.8 * tall, wide, 256 * tall, c0, c1}, kWave, 0, y, since,
               seed + 1, 1.0);
      }
      return;
    }
    for (int lane = 0; lane < 5; ++lane) {
      if (!(n.lanes >> lane & 1)) continue;
      const double x = LaneX(lane, line_);
      if (star ? effects_.star_power : effects_.hit) {
        constexpr std::array<float, 4> kOrange{1, 0.502f, 0.251f, 0.784f}, kOrangeEnd{1, 0.502f, 0, 0};
        constexpr std::array<float, 4> kBlue{0.502f, 1, 1, 0.784f}, kBlueEnd{0.502f, 1, 1, 0};
        sparks({2.0 / 60.0, 0.5, 0.05, 30, 12, 40, 12, 100, 128, 192, 1.92, 3.84, star ? kBlue : kOrange,
                star ? kBlueEnd : kOrangeEnd},
               kSpark, x, line_ + 35.0 * lanes_, since, seed + uint32_t(lane), lanes_);
        // The flame, a sheet of 16 pictures at 60 a second, the first 14 seen.
        const auto frame = int64_t(std::floor(since * 60.0));
        if (frame >= 0 && frame < 14) {
          Begin(Shade::kSprite, true, {kFlame, -1, -1}, Rgba(star ? colors_.flash_star_power : colors_.flash));
          const double half = 96.0 * lanes_, bottom = line_ + 25.0 * lanes_;
          Upright(x - half, bottom - 2 * half, x + half, bottom, SheetCell(frame, 4, 4));
        }
      }
      if (n.sustain > 0.0 && effects_.sustain) {
        sparks({0.02, 0.5, n.sustain, 0, 1, 160, 10, 50, 128, 128, 64, 64, {1, 0.502f, 0, 1}, {1, 0, 0, 0}}, kSpark, x,
               line_ - 30.0 * lanes_, since, seed + 40 + uint32_t(lane), lanes_);
        if (since < n.sustain) {
          Begin(Shade::kSprite, true, {kHold, -1, -1});
          const double half = 64.0 * lanes_;
          Upright(x - half, line_ - 2 * half, x + half, line_, SheetCell(int64_t(std::floor(since * 30.0)), 4, 4));
        }
      }
    }
  });
}

void Builder::Build(double time, double scroll) {
  star_power_ = StarPower(time);
  ReadButtons(time);
  // The surface moves with the notes: a.tiling textures (times the length) in a crossing.
  const double tiles = double(game::kHighwayAssets.tiling) * shape_.length;
  Surface(scroll >= 0.0 ? scroll : 1.0 - std::fmod(time * tiles / crossing_, 1.0));
  Strings();
  Sustains(time, true);
  Rails();
  Lines(time);
  StarPowerGlow(time, false);
  Buttons(false);
  Sustains(time, false);
  Gems(time);
  StarPowerGlow(time, true);
  Buttons(true);
  HitEffects(time);
}

}  // namespace

void BuildScene(Scene& out, const View& view, const Look& look, const NoteColors& colors, const Effects& effects,
                double time, double scroll) {
  out.vertices.clear();
  out.batches.clear();
  Builder(out, view, look, colors, effects).Build(time, scroll);
}

}  // namespace launcher::highway
