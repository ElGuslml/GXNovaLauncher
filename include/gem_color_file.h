// A gem colour profile's file (gem_color_profile.h): TOML with the profile's name and its colours as [red, green, blue]
// or [red, green, blue, alpha]. Read and written by the launcher, read by the game.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>

#if __has_include(<toml++/toml.hpp>)
#include <toml++/toml.hpp>
#else
#include <toml.hpp>
#endif

#include "gem_color_profile.h"

namespace gem_colors {

inline std::optional<Color> ReadColor(const toml::node* node) {
  const toml::array* values = node ? node->as_array() : nullptr;
  if (!values || values->size() < 3) return std::nullopt;
  float v[4] = {0, 0, 0, 1};
  for (size_t i = 0; i < std::min<size_t>(values->size(), 4); ++i) {
    const std::optional<double> number = (*values)[i].value<double>();
    if (!number || !std::isfinite(*number)) return std::nullopt;
    v[i] = float(std::clamp(*number, 0.0, i < 3 ? double(kBrightest) : 1.0));
  }
  return Color{v[0], v[1], v[2], v[3]};
}

// A profile from its text; none when it is not TOML.
inline std::optional<Profile> Parse(std::string_view text) {
  toml::table file;
  try {
    file = toml::parse(text);
  } catch (const toml::parse_error&) {
    return std::nullopt;
  }
  Profile p;
  p.name = file["name"].value_or(std::string());
  const auto take = [](auto&& view, Color& into) {
    if (const std::optional<Color> c = ReadColor(view.node())) into = *c;
  };
  for (size_t i = 0; i < kLanes; ++i) {
    LaneChoice& lane = p.lanes[i];
    take(file["gems"][kLaneKeys[i]], lane.gem);
    take(file["rims"][kLaneKeys[i]], lane.rim);
    const std::optional<Color> rest = ReadColor(file["buttons"][kLaneKeys[i]]["rest"].node());
    const std::optional<Color> lit = ReadColor(file["buttons"][kLaneKeys[i]]["lit"].node());
    if (rest) {
      lane.follows = false;
      lane.button = *rest;
      lane.lit = lit ? *lit : Times(*rest, 2.0f);
    }
  }
  take(file["stars"]["edge"], p.star);
  take(file["stars"]["star_power"], p.star_power);
  take(file["effects"]["flame"], p.flame);
  take(file["effects"]["flame_star_power"], p.flame_star_power);
  take(file["effects"]["sparks"], p.sparks);
  return p;
}

inline std::optional<Profile> Read(const std::filesystem::path& path) {
  std::error_code ec;
  const uintmax_t size = std::filesystem::file_size(path, ec);
  if (ec || size > 64 * 1024) return std::nullopt;  // a profile is one or two kilobytes
  std::ifstream file(path, std::ios::binary);
  std::string text(size_t(size), '\0');
  if (!file.read(text.data(), std::streamsize(size))) return std::nullopt;
  if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
  return Parse(text);
}

inline std::string Text(const Profile& p) {
  const auto color = [](const Color& c) {
    return c.a < 0.999f ? std::format("[{:.4g}, {:.4g}, {:.4g}, {:.4g}]", c.r, c.g, c.b, c.a)
                        : std::format("[{:.4g}, {:.4g}, {:.4g}]", c.r, c.g, c.b);
  };
  std::string name;
  for (const char ch : p.name) {
    if (ch == '"' || ch == '\\') name += '\\';
    if (static_cast<unsigned char>(ch) >= 0x20) name += ch;
  }
  std::string s = "# Colours of the notes: red, green and blue from 0 to 1 (above 1 they glow).\nname = \"" + name +
                  "\"\nversion = 1\n\n[gems]\n";
  for (size_t i = 0; i < kLanes; ++i) s += std::string(kLaneKeys[i]) + " = " + color(p.lanes[i].gem) + "\n";
  s += "\n[rims]\n";
  for (size_t i = 0; i < kLanes; ++i) s += std::string(kLaneKeys[i]) + " = " + color(p.lanes[i].rim) + "\n";
  s += "\n[buttons]  # the strike line's; one left out takes its gem's colour\n";
  for (size_t i = 0; i < kLanes; ++i) {
    const LaneChoice& lane = p.lanes[i];
    if (lane.follows) continue;
    s += std::string(kLaneKeys[i]) + " = { rest = " + color(lane.button) + ", lit = " + color(lane.lit) + " }\n";
  }
  s += "\n[stars]\nedge = " + color(p.star) + "\nstar_power = " + color(p.star_power) + "\n";
  s += "\n[effects]\nflame = " + color(p.flame) + "\nflame_star_power = " + color(p.flame_star_power) +
       "\nsparks = " + color(p.sparks) + "\n";
  return s;
}

}  // namespace gem_colors
