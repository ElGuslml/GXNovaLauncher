// The colours of the note highway's gems (Customize > Highway > Gem colours), shared by the launcher, which edits and
// previews them, and the game, which writes them into its scripts' colour sets: what a profile chooses, every colour
// that follows from it (gem_color_file.h: its file).
//
// A profile is a file of its own in the game's user data folder (GemColors\<name>.toml), so that players can pass them
// around. Colours are the engine's: red, green and blue from 0 to 1, above 1 a glow. What a file leaves out is the
// game's, and what a profile leaves as the game's keeps every one of the game's own values, those a rule would only come
// near to.
//
// For Guitar Hero 5's engine (Guitar Hero 5, Band Hero, Warriors of Rock): guitar_material.qb's colour sets.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>

namespace gem_colors {

struct Color {
  float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
};

inline constexpr float kBrightest = 4.0f;  // the disc's brightest set has a 4

enum Lane : int { kGreen, kRed, kYellow, kBlue, kOrange, kOpen, kLanes };
inline constexpr const char* kLaneKeys[kLanes] = {"green", "red", "yellow", "blue", "orange", "open"};
// The names of the scripts' globals of a lane: col_<name>, col_base_<name>, col_now_<name>_dark, col_now_<name>_brite.
inline constexpr const char* kLaneGlobals[kLanes] = {"green", "red", "yellow", "blue", "orange", "purple"};

// --- What a profile chooses ---

struct LaneChoice {
  Color gem;                // the gem's colour, and its sustain's
  Color rim{1, 1, 1};       // the metal around it
  bool follows = true;      // the strike line's button takes the gem's colour; else its own, at rest and lit
  Color button, lit;
};

struct Profile {
  std::string name;
  std::array<LaneChoice, kLanes> lanes{{{{0, 1, 0}},
                                        {{1.2f, 0, 0}},
                                        {{1.15f, 1, 0}},
                                        {{0, 0.6f, 1.5f}},
                                        {{1.3f, 0.7f, 0}},
                                        {{0.5f, 0, 0.75f}}}};
  Color star{0, 1, 1};              // a star gem's edge
  Color star_power{0, 1, 1};        // while Star Power is on: the gems, their sustains and the highway's light
  Color flame{1, 0.75f, 0.4f};      // a hit's
  Color flame_star_power{0, 1, 1};  // the same in Star Power
  Color sparks{1, 0.5f, 0.25f};     // a hit's and a sustain's
};

inline bool Same(const Color& a, const Color& b) {
  constexpr float kNear = 0.004f;
  return std::abs(a.r - b.r) < kNear && std::abs(a.g - b.g) < kNear && std::abs(a.b - b.b) < kNear &&
         std::abs(a.a - b.a) < kNear;
}

// --- Every colour that follows from it ---

// A particle's colour from its start to its end.
struct Fade {
  Color from, to;
};

struct Colors {
  std::array<Color, kLanes> gem, rim;
  std::array<Color, kLanes> button, lit;  // the strike line's buttons, at rest and lit
  Color star_rim;                         // a star gem's edge
  Color star_power;                       // the gems in Star Power
  Color star_sustain;                     // the sustains in Star Power
  Color open_sustain, open_glow;          // an open note's sustain, and the glow over it while it is held
  Color open_glow_star_power;
  Color surface;                          // the highway's tint in Star Power
  Color light, light_low, light_far;      // Star Power's over the rails and the highway: high, low and as it comes
  Color flash, flash_star_power;          // a hit's flame
  Color hold;                             // the tint of a sustain's flame, whose picture has its own colours
  Fade sparks, sparks_star_power, sparks_sustain;
  Fade wave_ring, wave, wave_star_power;  // an open note's
  Fade wave_held, wave_held_star_power;   // a held open note's
  // Whether the profile has its own colour for the open note (the game's wave differs by instrument) and Star Power.
  bool own_open = false, own_star_power = false;
};

inline Color Mix(const Color& a, const Color& b, float f) {
  return {a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, a.a + (b.a - a.a) * f};
}
inline Color Times(const Color& c, float f) { return {c.r * f, c.g * f, c.b * f, c.a}; }
inline Color WithAlpha(Color c, float a) {
  c.a = a;
  return c;
}
// Without its glow: its largest component 1 at most, opaque.
inline Color Plain(const Color& c) {
  const float most = std::max({c.r, c.g, c.b, 1.0f});
  return {c.r / most, c.g / most, c.b / most, 1.0f};
}

inline Colors Resolve(const Profile& p) {
  static const Profile game;
  constexpr Color kWhite{1, 1, 1, 1};
  // guitar_material.qb's standard_gems: the buttons, at rest and lit.
  constexpr Color kButton[kLanes] = {{0, 1, 0}, {1, 0, 0}, {1.1f, 1, 0}, {0, 0.5f, 1}, {1, 0.5f, 0}, {0.5f, 0, 1}};
  constexpr Color kLit[kLanes] = {{0, 2, 0}, {2, 0, 0}, {2.2f, 2, 0}, {0, 1, 3}, {2, 1, 0}, {2, 1.5f, 1}};
  Colors c;
  for (size_t i = 0; i < kLanes; ++i) {
    const LaneChoice& lane = p.lanes[i];
    c.gem[i] = lane.gem;
    c.rim[i] = lane.rim;
    if (!lane.follows) {
      c.button[i] = lane.button;
      c.lit[i] = lane.lit;
    } else if (Same(lane.gem, game.lanes[i].gem)) {
      c.button[i] = kButton[i];
      c.lit[i] = kLit[i];
    } else {
      c.button[i] = Plain(lane.gem);
      c.lit[i] = Times(c.button[i], 2.0f);
    }
  }
  c.star_rim = p.star;
  c.star_power = p.star_power;
  c.flash = p.flame;
  c.flash_star_power = p.flame_star_power;
  // Star Power: standard_stars' sustain, guitar_starpower.qb's lights.
  c.own_star_power = !Same(p.star_power, game.star_power);
  const Color power = Plain(p.star_power);
  c.star_sustain = c.own_star_power ? Times(power, 1.3f) : Color{0, 1.2f, 1.4f};
  c.open_glow_star_power = c.own_star_power ? Mix(power, kWhite, 0.5f) : Color{0.7f, 1, 1};
  c.surface = c.own_star_power ? Mix(power, kWhite, 0.251f) : Color{0.251f, 1, 1};
  c.light = power;
  c.light_low = c.own_star_power ? power : Color{0, 0.784f, 1};
  c.light_far = c.own_star_power ? Times(power, 0.5f) : Color{0, 0, 1};
  c.hold = Same(p.flame, game.flame) ? kWhite : Plain(p.flame);
  // The sparks: guitar_events.qb's hit_particle_params, star_hit_particle_params and whammy_particle_params.
  if (Same(p.sparks, game.sparks)) {
    c.sparks = {{1, 0.502f, 0.251f, 0.784f}, {1, 0.502f, 0, 0}};
    c.sparks_sustain = {{1, 0.502f, 0, 1}, {1, 0, 0, 0}};
  } else {
    const Color s = Plain(p.sparks);
    c.sparks = {WithAlpha(s, 0.784f), WithAlpha(s, 0)};
    c.sparks_sustain = {s, WithAlpha(Times(s, 0.6f), 0)};
  }
  const Color bright = Mix(kWhite, Plain(p.flame_star_power), 0.498f);
  c.sparks_star_power = {WithAlpha(bright, 0.784f), WithAlpha(bright, 0)};
  // An open note's wave: guitarevent_kick_drum_hit_note's, a guitar's; held, guitarevent_open_note_sustain's.
  const auto wave = [&](const Color& of, float white) {
    const Color plain = Plain(of);
    return Fade{Mix(plain, kWhite, white), WithAlpha(Times(plain, 0.502f), 0)};
  };
  const Color open = p.lanes[kOpen].gem;
  c.own_open = !Same(open, game.lanes[kOpen].gem);
  if (c.own_open) {
    c.open_sustain = Times(Plain(open), 1.2f);
    c.open_glow = Mix(Plain(open), kWhite, 0.6f);
    c.wave_ring = c.wave = c.wave_held = wave(open, 0.502f);
  } else {
    c.open_sustain = {0.8f, 0, 1.2f};
    c.open_glow = {1, 0.7f, 1};
    c.wave_ring = {{1, 0.502f, 0, 1}, {0, 0, 0, 0}};
    c.wave = {{1, 0.784f, 0.502f, 1}, {1, 0.392f, 0, 0}};
    c.wave_held = {{1, 0.502f, 1, 1}, {1, 0, 1, 0}};
  }
  c.wave_star_power = wave(p.star_power, 0.784f);
  c.wave_held_star_power = wave(p.star_power, 0.502f);
  return c;
}

// --- The game's other colour sets ---

// guitar_material.qb has twelve more sets of gems that the game never chooses. Their names here are the option's value
// ("<pink>"); their colours are read from the player's own copy (Preset).
struct PresetSet {
  const char* id;     // the option's value, between < and >
  const char* gems;   // the set's global
  const char* fx;     // its effects', or null: the game's
  const char* stars;  // its stars', or null
};
inline constexpr PresetSet kPresets[] = {
    {"pink", "pink_gems", "pink_fx", nullptr},
    {"pastel", "pastel_gems", nullptr, nullptr},
    {"dark", "dark_gems", nullptr, nullptr},
    {"outline", "outline_gems", nullptr, nullptr},
    {"black", "black_gems", nullptr, nullptr},
    {"stealth", "stealth_gems", "stealth_fx", nullptr},
    {"gold", "solid_gold_gems", nullptr, "gold_stars"},
    {"platinum", "platinum_gems", nullptr, nullptr},
    {"diabolic", "diabolic_gems", "diabolic_fx", nullptr},
    {"toxic", "toxic_waste_gems", "toxic_waste_fx", nullptr},
    {"glory", "old_glory_gems", "old_glory_fx", nullptr},
    {"eggs", "eggs_n_bacon_gems", "eggs_n_bacon_fx", nullptr},
};

inline const PresetSet* FindPreset(std::string_view choice) {
  if (choice.size() < 3 || choice.front() != '<' || choice.back() != '>') return nullptr;
  for (const PresetSet& p : kPresets) {
    if (choice.substr(1, choice.size() - 2) == p.id) return &p;
  }
  return nullptr;
}

// A set as a profile. `read`: (a set's global, an element's name) -> std::optional<Color>.
template <typename Read>
std::optional<Profile> Preset(const PresetSet& set, Read&& read) {
  Profile p;
  for (size_t i = 0; i < kLanes; ++i) {
    const std::string lane = kLaneGlobals[i];
    const std::optional<Color> gem = read(set.gems, "col_" + lane), rim = read(set.gems, "col_base_" + lane);
    const std::optional<Color> button = read(set.gems, "col_now_" + lane + "_dark");
    const std::optional<Color> lit = read(set.gems, "col_now_" + lane + "_brite");
    if (!gem || !rim || !button || !lit) return std::nullopt;
    p.lanes[i] = {*gem, *rim, false, *button, *lit};
  }
  if (set.fx) {
    if (const std::optional<Color> hit = read(set.fx, "col_hit_orange")) p.flame = p.sparks = *hit;
    if (const std::optional<Color> hit = read(set.fx, "col_hit_blue")) p.flame_star_power = *hit;
  }
  if (set.stars) {
    if (const std::optional<Color> star = read(set.stars, "col_base_star")) p.star = *star;
  }
  return p;
}

// A profile's files (gem_color_file.h).
inline constexpr const char* kFolder = "GemColors";  // in the game's user data folder
inline constexpr size_t kNameLength = 40;            // characters of a profile's name

}  // namespace gem_colors
