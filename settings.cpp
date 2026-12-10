// The launcher's settings (settings.h).

#include "settings.h"
#include "character_import.h"
#include "dlc.h"
#include "texts.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi.h>
#include <shellscalingapi.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>

namespace launcher {

const BindInfo kBinds[int(Bind::kCount)] = {
    {"keybind_lstick_up", "W"},
    {"keybind_lstick_down", "S"},
    {"keybind_lstick_left", "A"},
    {"keybind_lstick_right", "D"},
    {"keybind_lstick_press", "F"},
    {"keybind_rstick_up", "Up"},
    {"keybind_rstick_down", "Down"},
    {"keybind_rstick_left", "Left"},
    {"keybind_rstick_right", "Right"},
    {"keybind_rstick_press", "K"},
    {"keybind_a", "Semicolon,Space"},
    {"keybind_b", "Quote,Backspace"},
    {"keybind_x", "L"},
    {"keybind_y", "P"},
    {"keybind_left_shoulder", "1"},
    {"keybind_right_shoulder", "3"},
    {"keybind_left_trigger", "Q,I"},
    {"keybind_right_trigger", "E,O"},
    {"keybind_dpad_up", "Shift+Up"},
    {"keybind_dpad_down", "Shift+Down"},
    {"keybind_dpad_left", "Shift+Left"},
    {"keybind_dpad_right", "Shift+Right"},
    {"keybind_start", "X,Return"},
    {"keybind_back", "Z,Tab"},
};

namespace {

// The game's switches and rows with several values of these groups back to their defaults.
void ResetToggles(Options& o, std::initializer_list<game::ToggleGroup> groups) {
  for (size_t i = 0; i < game::kToggles.size(); ++i) {
    if (std::find(groups.begin(), groups.end(), game::kToggles[i].group) != groups.end()) {
      o.toggles[i] = game::kToggles[i].default_value;
    }
  }
  const std::array<int, game::kChoices.size()> defaults = DefaultChoices();
  for (size_t i = 0; i < game::kChoices.size(); ++i) {
    if (std::find(groups.begin(), groups.end(), game::kChoices[i].group) != groups.end()) {
      o.choices[i] = defaults[i];
    }
  }
}

}  // namespace

void ResetDisplay(Options& o) {
  Options defaults;
  o.monitor = defaults.monitor;
  o.display = defaults.display;
  o.window = defaults.window;
  o.native_aspect = defaults.native_aspect;
  o.frame_rate = defaults.frame_rate;
  o.vsync = defaults.vsync;
  ResetToggles(o, {game::ToggleGroup::kSmoothness});
}

void ResetGraphics(Options& o) {
  Options defaults;
  o.native = defaults.native;
  o.vulkan = defaults.vulkan;
  o.gpu_adapter = defaults.gpu_adapter;
  o.upscaler = defaults.upscaler;
  o.upscale_quality = defaults.upscale_quality;
  o.dlss_model = defaults.dlss_model;
  o.frame_generation = defaults.frame_generation;
  o.native_height = defaults.native_height;
  o.lower_scene = defaults.lower_scene;
  o.scale = defaults.scale;
  o.no_msaa = defaults.no_msaa;
  o.native_aa = defaults.native_aa;
  o.sharpness = defaults.sharpness;
  o.anisotropic = defaults.anisotropic;
  o.shadow_quality = defaults.shadow_quality;
  o.ambient_occlusion = defaults.ambient_occlusion;
  o.texture_detail = defaults.texture_detail;
  o.upscaler_texture_detail = defaults.upscaler_texture_detail;
  ResetToggles(o, {game::ToggleGroup::kUpscaling});
}

void ResetEffects(Options& o) { ResetToggles(o, {game::ToggleGroup::kScreenEffects}); }

void ResetGame(Options& o) {
  Options defaults;
  o.launcher_language = defaults.launcher_language;
  o.language = SystemGameLanguage();
  ResetToggles(o, {game::ToggleGroup::kStart, game::ToggleGroup::kGame});
}

void ResetModsHighway(Options& o) {
  Options defaults;
  o.highway_folder = o.highway_default_folder;
  o.highway_image = defaults.highway_image;
  o.highway_random_favorites = defaults.highway_random_favorites;
  o.highway_dim = defaults.highway_dim;
  ResetToggles(o, {game::ToggleGroup::kModsHighway, game::ToggleGroup::kModsHighwayLook,
                   game::ToggleGroup::kModsNoteEffects});
}

void ResetModsStage(Options& o) { ResetToggles(o, {game::ToggleGroup::kModsStage, game::ToggleGroup::kModsVenues}); }

void ResetModsGameplay(Options& o) { ResetToggles(o, {game::ToggleGroup::kModsGameplay}); }

void ResetModsSound(Options& o) { ResetToggles(o, {game::ToggleGroup::kModsSound}); }

void ResetModsTools(Options& o) {
  Options defaults;
  o.debug_hotkeys = defaults.debug_hotkeys;
  ResetToggles(o, {game::ToggleGroup::kModsTools});
}

namespace {

// File names compared as Windows does, ASCII letters in any case.
bool SameName(std::string_view a, std::string_view b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
         });
}

std::vector<std::string> SplitList(std::string_view s, char separator) {
  std::vector<std::string> out;
  size_t start = 0;
  while (start <= s.size()) {
    size_t end = s.find(separator, start);
    if (end == std::string_view::npos) end = s.size();
    if (end > start) out.emplace_back(s.substr(start, end - start));
    start = end + 1;
  }
  return out;
}

std::string JoinList(const std::vector<std::string>& items) {
  std::string out;
  for (const std::string& item : items) {
    if (!out.empty()) out += '|';
    out += item;
  }
  return out;
}

}  // namespace

std::string HighwayImageDim(const Options& o, std::string_view name) {
  for (const auto& [file, value] : o.highway_image_dims) {
    if (SameName(file, name)) return value;
  }
  return {};
}

void SetHighwayImageDim(Options& o, std::string_view name, std::string_view value) {
  auto& dims = o.highway_image_dims;
  dims.erase(std::remove_if(dims.begin(), dims.end(), [&](const auto& d) { return SameName(d.first, name); }),
             dims.end());
  if (!value.empty()) dims.emplace_back(std::string(name), std::string(value));
}

bool IsHighwayFavorite(const Options& o, std::string_view name) {
  return std::any_of(o.highway_favorites.begin(), o.highway_favorites.end(),
                     [&](const std::string& f) { return SameName(f, name); });
}

void ToggleHighwayFavorite(Options& o, std::string_view name) {
  auto& favorites = o.highway_favorites;
  auto it = std::find_if(favorites.begin(), favorites.end(), [&](const std::string& f) { return SameName(f, name); });
  if (it != favorites.end()) {
    favorites.erase(it);
  } else {
    favorites.emplace_back(name);
  }
}

void AddHighwayRecent(Options& o, std::string_view name) {
  auto& recent = o.highway_recent;
  recent.erase(std::remove_if(recent.begin(), recent.end(), [&](const std::string& r) { return SameName(r, name); }),
               recent.end());
  recent.insert(recent.begin(), std::string(name));
  if (recent.size() > kHighwayRecentCount) recent.resize(kHighwayRecentCount);
}

void ResetAudio(Options& o) {
  Options defaults;
  o.audio_device = defaults.audio_device;
  o.audio_channels = defaults.audio_channels;
  o.audio_volume = defaults.audio_volume;
  o.audio_mute_unfocused = defaults.audio_mute_unfocused;
  o.audio_exclusive = defaults.audio_exclusive;
}

// The friend's address is kept: typed once, it is there when online play is turned on again.
void ResetOnline(Options& o) {
  Options defaults;
  o.online = defaults.online;
  o.online_join = defaults.online_join;
  o.online_port = defaults.online_port;
  o.online_steam = defaults.online_steam;
}

int OnlinePortOf(std::string_view text) {
  while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
  while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
  if (text.empty() || text.size() > 5) return 0;
  int port = 0;
  for (char c : text) {
    if (c < '0' || c > '9') return 0;
    port = port * 10 + (c - '0');
  }
  return port >= 1024 && port <= 65535 ? port : 0;
}

std::string OnlineEndpoint(std::string_view text, int default_port) {
  while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
  while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
  // a.b.c.d, then :port or nothing: the SDK's Endpoint::Parse.
  int parts[4] = {};
  size_t part = 0;
  bool digit = false;
  size_t i = 0;
  for (; i < text.size(); ++i) {
    char c = text[i];
    if (c >= '0' && c <= '9') {
      parts[part] = parts[part] * 10 + (c - '0');
      if (parts[part] > 255) return {};
      digit = true;
    } else if (c == '.' && digit && part < 3) {
      ++part;
      digit = false;
    } else if (c == ':' && digit && part == 3) {
      break;
    } else {
      return {};
    }
  }
  if (part != 3 || !digit) return {};
  int port = default_port;
  if (i < text.size()) {
    // A port of its own: any the SDK takes (1-65535); the friend's may be under 1024.
    std::string_view rest = text.substr(i + 1);
    if (rest.empty() || rest.size() > 5) return {};
    port = 0;
    for (char c : rest) {
      if (c < '0' || c > '9') return {};
      port = port * 10 + (c - '0');
    }
    if (port < 1 || port > 65535) return {};
  }
  return std::to_string(parts[0]) + "." + std::to_string(parts[1]) + "." + std::to_string(parts[2]) + "." +
         std::to_string(parts[3]) + ":" + std::to_string(port);
}

std::vector<GpuAdapter> EnumerateGpus() {
  std::vector<GpuAdapter> gpus;
  IDXGIFactory1* factory = nullptr;
  if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) {
    return gpus;
  }
  IDXGIAdapter1* adapter = nullptr;
  for (UINT i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; ++i) {
    DXGI_ADAPTER_DESC1 desc;
    if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
      char id[16];
      std::snprintf(id, sizeof(id), "%04X:%04X", desc.VendorId, desc.DeviceId);
      // One row per card (Windows can list one twice).
      if (std::none_of(gpus.begin(), gpus.end(), [&](const GpuAdapter& g) { return g.id == id; })) {
        char name[256] = {};
        WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, int(sizeof(name)) - 1, nullptr, nullptr);
        gpus.push_back({name, id});
      }
    }
    adapter->Release();
  }
  factory->Release();
  return gpus;
}

std::vector<game::FrameRate> FrameRates([[maybe_unused]] const Monitor& monitor, [[maybe_unused]] bool any) {
  return std::vector<game::FrameRate>(game::kFrameRates.begin(), game::kFrameRates.end());
}

int SystemGameLanguage() {
  if (game::kLanguages.empty()) {
    return 0;
  }
  uint32_t id = 1;
  switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
    case LANG_JAPANESE: id = 2; break;
    case LANG_GERMAN: id = 3; break;
    case LANG_FRENCH: id = 4; break;
    case LANG_SPANISH: id = 5; break;
    case LANG_ITALIAN: id = 6; break;
    case LANG_KOREAN: id = 7; break;
    case LANG_CHINESE:
      id = SUBLANGID(GetUserDefaultUILanguage()) == SUBLANG_CHINESE_SIMPLIFIED ? 10 : 8;
      break;
    case LANG_PORTUGUESE: id = 9; break;
    case LANG_POLISH: id = 11; break;
    case LANG_RUSSIAN: id = 12; break;
    default: break;
  }
  // The user's locale ("es-MX") picks between two versions of the language.
  wchar_t wide[LOCALE_NAME_MAX_LENGTH] = {};
  GetUserDefaultLocaleName(wide, LOCALE_NAME_MAX_LENGTH);
  std::string locale;
  for (const wchar_t* c = wide; *c; ++c) locale += char(*c);
  // The longest `locales` prefix that matches wins; an entry without one comes next, then one whose prefix does not
  // match (the first of those).
  int best = -1;
  int best_score = 0;
  for (size_t i = 0; i < game::kLanguages.size(); ++i) {
    const game::Language& l = game::kLanguages[i];
    if (l.id != id) continue;
    int score = !l.locales ? 0 : locale.rfind(l.locales, 0) == 0 ? int(std::strlen(l.locales)) : -1;
    if (best < 0 || score > best_score) {
      best = int(i);
      best_score = score;
    }
  }
  if (best >= 0) {
    return best;
  }
  // English, or the first.
  for (size_t i = 0; i < game::kLanguages.size(); ++i) {
    if (game::kLanguages[i].id == 1) return int(i);
  }
  return 0;
}

// A control's keys by default: the game's (game::kKeyboardDefaults), else the SDK's.
const char* DefaultKeys(int bind) {
  for (const game::KeyDefault& d : game::kKeyboardDefaults) {
    if (std::string_view(d.cvar) == kBinds[bind].cvar) return d.keys;
  }
  return kBinds[bind].sdk_default;
}

// A drum key by default: the kit's (game::kDrumKeyboardDefaults), else the guitar's (DefaultKeys).
const char* DefaultDrumKeys(int bind, bool four_lanes) {
  if constexpr (game::kHasDrums) {
    const auto& defaults = four_lanes ? game::kDrumKeyboardDefaultsFourLanes : game::kDrumKeyboardDefaults;
    for (const game::KeyDefault& d : defaults) {
      if (std::string_view(d.cvar) == kBinds[bind].cvar) return d.keys;
    }
  }
  return DefaultKeys(bind);
}

void ResetDrumKeys(Options& o, bool four_lanes) {
  for (int i = 0; i < int(Bind::kCount); ++i) {
    o.drum_binds[size_t(i)] = DefaultDrumKeys(i, four_lanes);
  }
}

void FitDrumKeys(Options& o) {
  if (!KeyboardDrums(o)) return;
  const bool four = KeyboardFourLanes(o);
  if (DrumKeysAreDefault(o, !four)) ResetDrumKeys(o, four);
}

bool DrumKeysAreDefault(const Options& o, bool four_lanes) {
  for (int i = 0; i < int(Bind::kCount); ++i) {
    if (o.drum_binds[size_t(i)] != DefaultDrumKeys(i, four_lanes)) return false;
  }
  return true;
}

bool KeyboardSings(const Options& o) {
  return game::kHasMicrophones && PartOf(o.device_subtypes, kKeyboardKey) == kPartVocals;
}

// The keyboard's layouts as an Xbox 360 controller, in Bind's order (lstick up, down, left, right, press; rstick the
// same; A, B, X, Y; LB, RB, LT, RT; D-pad up, down, left, right; Start, Back). No key twice in a layout. Researched
// 2026-11-29 (Rock Band 2's local_docs/evidence/31): the emulators' keyboard defaults and Windows' own conventions.
// The first (recommended) puts WASD on the left stick and the D-pad together, on purpose.
const std::vector<PadLayout> kPadLayouts = {
    // Recommended (Gustavo's own after trying the others, 2026-11-29, with Escape for Start): WASD both the left stick
    // and the D-pad (the arrows too), Return A, Backspace B, X / Z X / Y, Q / E LB / RB, 1 / 3 the triggers, 2 the left
    // stick's click, Escape Start, Tab Back; no right stick (a singer's controller has no use for it).
    {"recommended",
     {"W", "S", "A", "D", "2", "", "", "", "", "", "Return", "Backspace", "X", "Z", "Q", "E", "1", "3", "Up,W", "Down,S",
      "Left,A", "Right,D", "Escape", "Tab"}},
    // Windows' menus (Microsoft's arrows = D-pad, Enter = A, Escape = B), Steam's Tab = Back, RPG Maker's PageUp /
    // PageDown = LB / RB; Start on Space. Keys named alike on any keyboard; a singer's menus with the right hand.
    {"menus",
     {"W", "S", "A", "D", "F", "I", "K", "J", "L", "H", "Return", "Escape", "Backspace", "Delete", "PageUp", "PageDown",
      "Home", "End", "Up", "Down", "Left", "Right", "Space", "Tab"}},
    // PCSX2's and DuckStation's defaults: WASD, the face buttons as a diamond on I / J / K / L, the D-pad on the arrows.
    {"pcsx2",
     {"W", "S", "A", "D", "2", "T", "G", "F", "H", "4", "K", "L", "J", "I", "Q", "E", "1", "3", "Up", "Down", "Left",
      "Right", "Return", "Backspace"}},
    // RetroArch's, PPSSPP's and RPG Maker's: the D-pad on the arrows, Z confirms and X goes back.
    {"retro",
     {"I", "K", "J", "L", "H", "Home", "End", "Delete", "PageDown", "PageUp", "Z", "X", "A", "S", "Q", "W", "1", "2", "Up",
      "Down", "Left", "Right", "Return", "Backspace"}},
    // Xenia's (the SDK's mnk driver's defaults, with its second keys).
    {"xenia",
     {"W", "S", "A", "D", "F", "Up", "Down", "Left", "Right", "K", "Semicolon,Space", "Quote,Backspace", "L", "P", "1",
      "3", "Q,I", "E,O", "Shift+Up", "Shift+Down", "Shift+Left", "Shift+Right", "X,Return", "Z,Tab"}},
};

int PadLayoutOf(const Options& o) {
  for (size_t l = 0; l < kPadLayouts.size(); ++l) {
    bool same = true;
    for (int i = 0; i < int(Bind::kCount) && same; ++i) same = o.pad_binds[size_t(i)] == kPadLayouts[l].keys[size_t(i)];
    if (same) return int(l);
  }
  return -1;
}

void ApplyPadLayout(Options& o, int layout) {
  if (layout < 0 || size_t(layout) >= kPadLayouts.size()) return;
  for (int i = 0; i < int(Bind::kCount); ++i) o.pad_binds[size_t(i)] = kPadLayouts[size_t(layout)].keys[size_t(i)];
}

namespace {

std::string_view TrimView(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}

bool EqualsNoCase(std::string_view a, std::string_view b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
         });
}

// gamepad_device_subtypes' value for `key` ("8", "8:1"), empty when the list does not name it.
std::string_view KindValue(std::string_view list, std::string_view key) {
  std::string_view found;
  while (!list.empty()) {
    size_t comma = list.find(',');
    std::string_view entry = list.substr(0, comma);
    list = comma == std::string_view::npos ? std::string_view() : list.substr(comma + 1);
    size_t equals = entry.find('=');
    if (equals != std::string_view::npos && EqualsNoCase(TrimView(entry.substr(0, equals)), key)) {
      found = TrimView(entry.substr(equals + 1));
    }
  }
  return found;
}

}  // namespace

Part PartOf(std::string_view list, std::string_view key) {
  std::string_view value = KindValue(list, key);
  int subtype = value.empty() ? -1 : std::atoi(std::string(value.substr(0, value.find(':'))).c_str());
  return subtype == 8 ? kPartDrums : subtype == 1 ? kPartVocals : kPartInstrument;
}

bool FourLanes(std::string_view list, std::string_view key) {
  if (!game::kHasFourLaneDrums) return false;
  std::string_view value = KindValue(list, key);
  size_t colon = value.find(':');
  return colon != std::string_view::npos && (std::strtol(std::string(value.substr(colon + 1)).c_str(), nullptr, 0) & 1);
}

std::string WithPart(std::string_view list, std::string_view key, Part part, bool four_lanes) {
  std::string out;
  while (!list.empty()) {
    size_t comma = list.find(',');
    std::string_view entry = list.substr(0, comma);
    list = comma == std::string_view::npos ? std::string_view() : list.substr(comma + 1);
    size_t equals = entry.find('=');
    if (equals == std::string_view::npos || EqualsNoCase(TrimView(entry.substr(0, equals)), key)) continue;
    if (!out.empty()) out += ',';
    out.append(TrimView(entry));
  }
  const char* value = part == kPartDrums ? (four_lanes ? "8:1" : "8") : part == kPartVocals ? "1" : nullptr;
  if (value) {
    if (!out.empty()) out += ',';
    out.append(key).append("=").append(value);
  }
  return out;
}

bool KeyboardDrums(const Options& o) {
  return game::kHasDrums && PartOf(o.device_subtypes, kKeyboardKey) == kPartDrums;
}

bool KeyboardFourLanes(const Options& o) {
  return KeyboardDrums(o) && FourLanes(o.device_subtypes, kKeyboardKey);
}

void ResetKeyboard(Options& o) {
  for (int i = 0; i < int(Bind::kCount); ++i) {
    o.binds[i] = DefaultKeys(i);
  }
  o.keyboard_tap = false;
  o.gh3_keyboard = true;
  o.mnk_mouse = false;
  o.mnk_sensitivity = 1.0f;
}

// --- The game's base settings and the options file ---

namespace {

std::string Trim(const std::string& s) {
  size_t begin = s.find_first_not_of(" \t\r\n");
  size_t end = s.find_last_not_of(" \t\r\n");
  return begin == std::string::npos ? std::string() : s.substr(begin, end - begin + 1);
}

std::string GetString(const Config& c, const std::string& key) {
  auto it = c.find(key);
  return it != c.end() ? it->second : std::string();
}

int GetInt(const Config& c, const std::string& key, int fallback) {
  std::string s = GetString(c, key);
  char* end = nullptr;
  long value = std::strtol(s.c_str(), &end, 10);
  return end != s.c_str() ? int(value) : fallback;
}

double GetDouble(const Config& c, const std::string& key, double fallback) {
  std::string s = GetString(c, key);
  char* end = nullptr;
  double value = std::strtod(s.c_str(), &end);
  return end != s.c_str() ? value : fallback;
}

bool GetBool(const Config& c, const std::string& key, bool fallback) {
  std::string s = GetString(c, key);
  return s == "true" ? true : s == "false" ? false : fallback;
}

// A TOML basic string with its escapes, for a text that can need them (a recording device's name).
std::string GetEscapedString(const Config& c, const std::string& key) {
  std::string s = GetString(c, key);
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '\\' && i + 1 < s.size()) {
      ++i;
    }
    out += s[i];
  }
  return out;
}

std::string Escaped(std::string_view s) {
  std::string out;
  for (char ch : s) {
    if (ch == '\\' || ch == '"') {
      out += '\\';
    }
    out += ch;
  }
  return out;
}

std::string Utf8(const wchar_t* text) {
  int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
  if (length <= 1) {
    return {};
  }
  std::string out(size_t(length - 1), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), length, nullptr, nullptr);
  return out;
}

}  // namespace

void ReadToml(const std::filesystem::path& path, Config& config) {
  std::ifstream f(path);
  std::string line;
  std::string table;
  bool first_line = true;
  while (std::getline(f, line)) {
    if (first_line && line.starts_with("\xEF\xBB\xBF")) {  // UTF-8 BOM
      line.erase(0, 3);
    }
    first_line = false;
    bool quoted = false;
    for (size_t i = 0; i < line.size(); ++i) {
      if (line[i] == '"') {
        quoted = !quoted;
      } else if (line[i] == '#' && !quoted) {
        line.resize(i);
        break;
      }
    }
    line = Trim(line);
    if (line.empty()) {
      continue;
    }
    if (line.front() == '[' && line.back() == ']') {
      table = Trim(line.substr(1, line.size() - 2));
      continue;
    }
    size_t eq = line.find('=');
    if (eq == std::string::npos) {
      continue;
    }
    std::string key = Trim(line.substr(0, eq));
    std::string value = Trim(line.substr(eq + 1));
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
      value = value.substr(1, value.size() - 2);
    }
    config[table.empty() ? key : table + "_" + key] = value;
  }
}

Options OptionsFromConfig(const Config& c, unsigned primary_dpi) {
  Options o;
  o.monitor = std::max(1, GetInt(c, "monitor", 1));
  if (!GetBool(c, "fullscreen", true)) {
    o.display = kWindow;
  } else {
    // fullscreen_exclusive (the SDK's): switch the display mode; otherwise fullscreen is borderless at the
    // desktop mode, the SDK's default. An options file from before it has fullscreen_borderless_window.
    bool exclusive = !GetString(c, "fullscreen_exclusive").empty()
                         ? GetBool(c, "fullscreen_exclusive", false)
                         : !GetString(c, "fullscreen_borderless_window").empty() &&
                               !GetBool(c, "fullscreen_borderless_window", false);
    o.display = exclusive ? kFullscreen : kBorderless;
  }
  // launcher_window_*: the chosen size, kept even when playing fullscreen (see SaveOptions).
  int window_width = GetInt(c, "launcher_window_width", GetInt(c, "window_width", 0));
  int window_height = GetInt(c, "launcher_window_height", GetInt(c, "window_height", 0));
  if (window_width > 0 && window_height > 0) {
    o.window = {MulDiv(window_width, int(primary_dpi), 96), MulDiv(window_height, int(primary_dpi), 96)};
  }
  o.vulkan = GetString(c, "gpu_backend") == "vulkan";
  o.vsync = game::kHasNativeXRenderer ? GetString(c, "native_x_renderer_present_mode") != "immediate"
                                      : !GetBool(c, "d3d12_allow_variable_refresh_rate_and_tearing", false);
  if (*game::kFrameRateCvar) {
    int value = game::kFrameRateIsBool
                    ? int(GetBool(c, game::kFrameRateCvar, game::kFrameRateDefault != 0))
                    : int(std::lround(std::strtod(GetString(c, game::kFrameRateCvar).c_str(), nullptr)));
    bool known = std::any_of(game::kFrameRates.begin(), game::kFrameRates.end(),
                             [value](const game::FrameRate& rate) { return rate.value == value; });
    o.frame_rate = known ? value : game::kFrameRateDefault;
  }
  o.no_msaa = *game::kNoMsaaCvar && GetBool(c, game::kNoMsaaCvar, false);
  // The language: the entry of user_language whose variant cvar is set, or the one without; the Windows display
  // language's until one is chosen.
  o.language = -1;
  if (uint32_t id = uint32_t(GetInt(c, "user_language", 0)); id != 0 && !GetString(c, "user_language").empty()) {
    for (size_t i = 0; i < game::kLanguages.size(); ++i) {
      const game::Language& l = game::kLanguages[i];
      if (l.id != id) continue;
      if (l.variant_cvar ? GetBool(c, l.variant_cvar, false) : o.language < 0) {
        o.language = int(i);
      }
    }
  }
  if (o.language < 0) {
    o.language = SystemGameLanguage();
  }
  for (size_t i = 0; i < game::kToggles.size(); ++i) {
    o.toggles[i] = GetBool(c, game::kToggles[i].cvar, game::kToggles[i].default_value);
  }
  // A row with several values: the value in the file, as text or as the same number ("100" and "100.0"); else its
  // default.
  for (size_t i = 0; i < game::kChoices.size(); ++i) {
    const std::string value = GetString(c, game::kChoices[i].cvar);
    char* end = nullptr;
    const double number = std::strtod(value.c_str(), &end);
    const bool numeric = !value.empty() && end && *end == 0;
    for (size_t j = 0; j < game::kChoices[i].values.size(); ++j) {
      const char* candidate = game::kChoices[i].values[j];
      if (value == candidate || (numeric && !game::kChoices[i].quoted && std::strtod(candidate, nullptr) == number)) {
        o.choices[i] = int(j);
      }
    }
  }
  // The Highway gallery (launcher 3.30): the game's cvars, and the launcher's recent pictures.
  if (kHighwayPictures) {
    const game::HighwayGallery& gallery = game::kHighwayGallery;
    o.highway_folder = GetEscapedString(c, gallery.folder_cvar);
    o.highway_image = GetEscapedString(c, gallery.image_cvar);
    o.highway_random_favorites = GetString(c, gallery.random_from_cvar) == "favorites";
    o.highway_favorites = SplitList(GetEscapedString(c, gallery.favorites_cvar), '|');
    const std::string dim = GetString(c, gallery.dim_cvar);
    o.highway_dim = "off";
    for (const char* value : kHighwayDims) {
      if (dim == value) o.highway_dim = value;
    }
    for (const std::string& item : SplitList(GetEscapedString(c, gallery.image_dims_cvar), '|')) {
      const size_t colon = item.rfind(':');
      if (colon == std::string::npos) continue;
      const std::string value = item.substr(colon + 1);
      if (std::find_if(std::begin(kHighwayDims), std::end(kHighwayDims),
                       [&](const char* v) { return value == v; }) != std::end(kHighwayDims)) {
        o.highway_image_dims.emplace_back(item.substr(0, colon), value);
      }
    }
    o.highway_recent = SplitList(GetEscapedString(c, "launcher_highway_recent"), '|');
    if (o.highway_recent.size() > kHighwayRecentCount) o.highway_recent.resize(kHighwayRecentCount);
  }
  if (game::kCharacterImport) {
    o.imported_off = SplitList(GetEscapedString(c, "imported_characters_off"), '|');
    o.instruments_off = SplitList(GetEscapedString(c, "imported_instruments_off"), '|');
    o.venues_off = SplitList(GetEscapedString(c, "imported_venues_off"), '|');
    o.import_offer_seen = GetBool(c, "launcher_import_offer_seen", false);
    o.ghwtde_folder = GetEscapedString(c, "launcher_ghwtde_folder");
    o.clonehero_folders = SplitList(GetEscapedString(c, "launcher_clonehero_folders"), '|');
    o.custom_lists.clear();
    for (const std::string& entry : SplitList(GetEscapedString(c, "imported_character_lists"), '|')) {
      const size_t eq = entry.find('=');
      Options::CustomList list;
      list.name = entry.substr(0, eq);
      if (list.name.empty()) continue;
      if (eq != std::string::npos) list.groups = SplitList(std::string_view(entry).substr(eq + 1), ',');
      o.custom_lists.push_back(std::move(list));
    }
    for (const SourceGameInfo& info : SourceGames()) {
      if (!info.band_cvar || info.band_looks.empty()) continue;
      const std::string value = GetString(c, info.band_cvar);
      const bool known = std::find_if(info.band_looks.begin(), info.band_looks.end(),
                                      [&](const char* v) { return value == v; }) != info.band_looks.end();
      o.band_looks[info.band_cvar] = known ? value : info.band_looks.front();
    }
    // A drummer's kit outside its venues (GH Van Halen's Alex) and a game's guest artists, kept beside the bands: one
    // of their values.
    for (const SourceGameInfo& info : SourceGames()) {
      for (const auto& [cvar, values] : {std::pair{info.kit_cvar, info.kit_values},
                                         std::pair{info.guests_cvar, info.guests_values}}) {
        if (!cvar || values.empty()) continue;
        const std::string value = GetString(c, cvar);
        const bool known =
            std::find_if(values.begin(), values.end(), [&](const char* v) { return value == v; }) != values.end();
        o.band_looks[cvar] = known ? value : values.front();
      }
    }
    for (const SourceGameInfo& info : SourceGames()) {
      if (!info.venue_brightness_cvar) continue;
      const int value = GetInt(c, info.venue_brightness_cvar, 100);
      const bool known = std::find(std::begin(kVenueBrightness), std::end(kVenueBrightness), value) !=
                         std::end(kVenueBrightness);
      o.venue_brightness[info.venue_brightness_cvar] = known ? value : 100;
    }
  }
  // Off where the game has no such row (game::kHasLowLatencyAudio), whatever an older launcher left in the file.
  o.audio_exclusive = game::kHasLowLatencyAudio && GetBool(c, "audio_wasapi_exclusive", false);
  o.debug_hotkeys = GetBool(c, "debug_hotkeys", false);
  o.audio_device = GetEscapedString(c, "audio_output_device");
  if (o.audio_device == "default") o.audio_device.clear();
  {
    std::string channels = GetString(c, "audio_channels");
    o.audio_channels = channels == "stereo"                                ? kAudioStereo
                       : channels == "mono"                                ? kAudioMono
                       : channels == "surround" && game::kSpeakerChoice ? kAudioSurround
                                                                           : kAudioAuto;
  }
  o.audio_volume = std::clamp(GetInt(c, "audio_volume", 100), 0, 200);
  o.audio_mute_unfocused = GetBool(c, "audio_mute_unfocused", false);
  if (game::kHasOnline) {
    // Joining when online_host names a friend; hosting otherwise, the friend's address kept in launcher_online_address.
    o.online = GetBool(c, "online_play", false);
    o.online_port = std::clamp(GetInt(c, "online_port", kOnlinePort), 1, 65535);
    o.online_steam = GetBool(c, "online_steam", false);
    o.online_address = GetEscapedString(c, "launcher_online_address");
    std::string host = GetEscapedString(c, "online_host");
    o.online_join = !host.empty();
    if (o.online_join) o.online_address = host;
  }
  o.gpu_adapter = GetString(c, "gpu_adapter");
  o.native = game::kHasNativeXRenderer && GetBool(c, "native_x_renderer", game::kNativeXRendererDefault);
  if (game::kShadowQuality) {
    double shadow_scale = std::strtod(GetString(c, "native_x_renderer_shadow_scale").c_str(), nullptr);
    o.shadow_quality = shadow_scale >= 4.0 ? 2 : shadow_scale >= 2.0 ? 1 : 0;
  }
  if (game::kAmbientOcclusion) {
    const std::string ao = GetString(c, "native_x_renderer_ao");
    o.ambient_occlusion = ao == "low" ? 1 : ao == "medium" ? 2 : ao == "high" ? 3 : ao == "ultra" ? 4 : 0;
  }
  if (game::kTextureDetail) {
    double bias = std::strtod(GetString(c, "native_x_renderer_texture_lod_bias").c_str(), nullptr);
    o.texture_detail = bias <= -0.75 ? 2 : bias <= -0.25 ? 1 : 0;
    o.upscaler_texture_detail = GetDouble(c, "native_x_renderer_upscaler_lod_bias", 0.0) <= -0.5;
  }
  {
    // The image format: 16:9 when the screen is not filled, else the ratio asked (0: the screen's).
    double aspect = GetDouble(c, "native_x_renderer_aspect", 0.0);
    o.native_aspect = !GetBool(c, "native_x_renderer_fill_screen", true) ? kAspect16x9 : aspect > 0.0 ? aspect : 0.0;
  }
  double native_scale = std::strtod(GetString(c, "native_x_renderer_resolution_scale").c_str(), nullptr);
  o.native_height = native_scale > 0.0 ? int(std::lround(native_scale * kGuestHeight)) : 0;
  {
    // The upscaler: a temporal one by the antialiasing's mode (fsr_native, dlaa, fsr_quality, dlss_quality...), only where
    // the game marks its views (elsewhere DLSS never runs and SMAA would be off: SMAA); FSR 1 or NIS by the scaling.
    std::string native_aa = GetString(c, "native_x_renderer_antialiasing");
    for (int i = 0; i < kNativeAntialiasingCount; ++i) {
      if (native_aa == kNativeAntialiasingNames[i]) o.native_aa = i;
    }
    int temporal = native_aa == "dlaa" || native_aa.rfind("dlss_", 0) == 0 ? kUpscaleDlss
                   : native_aa.rfind("fsr_", 0) == 0                     ? kUpscaleFsr3
                                                                         : kUpscaleOff;
    if (temporal != kUpscaleOff && game::kHasDlaa) {
      o.upscaler = temporal;
      std::string mode = native_aa == "dlaa" ? "native" : native_aa.substr(native_aa.find('_') + 1);
      for (int i = 0; i < kUpscaleQualityCount; ++i) {
        if (mode == kUpscaleQualityNames[i]) o.upscale_quality = i;
      }
    } else {
      std::string scaling = GetString(c, "native_x_renderer_scaling");
      o.upscaler = scaling == "fsr" ? kUpscaleFsr1 : scaling == "nis" ? kUpscaleNis : kUpscaleOff;
      std::string quality = GetString(c, "launcher_upscaling_quality");
      for (int i = 0; i < kUpscaleQualityCount; ++i) {
        if (quality == kUpscaleQualityNames[i]) o.upscale_quality = i;
      }
      // FSR 1 and NIS set the internal resolution: the one chosen without them is the automatic one.
      if (IsSpatial(o.upscaler)) o.native_height = 0;
      // A lower resolution on the 3D scene only (launcher 3.27): the internal resolution is the screen's, the height
      // chosen kept apart.
      if (game::kLowResolutions) {
        o.lower_scene = GetString(c, "launcher_lower_resolution") != "image";
        if (LowersScene(o) && !IsSpatial(o.upscaler)) o.native_height = std::max(GetInt(c, "launcher_internal_height", 0), 0);
      }
    }
    o.sharpness = SharpnessFromValue(o.upscaler, GetDouble(c, "native_x_renderer_sharpness", -1.0));
    // DLSS's model (game::kHasDlssModel): CNN, Transformer K ("k" in either case), or Transformer for anything else
    // ("transformer", none, another letter).
    std::string dlss_model = game::kHasDlssModel ? GetString(c, "native_x_renderer_dlss_model") : std::string();
    o.dlss_model = dlss_model == "cnn"             ? kDlssCnn
                   : EqualsNoCase(dlss_model, "k") ? kDlssTransformerK
                                                   : kDlssTransformer;
    o.frame_generation = game::kHasDlaa && GetBool(c, "native_x_renderer_frame_generation", false);
  }
  // Without the key, the game's default (src/startup.cpp adds it to its base settings at the next start): 16x.
  // A value the row does not offer: -1 (only what the game asks: 4x on some textures) shows as 4x, 1 (1x)
  // as off.
  int anisotropic = GetInt(c, "anisotropic_override", 5);
  o.anisotropic = anisotropic < 0 ? 3 : anisotropic == 1 ? 0 : std::min(anisotropic, 5);
  if (GetString(c, "launcher_render_scale") == "auto") {
    o.scale = 0;
  } else if (int scale = GetInt(c, "launcher_render_scale", 0); scale >= 1) {
    o.scale = std::min(scale, kMaxScale);
  } else {
    // Without that key (the base settings edited by hand): the square scale that was chosen there.
    int x = GetInt(c, "draw_resolution_scale_x", 0);
    int y = GetInt(c, "draw_resolution_scale_y", 0);
    o.scale = x >= 1 && x == y ? std::min(x, kMaxScale) : 0;
  }

  o.mnk = GetBool(c, "mnk_mode", false);
  o.mnk_mouse = GetBool(c, "mnk_mouse", false);
  o.mnk_sensitivity = float(std::clamp(GetDouble(c, "mnk_sensitivity", 1.0), 0.01, 10.0));
  // The guitar's keys: keybind_*, or launcher_guitar_keybind_* while the keyboard played drums; the drum keys apart.
  for (int i = 0; i < int(Bind::kCount); ++i) {
    auto guitar = c.find(std::string("launcher_guitar_") + kBinds[i].cvar);
    auto it = c.find(kBinds[i].cvar);
    o.binds[i] = guitar != c.end() ? guitar->second : it != c.end() ? it->second : DefaultKeys(i);
  }
  o.keyboard_tap = *game::kKeyboardTapTarget && !GetString(c, "mnk_tap_target").empty();
  o.gamepad_tap = *game::kKeyboardTapTarget && !GetString(c, "gamepad_tap_target").empty();
  // Guitar Hero III's layout unless the file says "guitar" (the game's own default, src/startup.cpp).
  o.gh3_pad = game::kHasGh3PadLayout && GetString(c, "gamepad_guitar_layout") != "guitar";
  // The keyboard's too unless the file says "guitar" (launcher 3.33; the game's own default, src/startup.cpp).
  o.gh3_keyboard = game::kHasGh3PadLayout && GetString(c, "keyboard_guitar_layout") != "guitar";

  o.gamepad_remap = GetString(c, "gamepad_remap");
  o.device_remap = GetEscapedString(c, "gamepad_device_remap");
  if (game::kHasGh3PadLayout) {
    o.song_binds = GetEscapedString(c, "gamepad_song_binds");
    o.guitar_layouts = GetEscapedString(c, "gamepad_device_guitar_layout");
  }
  if (game::kHasWhammy) {
    o.whammy_calibration = GetEscapedString(c, "gamepad_whammy_calibration");
    o.tilt_calibration = GetEscapedString(c, "gamepad_tilt_calibration");
  }
  if (game::kHasMicrophones) {
    for (int i = 0; i < 2; ++i) {
      std::string n = std::to_string(i + 1);
      o.microphones[size_t(i)] = GetEscapedString(c, "usb_microphone_" + n);
      o.microphone_channels[size_t(i)] = std::clamp(GetInt(c, "usb_microphone_" + n + "_channel", 0), 0, 8);
      o.microphone_gains[size_t(i)] = int(std::lround(
          std::clamp(GetDouble(c, "usb_microphone_" + n + "_gain", game::kMicrophoneGainDefault), -40.0, 20.0)));
    }
  }
  if (game::kHasMicrophones || game::kHasDrums) {
    o.device_subtypes = GetString(c, "gamepad_device_subtypes");
  }
  {
    const bool four = FourLanes(o.device_subtypes, kKeyboardKey);
    for (int i = 0; i < int(Bind::kCount); ++i) {
      auto it = c.find(std::string("launcher_drums_") + kBinds[i].cvar);
      o.drum_binds[size_t(i)] = it != c.end() ? it->second : DefaultDrumKeys(i, four);
    }
    FitDrumKeys(o);
  }
  // The singer's controller keys (3.41): their own, or the first layout. Before 3.41 the keyboard sang with the guitar's
  // keys as keybind_*, read above as the guitar's.
  ApplyPadLayout(o, 0);
  for (int i = 0; i < int(Bind::kCount); ++i) {
    auto it = c.find(std::string("launcher_pad_") + kBinds[i].cvar);
    if (it != c.end()) o.pad_binds[size_t(i)] = it->second;
  }

  o.any_frame_rate = GetBool(c, "launcher_any_frame_rate", false);
  o.launcher_language = uint32_t(std::max(GetInt(c, "launcher_language", 0), 0));
  if (TextsLanguage(o.launcher_language) != o.launcher_language) o.launcher_language = 0;
  o.check_updates = GetBool(c, "launcher_check_updates", true);
  o.beta_updates = GetBool(c, "launcher_beta_updates", false);
  o.last_update_check = std::strtoll(GetString(c, "launcher_last_update_check").c_str(), nullptr, 10);
  o.ui_fullscreen = GetBool(c, "launcher_ui_fullscreen", true);
  o.ui_maximized = GetBool(c, "launcher_ui_maximized", false);
  o.ui_size = {GetInt(c, "launcher_ui_width", 0), GetInt(c, "launcher_ui_height", 0)};
  return o;
}

// --- Monitors ---

namespace {

// Name of each monitor by GDI device (\\.\DISPLAYn), obtained the same way as SDL.
std::map<std::wstring, std::wstring> MonitorNames() {
  std::map<std::wstring, std::wstring> names;
  UINT32 path_count = 0;
  UINT32 mode_count = 0;
  if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) != ERROR_SUCCESS) {
    return names;
  }
  std::vector<DISPLAYCONFIG_PATH_INFO> paths(path_count);
  std::vector<DISPLAYCONFIG_MODE_INFO> modes(mode_count);
  if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr) !=
      ERROR_SUCCESS) {
    return names;
  }
  for (UINT32 i = 0; i < path_count; ++i) {
    DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
    source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
    source.header.size = sizeof(source);
    source.header.adapterId = paths[i].sourceInfo.adapterId;
    source.header.id = paths[i].sourceInfo.id;
    DISPLAYCONFIG_TARGET_DEVICE_NAME target = {};
    target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
    target.header.size = sizeof(target);
    target.header.adapterId = paths[i].targetInfo.adapterId;
    target.header.id = paths[i].targetInfo.id;
    if (DisplayConfigGetDeviceInfo(&source.header) == ERROR_SUCCESS &&
        DisplayConfigGetDeviceInfo(&target.header) == ERROR_SUCCESS && target.monitorFriendlyDeviceName[0]) {
      names.emplace(source.viewGdiDeviceName, target.monitorFriendlyDeviceName);
    }
  }
  return names;
}

}  // namespace

std::vector<Monitor> EnumerateMonitors() {
  std::vector<HMONITOR> handles;
  EnumDisplayMonitors(
      nullptr, nullptr,
      [](HMONITOR handle, HDC, LPRECT, LPARAM param) -> BOOL {
        reinterpret_cast<std::vector<HMONITOR>*>(param)->push_back(handle);
        return TRUE;
      },
      LPARAM(&handles));
  std::map<std::wstring, std::wstring> names = MonitorNames();

  std::vector<Monitor> monitors;
  for (HMONITOR handle : handles) {
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(handle, &info)) {
      continue;
    }
    Monitor m;
    m.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
    m.work_left = info.rcWork.left;
    m.work_top = info.rcWork.top;
    m.work_right = info.rcWork.right;
    m.work_bottom = info.rcWork.bottom;
    m.size = {info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top};
    DEVMODEW current = {};
    current.dmSize = sizeof(current);
    if (EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &current)) {
      m.size = {int(current.dmPelsWidth), int(current.dmPelsHeight)};
      if (current.dmDisplayFrequency > 1) {
        m.refresh = int(current.dmDisplayFrequency);
      }
    }
    for (DWORD i = 0;; ++i) {
      DEVMODEW mode = {};
      mode.dmSize = sizeof(mode);
      if (!EnumDisplaySettingsW(info.szDevice, i, &mode)) {
        break;
      }
      Size size{int(mode.dmPelsWidth), int(mode.dmPelsHeight)};
      if (mode.dmBitsPerPel == 32 && std::find(m.modes.begin(), m.modes.end(), size) == m.modes.end()) {
        m.modes.push_back(size);
      }
    }
    std::sort(m.modes.begin(), m.modes.end(), std::greater<>());
    UINT dpi_x = 96;
    UINT dpi_y = 96;
    if (SUCCEEDED(GetDpiForMonitor(handle, MDT_EFFECTIVE_DPI, &dpi_x, &dpi_y))) {
      m.dpi = dpi_x;
    }
    if (auto it = names.find(info.szDevice); it != names.end()) {
      m.name = Utf8(it->second.c_str());
    }
    monitors.push_back(std::move(m));
  }
  std::stable_partition(monitors.begin(), monitors.end(), [](const Monitor& m) { return m.primary; });
  if (monitors.empty()) {
    Monitor m;
    m.primary = true;
    m.size = {GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    m.work_right = m.size.first;
    m.work_bottom = m.size.second;
    monitors.push_back(m);
  }
  return monitors;
}

std::vector<Size> WindowSizes(const Monitor& m, Size keep) {
  RECT frame = {0, 0, 0, 0};
  AdjustWindowRectExForDpi(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0, m.dpi);
  int max_width = (m.work_right - m.work_left) - (frame.right - frame.left);
  int max_height = (m.work_bottom - m.work_top) - (frame.bottom - frame.top);
  std::vector<Size> sizes;
  for (Size size : m.modes) {
    if (size.first >= kGuestWidth && size.second >= kGuestHeight && size.first <= max_width &&
        size.second <= max_height) {
      sizes.push_back(size);
    }
  }
  for (Size extra : {Size{kGuestWidth, kGuestHeight}, keep}) {
    if (extra.first > 0 && extra.second > 0 && std::find(sizes.begin(), sizes.end(), extra) == sizes.end()) {
      sizes.push_back(extra);
    }
  }
  std::sort(sizes.begin(), sizes.end(), std::greater<>());
  return sizes;
}

bool Is16x9(Size size) {
  return std::abs(int64_t(size.first) * 9 - int64_t(size.second) * 16) * 100 <= int64_t(size.second) * 16;
}

Size AutoScale(Size output) {
  double width = output.first;
  double height = output.second;
  if (width * 9 > height * 16) {
    width = height * 16 / 9;
  } else {
    height = width * 9 / 16;
  }
  auto axis = [](double size, int guest) { return std::clamp(int(std::ceil(size / guest - 0.1)), 1, kMaxScale); };
  return {axis(width, kGuestWidth), axis(height, kGuestHeight)};
}

bool SameAspect(double a, double b) { return a > 0.0 && b > 0.0 && std::abs(a / b - 1.0) <= 0.02; }

double ImageAspect(Size output, double chosen) {
  if (chosen > 0.0) return chosen;
  return output.second ? double(output.first) / output.second : kAspect16x9;
}

std::string AspectName(double aspect) {
  struct Named {
    const char* name;
    double aspect;
  };
  static constexpr Named kNamed[] = {{"4:3", 4.0 / 3.0},   {"5:4", 5.0 / 4.0},    {"3:2", 3.0 / 2.0},
                                     {"16:10", 16.0 / 10.0}, {"16:9", 16.0 / 9.0},  {"21:9", kAspect21x9},
                                     {"32:10", 32.0 / 10.0}, {"32:9", 32.0 / 9.0}};
  const Named* best = nullptr;
  for (const Named& n : kNamed) {
    if (!best || std::abs(n.aspect / aspect - 1.0) < std::abs(best->aspect / aspect - 1.0)) best = &n;
  }
  if (best && std::abs(best->aspect / aspect - 1.0) <= 0.04) return best->name;
  char text[32];
  std::snprintf(text, sizeof(text), "%.2f:1", aspect);
  return text;
}

// As the renderer computes it from its swap chain (native_x_renderer/src/renderer.cpp). An image of another aspect
// ratio than the game's 16:9 (the output's, native_x_renderer_fill_screen, or the one asked,
// native_x_renderer_aspect) has a scale per axis, as large as fits the output; a 16:9 one is the 16:9 rectangle
// inside it. Its height is that, or `height` when one is chosen (native_x_renderer_resolution_scale = height /
// 720); at least the game's own 1280x720 on each axis.
Size NativeRenderSize(Size output, double image_aspect, int height) {
  double guest_aspect = double(kGuestWidth) / kGuestHeight;
  bool fill = std::abs(image_aspect / guest_aspect - 1.0) > 0.01;
  double factor = fill ? image_aspect / guest_aspect : 1.0;
  double fit = fill ? std::min(double(output.second) / kGuestHeight, double(output.first) / (kGuestWidth * factor))
                    : std::min(double(output.first) / kGuestWidth, double(output.second) / kGuestHeight);
  // A chosen height below the game's (game::kLowResolutions, NativeXRenderer's D175) down to a quarter of its lines.
  double lowest = height > 0 && game::kLowResolutions ? 0.25 : 1.0;
  double scale = std::max(height > 0 ? double(height) / kGuestHeight : fit, lowest / std::min(factor, 1.0));
  return {int(std::floor(kGuestWidth * scale * factor + 0.5)), int(std::floor(kGuestHeight * scale + 0.5))};
}

// 0 (automatic: the output's), then the usual heights below it, down to the lowest the image allows (720
// lines, or 360 with game::kLowResolutions; more for an output narrower than 16:9). `keep` (a height the options file
// named) is offered too if it is in that range. Nothing above the output's: no supersampling.
std::vector<int> NativeHeights(Size output, double image_aspect, int keep) {
  int highest = NativeRenderSize(output, image_aspect, 0).second;
  int lowest = NativeRenderSize(output, image_aspect, game::kLowResolutions ? kLowestHeight : kGuestHeight).second;
  std::vector<int> heights;
  for (int height : {2160, 1800, 1440, 1080, 900, 720, 540, 480, 360, lowest, keep}) {
    if (height >= lowest && height < highest && std::find(heights.begin(), heights.end(), height) == heights.end()) {
      heights.push_back(height);
    }
  }
  std::sort(heights.begin(), heights.end(), std::greater<>());
  heights.insert(heights.begin(), 0);
  return heights;
}

int SpatialHeight(Size output, double image_aspect, int quality) {
  int highest = NativeRenderSize(output, image_aspect, 0).second;
  int lowest =
      NativeRenderSize(output, image_aspect, game::kLowResolutions ? kLowestSpatialHeight : kGuestHeight).second;
  double ratio = kUpscaleRatios[std::clamp(quality, 0, kUpscaleQualityCount - 1)];
  return std::max(int(std::lround(highest / ratio)), lowest);
}

Size TemporalInputSize(int upscaler, Size output, double image_aspect, int quality) {
  Size size = NativeRenderSize(output, image_aspect, 0);
  double scale = upscaler == kUpscaleDlss && quality == kQualityBalanced
                     ? 0.58
                     : 1.0 / kUpscaleRatios[std::clamp(quality, 0, kUpscaleQualityCount - 1)];
  return {int(std::lround(size.first * scale)), int(std::lround(size.second * scale))};
}

bool SceneLowerable() { return game::kLowResolutions && game::kHasDlaa; }
bool LowersScene(const Options& o) { return SceneLowerable() && o.lower_scene; }

double SceneFraction(const Options& o, Size output) {
  if (!LowersScene(o)) return 0.0;
  const int upscaler = !game::kHasDlaa && IsTemporal(o.upscaler) ? kUpscaleOff : o.upscaler;
  const double aspect = ImageAspect(output, o.native_aspect);
  if (IsSpatial(upscaler)) {
    const int quality = FitUpscaleQuality(upscaler, o.upscale_quality, output, aspect);
    return 1.0 / kUpscaleRatios[std::clamp(quality, 0, kUpscaleQualityCount - 1)];
  }
  const int full_height = NativeRenderSize(output, aspect, 0).second;
  if (upscaler == kUpscaleOff && o.native_height > 0 && o.native_height < full_height) {
    return double(o.native_height) / full_height;
  }
  return 0.0;
}

bool SceneUpscaled(const Options& o, Size output) {
  return (game::kHasDlaa && IsTemporal(o.upscaler)) || SceneFraction(o, output) > 0.0;
}

std::vector<int> UpscaleQualities(int upscaler, Size output, double image_aspect) {
  std::vector<int> qualities;
  if (IsSpatial(upscaler) && game::kLowResolutions) {
    // Every step, below the game's own lines too.
    for (int q = kQualityUltra; q < kUpscaleQualityCount; ++q) qualities.push_back(q);
  } else if (IsTemporal(upscaler)) {
    for (int q : {kQualityNative, kQualityQuality, kQualityBalanced, kQualityPerformance, kQualityUltraPerformance}) {
      qualities.push_back(q);
    }
  } else if (IsSpatial(upscaler)) {
    // Each a lower internal resolution than the last; the first one at the lowest is the last offered.
    int last = NativeRenderSize(output, image_aspect, 0).second;
    for (int q = kQualityUltra; q < kUpscaleQualityCount; ++q) {
      int height = SpatialHeight(output, image_aspect, q);
      if (height >= last && !qualities.empty()) break;
      qualities.push_back(q);
      last = height;
    }
  }
  return qualities;
}

int FitUpscaleQuality(int upscaler, int quality, Size output, double image_aspect) {
  std::vector<int> qualities = UpscaleQualities(upscaler, output, image_aspect);
  if (qualities.empty() || std::find(qualities.begin(), qualities.end(), quality) != qualities.end()) return quality;
  if (quality == kQualityUltra && IsTemporal(upscaler)) return kQualityNative;
  if (quality == kQualityNative && IsSpatial(upscaler)) return kQualityUltra;
  return qualities.back();  // lower than the screen allows: the lowest it does
}

namespace {
const double* SharpnessTable(int upscaler) {
  return upscaler == kUpscaleFsr1 ? kSharpnessFsr1 : upscaler == kUpscaleNis ? kSharpnessNis : kSharpnessCas;
}
}  // namespace

double SharpnessValue(int upscaler, int sharpness) {
  return SharpnessTable(upscaler)[std::clamp(sharpness, 0, kSharpnessCount - 1)];
}

int SharpnessFromValue(int upscaler, double value) {
  if (value < 0.0) return IsSpatial(upscaler) ? kSharpnessMedium : kSharpnessOff;
  const double* table = SharpnessTable(upscaler);
  int nearest = 0;
  for (int i = 1; i < kSharpnessCount; ++i) {
    if (std::abs(table[i] - value) < std::abs(table[nearest] - value)) nearest = i;
  }
  return nearest;
}

// --- The settings being edited ---

const Monitor& Settings::CurrentMonitor() const {
  return monitors[std::clamp(o.monitor, 1, int(monitors.size())) - 1];
}

Size Settings::OutputSize() const { return o.display == kWindow ? o.window : CurrentMonitor().size; }

Size Settings::EffectiveScale() const { return o.scale == 0 ? AutoScale(OutputSize()) : Size{o.scale, o.scale}; }

void Settings::MonitorChanged() {
  window_sizes = WindowSizes(CurrentMonitor(), {0, 0});
  FitFrameRate();
  if (std::find(window_sizes.begin(), window_sizes.end(), o.window) == window_sizes.end()) {
    o.window = {kGuestWidth, kGuestHeight};
  }
}

bool Settings::FrameGenerationPossible() const {
  if (!kFrameGenerationRow || !game::kHasNativeXRenderer || !game::kHasDlaa || !o.native || !IsTemporal(o.upscaler)) {
    return false;
  }
  bool rate_row = *game::kFrameRateCvar && !game::kFrameRateIsBool;
  return rate_row ? o.frame_rate >= 120 : CurrentMonitor().refresh >= 119;
}

void Settings::FitFrameRate() {
  std::vector<game::FrameRate> rates = FrameRates(CurrentMonitor(), o.any_frame_rate);
  if (std::none_of(rates.begin(), rates.end(), [this](const game::FrameRate& r) { return r.value == o.frame_rate; })) {
    // The highest rate offered below the one chosen (V-Sync turned on under 480: the monitor's), else the default.
    int fit = game::kFrameRateDefault;
    for (const game::FrameRate& rate : rates) {
      if (rate.value <= o.frame_rate && rate.value > fit) fit = rate.value;
    }
    o.frame_rate = fit;
  }
}

Settings LoadSettings(const std::filesystem::path& exe_dir) {
  Settings s;
  s.options_path = exe_dir / game::kOptionsFile;
  // The same the game will see: its base settings, then what the launcher saved on top.
  Config config;
  ReadToml(exe_dir / game::kConfigFile, config);
  ReadToml(s.options_path, config);
  s.monitors = EnumerateMonitors();
  s.gpus = EnumerateGpus();
  s.primary_dpi = s.monitors.front().dpi;
  s.o = OptionsFromConfig(config, s.primary_dpi);
  // A monitor that is not connected now (a TV) stays chosen: the page shows the primary for it
  // (CurrentMonitor), and the file keeps it unless another one is picked.
  s.window_sizes = WindowSizes(s.CurrentMonitor(), s.o.window);
  if (HMODULE vulkan = LoadLibraryW(L"vulkan-1.dll")) {
    s.has_vulkan = true;
    FreeLibrary(vulkan);
  }
  s.o.vulkan = s.o.vulkan && s.has_vulkan;
  s.o.native = s.o.native && s.has_vulkan;
  s.FitFrameRate();
  Size output = s.OutputSize();
  s.o.upscale_quality = FitUpscaleQuality(s.o.upscaler, s.o.upscale_quality, output, ImageAspect(output, s.o.native_aspect));
  // The Highway gallery's folder by default: Highways in the game's user data folder (launcher 3.30), written whole so
  // that the game finds it. A default folder of another place (the game moved) that is gone: this one's.
  if (kHighwayPictures) {
    const std::filesystem::path default_folder = GameUserDataFolder(exe_dir) / game::kHighwayGallery.folder;
    const std::u8string folder = default_folder.u8string();
    s.o.highway_default_folder.assign(reinterpret_cast<const char*>(folder.data()), folder.size());
    const std::filesystem::path chosen(
        std::u8string(reinterpret_cast<const char8_t*>(s.o.highway_folder.data()), s.o.highway_folder.size()));
    std::error_code ec;
    if (s.o.highway_folder.empty() ||
        (chosen.filename() == default_folder.filename() && !std::filesystem::is_directory(chosen, ec))) {
      s.o.highway_folder = s.o.highway_default_folder;
    }
  }
  return s;
}

bool SaveOptions(const Settings& s) {
  const Options& o = s.o;
  Size scale = s.EffectiveScale();
  std::ofstream f(s.options_path, std::ios::trunc);
  if (!f) {
    return false;
  }
  auto boolean = [](bool value) { return value ? "true" : "false"; };
  f << "# " << game::kLauncherName << " options (\"" << game::kLauncherExecutable << "\"): written whenever a\n"
       "# setting changes. " << game::kRecompExecutable << " loads them at startup, after " << game::kConfigFile
    << ", without\n"
       "# showing any window.\n"
       "# Command line options (for example those of a Steam shortcut) win over these.\n"
       "# monitor: 1 = primary, 2.. = the others (SDL order).\n"
       "# launcher_*: launcher only. launcher_render_scale is the choice (\"auto\" or 1-3); the\n"
       "# actual scale is draw_resolution_scale_x/y (with \"auto\", computed for the monitor or the\n"
       "# window). launcher_window_*: the chosen window size, kept even when playing fullscreen\n"
       "# (window_width/height are not written then: they are the console video mode).\n"
       "# launcher_ui_*: the launcher's own window. launcher_language: its texts' language (1 English,\n"
       "# 3 German, 4 French, 5 Spanish, 6 Italian; 0 = the Windows display language's).\n";
  f << "monitor = " << o.monitor << "\n";
  f << "fullscreen = " << boolean(o.display != kWindow) << "\n";
  f << "fullscreen_exclusive = " << boolean(o.display == kFullscreen) << "\n";
  // window_width/height are also the console video mode (VdQueryVideoMode, when there is no
  // video_mode_width/height), and the presenter takes the image aspect ratio from it.
  // In fullscreen they are not written: 1280x720 mode, as always. In a window they are (in logical
  // pixels: the SDK converts them with the primary monitor's scale), and if the window is not 16:9
  // a separate 16:9 mode is set so the image is letterboxed instead of distorted (1280x720 does not
  // work: it is the default value and the SDK would fall back to the window size).
  int window_width = MulDiv(o.window.first, 96, int(s.primary_dpi));
  int window_height = MulDiv(o.window.second, 96, int(s.primary_dpi));
  if (o.display == kWindow) {
    f << "window_width = " << window_width << "\n";
    f << "window_height = " << window_height << "\n";
    if (!Is16x9(o.window)) {
      f << "video_mode_width = 1920\n";
      f << "video_mode_height = 1080\n";
    }
  }
  f << "launcher_window_width = " << window_width << "\n";
  f << "launcher_window_height = " << window_height << "\n";
  if (o.scale == 0) {
    f << "launcher_render_scale = \"auto\"\n";
  } else {
    f << "launcher_render_scale = " << o.scale << "\n";
  }
  // resolution_scale = 1 so that draw_resolution_scale_x/y win (even if the base settings say
  // otherwise). With NativeXRenderer the SDK's backend only keeps the GPU in sync, at 1x;
  // launcher_render_scale keeps the choice for Xenos.
  if (o.native) {
    scale = {1, 1};
  }
  f << "resolution_scale = 1\n";
  f << "draw_resolution_scale_x = " << scale.first << "\n";
  f << "draw_resolution_scale_y = " << scale.second << "\n";
  f << "gpu_backend = \"" << (o.vulkan ? "vulkan" : "d3d12") << "\"\n";
  // V-Sync: each frame shown once, never torn (NativeXRenderer's FIFO, D107; the SDK's Direct3D 12 presenter without
  // its tearing flag, its Vulkan one without IMMEDIATE and FIFO_RELAXED), the game's vertical blank following the
  // monitor's (the SDK's vblank_follows_display, recomp change 61: the game never runs ahead of the display and its
  // frames do not queue); or each frame shown as it is ready (tearing; a G-Sync or FreeSync monitor follows the game).
  // Frame generation shows its frames with V-Sync (NativeXRenderer forces FIFO): it keeps the game's vertical blank on
  // the display's too.
  const bool vsync = o.vsync || s.FrameGenerationOn();
  if (game::kHasNativeXRenderer) {
    f << "native_x_renderer_present_mode = \"" << (vsync ? "vsync" : "immediate") << "\"\n";
  }
  f << "d3d12_allow_variable_refresh_rate_and_tearing = " << boolean(!vsync) << "\n";
  f << "vulkan_allow_present_mode_immediate = " << boolean(!vsync) << "\n";
  f << "vulkan_allow_present_mode_fifo_relaxed = " << boolean(!vsync) << "\n";
  f << "vblank_follows_display = " << boolean(vsync) << "\n";
  if (o.any_frame_rate) {
    f << "launcher_any_frame_rate = true\n";
  }
  // The game's own options (game.h).
  if (*game::kFrameRateCvar) {
    // 60 FPS (src/framerate.cpp), or the emulated vblank's rate the game follows.
    if (game::kFrameRateIsBool) {
      f << game::kFrameRateCvar << " = " << boolean(o.frame_rate != 0) << "\n";
    } else {
      f << game::kFrameRateCvar << " = " << o.frame_rate << "\n";
    }
  }
  if (*game::kNoMsaaCvar) {
    // Render surfaces without the game's MSAA (src/msaa.cpp): less GPU work, no edge antialiasing.
    f << game::kNoMsaaCvar << " = " << boolean(o.no_msaa) << "\n";
  }
  if (*game::kUltrawideCvar) {
    // The image format for both renderers: the cameras widened (src/widescreen.cpp) and the Xenos path's image
    // stretched over a screen wider than 16:9, or 16:9 with bars.
    bool fill = !(o.native_aspect > 0.0 && SameAspect(o.native_aspect, kAspect16x9));
    f << game::kUltrawideCvar << " = " << boolean(fill) << "\n";
    f << "present_letterbox = " << boolean(!fill) << "\n";
  }
  if (!game::kLanguages.empty()) {
    // The game's language, and its version where it has two (each variant cvar written, set for the one chosen).
    const game::Language& chosen = game::kLanguages[std::clamp(o.language, 0, int(game::kLanguages.size()) - 1)];
    f << "user_language = " << chosen.id << "\n";
    for (const game::Language& l : game::kLanguages) {
      if (l.variant_cvar) {
        f << l.variant_cvar << " = " << boolean(&l == &chosen) << "\n";
      }
    }
  }
  for (size_t i = 0; i < game::kToggles.size(); ++i) {
    f << game::kToggles[i].cvar << " = " << boolean(o.toggles[i]) << "\n";
  }
  for (size_t i = 0; i < game::kChoices.size(); ++i) {
    const game::Choice& choice = game::kChoices[i];
    const char* value = choice.values[size_t(std::clamp(o.choices[i], 0, int(choice.values.size()) - 1))];
    const char* quote = choice.quoted ? "\"" : "";
    f << choice.cvar << " = " << quote << value << quote << "\n";
  }
  // The Highway gallery (launcher 3.30): the folder of pictures, the one chosen ("" the game's own, "<random>"), where
  // a random one comes from, the favorites, the darkenings (every picture's, each one's).
  if (kHighwayPictures) {
    const game::HighwayGallery& gallery = game::kHighwayGallery;
    std::vector<std::string> dims;
    for (const auto& [name, value] : o.highway_image_dims) dims.push_back(name + ":" + value);
    f << gallery.folder_cvar << " = \"" << Escaped(o.highway_folder) << "\"\n";
    f << gallery.image_cvar << " = \"" << Escaped(o.highway_image) << "\"\n";
    f << gallery.random_from_cvar << " = \"" << (o.highway_random_favorites ? "favorites" : "all") << "\"\n";
    f << gallery.favorites_cvar << " = \"" << Escaped(JoinList(o.highway_favorites)) << "\"\n";
    f << gallery.dim_cvar << " = \"" << o.highway_dim << "\"\n";
    f << gallery.image_dims_cvar << " = \"" << Escaped(JoinList(dims)) << "\"\n";
  }
  // The imported characters left out (launcher next, game::kCharacterImport): the game reads it at its start.
  if (game::kCharacterImport) {
    f << "imported_characters_off = \"" << Escaped(JoinList(o.imported_off)) << "\"\n";
    // Mods > Instruments' and Mods > Stage's switches (GHWoRRecomp 2026-12-02): the game reads them at its start.
    f << "imported_instruments_off = \"" << Escaped(JoinList(o.instruments_off)) << "\"\n";
    f << "imported_venues_off = \"" << Escaped(JoinList(o.venues_off)) << "\"\n";
    f << "launcher_import_offer_seen = " << (o.import_offer_seen ? "true" : "false") << "\n";
    f << "launcher_ghwtde_folder = \"" << Escaped(o.ghwtde_folder) << "\"\n";
    f << "launcher_clonehero_folders = \"" << Escaped(JoinList(o.clonehero_folders)) << "\"\n";
    // Custom > Characters' lists: each a group of its own in the game's menu.
    std::vector<std::string> lists;
    for (const Options::CustomList& list : o.custom_lists) {
      std::string entry = list.name + "=";
      for (size_t i = 0; i < list.groups.size(); ++i) entry += (i ? "," : "") + list.groups[i];
      lists.push_back(std::move(entry));
    }
    f << "imported_character_lists = \"" << Escaped(JoinList(lists)) << "\"\n";
    // Each source game's band in its songs (Mods > Characters): off, or the look it plays in.
    for (const SourceGameInfo& info : SourceGames()) {
      if (!info.band_cvar || info.band_looks.empty()) continue;
      auto it = o.band_looks.find(info.band_cvar);
      f << info.band_cvar << " = \"" << (it != o.band_looks.end() ? it->second : info.band_looks.front()) << "\"\n";
    }
    for (const SourceGameInfo& info : SourceGames()) {
      for (const auto& [cvar, values] : {std::pair{info.kit_cvar, info.kit_values},
                                         std::pair{info.guests_cvar, info.guests_values}}) {
        if (!cvar || values.empty()) continue;
        auto it = o.band_looks.find(cvar);
        f << cvar << " = \"" << (it != o.band_looks.end() ? it->second : values.front()) << "\"\n";
      }
    }
    // Each source game's imported venues' brightness (Mods > Stage), in percent: the game reads it at its start.
    for (const SourceGameInfo& info : SourceGames()) {
      if (!info.venue_brightness_cvar) continue;
      auto it = o.venue_brightness.find(info.venue_brightness_cvar);
      f << info.venue_brightness_cvar << " = " << (it != o.venue_brightness.end() ? it->second : 100) << "\n";
    }
  }
  // The sound in exclusive mode (WASAPI), past Windows' audio engine; the shared output when the device refuses.
  f << "audio_wasapi_exclusive = " << boolean(o.audio_exclusive) << "\n";
  // Settings > Audio (the SDK's change 85): the output device by name ("" = Windows' default), the channels (auto,
  // stereo, mono), the volume (0-100) and the silence while the window is in the background.
  static const char* const kChannelNames[] = {"auto", "stereo", "mono", "surround"};
  f << "audio_output_device = \"" << Escaped(o.audio_device) << "\"\n";
  f << "audio_channels = \"" << kChannelNames[std::clamp(o.audio_channels, 0, int(kAudioChannelsCount) - 1)]
    << "\"\n";
  f << "audio_volume = " << std::clamp(o.audio_volume, 0, 200) << "\n";
  f << "audio_mute_unfocused = " << boolean(o.audio_mute_unfocused) << "\n";
  if (game::kHasOnline) {
    // Settings > Online (the SDK's online_play, experimental): hosting (online_host "") or joining the friend's game at
    // its address; the UDP port; Steam's friends, invites and relays (rexsteam.exe). The friend's address is kept.
    // Through Steam only (game::kOnlineByAddress false): Steam with online play, no friend's address, and no port asked
    // of the router (the SDK's online_upnp).
    const bool by_address = game::kOnlineByAddress;
    f << "online_play = " << boolean(o.online) << "\n";
    f << "online_host = \"" << Escaped(by_address && o.online_join ? o.online_address : std::string()) << "\"\n";
    f << "online_port = " << std::clamp(o.online_port, 1, 65535) << "\n";
    f << "online_steam = " << boolean(by_address ? o.online_steam : o.online) << "\n";
    f << "online_upnp = " << boolean(by_address) << "\n";
    f << "launcher_online_address = \"" << Escaped(o.online_address) << "\"\n";
  }
  // The GPU to draw with (the SDK's change 86: its PCI vendor and device IDs; "" = each renderer's own choice).
  f << "gpu_adapter = \"" << o.gpu_adapter << "\"\n";
  // The SDK's developer keys (F3, F4, `): off, they do nothing in the game (a key on a control plays it either way).
  f << "debug_hotkeys = " << boolean(o.debug_hotkeys) << "\n";
  // Anisotropic filtering for textures with mipmaps, sharper at oblique angles (SDK cvar; the game itself
  // asks for 4x on some textures only): 5 = 16x, 4 = 8x, 3 = 4x, 2 = 2x, 0 = off.
  f << "anisotropic_override = " << o.anisotropic << "\n";
  // NativeXRenderer (native_x_renderer/): draw natively on Vulkan instead of emulating the GPU (game::kNativeXRendererDefault).
  if (game::kHasNativeXRenderer) {
    f << "native_x_renderer = " << boolean(o.native) << "\n";
    // NativeXRenderer's image format and internal resolution (D54).
    f << "# native_x_renderer_fill_screen: NativeXRenderer fills a screen or window that is not 16:9 (true), or keeps\n"
         "# 16:9 with bars (false). native_x_renderer_aspect: with it, the image's aspect ratio (0 = the screen's;\n"
         "# 2.3889 = 21:9, 3.5556 = 32:9, with bars where the screen differs). native_x_renderer_resolution_scale: its\n"
         "# internal resolution, as a multiple of the game's frame height (2 = twice its lines); 0 = the screen's or\n"
         "# the window's.\n";
    bool fill = !(o.native_aspect > 0.0 && SameAspect(o.native_aspect, kAspect16x9));
    f << "native_x_renderer_fill_screen = " << boolean(fill) << "\n";
    {
      char text[32];
      std::snprintf(text, sizeof(text), "%.4f", fill && o.native_aspect > 0.0 ? o.native_aspect : 0.0);
      f << "native_x_renderer_aspect = " << text << "\n";
    }
    // The upscaling (launcher 3.9): FSR 1 and NIS from the internal resolution their quality sets, FSR 3.1 and DLSS at
    // the screen's (they draw the 3D view smaller themselves); FSR 1 and NIS on the 3D scene only (3.27) at the screen's
    // too, the scene drawn smaller (native_x_renderer_scene_scale below).
    int upscaler = !game::kHasDlaa && IsTemporal(o.upscaler) ? kUpscaleOff : o.upscaler;
    Size output = s.OutputSize();
    double aspect = ImageAspect(output, o.native_aspect);
    int quality = FitUpscaleQuality(upscaler, o.upscale_quality, output, aspect);
    // A lower resolution on the 3D scene only (3.27): FSR 1's or NIS's quality, or a lower internal resolution without
    // them, as the scene's fraction of the screen's.
    double scene_fraction = SceneFraction(o, output);
    bool scene_scaled = scene_fraction > 0.0;
    int height = IsTemporal(upscaler) || scene_scaled ? 0
                 : IsSpatial(upscaler)               ? SpatialHeight(output, aspect, quality)
                                                     : o.native_height;
    {
      char text[32];
      std::snprintf(text, sizeof(text), "%.6f", height > 0 ? double(height) / kGuestHeight : 0.0);
      std::string value = text;
      value.erase(value.find_last_not_of('0') + 1);
      if (value.back() == '.') value.pop_back();
      f << "native_x_renderer_resolution_scale = " << value << "\n";
    }
    // A lower resolution on the 3D scene only (launcher 3.27, NativeXRenderer's D174): the scene's fraction of the
    // internal resolution on each axis, 0 for the whole of it; what a lower resolution lowers, and the height chosen
    // without FSR 1 or NIS (the internal resolution is then the screen's).
    if (game::kLowResolutions) {
      f << "# native_x_renderer_scene_scale: the 3D scene drawn at this fraction of the internal resolution on each\n"
           "# axis (0.125 to 1; FSR 1's and NIS's qualities: 0.769, 0.667, 0.588, 0.5, 0.333) and enlarged by\n"
           "# native_x_renderer_scaling before the HUD and the game's effects; 0 = the whole internal resolution.\n"
           "# launcher_lower_resolution: what the launcher's lower resolutions lower: scene (the 3D scene only) or\n"
           "# image (the whole image). launcher_internal_height: the internal resolution chosen for the scene.\n";
      char text[32];
      std::snprintf(text, sizeof(text), "%.6f", scene_fraction);
      std::string value = text;
      value.erase(value.find_last_not_of('0') + 1);
      if (value.back() == '.') value.pop_back();
      f << "native_x_renderer_scene_scale = " << value << "\n";
      f << "launcher_lower_resolution = \"" << (o.lower_scene ? "scene" : "image") << "\"\n";
      f << "launcher_internal_height = " << (scene_scaled && upscaler == kUpscaleOff ? o.native_height : 0) << "\n";
    }
    // How the image is scaled into the window, and sharpened (D115).
    f << "# native_x_renderer_scaling: bilinear, fsr (AMD FSR 1) or nis (NVIDIA Image Scaling), when the internal\n"
         "# resolution is lower than the screen's. native_x_renderer_sharpness: 0 to 1 (0 none), or -1 for the\n"
         "# filter's default (bilinear none, fsr RCAS at 0.2 stops, nis 0.5); AMD CAS sharpens the bilinear image.\n"
         "# launcher_upscaling_quality: the launcher's Quality row (native, ultra_quality, quality, balanced,\n"
         "# performance, ultra_performance), which sets the internal resolution with fsr and nis.\n";
    f << "native_x_renderer_scaling = \""
      << (upscaler == kUpscaleFsr1 ? "fsr" : upscaler == kUpscaleNis ? "nis" : "bilinear") << "\"\n";
    {
      char text[32];
      std::snprintf(text, sizeof(text), "%g", SharpnessValue(upscaler, o.sharpness));
      f << "native_x_renderer_sharpness = " << text << "\n";
    }
    f << "launcher_upscaling_quality = \"" << kUpscaleQualityNames[std::clamp(quality, 0, kUpscaleQualityCount - 1)]
      << "\"\n";
    // NativeXRenderer's own antialiasing, or the temporal upscaler's mode (D47-D49, D116; the upscaling modes are
    // experimental, D53).
    f << "# native_x_renderer_antialiasing: smaa, fxaa or off"
      << (game::kHasDlaa ? "; with FSR 3.1 or DLSS, their mode: fsr_native or dlaa (antialiasing\n"
                           "# alone), fsr_quality / dlss_quality, _balanced, _performance, _ultra_performance\n"
                           "# (experimental)"
                         : "")
      << ".\n";
    std::string native_aa = kNativeAntialiasingNames[std::clamp(o.native_aa, 0, kNativeAntialiasingCount - 1)];
    if (IsTemporal(upscaler)) {
      const char* prefix = upscaler == kUpscaleDlss ? "dlss_" : "fsr_";
      native_aa = upscaler == kUpscaleDlss && quality == kQualityNative
                      ? std::string("dlaa")
                      : prefix + std::string(kUpscaleQualityNames[std::clamp(quality, 0, kUpscaleQualityCount - 1)]);
    }
    f << "native_x_renderer_antialiasing = \"" << native_aa << "\"\n";
    // DLSS's model (launcher 3.24), kept whatever the upscaler: NativeXRenderer reads it with DLSS only.
    if (game::kHasDlssModel) {
      f << "# native_x_renderer_dlss_model: with DLSS, transformer (NVIDIA's own model for each mode), k (the first\n"
           "# Transformer model in every mode) or cnn (the earlier one).\n";
      f << "native_x_renderer_dlss_model = \"" << kDlssModelNames[std::clamp(o.dlss_model, 0, kDlssModelCount - 1)]
        << "\"\n";
    }
    // Frame generation (D123), where FSR 3.1 and DLSS are offered: written as it applies (with FSR 3.1 or DLSS, and
    // the frame rate it needs).
    if (game::kHasDlaa) {
      f << "# native_x_renderer_frame_generation: AMD FSR 3.1's, with FSR 3.1 or DLSS; the frame rate chosen is the\n"
           "# one shown, the game runs at half (experimental).\n";
      // Without the row (kFrameGenerationRow), the value read is written back: a test by hand stays.
      f << "native_x_renderer_frame_generation = "
        << boolean(kFrameGenerationRow ? s.FrameGenerationOn() : o.frame_generation) << "\n";
    }
    // The shadow maps' resolution (D92): 0 = the internal resolution's, as everything else; 2 or 4 = at least twice
    // or four times the game's.
    if (game::kShadowQuality) {
      f << "native_x_renderer_shadow_scale = " << (o.shadow_quality == 2 ? 4 : o.shadow_quality == 1 ? 2 : 0) << "\n";
    }
    // Ambient occlusion of NativeXRenderer's own (launcher 3.31): off leaves the game's own.
    if (game::kAmbientOcclusion) {
      static constexpr const char* kQualities[] = {"off", "low", "medium", "high", "ultra"};
      f << "native_x_renderer_ao = \"" << kQualities[std::clamp(o.ambient_occlusion, 0, 4)] << "\"\n";
    }
    // The main 3D view's textures sharper (launcher 3.31), in mip levels.
    if (game::kTextureDetail) {
      f << "native_x_renderer_texture_lod_bias = "
        << (o.texture_detail == 2 ? "-1.0" : o.texture_detail == 1 ? "-0.5" : "0.0") << "\n";
      // With DLSS or FSR 3.1 only (NativeXRenderer reads it with them), kept whatever the upscaler.
      f << "native_x_renderer_upscaler_lod_bias = " << (o.upscaler_texture_detail ? "-1.0" : "0.0") << "\n";
    }
  }
  // The keyboard and the mouse as the player's controller (the SDK's mnk driver): its keys are lists of
  // alternatives ("Q,I"), each optionally with Shift+, Ctrl+ or Alt+.
  f << "# Keyboard and mouse: mnk_mode plays with them; mnk_mouse moves the camera (the right stick) with the\n"
       "# mouse, mnk_sensitivity its speed; keybind_*: each control's keys, comma-separated alternatives.\n";
  f << "mnk_mode = " << boolean(o.mnk) << "\n";
  f << "mnk_mouse = " << boolean(o.mnk_mouse) << "\n";
  const bool keyboard_drums = KeyboardDrums(o);
  if (*game::kKeyboardTapTarget) {
    // Off while the keyboard plays drums: its pads are not frets.
    f << "mnk_tap_target = \"" << (o.keyboard_tap && !keyboard_drums ? game::kKeyboardTapTarget : "") << "\"\n";
    f << "gamepad_tap_target = \"" << (o.gamepad_tap ? game::kKeyboardTapTarget : "") << "\"\n";
  }
  if (game::kHasGh3PadLayout) {
    f << "gamepad_guitar_layout = \"" << (o.gh3_pad ? "gh3" : "guitar") << "\"\n";
    f << "keyboard_guitar_layout = \"" << (o.gh3_keyboard ? "gh3" : "guitar") << "\"\n";
  }
  {
    char text[32];
    std::snprintf(text, sizeof(text), "%.2f", double(o.mnk_sensitivity));
    f << "mnk_sensitivity = " << text << "\n";
  }
  // The keys of what the keyboard plays; while it plays drums or sings the guitar's are kept for later.
  const bool keyboard_sings = KeyboardSings(o);
  for (int i = 0; i < int(Bind::kCount); ++i) {
    f << kBinds[i].cvar << " = \""
      << (keyboard_drums ? o.drum_binds[size_t(i)] : keyboard_sings ? o.pad_binds[size_t(i)] : o.binds[i]) << "\"\n";
  }
  if (game::kHasDrums) {
    for (int i = 0; i < int(Bind::kCount); ++i) {
      f << "launcher_drums_" << kBinds[i].cvar << " = \"" << o.drum_binds[size_t(i)] << "\"\n";
    }
  }
  if (game::kHasMicrophones) {
    for (int i = 0; i < int(Bind::kCount); ++i) {
      f << "launcher_pad_" << kBinds[i].cvar << " = \"" << o.pad_binds[size_t(i)] << "\"\n";
    }
  }
  if (keyboard_drums || keyboard_sings) {
    for (int i = 0; i < int(Bind::kCount); ++i) {
      f << "launcher_guitar_" << kBinds[i].cvar << " = \"" << o.binds[i] << "\"\n";
    }
  }
  // The controllers' layouts: per SDL gamepad type, which button presses each Xbox 360 control
  // ("ps5:a=east,b=south"), then per controller (its serial number or GUID: "<GUID>:x=north,y=west"); empty: the
  // standard layout.
  f << "gamepad_remap = \"" << o.gamepad_remap << "\"\n";
  f << "gamepad_device_remap = \"" << Escaped(o.device_remap) << "\"\n";
  if (game::kHasGh3PadLayout) {
    // Each controller's buttons in a song on Guitar Hero III's layout ("<GUID>:orange=north,star=back|dpup").
    f << "gamepad_song_binds = \"" << Escaped(o.song_binds) << "\"\n";
    // Each controller's play style where it is not the default's ("<GUID>=guitar": a guitar through an adapter).
    f << "gamepad_device_guitar_layout = \"" << Escaped(o.guitar_layouts) << "\"\n";
  }
  if (game::kHasWhammy) {
    // The whammy bars calibrated: each controller's axis, its value at rest and all the way ("<GUID>=rx:-32768:32767").
    f << "gamepad_whammy_calibration = \"" << Escaped(o.whammy_calibration) << "\"\n";
    // The tilts assigned: each controller's axis, or ax ay az for its accelerometer, its value at rest and tilted.
    f << "gamepad_tilt_calibration = \"" << Escaped(o.tilt_calibration) << "\"\n";
  }
  if (game::kHasMicrophones) {
    f << "# Singing: usb_microphone_1/2 are the recording devices of the game's two microphones (\"default\" = the\n"
         "# system's, empty = none); usb_microphone_*_channel the channel each takes (0 = all mixed), *_gain its\n"
         "# gain in dB;\n"
         "# gamepad_device_subtypes (below) each controller's part.\n";
    for (int i = 0; i < 2; ++i) {
      std::string n = std::to_string(i + 1);
      f << "usb_microphone_" << n << " = \"" << Escaped(o.microphones[size_t(i)]) << "\"\n";
      f << "usb_microphone_" << n << "_channel = " << o.microphone_channels[size_t(i)] << "\n";
      f << "usb_microphone_" << n << "_gain = " << o.microphone_gains[size_t(i)] << "\n";
    }
  }
  if (game::kHasMicrophones || game::kHasDrums) {
    // Each controller's part: its serial number or GUID = 1 for the singer, 8 for drums (8:1 four lanes).
    f << "gamepad_device_subtypes = \"" << o.device_subtypes << "\"\n";
  }
  f << "launcher_language = " << o.launcher_language << "\n";
  f << "launcher_check_updates = " << boolean(o.check_updates) << "\n";
  f << "launcher_beta_updates = " << boolean(o.beta_updates) << "\n";
  if (kHighwayPictures) {
    f << "launcher_highway_recent = \"" << Escaped(JoinList(o.highway_recent)) << "\"\n";
  }
  if (o.last_update_check > 0) {
    f << "launcher_last_update_check = " << o.last_update_check << "\n";
  }
  f << "launcher_ui_fullscreen = " << boolean(o.ui_fullscreen) << "\n";
  f << "launcher_ui_maximized = " << boolean(o.ui_maximized) << "\n";
  if (o.ui_size.first > 0 && o.ui_size.second > 0) {
    f << "launcher_ui_width = " << o.ui_size.first << "\n";
    f << "launcher_ui_height = " << o.ui_size.second << "\n";
  }
  return bool(f);
}

}  // namespace launcher
