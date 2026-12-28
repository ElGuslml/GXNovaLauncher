// The Controls tab (Gustavo's 2026-10-28 mockup): the devices on the left (the controllers SDL sees, then the keyboard,
// then the microphone where the game sings: page_microphone.cpp), the chosen one's mapping in the middle (each of the
// game's functions, or each Xbox 360 control, and what presses it; the microphone's device) and its help on the right,
// with Reset. Every change is saved at once.
//
// A controller's mapping is its own: the SDK's gamepad_device_remap (recomp change 59,
// thirdparty/rexglue-sdk/src/input/sdl/sdl_input_driver.cpp), a section per controller named by its serial number or
// GUID (PadKey), applied after gamepad_remap's sections for its type (change 36: one layout per type of controller,
// as launchers before 3.4 kept them, still read). The names, the standard layout and the order sections apply in are
// the SDK's, repeated here. The keyboard's rows are page_keyboard.cpp's.
//
// A controller on Guitar Hero III's layout in a song (game::kHasGh3PadLayout, launcher 3.23) has its own buttons there,
// apart from the menus': the SDK's gamepad_song_binds (recomp change 113), the frets, the open note, Star Power and the
// whammy bar, each on up to two inputs ("In a song"); its gamepad_device_remap is then the menus' ("Navigation").

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_joystick.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "app.h"
#include "controllers.h"
#include "launcher_log.h"
#include "pages.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

namespace {

// --- gamepad_remap, as the SDK reads it ---

constexpr int kInputLeftTrigger = 32;
constexpr int kInputRightTrigger = 33;
constexpr uint64_t Bit(int input) { return uint64_t(1) << input; }

// The D-pad's four directions too (GHWoRRecomp issue #19, the SDK's gamepad_remap): a Wii guitar through a raphnet
// adapter strums on buttons its mapping may not put on the D-pad.
constexpr int kControls = 17;
enum Control : int { kA, kB, kX, kY, kLB, kRB, kLT, kRT, kLS, kRS, kStart, kBack, kGuide, kDUp, kDDown, kDLeft, kDRight };
constexpr const char* kControlNames[kControls] = {"a",  "b",  "x",     "y",    "lb",    "rb",   "lt",     "rt",    "ls",
                                                  "rs", "start", "back", "guide", "dpup", "dpdown", "dpleft", "dpright"};

struct InputName {
  const char* name;
  int input;
};
constexpr InputName kInputNames[] = {
    {"south", SDL_GAMEPAD_BUTTON_SOUTH},
    {"east", SDL_GAMEPAD_BUTTON_EAST},
    {"west", SDL_GAMEPAD_BUTTON_WEST},
    {"north", SDL_GAMEPAD_BUTTON_NORTH},
    {"back", SDL_GAMEPAD_BUTTON_BACK},
    {"guide", SDL_GAMEPAD_BUTTON_GUIDE},
    {"start", SDL_GAMEPAD_BUTTON_START},
    {"ls", SDL_GAMEPAD_BUTTON_LEFT_STICK},
    {"rs", SDL_GAMEPAD_BUTTON_RIGHT_STICK},
    {"lb", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    {"rb", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    {"dpup", SDL_GAMEPAD_BUTTON_DPAD_UP},
    {"dpdown", SDL_GAMEPAD_BUTTON_DPAD_DOWN},
    {"dpleft", SDL_GAMEPAD_BUTTON_DPAD_LEFT},
    {"dpright", SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
    {"misc1", SDL_GAMEPAD_BUTTON_MISC1},
    {"paddle1", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1},
    {"paddle2", SDL_GAMEPAD_BUTTON_LEFT_PADDLE1},
    {"paddle3", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2},
    {"paddle4", SDL_GAMEPAD_BUTTON_LEFT_PADDLE2},
    {"touchpad", SDL_GAMEPAD_BUTTON_TOUCHPAD},
    {"misc2", SDL_GAMEPAD_BUTTON_MISC2},
    {"misc3", SDL_GAMEPAD_BUTTON_MISC3},
    {"misc4", SDL_GAMEPAD_BUTTON_MISC4},
    {"misc5", SDL_GAMEPAD_BUTTON_MISC5},
    {"misc6", SDL_GAMEPAD_BUTTON_MISC6},
    {"lt", kInputLeftTrigger},
    {"rt", kInputRightTrigger},
};

using Sources = std::array<uint64_t, kControls>;

// The standard layout (the SDK's kDefaultSources).
constexpr Sources kDefaultSources = {
    Bit(SDL_GAMEPAD_BUTTON_SOUTH) | Bit(SDL_GAMEPAD_BUTTON_LEFT_PADDLE2),
    Bit(SDL_GAMEPAD_BUTTON_EAST) | Bit(SDL_GAMEPAD_BUTTON_LEFT_PADDLE1),
    Bit(SDL_GAMEPAD_BUTTON_WEST) | Bit(SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2),
    Bit(SDL_GAMEPAD_BUTTON_NORTH) | Bit(SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1),
    Bit(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER),
    Bit(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER),
    Bit(kInputLeftTrigger),
    Bit(kInputRightTrigger),
    Bit(SDL_GAMEPAD_BUTTON_LEFT_STICK),
    Bit(SDL_GAMEPAD_BUTTON_RIGHT_STICK),
    Bit(SDL_GAMEPAD_BUTTON_START),
    Bit(SDL_GAMEPAD_BUTTON_BACK),
    Bit(SDL_GAMEPAD_BUTTON_GUIDE) | Bit(SDL_GAMEPAD_BUTTON_MISC1) | Bit(SDL_GAMEPAD_BUTTON_TOUCHPAD),
    Bit(SDL_GAMEPAD_BUTTON_DPAD_UP),
    Bit(SDL_GAMEPAD_BUTTON_DPAD_DOWN),
    Bit(SDL_GAMEPAD_BUTTON_DPAD_LEFT),
    Bit(SDL_GAMEPAD_BUTTON_DPAD_RIGHT),
};

std::string_view Trim(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}

template <typename F>
void ForEachPiece(std::string_view s, char separator, F f) {
  while (true) {
    size_t end = s.find(separator);
    f(Trim(s.substr(0, end)));
    if (end == std::string_view::npos) return;
    s.remove_prefix(end + 1);
  }
}

bool EqualsCI(std::string_view a, std::string_view b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
         });
}

// A section's type ("*", "ps5"...), or empty for a piece that is not a section.
std::string_view SectionType(std::string_view section) {
  size_t colon = section.find(':');
  return colon == std::string_view::npos ? std::string_view() : Trim(section.substr(0, colon));
}

// Moves the controls a section lists ("control=input|input,...") onto their inputs.
void ApplyEntries(std::string_view entries, Sources& sources) {
  ForEachPiece(entries, ',', [&](std::string_view entry) {
    size_t equals = entry.find('=');
    if (equals == std::string_view::npos) return;
    std::string_view control = Trim(entry.substr(0, equals));
    auto c = std::find_if(std::begin(kControlNames), std::end(kControlNames),
                          [&](const char* name) { return EqualsCI(control, name); });
    if (c == std::end(kControlNames)) return;
    uint64_t mask = 0;
    ForEachPiece(entry.substr(equals + 1), '|', [&](std::string_view input) {
      auto i = std::find_if(std::begin(kInputNames), std::end(kInputNames),
                            [&](const InputName& n) { return EqualsCI(input, n.name); });
      if (i != std::end(kInputNames)) mask |= Bit(i->input);
    });
    sources[size_t(c - std::begin(kControlNames))] = mask;
  });
}

// The sources of each control for `type`: the standard layout, then gamepad_remap's '*' sections, then (with
// `with_type`) the sections of `type`.
Sources SourcesFor(std::string_view text, std::string_view type, bool with_type) {
  Sources sources = kDefaultSources;
  for (int pass = 0; pass < (with_type ? 2 : 1); ++pass) {
    ForEachPiece(text, ';', [&](std::string_view section) {
      std::string_view section_type = SectionType(section);
      if (section_type.empty() || !(pass == 0 ? section_type == "*" : EqualsCI(section_type, type))) {
        return;
      }
      ApplyEntries(section.substr(section.find(':') + 1), sources);
    });
  }
  return sources;
}

// The entries that give `sources` from `base`: "control=input|input,...".
std::string EntriesFrom(const Sources& sources, const Sources& base) {
  std::string entries;
  for (int c = 0; c < kControls; ++c) {
    if (sources[size_t(c)] == base[size_t(c)]) continue;
    std::string inputs;
    for (const InputName& n : kInputNames) {
      if (sources[size_t(c)] & Bit(n.input)) inputs += (inputs.empty() ? "" : "|") + std::string(n.name);
    }
    entries += (entries.empty() ? "" : ",") + std::string(kControlNames[c]) + "=" + inputs;
  }
  return entries;
}

// gamepad_device_remap's section of the controller `key`: its name is cut at the section's last ':' (the entries
// have none; a serial number may).
bool IsSectionOf(std::string_view section, std::string_view key) {
  size_t colon = section.rfind(':');
  return colon != std::string_view::npos && EqualsCI(Trim(section.substr(0, colon)), key);
}

// A controller's layout: its type's (gamepad_remap), then its own section of gamepad_device_remap (`device_text`).
Sources DeviceSources(std::string_view text, std::string_view device_text, std::string_view type,
                      std::string_view key) {
  Sources sources = SourcesFor(text, type, true);
  ForEachPiece(device_text, ';', [&](std::string_view section) {
    if (IsSectionOf(section, key)) ApplyEntries(section.substr(section.rfind(':') + 1), sources);
  });
  return sources;
}

// gamepad_device_remap with the controller `key`'s section replaced by one holding what `sources` changes from `base`
// (its type's layout); none when nothing does.
std::string WithDeviceLayout(std::string_view device_text, std::string_view key, const Sources& sources,
                             const Sources& base) {
  std::string entries = EntriesFrom(sources, base);
  std::string out;
  ForEachPiece(device_text, ';', [&](std::string_view section) {
    if (section.empty() || IsSectionOf(section, key)) return;
    out += (out.empty() ? "" : ";") + std::string(section);
  });
  if (!entries.empty()) {
    out += (out.empty() ? "" : ";") + std::string(key) + ":" + entries;
  }
  return out;
}

// A trigger is the input pressed only from released (under 10 %) to nearly all the way (over 90 %).
constexpr Sint16 kTriggerFree = 3277;
constexpr Sint16 kTriggerPressed = 29491;

// --- The whammy bar (game::kHasWhammy): the SDK's gamepad_whammy_calibration (recomp change 60) ---

// What a bar or a tilt can be on, as the SDK names them: SDL_GamepadAxis's order, then the accelerometer's axes, then
// an Xbox One guitar's tilt, its GameInput report's byte (launcher 3.23, the SDK's change 110).
constexpr const char* kAxisNames[] = {"lx", "ly", "rx", "ry", "lt", "rt", "ax", "ay", "az", "gip"};
constexpr int kAccelSource = SDL_GAMEPAD_AXIS_COUNT;
constexpr int kGipTiltSource = kAccelSource + 3;
// The SDK's gamepad_tilt_calibration: 32767 from a fifth short of the position held, as the game takes only the
// axis's very end.
constexpr double kTiltReachedAt = 0.8;

// As the row shows it: LX ... RT.
std::string AxisLabel(int axis) {
  std::string label = kAxisNames[axis];
  for (char& c : label) c = char(std::toupper(static_cast<unsigned char>(c)));
  return label;
}

// An axis's span of values: a stick's -32768 to 32767, a trigger's 0 to 32767, an accelerometer's about 2 g, in
// thousandths of m/s2.
double AxisSpan(int axis) {
  return axis == kGipTiltSource ? 255.0
         : axis >= kAccelSource ? 20000.0
         : axis < SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? 65535.0
                                                : 32767.0;
}

struct WhammyEntry {
  int axis = -1;  // -1: not calibrated
  int rest = 0;
  int full = 0;
};

// gamepad_whammy_calibration's entry for the controller `key` ("key=axis:rest:full"; the key is cut at the entry's
// last '=').
WhammyEntry WhammyEntryOf(std::string_view text, std::string_view key) {
  WhammyEntry found;
  ForEachPiece(text, ',', [&](std::string_view entry) {
    size_t equals = entry.rfind('=');
    if (equals == std::string_view::npos || !EqualsCI(Trim(entry.substr(0, equals)), key)) return;
    std::string value(Trim(entry.substr(equals + 1)));
    char axis[3] = {};
    WhammyEntry e;
    if (std::sscanf(value.c_str(), "%2[a-z]:%d:%d", axis, &e.rest, &e.full) != 3 || e.rest == e.full) return;
    for (int i = 0; i < int(std::size(kAxisNames)); ++i) {
      if (std::string_view(axis) == kAxisNames[i]) e.axis = i;
    }
    if (e.axis >= 0) found = e;
  });
  return found;
}

// gamepad_whammy_calibration with the controller `key`'s entry replaced by `value` ("axis:rest:full"), or without it
// when `value` is empty.
std::string WithWhammyEntry(std::string_view text, std::string_view key, const std::string& value) {
  std::string out;
  ForEachPiece(text, ',', [&](std::string_view entry) {
    size_t equals = entry.rfind('=');
    if (entry.empty() || (equals != std::string_view::npos && EqualsCI(Trim(entry.substr(0, equals)), key))) return;
    out += (out.empty() ? "" : ",") + std::string(entry);
  });
  if (!value.empty()) {
    out += (out.empty() ? "" : ",") + std::string(key) + "=" + value;
  }
  return out;
}

// The input a control shows: the first of its sources in the names' order (A shows South, not the Elite's
// paddle that also presses it), or -1.
int PrimaryInput(uint64_t sources) {
  for (const InputName& n : kInputNames) {
    if (sources & Bit(n.input)) return n.input;
  }
  return -1;
}

// --- gamepad_song_binds (recomp change 113), as the SDK reads it ---

// The controls of Guitar Hero III's layout in a song, as the SDK names them, and the sticks pushed as two more inputs.
// GXNova: and strummed as a guitar (strum up and down, the tilt), and a drum kit's kick (the SDK's
// gamepad_strum_song_binds and gamepad_drum_song_binds use the same names). Guitar Hero III's layout has the first eight.
constexpr int kSongActions = 12;
constexpr int kGh3SongActions = 8;
constexpr const char* kSongActionNames[kSongActions] = {"green", "red",  "yellow", "blue",     "orange",     "open",
                                                        "star",  "whammy", "strum_up", "strum_down", "tilt", "kick"};
constexpr int kSongStrumUp = 8;
constexpr int kSongStrumDown = 9;
constexpr int kSongTilt = 10;
constexpr int kSongKick = 11;
// Which buttons for songs: Guitar Hero III's layout, strummed as a guitar, a drum kit's.
enum SongSet { kSetGh3, kSetStrum, kSetDrums };
constexpr int kInputLeftStick = 34;
constexpr int kInputRightStick = 35;
constexpr int kSongOpen = 5;
constexpr int kSongStar = 6;
constexpr int kSongWhammy = 7;
// Each control's two chips (an input's token each, "" for none); Guitar Hero III's own, the SDK's defaults.
using SongTokens = std::array<std::array<std::string, 2>, kSongActions>;
SongTokens DefaultSongTokens(SongSet set = kSetGh3) {
  if (set == kSetStrum) {
    return {{{"south", ""}, {"east", ""}, {"north", ""}, {"west", ""}, {"lb", ""}, {"", ""},
             {"back", ""}, {"rstick", ""}, {"dpup", ""}, {"dpdown", ""}, {"", ""}, {"", ""}}};
  }
  if (set == kSetDrums) {
    return {{{"south", ""}, {"east", ""}, {"north", ""}, {"west", ""}, {"rb", ""}, {"", ""},
             {"back", ""}, {"", ""}, {"", ""}, {"", ""}, {"", ""}, {"lb", ""}}};
  }
  return {{{"lt", ""},
           {"lb", ""},
           {"rb", ""},
           {"rt", ""},
           {"south", ""},
           {"east", ""},
           {"back", "dpad"},
           {"lstick", "rstick"},
           {"", ""},
           {"", ""},
           {"", ""},
           {"", ""}}};
}
// The rows' swatches: the frets' colors (the game's), the open note's purple; none for Star Power and the bar.
constexpr uint32_t kSongColors[kSongActions] = {0x3FAE5F, 0xD9443A, 0xE8C547, 0x3E82D6, 0xEB8A35, 0x9B6BD6,
                                                0,        0,        0,        0,        0,        0};

// The inputs a token is: a button or a trigger (gamepad_remap's names), the D-pad's four directions, a stick.
uint64_t TokenBits(std::string_view token) {
  if (token.empty()) return 0;
  if (token == "dpad") {
    return Bit(SDL_GAMEPAD_BUTTON_DPAD_UP) | Bit(SDL_GAMEPAD_BUTTON_DPAD_DOWN) | Bit(SDL_GAMEPAD_BUTTON_DPAD_LEFT) |
           Bit(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
  }
  if (token == "lstick") return Bit(kInputLeftStick);
  if (token == "rstick") return Bit(kInputRightStick);
  for (const InputName& n : kInputNames) {
    if (EqualsCI(token, n.name)) return Bit(n.input);
  }
  return 0;
}

// gamepad_song_binds' section of the controller `key` over Guitar Hero III's own: each control's first two inputs.
SongTokens SongTokensOf(std::string_view text, std::string_view key, SongSet set = kSetGh3) {
  SongTokens tokens = DefaultSongTokens(set);
  ForEachPiece(text, ';', [&](std::string_view section) {
    if (!IsSectionOf(section, key)) return;
    ForEachPiece(section.substr(section.rfind(':') + 1), ',', [&](std::string_view entry) {
      size_t equals = entry.find('=');
      if (equals == std::string_view::npos) return;
      std::string_view action = Trim(entry.substr(0, equals));
      for (int a = 0; a < kSongActions; ++a) {
        if (!EqualsCI(action, kSongActionNames[a])) continue;
        std::array<std::string, 2> chips;
        size_t n = 0;
        ForEachPiece(entry.substr(equals + 1), '|', [&](std::string_view input) {
          if (!input.empty() && n < 2 && TokenBits(input)) chips[n++] = std::string(input);
        });
        tokens[size_t(a)] = chips;
      }
    });
  });
  return tokens;
}

// gamepad_song_binds with the controller `key`'s section replaced by one holding what `tokens` changes from Guitar
// Hero III's own; none when nothing does.
std::string WithSongTokens(std::string_view text, std::string_view key, const SongTokens& tokens,
                           SongSet set = kSetGh3) {
  const SongTokens defaults = DefaultSongTokens(set);
  std::string entries;
  for (int a = 0; a < kSongActions; ++a) {
    const auto& chips = tokens[size_t(a)];
    if (chips == defaults[size_t(a)]) continue;
    std::string inputs;
    for (const std::string& chip : chips) {
      if (!chip.empty()) inputs += (inputs.empty() ? "" : "|") + chip;
    }
    entries += (entries.empty() ? "" : ",") + std::string(kSongActionNames[a]) + "=" + inputs;
  }
  std::string out;
  ForEachPiece(text, ';', [&](std::string_view section) {
    if (section.empty() || IsSectionOf(section, key)) return;
    out += (out.empty() ? "" : ";") + std::string(section);
  });
  if (!entries.empty()) {
    out += (out.empty() ? "" : ";") + std::string(key) + ":" + entries;
  }
  return out;
}

// --- gamepad_device_guitar_layout: each controller's play style ---

// A controller's play style: its own entry ("key=gh3" or "key=guitar", the key cut at the entry's last '='), else
// every controller's (`all`, the options file's gamepad_guitar_layout).
bool Gh3StyleOf(std::string_view text, std::string_view key, bool all) {
  bool gh3 = all;
  ForEachPiece(text, ',', [&](std::string_view entry) {
    size_t equals = entry.rfind('=');
    if (equals == std::string_view::npos || !EqualsCI(Trim(entry.substr(0, equals)), key)) return;
    std::string_view value = Trim(entry.substr(equals + 1));
    if (EqualsCI(value, "gh3")) gh3 = true;
    if (EqualsCI(value, "guitar") || EqualsCI(value, "strum")) gh3 = false;
  });
  return gh3;
}

// --- The controllers ---

struct Pad {
  SDL_JoystickID id = 0;
  std::string name;
  SDL_GamepadType type = SDL_GAMEPAD_TYPE_UNKNOWN;
  SDL_JoystickType kind = SDL_JOYSTICK_TYPE_GAMEPAD;  // a guitar or a drum kit (XInput's subtype, through SDL)
};

std::vector<Pad> ConnectedPads() {
  std::vector<Pad> pads;
  int count = 0;
  SDL_JoystickID* ids = Gamepads(&count);
  for (int i = 0; i < count; ++i) {
    Pad pad;
    pad.id = ids[i];
    const char* name = SDL_GetGamepadNameForID(ids[i]);
    pad.name = name && *name ? name : "";
    pad.type = SDL_GetGamepadTypeForID(ids[i]);
    pad.kind = JoystickTypeFor(ids[i]);  // a PS4 guitar's dongle a guitar (SDL says gamepad)
    pads.push_back(std::move(pad));
  }
  SDL_free(ids);
  return pads;
}

enum class Family { kXbox, kPlayStation, kNintendo };

Family FamilyOf(SDL_GamepadType type) {
  switch (type) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
      return Family::kPlayStation;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
      return Family::kNintendo;
    default:
      return Family::kXbox;
  }
}

const char* TypeName(SDL_GamepadType type, const Texts& t) {
  switch (type) {
    case SDL_GAMEPAD_TYPE_XBOX360:
      return "Xbox 360";
    case SDL_GAMEPAD_TYPE_XBOXONE:
      return "Xbox One / Series";
    case SDL_GAMEPAD_TYPE_PS3:
      return "PlayStation 3";
    case SDL_GAMEPAD_TYPE_PS4:
      return "PlayStation 4";
    case SDL_GAMEPAD_TYPE_PS5:
      return "PlayStation 5";
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
      return "Nintendo Switch Pro";
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
      return "Joy-Con";
    default:
      return t.controller;
  }
}

// How a physical input is labeled on a controller of `type`: text, or an icon (PlayStation symbols, the
// D-pad's arrows).
struct Label {
  std::string text;
  Icon icon = Icon::kNone;
  ImU32 color = col::kText;
};

Label LabelOf(int input, SDL_GamepadType type) {
  Family family = FamilyOf(type);
  bool ps4 = type == SDL_GAMEPAD_TYPE_PS4;
  bool ps5 = type == SDL_GAMEPAD_TYPE_PS5;
  bool one = type == SDL_GAMEPAD_TYPE_XBOXONE;
  // The face buttons by position: South, East, West, North.
  if (input >= 0 && input <= SDL_GAMEPAD_BUTTON_NORTH) {
    if (family == Family::kPlayStation) {
      constexpr Icon kIcons[] = {Icon::kPsCross, Icon::kPsCircle, Icon::kPsSquare, Icon::kPsTriangle};
      constexpr ImU32 kColors[] = {Hex(0x7CB2E8), Hex(0xF07B6B), Hex(0xE6A4D7), Hex(0x5BC489)};
      return {"", kIcons[input], kColors[input]};
    }
    if (family == Family::kNintendo) {
      constexpr const char* kNames[] = {"B", "A", "Y", "X"};
      return {kNames[input]};
    }
    constexpr const char* kNames[] = {"A", "B", "X", "Y"};
    constexpr ImU32 kColors[] = {col::kGlyphA, col::kGlyphB, col::kGlyphX, col::kGlyphY};
    return {kNames[input], Icon::kNone, kColors[input]};
  }
  auto pick = [family](const char* xbox, const char* playstation, const char* nintendo) {
    return Label{family == Family::kPlayStation ? playstation : family == Family::kNintendo ? nintendo : xbox};
  };
  switch (input) {
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
      return pick("LB", "L1", "L");
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
      return pick("RB", "R1", "R");
    case kInputLeftTrigger:
      return pick("LT", "L2", "ZL");
    case kInputRightTrigger:
      return pick("RT", "R2", "ZR");
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:
      return pick("LS", "L3", "LS");
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
      return pick("RS", "R3", "RS");
    case SDL_GAMEPAD_BUTTON_START:
      return pick(one ? "Menu" : "Start", ps4 || ps5 ? "Options" : "Start", "+");
    case SDL_GAMEPAD_BUTTON_BACK:
      return pick(one ? "View" : "Back", ps5 ? "Create" : ps4 ? "Share" : "Select", "−");
    case SDL_GAMEPAD_BUTTON_GUIDE:
      return pick("Xbox", "PS", "Home");
    case SDL_GAMEPAD_BUTTON_MISC1:
      return pick("Share", "Mic", "Capture");
    case SDL_GAMEPAD_BUTTON_TOUCHPAD:
      return {"Touchpad"};
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1:
      return {"P1"};
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1:
      return {"P3"};
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2:
      return {"P2"};
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2:
      return {"P4"};
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
      return {"", Icon::kArrowUp};
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
      return {"", Icon::kArrowDown};
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
      return {"", Icon::kArrowLeft};
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
      return {"", Icon::kArrowRight};
    default:
      if (input >= SDL_GAMEPAD_BUTTON_MISC2 && input <= SDL_GAMEPAD_BUTTON_MISC6) {
        return {"M" + std::to_string(input - SDL_GAMEPAD_BUTTON_MISC2 + 2)};
      }
      return {"—", Icon::kNone, col::kTextDim};  // no button: the control is off
  }
}

// A chip of the song's rows: an input as LabelOf names it, the D-pad's four directions as the D-pad, a stick by name.
Label SongLabelOf(std::string_view token, SDL_GamepadType type, const Texts& t) {
  if (token == "dpad") return {t.pad_buttons[12]};
  if (token == "lstick") return {t.song_left_stick};
  if (token == "rstick") return {t.song_right_stick};
  for (const InputName& n : kInputNames) {
    if (EqualsCI(token, n.name)) return LabelOf(n.input, type);
  }
  return {"—", Icon::kNone, col::kTextDim};
}

// The rows without the game's functions: the original buttons, the D-pad (not remappable) before Guide.
constexpr int kRows = 14;
constexpr int kRowControl[kRows] = {kA, kB, kX, kY, kLB, kRB, kLT, kRT, kLS, kRS, kStart, kBack, -1, kGuide};

// The control of gamepad_remap a keyboard Bind is (settings.h), or -1 for one it cannot move (the D-pad, a stick's
// direction): the rows of the game's functions (game.h, GameControlsFor).
int ControlOf(int bind) {
  switch (Bind(bind)) {
    case Bind::kA:
      return kA;
    case Bind::kB:
      return kB;
    case Bind::kX:
      return kX;
    case Bind::kY:
      return kY;
    case Bind::kLeftShoulder:
      return kLB;
    case Bind::kRightShoulder:
      return kRB;
    case Bind::kLeftTrigger:
      return kLT;
    case Bind::kRightTrigger:
      return kRT;
    case Bind::kLStickPress:
      return kLS;
    case Bind::kRStickPress:
      return kRS;
    case Bind::kStart:
      return kStart;
    case Bind::kBack:
      return kBack;
    case Bind::kDpadUp:
      return kDUp;
    case Bind::kDpadDown:
      return kDDown;
    case Bind::kDpadLeft:
      return kDLeft;
    case Bind::kDpadRight:
      return kDRight;
    default:
      return -1;
  }
}

// gamepad_remap's name for a type of controller (SDL's: "ps5", "xboxone"...).
std::string TypeKey(SDL_GamepadType type) {
  const char* name = SDL_GetGamepadStringForType(type);
  return name ? name : "standard";
}

// A device's tile in the list, and its help's kicker: a guitar's green, a drum kit's red, the others' grey.
struct DeviceLook {
  Icon icon;
  ImU32 ink;
  ImU32 tile;
};

constexpr DeviceLook kMicrophoneLook = {Icon::kMicrophone, col::kTextSoft, col::kField};

DeviceLook LookOf(SDL_JoystickType kind, bool keyboard) {
  if (keyboard) {
    return {Icon::kKeyboard, col::kTextSoft, col::kField};
  }
  if (kind == SDL_JOYSTICK_TYPE_GUITAR) {
    return {Icon::kGuitar, col::kSuccess, col::kSuccessTint};
  }
  if (kind == SDL_JOYSTICK_TYPE_DRUM_KIT) {
    return {Icon::kDrum, col::kError, col::kErrorTint};
  }
  return {Icon::kGamepad, col::kTextSoft, col::kField};
}

}  // namespace

void MappingRow(const ImRect& row, ImU32 swatch, std::string_view label, float label_right, bool listening,
                bool focused) {
  // The mockup's ".mrow": a hairline under it; the focused one the focus's fill and outline instead.
  if (focused) {
    FocusRow(row, 12.0f);
  } else {
    if (listening) FillRect(row, Fade(col::kAccent, 0.08f), 12.0f);
    FillRect(ImRect(ImVec2(row.Min.x, row.Max.y - Snap(Px(1.0f))), row.Max), col::kHairline);
  }
  // A 12 dp swatch 16 dp in (a fret's color), the name 16 dp after its place.
  if (swatch) {
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(row.Min.x + Px(16.0f) + Px(6.0f), row.GetCenter().y), Px(6.0f),
                                                swatch, 24);
  }
  const Type type{focused ? Font::kSemiBold : Font::kMedium, 17};
  float x = row.Min.x + Px(16.0f) + Px(12.0f) + Px(16.0f);
  DrawLabel(type, ImVec2(x, row.Min.y), focused ? col::kText : col::kTextSoft, Ellipsize(type, label, label_right - x),
            row.GetHeight());
}

bool RowFocused(ImGuiID id) {
  ImGuiContext& g = *GImGui;
  return id != 0 && g.NavId == id && g.NavCursorVisible;
}

ImRect MappingChipRect(const ImRect& row, float width, float right_inset) {
  float right = row.Max.x - Px(right_inset);
  return ImRect(ImVec2(right - Px(width), row.GetCenter().y - Px(16.0f)), ImVec2(right, row.GetCenter().y + Px(16.0f)));
}

ItemState MappingChip(const char* id, const ImRect& rect, const ChipLook& look) {
  // The mockup's ".kc": the field's grey with its border, 8 dp corners; nothing on it dashed and dim; waiting for a
  // button or a key on the accent, pulsing.
  ItemState state = Item(id, rect, look.enabled);
  Type type{Font::kSemiBold, 15};
  ImU32 text = col::kText;
  if (look.listening) {
    // The mockup's pulse: the chip's opacity between 1 and 0.45 once a second.
    float pulse = 0.725f + 0.275f * std::cos(float(ImGui::GetTime()) * 6.2831853f);
    FillRect(rect, Fade(col::kAccent, pulse), 8.0f);
    text = Fade(col::kOnAccent, pulse);
  } else if (look.empty) {
    DashedRect(rect, state.hovered ? col::kTextDim : col::kOutline, 8.0f);
    type.font = Font::kMedium;
    text = col::kTextDim;
  } else {
    FillRect(rect, state.hovered && look.enabled ? Brighten(col::kField) : col::kField, 8.0f);
    StrokeRect(rect, state.focused ? col::kTextDim : col::kFieldBorder, 8.0f);
    if (!look.enabled) text = col::kTextMuted;
  }
  // The text and the icon after it, centered.
  float icon = look.icon != Icon::kNone ? Px(16.0f) : 0.0f;
  float gap = icon > 0.0f && !look.text.empty() ? Px(6.0f) : 0.0f;
  std::string shown = Ellipsize(type, look.text, rect.GetWidth() - Px(28.0f) - icon - gap);
  float text_width = MeasureText(type, shown).x;
  float x = rect.GetCenter().x - (text_width + gap + icon) * 0.5f;
  DrawLabel(type, ImVec2(x, rect.Min.y), text, shown, rect.GetHeight());
  if (icon > 0.0f) {
    DrawIcon(look.icon, ImVec2(x + text_width + gap, rect.GetCenter().y - Px(8.0f)), 16.0f,
             look.listening || !look.enabled ? text : look.icon_color, 2.0f);
  }
  return state;
}

bool SwitchRow(const char* id, const ImRect& row, std::string_view label, bool* value, bool enabled) {
  ItemState state = Item(id, row, enabled);
  ImVec2 pos(row.Max.x - Px(16.0f) - Px(52.0f), row.GetCenter().y - Px(15.0f));
  MappingRow(row, 0, label, pos.x - Px(16.0f), false, state.focused);
  if (state.hovered && !state.focused) FillRect(row, Fade(col::kFocus, 0.03f), 12.0f);
  if (state.pressed) *value = !*value;
  DrawToggle(pos, *value, enabled, false, state.hovered);
  return state.pressed;
}

bool ClearPressed(const ItemState& state) {
  return (state.focused && (ImGui::IsKeyPressed(ImGuiKey_Delete) || ImGui::IsKeyPressed(ImGuiKey_Backspace) ||
                            ButtonPressed(PadButton::kX))) ||
         (state.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right));
}
bool App::OnPadCapture(const SDL_Event& event) {
  // The whammy bar's calibration: Esc, B or a click cancels it; no other key, button or click is taken meanwhile.
  if (WhammyCalibrating()) {
    switch (event.type) {
      case SDL_EVENT_KEY_DOWN:
        if (event.key.scancode == SDL_SCANCODE_ESCAPE) whammy_cal_.step = WhammyCalibration::kOff;
        return true;
      case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (event.gbutton.button == SDL_GAMEPAD_BUTTON_EAST) {
          whammy_cal_.step = WhammyCalibration::kOff;
          pad_release_wait_ = true;  // B, still held, must not go back a page
        }
        return true;
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
        whammy_cal_.step = WhammyCalibration::kOff;
        return true;
      case SDL_EVENT_GAMEPAD_BUTTON_UP:
      case SDL_EVENT_KEY_UP:
      case SDL_EVENT_TEXT_INPUT:
      case SDL_EVENT_MOUSE_BUTTON_UP:
        return true;
      default:
        return false;
    }
  }
  if (pad_listen_ < 0 && song_listen_ < 0) {
    return false;
  }
  switch (event.type) {
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
      // Only the controller being edited.
      if (event.gbutton.which == pad_listen_id_) {
        if (song_listen_ >= 0) {
          auto n = std::find_if(std::begin(kInputNames), std::end(kInputNames),
                                [&](const InputName& i) { return i.input == event.gbutton.button; });
          if (n != std::end(kInputNames)) AssignSong(n->name);
        } else {
          AssignPad(event.gbutton.button);
        }
      }
      return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
      // A trigger counts when it was released as the wait began and is then pressed nearly all the way: an Xbox 360
      // Guitar Hero guitar's accelerometer is on its triggers, at half when still and at either end as the guitar
      // turns, and a trigger that rests pressed only ever leaves the end.
      int trigger = event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER    ? 0
                    : event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER ? 1
                                                                         : -1;
      if (trigger >= 0 && event.gaxis.which == pad_listen_id_ && pad_trigger_free_[size_t(trigger)] &&
          event.gaxis.value > kTriggerPressed) {
        if (song_listen_ >= 0) {
          AssignSong(trigger == 0 ? "lt" : "rt");
        } else {
          AssignPad(trigger == 0 ? kInputLeftTrigger : kInputRightTrigger);
        }
      }
      // A stick, for a control in a song: at rest as the wait began, then pushed most of the way.
      int stick = event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY     ? 0
                  : event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTX || event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTY ? 1
                                                                                                                : -1;
      if (song_listen_ >= 0 && stick >= 0 && event.gaxis.which == pad_listen_id_ &&
          song_stick_free_[size_t(stick)] && std::abs(int(event.gaxis.value)) > kTriggerPressed) {
        AssignSong(stick == 0 ? "lstick" : "rstick");
      }
      return true;
    }
    case SDL_EVENT_KEY_DOWN:
      if (event.key.scancode == SDL_SCANCODE_ESCAPE) {
        StopListening();
      }
      return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      StopListening();  // a click anywhere cancels
      return true;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_MOUSE_BUTTON_UP:
      return true;
    default:
      return false;
  }
}

void App::StartPadListen(SDL_JoystickID id, int control) {
  StopListening();
  pad_listen_ = control;
  pad_listen_id_ = id;
  listen_started_ = std::chrono::steady_clock::now();
  SDL_Gamepad* gamepad = SDL_GetGamepadFromID(id);
  pad_trigger_free_ = {gamepad && SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) < kTriggerFree,
                       gamepad && SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) < kTriggerFree};
}

void App::StartSongListen(SDL_JoystickID id, int action, int slot, int set) {
  StopListening();
  song_listen_set_ = set;
  song_listen_ = action;
  song_listen_slot_ = slot;
  pad_listen_id_ = id;
  listen_started_ = std::chrono::steady_clock::now();
  SDL_Gamepad* gamepad = SDL_GetGamepadFromID(id);
  auto axis = [gamepad](SDL_GamepadAxis which) { return gamepad ? int(SDL_GetGamepadAxis(gamepad, which)) : 0; };
  pad_trigger_free_ = {axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) < kTriggerFree, axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) < kTriggerFree};
  song_stick_free_ = {std::abs(axis(SDL_GAMEPAD_AXIS_LEFTX)) < kTriggerFree * 2 &&
                          std::abs(axis(SDL_GAMEPAD_AXIS_LEFTY)) < kTriggerFree * 2,
                      std::abs(axis(SDL_GAMEPAD_AXIS_RIGHTX)) < kTriggerFree * 2 &&
                          std::abs(axis(SDL_GAMEPAD_AXIS_RIGHTY)) < kTriggerFree * 2};
}

// The input pressed for the control being assigned. A button another control had moves over to it: the two
// swap, so every control stays on some button.
void App::AssignPad(int input) {
  std::string type = TypeKey(SDL_GetGamepadTypeForID(pad_listen_id_));
  const std::string key = PadKey(pad_listen_id_);
  const std::string& remap = settings_.o.gamepad_remap;
  Sources sources = DeviceSources(remap, settings_.o.device_remap, type, key);
  int control = pad_listen_;
  int old = PrimaryInput(sources[size_t(control)]);
  if (sources[size_t(control)] != Bit(input)) {
    for (int c = 0; c < kControls; ++c) {
      if (c != control && (sources[size_t(c)] & Bit(input))) {
        sources[size_t(c)] = (sources[size_t(c)] & ~Bit(input)) | (old >= 0 && old != input ? Bit(old) : 0);
      }
    }
    sources[size_t(control)] = Bit(input);
    // A control back on its usual button gets all its usual inputs again (A's Elite paddle with South).
    Sources base = SourcesFor(remap, type, false);
    for (int c = 0; c < kControls; ++c) {
      if (PrimaryInput(sources[size_t(c)]) == PrimaryInput(base[size_t(c)])) {
        sources[size_t(c)] = base[size_t(c)];
      }
    }
    settings_.o.device_remap = WithDeviceLayout(settings_.o.device_remap, key, sources, SourcesFor(remap, type, true));
    Changed();
  }
  StopListening();
  pad_release_wait_ = true;
}

// The input given to the control of the song being assigned. It leaves any other chip it was on, so that one input
// never plays two controls (the D-pad's chip goes when one of its directions is taken).
std::string& App::SongBindsText(int set) {
  return set == kSetStrum ? settings_.o.strum_song_binds : set == kSetDrums ? settings_.o.drum_song_binds
                                                                            : settings_.o.song_binds;
}

void App::AssignSong(const std::string& token) {
  const std::string key = PadKey(pad_listen_id_);
  const SongSet set = SongSet(song_listen_set_);
  std::string& text = SongBindsText(set);
  SongTokens tokens = SongTokensOf(text, key, set);
  const int action = song_listen_;
  const int slot = song_listen_slot_;
  if (tokens[size_t(action)][size_t(slot)] != token) {
    const uint64_t bits = TokenBits(token);
    for (int a = 0; a < kSongActions; ++a) {
      for (int c = 0; c < 2; ++c) {
        if ((a != action || c != slot) && (TokenBits(tokens[size_t(a)][size_t(c)]) & bits)) {
          tokens[size_t(a)][size_t(c)].clear();
        }
      }
    }
    tokens[size_t(action)][size_t(slot)] = token;
    text = WithSongTokens(text, key, tokens, set);
    Changed();
  }
  StopListening();
  pad_release_wait_ = true;
}

// Texts of the game's own about Guitar Hero III's layout (launcher 3.44), which only some games' GameTexts declare: a game
// whose controller code is not Guitar Hero III's says so in its own words (Rock Band's joypad guitar, its Overdrive's
// name). Null where its game.h has none: the launcher's own (texts.cpp).
template <typename T>
const char* OwnGh3LayoutTip(const T& own) {
  if constexpr (requires { own.gh3_layout_tip; }) return own.gh3_layout_tip;
  return nullptr;
}
// The functions of a controller strummed as an Xbox 360 guitar: a guitar's own list where the game's controllers play on
// another layout (game::kGuitarControlsApart), else the game's.
const std::vector<game::GameControlGroup>& StrummedControls(uint32_t language) {
  if constexpr (game::kGuitarControlsApart) {
    return game::GameGuitarControlsFor(language);
  } else {
    return game::GameControlsFor(language);
  }
}
template <typename T>
const char* OwnGh3KeyboardTip(const T& own) {
  if constexpr (requires { own.gh3_keyboard_tip; }) return own.gh3_keyboard_tip;
  return nullptr;
}
template <typename T>
const char* OwnSongStar(const T& own) {
  if constexpr (requires { own.song_star; }) return own.song_star;
  return nullptr;
}

float App::SongRows(ImVec2 origin, float width, SDL_JoystickID id, SDL_GamepadType type) {
  const std::string key = PadKey(id);
  SongTokens tokens = SongTokensOf(settings_.o.song_binds, key);
  float y = origin.y;
  constexpr float kSlot = 128.0f;
  const char* own_star = OwnSongStar(game::GameTextsFor(language_));
  for (int a = 0; a < kGh3SongActions; ++a) {
    if (a == kSongOpen && !game::kHasOpenNote) continue;  // a game without open notes
    ImRect r(ImVec2(origin.x, y), ImVec2(origin.x + width, y + Px(kMappingRow)));
    ImRect slots[2];
    slots[1] = MappingChipRect(r, kSlot);
    slots[0] = MappingChipRect(r, kSlot, 16.0f + kSlot + 8.0f);
    // The row shows the focus when either of its chips has it.
    bool focused = false;
    for (int slot = 0; slot < 2; ++slot) {
      ImGui::PushID(1000 + a * 2 + slot);
      focused = focused || RowFocused(ImGui::GetID("##song"));
      ImGui::PopID();
    }
    const char* name = a == kSongStar && own_star ? own_star : t_.song_actions[a];
    MappingRow(r, kSongColors[a] ? Hex(kSongColors[a]) : 0, name, slots[0].Min.x - Px(16.0f),
               song_listen_ == a, focused);
    std::array<ImGuiID, 2> chips{};
    for (int slot = 0; slot < 2; ++slot) {
      const std::string& token = tokens[size_t(a)][size_t(slot)];
      const bool listening = song_listen_ == a && song_listen_slot_ == slot;
      ChipLook look;
      if (listening) {
        look.text = t_.press_button;
        look.listening = true;
      } else if (token.empty()) {
        look.text = t_.unbound;
        look.empty = true;
      } else {
        Label label = SongLabelOf(token, type, t_);
        look.text = label.text;
        look.icon = label.icon;
        look.icon_color = label.color;
      }
      ImGui::PushID(1000 + a * 2 + slot);
      ItemState state = MappingChip("##song", slots[slot], look);
      ImGui::PopID();
      chips[size_t(slot)] = ImGui::GetItemID();
      if (!mapping_first_) mapping_first_ = chips[size_t(slot)];
      if (state.pressed) {
        const bool again = listening;
        StopListening();
        if (!again) StartSongListen(id, a, slot);
      } else if (!listening && !token.empty() && !pad_release_wait_ && ClearPressed(state)) {
        // Cleared: nothing on this chip.
        tokens[size_t(a)][size_t(slot)].clear();
        settings_.o.song_binds = WithSongTokens(settings_.o.song_binds, key, tokens);
        Changed();
      }
    }
    mapping_rows_.push_back(chips);
    y += Px(kMappingRow);
  }
  return y - origin.y;
}

float App::PadRows(ImVec2 origin, float width, SDL_JoystickID id, SDL_GamepadType type, SDL_JoystickType kind,
                   bool with_part) {
  std::string type_key = TypeKey(type);
  const std::string key = PadKey(id);
  const std::string& remap = settings_.o.gamepad_remap;
  Sources sources = DeviceSources(remap, settings_.o.device_remap, type_key, key);
  // The game's functions (game.h): the instrument's, or the drums' on a drum kit and a controller playing drums
  // (game::kHasDrums, five or four lanes); a drum kit without them shows the Xbox 360 controller's buttons.
  const bool real_kit = kind == SDL_JOYSTICK_TYPE_DRUM_KIT;
  const bool drums = real_kit || PlaysDrums(key);
  const bool four = FourLanes(settings_.o.device_subtypes, key);
  // A controller playing guitar (not singing: PartRow below returns first then), on Guitar Hero III's layout while
  // its switch is on (game::kHasGh3PadLayout).
  const bool pad_guitar = kind != SDL_JOYSTICK_TYPE_GUITAR && !drums;
  const bool gh3 = game::kHasGh3PadLayout && pad_guitar && Gh3StyleOf(settings_.o.guitar_layouts, key, settings_.o.gh3_pad);
  // Guitar Hero III's own engine (game::kGuitarControlsApart with kHasGh3PadLayout): the game plays a controller on its
  // layout itself, so a controller strummed (its play style) has a guitar's functions, one played as a controller the
  // game's list, and neither has buttons for songs apart here.
  const bool own_layout = game::kGuitarControlsApart && game::kHasGh3PadLayout;
  const bool song_rows = gh3 && !own_layout;
  // A real guitar's own list where the game's controllers play on another layout (game::kGuitarControlsApart).
  auto instrument = [&]() -> const std::vector<game::GameControlGroup>& {
    if constexpr (game::kGuitarControlsApart) {
      if (kind == SDL_JOYSTICK_TYPE_GUITAR || (own_layout && pad_guitar && !gh3)) {
        return game::GameGuitarControlsFor(language_);
      }
    }
    return game::GameControlsFor(language_);
  };
  const std::vector<game::GameControlGroup>& functions =
      drums && game::kHasDrums ? game::GameDrumControlsFor(language_, four) : instrument();
  // On Guitar Hero III's layout the song's controls are rows of their own (SongRows), and these the menus' Xbox 360
  // controls.
  bool with_functions = !functions.empty() && (!real_kit || game::kHasDrums) && !song_rows;
  struct Row {
    int control;                         // -1: one the controllers cannot move
    const game::GameControl* function;   // null: the Xbox 360 control of kRowControl[xbox_row]
    int xbox_row;
  };
  std::vector<Row> rows;
  if (with_functions) {
    for (const game::GameControlGroup& group : functions) {
      for (const game::GameControl& control : group.controls) rows.push_back({ControlOf(control.bind), &control, -1});
    }
  } else {
    for (int row = 0; row < kRows; ++row) rows.push_back({kRowControl[row], nullptr, row});
  }
  constexpr ImU32 kGlyphColors[] = {col::kGlyphA, col::kGlyphB, col::kGlyphX, col::kGlyphY};
  float y = origin.y;
  // What it plays (page_microphone.cpp): a gamepad can sing; a guitar and a drum kit play their own.
  if (with_part && kind != SDL_JOYSTICK_TYPE_GUITAR && kind != SDL_JOYSTICK_TYPE_DRUM_KIT) {
    y += PartRow(ImVec2(origin.x, y), width, key);
    // A controller that sings has no frets to assign.
    if (Sings(key)) {
      return y - origin.y;
    }
  }
  // A drum kit's lanes, a real one's too (launcher 3.19.1).
  if (game::kHasDrums && drums) {
    y += KitRow(ImVec2(origin.x, y), width, key, real_kit);
  }
  // Its play style (game::kHasGh3PadLayout): a controller as in Guitar Hero III, or an Xbox 360 guitar (a guitar
  // through an adapter that Windows sees as a controller). Each controller its own (the SDK's
  // gamepad_device_guitar_layout); an entry only where it is not every controller's (gamepad_guitar_layout).
  if (game::kHasGh3PadLayout && pad_guitar) {
    if (SelectorRow("play_style", ImVec2(origin.x, y), width, t_.play_style,
                    {t_.play_style_controller, t_.play_style_guitar}, gh3 ? 0 : 1) >= 0) {
      const bool now_gh3 = !gh3;
      settings_.o.guitar_layouts = WithWhammyEntry(settings_.o.guitar_layouts, key,
                                                   now_gh3 == settings_.o.gh3_pad ? "" : now_gh3 ? "gh3" : "strum");
      Changed();
    }
    y += Px(kMappingRow);
  }
  // Its frets strum as they are pressed (game.h's kKeyboardTapTarget, the SDK's gamepad_tap_target): one switch for
  // every controller playing guitar, as the keyboard's on its page; on Guitar Hero III's layout there is no strum.
  const game::GameTexts& own = game::GameTextsFor(language_);
  if (*game::kKeyboardTapTarget && own.keyboard_tap_title && pad_guitar && !gh3) {
    ImRect r(ImVec2(origin.x, y), ImVec2(origin.x + width, y + Px(kMappingRow)));
    if (SwitchRow("##gamepad_tap", r, own.keyboard_tap_title, &settings_.o.gamepad_tap)) {
      Changed();
    }
    if (!mapping_first_) mapping_first_ = ImGui::GetItemID();
    mapping_rows_.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
    y += Px(kMappingRow);
  }
  // The whammy bar and the tilt: a guitar's, or those of a controller playing guitar (a drum kit has neither). On
  // Guitar Hero III's layout the bar is a song's control (SongRows) and there is no tilt (a calibration would make the
  // SDK take the controller for a guitar).
  if (game::kHasWhammy && !drums && !gh3) {
    y += AxisRow(ImVec2(origin.x, y), width, id, kind, false);
    y += AxisRow(ImVec2(origin.x, y), width, id, kind, true);
  }
  // Guitar Hero III's layout: a song's buttons, then the menus' (a group's title as the keyboard's page has them).
  constexpr Type kGroup{Font::kSemiBold, 14};
  auto group = [&](const char* title) {
    y += Px(16.0f);
    DrawLabel(kGroup, ImVec2(origin.x + Px(16.0f), y), col::kTextMuted, title);
    y += LineHeight(kGroup) + Px(6.0f);
  };
  if (song_rows) {
    group(t_.song_section);
    y += SongRows(ImVec2(origin.x, y), width, id, type);
    group(t_.nav_section);
  }
  for (int i = 0; i < int(rows.size()); ++i) {
    const Row& row = rows[size_t(i)];
    ImRect r(ImVec2(origin.x, y), ImVec2(origin.x + width, y + Px(kMappingRow)));
    ImRect chip = MappingChipRect(r);
    bool listening = row.control >= 0 && pad_listen_ == row.control;
    // A fret's color, or A, B, X and Y's; none for the rest.
    ImU32 swatch = row.function ? (*row.function->chip ? 0 : Hex(row.function->chip_color))
                                : row.xbox_row < 4 ? kGlyphColors[row.xbox_row] : 0;
    ImGui::PushID(i);
    bool focused = RowFocused(ImGui::GetID("##chip"));
    ImGui::PopID();
    MappingRow(r, swatch, row.function ? row.function->name : t_.pad_buttons[row.xbox_row], chip.Min.x - Px(16.0f),
               listening, focused);
    ChipLook look;
    int input = row.control >= 0 ? PrimaryInput(sources[size_t(row.control)]) : -1;
    if (listening) {
      look.text = t_.press_button;
      look.listening = true;
    } else if (row.control < 0) {
      // The D-pad and the sticks stay: their name on the controller.
      look.text = row.function ? (row.function->on_pad ? row.function->on_pad : row.function->name)
                               : t_.pad_buttons[12];
      look.enabled = false;
    } else if (input < 0) {
      look.text = t_.unbound;
      look.empty = true;
    } else {
      Label label = LabelOf(input, type);
      look.text = label.text;
      look.icon = label.icon;
      look.icon_color = label.color;
    }
    ImGui::PushID(i);
    ItemState state = MappingChip("##chip", chip, look);
    ImGui::PopID();
    if (look.enabled) {
      if (!mapping_first_) mapping_first_ = ImGui::GetItemID();
      mapping_rows_.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
    }
    if (state.pressed) {
      StopListening();
      if (!listening) StartPadListen(id, row.control);
    } else if (row.control >= 0 && !listening && input >= 0 && !pad_release_wait_ && ClearPressed(state)) {
      // Cleared: no button presses it.
      sources[size_t(row.control)] = 0;
      settings_.o.device_remap =
          WithDeviceLayout(settings_.o.device_remap, key, sources, SourcesFor(remap, type_key, true));
      Changed();
    }
    y += Px(kMappingRow);
  }
  return y - origin.y;
}

App::AxisState App::UpdateAxis(SDL_JoystickID id, SDL_JoystickType kind, bool tilt) {
  using Clock = std::chrono::steady_clock;
  using namespace std::chrono_literals;
  const Clock::time_point now = Clock::now();
  const std::string key = PadKey(id);
  std::string& assignments = tilt ? settings_.o.tilt_calibration : settings_.o.whammy_calibration;
  const char* what = tilt ? "tilt" : "whammy bar";
  SDL_Gamepad* gamepad = SDL_GetGamepadFromID(id);
  std::array<int, WhammyCalibration::kSources> axes{};
  static_assert(std::size(kAxisNames) == WhammyCalibration::kSources, "a name for each source");
  for (int a = 0; a < kAccelSource; ++a) {
    axes[size_t(a)] = gamepad ? SDL_GetGamepadAxis(gamepad, SDL_GamepadAxis(a)) : 0;
  }
  // A tilt may be on the accelerometer: a PS3 guitar's protocol has it nowhere else.
  if (tilt && gamepad && SDL_GamepadHasSensor(gamepad, SDL_SENSOR_ACCEL)) {
    SDL_SetGamepadSensorEnabled(gamepad, SDL_SENSOR_ACCEL, true);
    float accel[3] = {};
    if (SDL_GetGamepadSensorData(gamepad, SDL_SENSOR_ACCEL, accel, 3)) {
      for (int a = 0; a < 3; ++a) axes[size_t(kAccelSource + a)] = int(std::lround(accel[a] * 1000.0f));
    }
  }
  // An Xbox One guitar's tilt is its GameInput report's byte (SDL gives it only as the right shoulder, and its pickup
  // selector as the right stick's Y).
  const bool xbox_one_guitar = tilt && IsXboxOneGuitar(id);
  if (xbox_one_guitar) {
    axes[size_t(kGipTiltSource)] = std::max(0, XboxOneGuitarTilt(id));
  }
  // A PS4 or PS5 Rock Band guitar's tilt is the accelerometer's X (its pickup selector is the right stick's Y).
  const bool ps_guitar = tilt && IsPlayStationRockBandGuitar(id);

  // The assignment: pushed all the way or tilted and held, then let go. Where each source has stayed, and since when.
  WhammyCalibration& cal = whammy_cal_;
  const bool mine = cal.id == id && cal.tilt == tilt && cal.step != WhammyCalibration::kOff;
  if (mine && WhammyCalibrating()) {
    if (!gamepad) {
      cal.step = WhammyCalibration::kFailed;
      cal.since = now;
      Log("the %s's assignment: the controller is not open", what);
    }
    // A bar goes through its axis; a tilt covers part of one.
    const double reach = tilt ? 0.15 : 0.4;
    for (size_t a = 0; a < axes.size() && gamepad; ++a) {
      // An accelerometer's noise grows with its scale (a PS3 guitar's reads in steps of over 20 m/s2 through SDL).
      const int still = a == size_t(kGipTiltSource) ? 4
                        : a < size_t(kAccelSource)  ? 1024
                                                    : std::max(600, std::abs(axes[a] - cal.start[a]) / 10);
      if (std::abs(axes[a] - cal.still[a]) > still) {
        cal.still[a] = axes[a];
        cal.still_since[a] = now;
      }
    }
    if (cal.step == WhammyCalibration::kHold) {
      // All the way: a source far enough from where it began, still for 0.8 s. The axis the game reads first, then the
      // others, then the accelerometer: a guitar's other axes may move with it.
      const size_t usual = xbox_one_guitar ? size_t(kGipTiltSource)
                           : ps_guitar     ? size_t(kAccelSource)
                           : tilt          ? SDL_GAMEPAD_AXIS_RIGHTY
                                           : SDL_GAMEPAD_AXIS_RIGHTX;
      double best = 0.0;
      for (size_t a = 0; a < axes.size(); ++a) {
        double moved = std::abs(cal.still[a] - cal.start[a]) / AxisSpan(int(a));
        double rank = std::min(moved, 1.0) + (a == usual ? 2.0 : a < size_t(kAccelSource) ? 1.0 : 0.0);
        if (moved >= reach && now - cal.still_since[a] >= 800ms && rank > best) {
          best = rank;
          cal.axis = int(a);
        }
      }
      if (cal.axis >= 0) {
        cal.full = cal.still[size_t(cal.axis)];
        cal.step = WhammyCalibration::kRelease;
        cal.since = now;
      }
    } else if (cal.step == WhammyCalibration::kRelease) {
      // Let go: the source far enough from all the way, still for 0.6 s, is at rest.
      size_t a = size_t(cal.axis);
      if (std::abs(cal.still[a] - cal.full) / AxisSpan(cal.axis) >= reach && now - cal.still_since[a] >= 600ms) {
        const std::string value =
            std::string(kAxisNames[a]) + ":" + std::to_string(cal.still[a]) + ":" + std::to_string(cal.full);
        assignments = WithWhammyEntry(assignments, key, value);
        Log("the %s's assignment for %s: %s", what, key.c_str(), value.c_str());
        Changed();
        cal.step = WhammyCalibration::kDone;
        cal.since = now;
      }
    }
    if (WhammyCalibrating() && now - cal.since >= 10s) {
      std::string moved;
      for (size_t a = 0; a < axes.size(); ++a) {
        moved += " " + std::to_string(cal.start[a]) + ">" + std::to_string(axes[a]);
      }
      Log("the %s's assignment for %s found no movement:%s", what, key.c_str(), moved.c_str());
      cal.step = WhammyCalibration::kFailed;
      cal.since = now;
    }
  } else if (mine && now - cal.since >= 2500ms) {
    cal.step = WhammyCalibration::kOff;
  }

  // How far the game reads it: assigned, or as the SDK does by itself. A guitar's right stick's X from -32768 (0 until
  // it first moves: at rest), a controller's folded at its middle unless it rests at -32768 for a second (a guitar that
  // reports itself as a gamepad); a tilt is the right stick's Y upward.
  WhammyEntry entry = WhammyEntryOf(assignments, key);
  const bool assigned = entry.axis >= 0;
  if (!assigned && !tilt && IsPs3Guitar(id)) {
    entry = {SDL_GAMEPAD_AXIS_RIGHTX, kPs3GuitarWhammyRest, kPs3GuitarWhammyFull};
  }
  if (!assigned && xbox_one_guitar) {
    entry = {kGipTiltSource, kXboxOneGuitarTiltRest, kXboxOneGuitarTiltFull};
  }
  if (!assigned && ps_guitar) {
    entry = {kAccelSource, kPsGuitarTiltRest, kPsGuitarTiltFull};
  }
  double position = 0.0;
  if (entry.axis >= 0) {
    position = double(axes[size_t(entry.axis)] - entry.rest) / double(entry.full - entry.rest);
    position = std::clamp(tilt ? position / kTiltReachedAt : position, 0.0, 1.0);
  } else if (tilt) {
    position = std::clamp(-axes[SDL_GAMEPAD_AXIS_RIGHTY] / 32767.0, 0.0, 1.0);
  } else {
    int x = axes[SDL_GAMEPAD_AXIS_RIGHTX];
    RightXRest& rest = right_x_rest_[id];
    rest.moved = rest.moved || x != 0;
    if (rest.kind == 0) {
      if (rest.since == Clock::time_point{} || std::abs(x - rest.still) > 1024) {
        rest.still = x;
        rest.since = now;
      } else if (now - rest.since >= 1s) {
        rest.kind = rest.still <= -32768 + 3277 ? 2 : std::abs(rest.still) <= 3277 ? 1 : 0;
      }
    }
    if (kind == SDL_JOYSTICK_TYPE_GUITAR || rest.kind == 2) {
      position = rest.moved ? (x + 32768) / 65535.0 : 0.0;
    } else {
      position = std::max(0, std::abs(x) - 3277) / double(32767 - 3277);
    }
  }
  AxisState state;
  state.position = float(position);
  state.assigned = assigned;
  state.axis = entry.axis;
  if (entry.axis >= 0) state.axis_label = AxisLabel(entry.axis);
  state.calibrating = mine && WhammyCalibrating();
  state.holding = state.calibrating && cal.step == WhammyCalibration::kHold;
  state.failed = mine && cal.step == WhammyCalibration::kFailed;
  state.done = mine && cal.step == WhammyCalibration::kDone;
  if (state.calibrating) {
    state.seconds_left = std::max(0.0f, 10.0f - std::chrono::duration<float>(now - cal.since).count());
  }
  state.axes = axes;
  return state;
}

void App::StartCalibration(SDL_JoystickID id, bool tilt, const AxisState& state) {
  const auto now = std::chrono::steady_clock::now();
  StopListening();
  WhammyCalibration& cal = whammy_cal_;
  cal = WhammyCalibration{};
  cal.step = WhammyCalibration::kHold;
  cal.id = id;
  cal.tilt = tilt;
  cal.since = now;
  cal.start = state.axes;
  cal.still = state.axes;
  cal.still_since.fill(now);
}

void App::ClearCalibration(SDL_JoystickID id, bool tilt) {
  std::string& assignments = tilt ? settings_.o.tilt_calibration : settings_.o.whammy_calibration;
  assignments = WithWhammyEntry(assignments, PadKey(id), "");
  Changed();
}

float App::AxisRow(ImVec2 origin, float width, SDL_JoystickID id, SDL_JoystickType kind, bool tilt) {
  const AxisState axis = UpdateAxis(id, kind, tilt);
  const WhammyCalibration& cal = whammy_cal_;
  const bool mine = cal.id == id && cal.tilt == tilt && cal.step != WhammyCalibration::kOff;
  const bool assigned = axis.assigned;
  const double position = axis.position;
  // The row: what it is (or the step), its position (the mockup's ".mt", live: the accent), the assignment's chip.
  ImRect r(origin, ImVec2(origin.x + width, origin.y + Px(kMappingRow)));
  ImRect chip = MappingChipRect(r);
  ImRect meter(ImVec2(chip.Min.x - Px(18.0f) - Px(120.0f), r.GetCenter().y - Px(3.0f)),
               ImVec2(chip.Min.x - Px(18.0f), r.GetCenter().y + Px(3.0f)));
  const bool active = mine && WhammyCalibrating();
  const char* step_hold = tilt ? t_.tilt_step_hold : t_.whammy_step_hold;
  const char* step_release = tilt ? t_.tilt_step_release : t_.whammy_step_release;
  std::string label = active ? (cal.step == WhammyCalibration::kHold ? step_hold : step_release)
                      : mine && cal.step == WhammyCalibration::kFailed
                          ? t_.whammy_failed
                          : std::string(tilt ? t_.tilt_name : t_.whammy_bar) + " \xC2\xB7 " +
                                (assigned ? std::string(t_.whammy_calibrated) + " (" + axis.axis_label + ")"
                                          : std::string(t_.whammy_automatic));
  ImGui::PushID(tilt ? "tilt" : "whammy");
  MappingRow(r, 0, label, meter.Min.x - Px(16.0f), active, RowFocused(ImGui::GetID("##chip")));
  Progress(meter, float(position), col::kChip, col::kAccent);
  ChipLook look;
  look.text = active ? "..." : assigned ? t_.whammy_calibrate_again : t_.whammy_calibrate;
  look.listening = active;
  ItemState state = MappingChip("##chip", chip, look);
  ImGui::PopID();
  if (!mapping_first_) mapping_first_ = ImGui::GetItemID();
  mapping_rows_.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
  if (state.pressed && !active) {
    StartCalibration(id, tilt, axis);
  } else if (!active && assigned && ClearPressed(state)) {
    // Cleared: the SDK's own judgment again.
    ClearCalibration(id, tilt);
  }
  return Px(kMappingRow);
}

void App::ControlsPage(const ImRect& rect) {
  ImGuiContext& g = *GImGui;
  // A controller's button not pressed in time: the assignment ends unchanged (GXNova's design: 6 s).
  if ((pad_listen_ >= 0 || song_listen_ >= 0) && std::chrono::steady_clock::now() - listen_started_ > kListenTimeout) {
    StopListening();
  }
  std::vector<Pad> pads = ConnectedPads();
  // The chosen device: the controller picked while it stays connected, else the first guitar, drum kit or other
  // controller (as the footer names them); the keyboard when it was picked or when no controller is connected.
  auto chosen = std::find_if(pads.begin(), pads.end(), [&](const Pad& p) { return p.id == selected_device_; });
  if (chosen == pads.end()) {
    auto rank = [](const Pad& p) {
      return p.kind == SDL_JOYSTICK_TYPE_GUITAR ? 0 : p.kind == SDL_JOYSTICK_TYPE_DRUM_KIT ? 1 : 2;
    };
    chosen = std::min_element(pads.begin(), pads.end(), [&](const Pad& a, const Pad& b) { return rank(a) < rank(b); });
  }
  bool microphone = game::kHasMicrophones && microphone_selected_;
  const Pad* pad = microphone || keyboard_selected_ || pads.empty() ? nullptr : &*chosen;
  SDL_GamepadType type = pad ? pad->type : SDL_GAMEPAD_TYPE_UNKNOWN;
  if (type != pad_type_) {
    if (pad_listen_ >= 0 || song_listen_ >= 0) StopListening();
    pad_type_ = type;
  }
  auto name_of = [&](const Pad& p) { return p.name.empty() ? std::string(TypeName(p.type, t_)) : p.name; };
  auto kind_of = [&](SDL_JoystickType kind) {
    return kind == SDL_JOYSTICK_TYPE_GUITAR     ? t_.help_guitar_kicker
           : kind == SDL_JOYSTICK_TYPE_DRUM_KIT ? t_.help_drums_kicker
                                                : t_.help_pad_kicker;
  };

  // --- The layout (launcher 3.18, the mockup's boards 6-10; dp from the page's top left): the title at 56, 20; the
  // devices from 40, 126, 320 wide; the mapping from 392 to 56 from the right edge: its title at 28, its hint at 70,
  // its rows from 104. No help column: Y opens the tips. ---
  const float page_left = rect.Min.x;
  const float page_top = rect.Min.y;
  const float map_left = page_left + Px(392.0f);
  const float map_right = rect.Max.x - Px(56.0f);

  // The devices: a row each (icon, name, a dot and its status), an accent dot left of the chosen one.
  ImGuiID device_focus = 0;
  std::vector<ImGuiID> device_ids;
  // A device chosen with A (or right on one): its mapping is drawn now; the focus goes to its first row after it, once
  // A is up (ImGui keeps the focus on an item held active).
  bool focus_mapping = controls_focus_mapping_ && g.ActiveId == 0;
  if (focus_mapping) controls_focus_mapping_ = false;
  mapping_first_ = 0;
  mapping_rows_.clear();
  {
    constexpr Type kTitle{Font::kDisplaySemiBold, 44, 0.015f};
    DrawLabel(kTitle, ImVec2(page_left + Px(56.0f), page_top + Px(20.0f)), col::kText, Title(t_.nav_controls),
              Px(44.0f * 1.1f));
    constexpr Type kSection{Font::kSemiBold, 14};
    DrawLabel(kSection, ImVec2(page_left + Px(56.0f), page_top + Px(98.0f)), col::kTextMuted, t_.devices_detected);
    constexpr Type kName{Font::kSemiBold, 16};
    constexpr Type kStatus{Font::kRegular, 14};
    const float left = page_left + Px(40.0f);
    const float width = Px(320.0f);
    const float height = Px(64.0f);
    float y = page_top + Px(126.0f);
    // Last, while Microsoft GameInput is missing: Xbox One guitars, which need it (pressed: its installer).
    const GameInputState gameinput = GameInputStatus();
    const bool gameinput_row = (gameinput == GameInputState::kMissing && GameInputInstallerFound()) ||
                               gameinput == GameInputState::kInstalling;
    int entries = int(pads.size()) + 1 + (game::kHasMicrophones ? 1 : 0) + (gameinput_row ? 1 : 0);
    for (int i = 0; i < entries; ++i) {
      bool gi = gameinput_row && i == entries - 1;
      bool keyboard = i == int(pads.size());
      bool mic = !gi && i == int(pads.size()) + 1;
      const Pad* p = keyboard || mic || gi ? nullptr : &pads[size_t(i)];
      if (keyboard && pads.empty()) {
        // No controller: a dashed place for one above the keyboard.
        ImRect place(ImVec2(left, y), ImVec2(left + width, y + height));
        DashedRect(place, col::kOutline, 12.0f);
        DrawLabel(kStatus, ImVec2(place.Min.x + Px(30.0f), place.Min.y), col::kTextDim, t_.no_controller_title,
                  place.GetHeight());
        y += height + Px(6.0f);
      }
      ImRect r(ImVec2(left, y), ImVec2(left + width, y + height));
      ImGui::PushID(gi ? -3 : mic ? -2 : keyboard ? -1 : int(p->id));
      ItemState state = Item("##device", r);
      ImGuiID id = ImGui::GetItemID();
      ImGui::PopID();
      device_ids.push_back(id);
      bool on = gi ? false : mic ? microphone : keyboard ? !pad && !microphone : pad == p;
      if (on) {
        device_focus = id;
      }
      if (gi && state.pressed) {
        if (gameinput != GameInputState::kInstalling) {
          AskConfirm(t_.gameinput_title, t_.gameinput_text, t_.gameinput_action, [] { InstallGameInput(); });
        }
      } else if (state.pressed) {
        if (!on) {
          StopListening();
          microphone_selected_ = mic;
          keyboard_selected_ = keyboard;
          if (p) selected_device_ = p->id;
        }
        controls_focus_mapping_ = PressedByNav();
      }
      if (state.focused) {
        FocusRow(r, 12.0f);
      } else if (state.hovered) {
        FillRect(r, Fade(col::kFocus, 0.03f), 12.0f);
      }
      if (on) {
        float dot = Px(8.0f);
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(r.Min.x + Px(10.0f) + dot * 0.5f, r.GetCenter().y), dot * 0.5f,
                                                    col::kAccent, 16);
      }
      DeviceLook device = mic ? kMicrophoneLook
                          : LookOf(gi ? SDL_JOYSTICK_TYPE_GUITAR : p ? p->kind : SDL_JOYSTICK_TYPE_GAMEPAD, keyboard);
      DrawIcon(device.icon, ImVec2(r.Min.x + Px(30.0f), r.GetCenter().y - Px(13.0f)), 26.0f, col::kTextMuted, 1.75f);
      // The name, and under it a dot and the status: connected (green) with its kind, or the keyboard on or off.
      float text_x = r.Min.x + Px(30.0f) + Px(26.0f) + Px(14.0f);
      float text_width = r.Max.x - Px(14.0f) - text_x;
      std::string name = gi         ? std::string(t_.gameinput_row)
                         : keyboard ? std::string(t_.device_keyboard)
                         : mic      ? std::string(t_.device_microphone)
                                    : name_of(*p);
      std::string status;
      ImU32 dot = col::kSuccess;
      if (gi) {
        status = gameinput == GameInputState::kInstalling ? t_.gameinput_installing
                 : GameInputInstallFailed()               ? t_.gameinput_failed
                                                          : t_.gameinput_missing;
        dot = gameinput == GameInputState::kInstalling ? col::kTextDim : col::kError;
      } else if (mic) {
        status = MicStatus(&dot);
      } else if (keyboard) {
        status = settings_.o.mnk ? t_.keyboard_status_on : t_.keyboard_status_off;
        dot = settings_.o.mnk ? col::kSuccess : col::kTextDim;
      } else {
        status = kind_of(p->kind);
        const char* type_name = TypeName(p->type, t_);
        if (type_name != t_.controller) status += std::string(" \xC2\xB7 ") + type_name;
      }
      // The singer's controller says so, and a controller playing drums (its part: page_microphone.cpp).
      if (!gi && game::kHasMicrophones && !mic &&
          (keyboard ? settings_.o.mnk && Sings(kKeyboardKey)
                    : p->kind == SDL_JOYSTICK_TYPE_GAMEPAD && Sings(PadKey(p->id)))) {
        const game::GameTexts& own = game::GameTextsFor(language_);
        status += std::string(" \xC2\xB7 ") + (own.part_vocals ? own.part_vocals : t_.part_vocals);
      } else if (!gi && game::kHasDrums && !mic &&
                 (keyboard ? settings_.o.mnk && PlaysDrums(kKeyboardKey)
                           : p->kind == SDL_JOYSTICK_TYPE_GAMEPAD && PlaysDrums(PadKey(p->id)))) {
        status += std::string(" \xC2\xB7 ") + t_.part_drums;
      }
      float block = LineHeight(kName) + Px(1.0f) + LineHeight(kStatus);
      float top = r.GetCenter().y - block * 0.5f;
      DrawLabel(kName, ImVec2(text_x, top), col::kText, Ellipsize(kName, name, text_width));
      float status_y = top + LineHeight(kName) + Px(1.0f);
      float dot_size = Px(8.0f);
      ImGui::GetWindowDrawList()->AddCircleFilled(
          ImVec2(text_x + dot_size * 0.5f, status_y + LineHeight(kStatus) * 0.5f), dot_size * 0.5f, dot, 16);
      DrawLabel(kStatus, ImVec2(text_x + dot_size + Px(7.0f), status_y), col::kTextDim,
                Ellipsize(kStatus, status, text_width - dot_size - Px(7.0f)));
      y += height + Px(6.0f);
    }
    // The controller starts on the chosen device; up and down go through the devices, right to the mapping.
    page_focus_ = device_focus;
    std::vector<std::array<ImGuiID, 2>> column;
    for (ImGuiID device : device_ids) column.push_back({device, device});
    ColumnNav(column);
    auto focused = std::find(device_ids.begin(), device_ids.end(), g.NavId);
    if (g.NavMoveSubmitted && g.NavMoveDir == ImGuiDir_Right && focused != device_ids.end()) {
      // Right chooses the device in focus, as A does, and goes to its mapping's first row next frame (its id is known
      // once that mapping is drawn).
      size_t index = size_t(focused - device_ids.begin());
      bool keyboard = index == pads.size();
      bool mic = index == pads.size() + 1;
      if (mic != microphone || keyboard != keyboard_selected_ ||
          (!keyboard && !mic && pads[index].id != selected_device_)) {
        StopListening();
        microphone_selected_ = mic;
        keyboard_selected_ = keyboard;
        if (!keyboard && !mic) selected_device_ = pads[index].id;
      }
      controls_focus_mapping_ = true;
      ImGui::NavMoveRequestCancel();
    }
    // "Connect another guitar…" at the foot, 28 dp over the footer.
    constexpr Type kNote{Font::kRegular, 14};
    float note_width = Px(290.0f);
    float note_height = DrawParagraph(kNote, ImVec2(0, 0), note_width, 1.45f, 0, t_.connect_more, false);
    DrawParagraph(kNote, ImVec2(page_left + Px(56.0f), rect.Max.y - Px(28.0f) - note_height), note_width, 1.45f,
                  col::kTextDim, t_.connect_more);
  }

  // The mapping: its title (with "Experimental" for the keyboard and the microphone) and Reset at its right, the hint,
  // the rows (scrolling when they do not fit).
  ImGuiID reset_id = 0;
  bool reset = false;
  {
    constexpr Type kTitle{Font::kDisplayMedium, 26, 0.015f};
    char title[192];
    if (microphone) {
      std::snprintf(title, sizeof(title), "%s", t_.device_microphone);
    } else {
      std::snprintf(title, sizeof(title), t_.mapping_of, pad ? name_of(*pad).c_str() : t_.device_keyboard);
    }
    ButtonSpec spec{ButtonKind::kGhost, Type{Font::kSemiBold, 14}, 34, 16, 10};
    float reset_width = ButtonWidth(spec, t_.hint_reset);
    float title_y = page_top + Px(28.0f);
    float title_center = title_y + LineHeight(kTitle) * 0.5f;
    if (Button("##reset", ImVec2(map_right - reset_width, title_center - Px(17.0f)), spec, t_.hint_reset)) {
      reset = true;
    }
    reset_id = ImGui::GetItemID();
    bool experimental = microphone || !pad;
    std::string tag = experimental ? std::string(t_.experimental) : std::string();
    if (!tag.empty() && tag[0] >= 'a' && tag[0] <= 'z') tag[0] = char(tag[0] - 'a' + 'A');
    float tag_width = tag.empty() ? 0.0f : Px(14.0f) + ChipWidth(tag);
    std::string shown = Ellipsize(kTitle, title, map_right - reset_width - Px(24.0f) - tag_width - map_left);
    DrawLabel(kTitle, ImVec2(map_left, title_y), col::kText, shown);
    if (!tag.empty()) {
      DrawChip(ImVec2(map_left + MeasureText(kTitle, shown).x + Px(14.0f), title_center), tag, true);
    }
    // The hint (the microphone's: who sings); for a moment after Shift, Ctrl or Alt was pressed alone, why it was not
    // taken.
    constexpr Type kHint{Font::kRegular, 14};
    bool notice = !pad && !microphone && std::chrono::steady_clock::now() < notice_until_;
    std::string hint = microphone ? SingersText() : pad ? t_.mapping_select_hint : t_.mapping_select_key_hint;
    if (game::kHasMicrophones && pad && pad->kind != SDL_JOYSTICK_TYPE_GUITAR &&
        pad->kind != SDL_JOYSTICK_TYPE_DRUM_KIT && Sings(PadKey(pad->id))) {
      // The singer's controller has nothing to assign: the microphone it sings with.
      ImU32 dot = 0;
      hint = std::string(t_.device_microphone) + ": " + MicStatus(&dot);
    }
    DrawLabel(kHint, ImVec2(map_left, page_top + Px(70.0f)), notice ? col::kAccentLight : col::kTextDim,
              Ellipsize(kHint, notice ? notice_ : hint, map_right - map_left));
    float rows_top = page_top + Px(104.0f);
    FillRect(ImRect(ImVec2(map_left, rows_top), ImVec2(map_right, rows_top + Snap(Px(1.0f)))), col::kHairline);
    // The scroll bar 16 dp right of the rows.
    ImRect list(ImVec2(map_left, rows_top + Snap(Px(1.0f))), ImVec2(map_right + Px(16.0f), rect.Max.y - Px(28.0f)));
    BeginScroll("##mapping", list);
    ImVec2 origin = ImGui::GetCursorScreenPos();
    float rows_width = map_right - map_left;
    float height = microphone ? MicRows(origin, rows_width)
                   : pad      ? PadRows(origin, rows_width, pad->id, pad->type, pad->kind, game::kHasMicrophones)
                              : KeyRows(origin, rows_width);
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(rows_width, height));
    // Reset is above the rows: up from the first reaches it, up from it the header.
    mapping_rows_.insert(mapping_rows_.begin(), {reset_id, reset_id});
    // The rows: up and down in their column; left from a row's first control (or B) back to the device.
    ColumnNav(mapping_rows_);
    bool in_mapping = g.NavWindow == ImGui::GetCurrentWindow() || g.NavId == reset_id;
    if (in_mapping) {
      back_focus_ = device_focus;
      bool first_column = std::any_of(mapping_rows_.begin(), mapping_rows_.end(),
                                      [&](const std::array<ImGuiID, 2>& row) { return row[0] == g.NavId; });
      if (g.NavMoveSubmitted && g.NavMoveDir == ImGuiDir_Left && first_column) {
        RequestFocus(device_focus);
        ImGui::NavMoveRequestCancel();
      }
    }
    EndScroll();
    if (focus_mapping && mapping_first_) {
      RequestFocus(mapping_first_);
    }
  }

  // The tips (Y): the device's kind, what to do, its tips, as the help column showed them before launcher 3.18.
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
  // Not the Y just assigned, still held (ImGui reads the controller's buttons as state).
  if (!popup && !Listening() && !pad_release_wait_ && ButtonPressed(PadButton::kY)) {
    SDL_JoystickType kind = pad ? pad->kind : SDL_JOYSTICK_TYPE_GAMEPAD;
    bool guitar = kind == SDL_JOYSTICK_TYPE_GUITAR;
    bool drums = kind == SDL_JOYSTICK_TYPE_DRUM_KIT || (pad && PlaysDrums(PadKey(pad->id)));
    bool singer = game::kHasMicrophones && pad && !guitar && !drums && Sings(PadKey(pad->id));
    const char* kicker = microphone ? t_.help_mic_kicker : !pad ? t_.help_keyboard_kicker
                         : guitar ? t_.help_guitar_kicker : drums ? t_.help_drums_kicker : t_.help_pad_kicker;
    const char* title = microphone ? t_.help_mic_title : !pad ? t_.help_keyboard_title
                        : singer ? t_.help_vocals_title : guitar ? t_.help_guitar_title
                        : drums ? t_.help_drums_title : t_.help_pad_title;
    const char* body = microphone ? t_.help_mic_text : !pad ? t_.help_keyboard_text
                       : singer ? t_.help_vocals_text : guitar ? t_.help_guitar_text
                       : drums ? t_.help_drums_text : t_.help_pad_text;
    std::vector<std::string> tips;
    if (microphone) {
      tips = {t_.help_mic_tip_level, t_.help_mic_tip_channel, t_.help_mic_tip_privacy};
    } else if (singer) {
      tips = {t_.help_tip_part};
    } else if (pad) {
      if ((game::kHasMicrophones || game::kHasDrums) && !guitar && kind != SDL_JOYSTICK_TYPE_DRUM_KIT) {
        tips.push_back(t_.help_tip_part);
      }
      if (game::kHasDrums && drums) tips.push_back(t_.help_tip_drum_kit);
      const bool gh3 = game::kHasGh3PadLayout && !guitar && !drums &&
                       Gh3StyleOf(settings_.o.guitar_layouts, PadKey(pad->id), settings_.o.gh3_pad);
      if (game::kHasGh3PadLayout && !guitar && !drums) {
        const char* own = OwnGh3LayoutTip(game::GameTextsFor(language_));
        tips.push_back(own ? own : game::kGuitarControlsApart ? t_.help_tip_play_style_own : t_.help_tip_gh3_layout);
      }
      if (*game::kKeyboardTapTarget && !guitar && !drums && !gh3) tips.push_back(t_.help_tip_gamepad_tap);
      if (game::kHasWhammy && !drums && !gh3) {
        tips.push_back(t_.help_tip_whammy);
        tips.push_back(t_.help_tip_tilt);
      }
      tips.push_back(t_.help_tip_this_controller);
      tips.push_back(t_.help_tip_fixed);
    } else {
      if (game::kHasMicrophones || game::kHasDrums) tips.push_back(t_.help_tip_part);
      if (KeyboardDrums(settings_.o)) tips.push_back(t_.help_tip_drum_kit);
      if (KeyboardSings(settings_.o)) tips.push_back(t_.help_tip_pad_layout);
      tips.push_back(t_.mnk_hint);
      // Its play style (launcher 3.33, game::kHasGh3PadLayout): what each does; the strum switch only as a guitar.
      const bool keyboard_guitar = !KeyboardDrums(settings_.o) && !(game::kHasMicrophones && Sings(kKeyboardKey));
      const bool keyboard_gh3 = game::kHasGh3PadLayout && keyboard_guitar && settings_.o.gh3_keyboard;
      // The game's own texts (game.cpp): its play style's tip, its switch's (kKeyboardTapTarget).
      const game::GameTexts& own = game::GameTextsFor(language_);
      if (game::kHasGh3PadLayout && keyboard_guitar) {
        const char* own_tip = OwnGh3KeyboardTip(own);
        tips.push_back(own_tip ? own_tip : t_.help_tip_gh3_keyboard);
      }
      if (*game::kKeyboardTapTarget && own.keyboard_tap_hint && !keyboard_gh3) tips.push_back(own.keyboard_tap_hint);
      tips.push_back(t_.help_tip_escape);
      tips.push_back(t_.help_tip_clear);
    }
    // The kicker as a word ("Guitar"), not in capitals.
    std::string word = kicker;
    if (word.size() > 1) {
      std::string lower = word.substr(1);
      bool caps = std::none_of(lower.begin(), lower.end(), [](char c) { return c >= 'a' && c <= 'z'; });
      if (caps) {
        for (char& c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
        word = word.substr(0, 1) + lower;
      }
    }
    OpenInfo(word, title, body, std::move(tips));
  }

  // An open selector's list (Instrument, Drum kit, Play style), over the rows.
  ChoiceList();

  // Reset: the button (with A on it, or a click). Back to the standard layout for this controller, its whammy bar and
  // tilt to the SDK's own judgment; the keyboard's defaults; the microphone's.
  if (reset) {
    StopListening();
    if (microphone) {
      settings_.o.microphones = {};
      settings_.o.microphone_channels = {};
      settings_.o.microphone_gains = {game::kMicrophoneGainDefault, game::kMicrophoneGainDefault};
    } else if (pad) {
      settings_.o.whammy_calibration = WithWhammyEntry(settings_.o.whammy_calibration, PadKey(pad->id), "");
      settings_.o.tilt_calibration = WithWhammyEntry(settings_.o.tilt_calibration, PadKey(pad->id), "");
      std::string type_key = TypeKey(type);
      settings_.o.device_remap =
          WithDeviceLayout(settings_.o.device_remap, PadKey(pad->id), SourcesFor(settings_.o.gamepad_remap, type_key, false),
                           SourcesFor(settings_.o.gamepad_remap, type_key, true));
      if (game::kHasGh3PadLayout) {
        settings_.o.song_binds = WithSongTokens(settings_.o.song_binds, PadKey(pad->id), DefaultSongTokens());
        settings_.o.guitar_layouts = WithWhammyEntry(settings_.o.guitar_layouts, PadKey(pad->id), "");
      }
    } else if (KeyboardDrums(settings_.o)) {
      ResetDrumKeys(settings_.o, KeyboardFourLanes(settings_.o));
    } else if (KeyboardSings(settings_.o)) {
      ApplyPadLayout(settings_.o, 0);
    } else {
      ResetKeyboard(settings_.o);
    }
    Changed();
  }
}

// --- GXNova's Controls (page_controls_board.cpp draws them) ---

namespace {

// A word with its first letter in capitals ("automática" -> "Automática"; ASCII only).
std::string Capital(std::string text) {
  if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] = char(text[0] - 'a' + 'A');
  return text;
}

// A game group's title without its instrument ("Guitar · Frets" -> "Frets").
std::string GroupWord(const char* title) {
  std::string_view s = title ? title : "";
  size_t dot = s.rfind("\xC2\xB7 ");
  return std::string(dot == std::string_view::npos ? s : s.substr(dot + 3));
}

std::string Format(const char* format, const std::string& value) {
  char text[512];
  std::snprintf(text, sizeof(text), format, value.c_str());
  return text;
}

ControlSlot SlotOf(const Label& label) {
  ControlSlot slot;
  slot.text = label.text;
  slot.icon = label.icon;
  slot.color = label.color == col::kText ? 0 : label.color;
  if (slot.text == "\xE2\x80\x94") slot.text.clear();  // no button
  return slot;
}

}  // namespace

std::vector<ControlDevice> App::ControlDevices() {
  std::vector<Pad> pads = ConnectedPads();
  // The chosen one: the controller picked while it stays connected, else the first guitar, drum kit or other
  // controller; the keyboard when it was picked or when no controller is connected; the microphone when picked.
  auto chosen = std::find_if(pads.begin(), pads.end(), [&](const Pad& p) { return p.id == selected_device_; });
  if (chosen == pads.end()) {
    auto rank = [](const Pad& p) {
      return p.kind == SDL_JOYSTICK_TYPE_GUITAR ? 0 : p.kind == SDL_JOYSTICK_TYPE_DRUM_KIT ? 1 : 2;
    };
    chosen = std::min_element(pads.begin(), pads.end(), [&](const Pad& a, const Pad& b) { return rank(a) < rank(b); });
  }
  const bool microphone = game::kHasMicrophones && microphone_selected_;
  std::vector<ControlDevice> midi;
  MidiDevices(midi);
  const bool kit = std::any_of(midi.begin(), midi.end(), [](const ControlDevice& d) { return d.chosen; });
  const Pad* pad = microphone || kit || keyboard_selected_ || pads.empty() ? nullptr : &*chosen;
  std::vector<ControlDevice> devices;
  for (const Pad& p : pads) {
    ControlDevice d;
    d.kind = ControlDevice::Kind::kPad;
    d.id = p.id;
    d.joystick = p.kind;
    d.type = p.type;
    d.name = p.name.empty() ? std::string(TypeName(p.type, t_)) : p.name;
    d.icon = LookOf(p.kind, false).icon;
    d.dot = col::kSuccess;
    const std::string key = PadKey(p.id);
    // What it plays: a controller playing guitar says its style, or that it sings or plays drums.
    if (p.kind == SDL_JOYSTICK_TYPE_GAMEPAD && game::kHasMicrophones && Sings(key)) {
      const game::GameTexts& own = game::GameTextsFor(language_);
      d.status = own.part_vocals ? own.part_vocals : t_.part_vocals;
    } else if (p.kind == SDL_JOYSTICK_TYPE_GAMEPAD && game::kHasDrums && PlaysDrums(key)) {
      d.status = t_.part_drums;
    } else if (p.kind == SDL_JOYSTICK_TYPE_GAMEPAD) {
      d.status = t_.plays_guitar;
    } else {
      d.status = t_.device_connected;
    }
    if (whammy_cal_.id == p.id && WhammyCalibrating()) {
      d.status = whammy_cal_.tilt ? t_.calibrating_tilt : t_.calibrating_whammy;
      d.dot = col::kAccent;
    }
    d.chosen = pad == &p;
    devices.push_back(std::move(d));
  }
  for (ControlDevice& d : midi) devices.push_back(std::move(d));
  {
    ControlDevice d;
    d.kind = ControlDevice::Kind::kKeyboard;
    d.name = t_.device_keyboard;
    d.icon = Icon::kKeyboard;
    d.status = settings_.o.mnk ? t_.keyboard_status_on : t_.keyboard_status_off;
    d.dot = settings_.o.mnk ? col::kSuccess : 0;
    d.chosen = !pad && !microphone && !kit;
    devices.push_back(std::move(d));
  }
  if (game::kHasMicrophones) {
    ControlDevice d;
    d.kind = ControlDevice::Kind::kMicrophone;
    d.name = t_.device_microphone;
    d.icon = Icon::kMicrophone;
    ImU32 dot = 0;
    d.status = MicStatus(&dot);
    d.dot = settings_.o.microphones[0].empty() ? 0 : dot;
    d.chosen = microphone;
    devices.push_back(std::move(d));
  }
  // While Microsoft GameInput is missing: Xbox One guitars, which need it (chosen: its installer).
  const GameInputState gameinput = GameInputStatus();
  if ((gameinput == GameInputState::kMissing && GameInputInstallerFound()) || gameinput == GameInputState::kInstalling) {
    ControlDevice d;
    d.kind = ControlDevice::Kind::kGameInput;
    d.name = t_.gameinput_row;
    d.icon = Icon::kGuitar;
    d.status = gameinput == GameInputState::kInstalling ? t_.gameinput_installing
               : GameInputInstallFailed()               ? t_.gameinput_failed
                                                        : t_.gameinput_missing;
    d.dot = gameinput == GameInputState::kInstalling ? 0 : ink::kYellow;
    devices.push_back(std::move(d));
  }
  return devices;
}

void App::ChooseControlDevice(const ControlDevice& device) {
  if (device.kind == ControlDevice::Kind::kGameInput) {
    if (GameInputStatus() != GameInputState::kInstalling) {
      AskConfirm(t_.gameinput_title, t_.gameinput_text, t_.gameinput_action, [] { InstallGameInput(); });
    }
    return;
  }
  const bool mic = device.kind == ControlDevice::Kind::kMicrophone;
  const bool keyboard = device.kind == ControlDevice::Kind::kKeyboard;
  const std::string midi = device.kind == ControlDevice::Kind::kMidi ? device.name : std::string();
  if (mic != microphone_selected_ || keyboard != keyboard_selected_ || midi != midi_selected_ ||
      (!mic && !keyboard && midi.empty() && device.id != selected_device_)) {
    StopListening();
    microphone_selected_ = mic;
    keyboard_selected_ = keyboard;
    midi_selected_ = midi;
    if (!mic && !keyboard && midi.empty()) selected_device_ = device.id;
  }
}

void App::PadControlRows(const ControlDevice& device, std::vector<ControlRow>& rows) {
  const SDL_JoystickID id = device.id;
  const SDL_GamepadType type = device.type;
  const SDL_JoystickType kind = device.joystick;
  const std::string type_key = TypeKey(type);
  const std::string key = PadKey(id);
  const std::string& remap = settings_.o.gamepad_remap;
  Sources sources = DeviceSources(remap, settings_.o.device_remap, type_key, key);
  const Sources base = SourcesFor(remap, type_key, true);
  const bool real_guitar = kind == SDL_JOYSTICK_TYPE_GUITAR;
  const bool real_kit = kind == SDL_JOYSTICK_TYPE_DRUM_KIT;
  const bool drums = real_kit || PlaysDrums(key);
  const bool four = FourLanes(settings_.o.device_subtypes, key);
  const game::GameTexts& own = game::GameTextsFor(language_);
  std::string section;  // the next row's section and group, when it starts them
  std::string group;
  std::string group_note;
  auto start_section = [&](const std::string& title) { section = title; };
  auto start_group = [&](const std::string& title, const std::string& note = std::string()) {
    group = title;
    group_note = note;
  };
  auto push = [&](ControlRow&& row) {
    if (!section.empty()) {
      row.section = section;
      section.clear();
    }
    if (!group.empty()) {
      row.group = group;
      row.group_note = group_note;
      group.clear();
      group_note.clear();
    }
    rows.push_back(std::move(row));
  };

  // What it plays (a controller: the instrument, drums or the vocals).
  if (!real_guitar && !real_kit && (game::kHasMicrophones || game::kHasDrums)) {
    std::vector<Part> parts = {kPartInstrument};
    if (game::kHasDrums) parts.push_back(kPartDrums);
    if (game::kHasMicrophones) parts.push_back(kPartVocals);
    const Part part = PartOf(settings_.o.device_subtypes, key);
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = "part";
    row.label = t_.part;
    row.desc = t_.instrument_desc;
    row.affects = t_.instrument_affects;
    for (Part p : parts) {
      row.values.push_back(p == kPartVocals  ? (own.part_vocals ? own.part_vocals : t_.part_vocals)
                           : p == kPartDrums ? t_.part_drums
                                             : (own.part_instrument ? own.part_instrument : t_.part_instrument));
    }
    row.index = int(std::find(parts.begin(), parts.end(), part) - parts.begin());
    row.default_index = 0;
    row.apply = [this, key, parts, four](int index) {
      settings_.o.device_subtypes = WithPart(settings_.o.device_subtypes, key, parts[size_t(index)], four);
      FitDrumKeys(settings_.o);
      Changed();
    };
    push(std::move(row));
  }
  // A drum kit's lanes.
  if (game::kHasDrums && game::kHasFourLaneDrums && drums) {
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = "kit";
    row.label = t_.drum_kit;
    row.desc = t_.help_tip_drum_kit;
    row.values = {t_.drum_kit_five, t_.drum_kit_four};
    row.index = four ? 1 : 0;
    row.default_index = 0;
    row.apply = [this, key, real_kit](int index) {
      Options& o = settings_.o;
      const bool now_four = index == 1;
      o.device_subtypes = real_kit && now_four  ? WithPart(o.device_subtypes, key, kPartDrums, true)
                          : real_kit            ? WithPart(o.device_subtypes, key, kPartInstrument, false)
                                                : WithPart(o.device_subtypes, key, kPartDrums, now_four);
      Changed();
    };
    push(std::move(row));
  }

  // A sensor: a guitar's whammy bar or tilt, calibrated, as a row (a real guitar's) or as a bind's third slot (a
  // controller's: its buttons too).
  auto sensor_fields = [&](ControlRow& row, bool tilt) {
    const AxisState axis = UpdateAxis(id, kind, tilt);
    row.level = axis.position;
    row.assigned = axis.assigned;
    row.calibrating = axis.calibrating;
    row.failed = axis.failed;
    row.seconds_left = axis.seconds_left;
    const char* hold = tilt ? t_.tilt_step_hold : t_.whammy_step_hold;
    const char* release = tilt ? t_.tilt_step_release : t_.whammy_step_release;
    row.steps = {hold, release, t_.step_saved};
    row.step_now = axis.calibrating ? (axis.holding ? 0 : 1) : axis.done ? 2 : -1;
    row.status = axis.calibrating ? (axis.holding ? hold : release)
                 : axis.failed    ? t_.whammy_failed
                 : axis.assigned  ? Capital(t_.whammy_calibrated) + " (" + axis.axis_label + ")"
                                  : Capital(t_.whammy_automatic);
    row.axis = axis.assigned ? Format(t_.axis_of, axis.axis_label) : tilt ? t_.tilt_sensor : Format(t_.axis_of, "RX");
    row.min_label = tilt ? t_.tilt_min : t_.whammy_min;
    row.max_label = tilt ? t_.tilt_max : t_.whammy_max;
    row.calibrate = [this, id, tilt, axis] {
      if (axis.calibrating) {
        StopListening();
      } else {
        StartCalibration(id, tilt, axis);
      }
    };
    if (axis.assigned) row.uncalibrate = [this, id, tilt] { ClearCalibration(id, tilt); };
  };
  // A button of the menus' layout (gamepad_device_remap): its slot, its default, its assignment and its clearing.
  auto pad_bind = [&](int control, const std::string& name, ImU32 dot, const std::string& desc) {
    ControlRow row;
    row.kind = ControlRow::Kind::kBind;
    row.id = "pad:" + std::to_string(control);
    row.label = name;
    row.dot = dot;
    row.desc = desc;
    row.affects = t_.swap_nav;
    const int input = PrimaryInput(sources[size_t(control)]);
    row.slots.push_back(input >= 0 ? SlotOf(LabelOf(input, type)) : ControlSlot{});
    const int def = PrimaryInput(base[size_t(control)]);
    row.default_text = def >= 0 ? LabelOf(def, type).text : std::string(t_.unbound);
    if (row.default_text.empty() && def >= 0) row.default_text = t_.pad_buttons[12];
    if (pad_listen_ == control && pad_listen_id_ == id) row.listening = 0;
    row.listen = [this, id, control](int) { StartPadListen(id, control); };
    row.clear = [this, id, control, type_key, key](int) {
      const std::string& remap_now = settings_.o.gamepad_remap;
      Sources now = DeviceSources(remap_now, settings_.o.device_remap, type_key, key);
      now[size_t(control)] = 0;
      settings_.o.device_remap = WithDeviceLayout(settings_.o.device_remap, key, now, SourcesFor(remap_now, type_key, true));
      Changed();
    };
    push(std::move(row));
  };
  auto fixed = [&](const std::string& id_text, const std::string& name, const std::string& value, const std::string& desc) {
    ControlRow row;
    row.kind = ControlRow::Kind::kFixed;
    row.id = id_text;
    row.label = name;
    row.value = value;
    row.desc = desc;
    push(std::move(row));
  };
  // The Xbox 360 controller's buttons (the menus'): each its own row, the D-pad's four directions last (GHWoRRecomp
  // issue #19: a guitar's strum through an adapter may be on other buttons).
  auto xbox_rows = [&]() {
    for (int r = 0; r < kRows; ++r) {
      if (kRowControl[r] < 0) continue;
      pad_bind(kRowControl[r], t_.pad_buttons[r], 0, Format(t_.bind_desc_nav, t_.pad_buttons[r]));
    }
    constexpr std::pair<int, Bind> kDirections[] = {
        {kDUp, Bind::kDpadUp}, {kDDown, Bind::kDpadDown}, {kDLeft, Bind::kDpadLeft}, {kDRight, Bind::kDpadRight}};
    for (const auto& [control, bind] : kDirections) {
      const char* name = t_.binds[int(bind)];
      pad_bind(control, name, 0, Format(t_.bind_desc_nav, name));
    }
  };

  // Auto strum: on, a fret pressed plays (Guitar Hero III's controller code, in the game); off, strummed.
  auto auto_strum_row = [&](bool gh3) {
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = "auto_strum";
    row.label = t_.auto_strum;
    row.desc = t_.auto_strum_help;
    row.affects = t_.auto_strum_affects;
    row.values = {t_.on, t_.off};
    row.index = gh3 ? 0 : 1;
    row.default_index = 0;  // the game's own (src/startup.cpp)
    row.apply = [this, key](int index) {
      const bool now_gh3 = index == 0;
      settings_.o.guitar_layouts =
          WithWhammyEntry(settings_.o.guitar_layouts, key, now_gh3 == settings_.o.gh3_pad ? "" : now_gh3 ? "gh3" : "strum");
      Changed();
    };
    push(std::move(row));
  };
  // Guitar Hero III's own engine (game::kGuitarControlsApart with kHasGh3PadLayout): a controller with Auto strum on
  // plays on the game's own layout: the game's functions on its buttons, as a real guitar's, with no buttons for
  // songs apart (the SDK makes those only for the layout of a later engine).
  const bool own_layout = game::kGuitarControlsApart && game::kHasGh3PadLayout && !real_guitar && !drums &&
                          !(game::kHasMicrophones && Sings(key)) &&
                          Gh3StyleOf(settings_.o.guitar_layouts, key, settings_.o.gh3_pad);
  // A real guitar or drum kit: its own controls, the game's functions on its buttons (the sensors first).
  // So are a controller's in a game without buttons for songs apart (not game::kHasGh3PadLayout: the options file has none
  // of them): one set of buttons for the menus and the game.
  const bool one_set = !game::kHasGh3PadLayout && !(game::kHasMicrophones && Sings(key));
  if (real_guitar || real_kit || own_layout || one_set) {
    if (own_layout) auto_strum_row(true);
    // Its frets strum as they are pressed (game.h's kKeyboardTapTarget): one switch for every controller playing guitar.
    if (*game::kKeyboardTapTarget && own.keyboard_tap_title && !game::kHasGh3PadLayout && !real_guitar && !drums) {
      ControlRow row;
      row.kind = ControlRow::Kind::kChoice;
      row.id = "tap";
      row.label = own.keyboard_tap_title;
      row.desc = t_.help_tip_gamepad_tap;
      row.values = {t_.on, t_.off};
      row.index = settings_.o.gamepad_tap ? 0 : 1;
      row.default_index = Options{}.gamepad_tap ? 0 : 1;
      row.apply = [this](int index) {
        settings_.o.gamepad_tap = index == 0;
        Changed();
      };
      push(std::move(row));
    }
    if (game::kHasWhammy && (real_guitar || (!game::kHasGh3PadLayout && !drums))) {
      start_group(t_.group_sensors, t_.sensors_note);
      for (int t = 0; t < 2; ++t) {
        ControlRow row;
        row.kind = ControlRow::Kind::kSensor;
        row.id = t ? "tilt" : "whammy";
        row.label = t ? t_.tilt_name : t_.whammy_bar;
        row.desc = t ? t_.tilt_desc : t_.whammy_desc;
        sensor_fields(row, t == 1);
        push(std::move(row));
      }
    }
    auto instrument = [&]() -> const std::vector<game::GameControlGroup>& {
      if constexpr (game::kGuitarControlsApart) {
        if (real_guitar) return game::GameGuitarControlsFor(language_);
      }
      return game::GameControlsFor(language_);
    };
    const std::vector<game::GameControlGroup>& functions =
        drums && game::kHasDrums ? game::GameDrumControlsFor(language_, four) : instrument();
    if (functions.empty() || (real_kit && !game::kHasDrums)) {
      start_group(t_.group_buttons);
      xbox_rows();
      return;
    }
    std::vector<const game::GameControl*> fixed_rows;
    bool buttons_started = false;
    for (size_t gi = 0; gi < functions.size(); ++gi) {
      if (gi == 0) start_group(GroupWord(functions[gi].title));
      for (const game::GameControl& control : functions[gi].controls) {
        const int c = ControlOf(control.bind);
        if (c < 0) {
          fixed_rows.push_back(&control);
          continue;
        }
        if (gi > 0 && !buttons_started) {
          start_group(t_.group_buttons);
          buttons_started = true;
        }
        pad_bind(c, control.name, *control.chip ? 0 : Hex(control.chip_color), Format(t_.bind_desc_button, control.name));
      }
    }
    if (!fixed_rows.empty()) {
      start_group(t_.group_fixed, t_.fixed_note);
      for (const game::GameControl* control : fixed_rows) {
        fixed("fixed:" + std::to_string(control->bind), control->name, control->on_pad ? control->on_pad : control->name,
              t_.help_tip_fixed);
      }
    }
    return;
  }

  // A controller that sings: the menus' layout, as an Xbox 360 controller's (the microphone sings).
  if (game::kHasMicrophones && Sings(key)) {
    start_group(t_.group_buttons);
    xbox_rows();
    return;
  }

  // A controller playing guitar or drums (GXNova, Gustavo 2026-12-11): in a song its own buttons (the SDK's
  // gamepad_song_binds on Guitar Hero III's layout, gamepad_strum_song_binds strummed, gamepad_drum_song_binds), in the
  // menus the menus' layout.
  const bool gh3 = !drums && Gh3StyleOf(settings_.o.guitar_layouts, key, settings_.o.gh3_pad);
  const SongSet set = drums ? kSetDrums : gh3 ? kSetGh3 : kSetStrum;
  if (!drums && game::kHasGh3PadLayout) auto_strum_row(gh3);
  const SongTokens tokens = SongTokensOf(SongBindsText(set), key, set);
  const SongTokens defaults = DefaultSongTokens(set);
  // A song's action as a row: up to two inputs; the whammy bar and the tilt with a calibrated axis as a third slot.
  auto song_row = [&](int a, const std::string& name, ImU32 dot) {
    ControlRow row;
    row.kind = ControlRow::Kind::kBind;
    row.id = "song:" + std::to_string(a);
    row.label = name;
    row.dot = dot;
    row.desc = Format(t_.bind_desc_button, name);
    row.affects = t_.swap_song;
    for (int slot = 0; slot < 2; ++slot) {
      const std::string& token = tokens[size_t(a)][size_t(slot)];
      row.slots.push_back(token.empty() ? ControlSlot{} : SlotOf(SongLabelOf(token, type, t_)));
    }
    std::string def;
    for (const std::string& token : defaults[size_t(a)]) {
      if (token.empty()) continue;
      Label label = SongLabelOf(token, type, t_);
      def += (def.empty() ? "" : " / ") + (label.text.empty() ? std::string(t_.pad_buttons[12]) : label.text);
    }
    row.default_text = def.empty() ? std::string(t_.unbound) : def;
    if (song_listen_ == a && pad_listen_id_ == id && song_listen_set_ == int(set)) row.listening = song_listen_slot_;
    row.listen = [this, id, a, set](int slot) { StartSongListen(id, a, slot, int(set)); };
    row.clear = [this, key, a, set](int slot) {
      std::string& text = SongBindsText(set);
      SongTokens now = SongTokensOf(text, key, set);
      now[size_t(a)][size_t(slot)].clear();
      text = WithSongTokens(text, key, now, set);
      Changed();
    };
    if (game::kHasWhammy && !drums && (a == kSongWhammy || a == kSongTilt)) {
      row.axis_slot = true;
      sensor_fields(row, a == kSongTilt);
      row.desc = a == kSongTilt ? t_.tilt_song_desc : t_.whammy_song_desc;
    }
    push(std::move(row));
  };
  // The game's functions in its groups, each control's action by the control it is on (an Xbox 360 guitar's or drum
  // kit's); the open note after the orange fret on Guitar Hero III's layout, the tilt after the whammy bar.
  auto action_of = [&](int bind) {
    if (drums) {
      switch (Bind(bind)) {
        case Bind::kA: return 0;  // green
        case Bind::kB: return 1;  // red
        case Bind::kY: return 2;  // yellow
        case Bind::kX: return 3;  // blue
        case Bind::kRightShoulder: return 4;  // orange
        case Bind::kLeftShoulder: return kSongKick;
        case Bind::kBack: return kSongStar;
        default: return -1;
      }
    }
    switch (Bind(bind)) {
      case Bind::kA: return 0;
      case Bind::kB: return 1;
      case Bind::kY: return 2;
      case Bind::kX: return 3;
      case Bind::kLeftShoulder: return 4;
      case Bind::kBack: return kSongStar;
      case Bind::kDpadUp: return kSongStrumUp;
      case Bind::kDpadDown: return kSongStrumDown;
      case Bind::kRStickRight: return kSongWhammy;
      default: return -1;
    }
  };
  const std::vector<game::GameControlGroup>& functions =
      drums && game::kHasDrums ? game::GameDrumControlsFor(language_, four) : StrummedControls(language_);
  start_section(t_.section_song);
  for (const game::GameControlGroup& function_group : functions) {
    bool started = false;
    for (const game::GameControl& control : function_group.controls) {
      const int a = action_of(control.bind);
      if (a < 0) continue;
      if (!drums && (a == kSongStrumUp || a == kSongStrumDown) && set == kSetGh3) continue;  // no strum: a fret plays
      if (!started) {
        start_group(function_group.title);
        started = true;
      }
      song_row(a, control.name, *control.chip ? 0 : Hex(control.chip_color));
      if (!drums && a == 4 && set == kSetGh3 && game::kHasOpenNote) song_row(kSongOpen, t_.song_actions[kSongOpen], Hex(kSongColors[kSongOpen]));
      if (!drums && a == kSongWhammy && game::kHasWhammy) song_row(kSongTilt, t_.tilt_name, 0);
    }
  }
  start_section(t_.section_menus);
  start_group(t_.group_buttons, t_.nav_note);
  xbox_rows();
}

void App::ResetControlDevice(const ControlDevice& device) {
  StopListening();
  Options& o = settings_.o;
  if (device.kind == ControlDevice::Kind::kMicrophone) {
    o.microphones = {};
    o.microphone_channels = {};
    o.microphone_gains = {game::kMicrophoneGainDefault, game::kMicrophoneGainDefault};
  } else if (device.kind == ControlDevice::Kind::kPad) {
    const std::string key = PadKey(device.id);
    o.whammy_calibration = WithWhammyEntry(o.whammy_calibration, key, "");
    o.tilt_calibration = WithWhammyEntry(o.tilt_calibration, key, "");
    const std::string type_key = TypeKey(device.type);
    o.device_remap = WithDeviceLayout(o.device_remap, key, SourcesFor(o.gamepad_remap, type_key, false),
                                      SourcesFor(o.gamepad_remap, type_key, true));
    if (game::kHasGh3PadLayout) {
      o.song_binds = WithSongTokens(o.song_binds, key, DefaultSongTokens());
      o.strum_song_binds = WithSongTokens(o.strum_song_binds, key, DefaultSongTokens(kSetStrum), kSetStrum);
      o.drum_song_binds = WithSongTokens(o.drum_song_binds, key, DefaultSongTokens(kSetDrums), kSetDrums);
      o.guitar_layouts = WithWhammyEntry(o.guitar_layouts, key, "");
    }
  } else if (device.kind == ControlDevice::Kind::kKeyboard) {
    ResetSongKeys(o);
    if (KeyboardDrums(o)) {
      ResetDrumKeys(o, KeyboardFourLanes(o));
    } else if (KeyboardSings(o)) {
      ApplyPadLayout(o, 0);
    } else {
      ResetKeyboard(o);
    }
  } else if (device.kind == ControlDevice::Kind::kMidi) {
    ResetMidiKit(device.name);
  } else {
    return;
  }
  Changed();
}

void App::OpenControlTips(const ControlDevice& device) {
  const bool microphone = device.kind == ControlDevice::Kind::kMicrophone;
  const bool has_pad = device.kind == ControlDevice::Kind::kPad;
  if (device.kind == ControlDevice::Kind::kGameInput) return;
  if (device.kind == ControlDevice::Kind::kMidi) {
    OpenInfo(t_.help_drums_kicker, t_.midi_help_title, t_.midi_help_text,
             {t_.midi_help_tip_menus, t_.midi_help_tip_pads, t_.midi_help_tip_other_program});
    return;
  }
  SDL_JoystickType kind = has_pad ? device.joystick : SDL_JOYSTICK_TYPE_GAMEPAD;
  bool guitar = kind == SDL_JOYSTICK_TYPE_GUITAR;
  bool drums = kind == SDL_JOYSTICK_TYPE_DRUM_KIT || (has_pad && PlaysDrums(PadKey(device.id)));
  bool singer = game::kHasMicrophones && has_pad && !guitar && !drums && Sings(PadKey(device.id));
  const char* kicker = microphone ? t_.help_mic_kicker : !has_pad ? t_.help_keyboard_kicker
                       : guitar ? t_.help_guitar_kicker : drums ? t_.help_drums_kicker : t_.help_pad_kicker;
  const char* title = microphone ? t_.help_mic_title : !has_pad ? t_.help_keyboard_title
                      : singer ? t_.help_vocals_title : guitar ? t_.help_guitar_title
                      : drums ? t_.help_drums_title : t_.help_pad_title;
  const char* body = microphone ? t_.help_mic_text : !has_pad ? t_.help_keyboard_text
                     : singer ? t_.help_vocals_text : guitar ? t_.help_guitar_text
                     : drums ? t_.help_drums_text : t_.help_pad_text;
  std::vector<std::string> tips;
  if (microphone) {
    tips = {t_.help_mic_tip_level, t_.help_mic_tip_channel, t_.help_mic_tip_privacy};
  } else if (singer) {
    tips = {t_.help_tip_part};
  } else if (has_pad) {
    tips.push_back(t_.help_tip_assign);
    if ((game::kHasMicrophones || game::kHasDrums) && !guitar && kind != SDL_JOYSTICK_TYPE_DRUM_KIT) {
      tips.push_back(t_.help_tip_part);
    }
    if (game::kHasDrums && drums) tips.push_back(t_.help_tip_drum_kit);
    if (game::kHasGh3PadLayout && !guitar && !drums) tips.push_back(t_.auto_strum_help);
    const bool gh3 = game::kHasGh3PadLayout && !guitar && !drums &&
                     Gh3StyleOf(settings_.o.guitar_layouts, PadKey(device.id), settings_.o.gh3_pad);
    if (game::kHasWhammy && !drums && !gh3) {
      tips.push_back(t_.help_tip_whammy);
      tips.push_back(t_.help_tip_tilt);
    }
    tips.push_back(t_.help_tip_this_controller);
    tips.push_back(t_.help_tip_fixed);
  } else {
    if (game::kHasMicrophones || game::kHasDrums) tips.push_back(t_.help_tip_part);
    if (KeyboardDrums(settings_.o)) tips.push_back(t_.help_tip_drum_kit);
    if (KeyboardSings(settings_.o)) tips.push_back(t_.help_tip_pad_layout);
    tips.push_back(t_.mnk_hint);
    const bool keyboard_guitar = !KeyboardDrums(settings_.o) && !(game::kHasMicrophones && Sings(kKeyboardKey));
    const bool keyboard_gh3 = game::kHasGh3PadLayout && keyboard_guitar && settings_.o.gh3_keyboard;
    const game::GameTexts& own = game::GameTextsFor(language_);
    if (game::kHasGh3PadLayout && keyboard_guitar) {
      const char* own_tip = OwnGh3KeyboardTip(own);
      tips.push_back(own_tip ? own_tip : t_.help_tip_gh3_keyboard);
    }
    if (*game::kKeyboardTapTarget && own.keyboard_tap_hint && !keyboard_gh3) tips.push_back(own.keyboard_tap_hint);
    tips.push_back(t_.help_tip_escape);
    tips.push_back(t_.help_tip_clear);
  }
  std::string word = kicker;
  if (word.size() > 1) {
    std::string lower = word.substr(1);
    bool caps = std::none_of(lower.begin(), lower.end(), [](char c) { return c >= 'a' && c <= 'z'; });
    if (caps) {
      for (char& c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
      word = word.substr(0, 1) + lower;
    }
  }
  OpenInfo(word, title, body, std::move(tips));
}

}  // namespace launcher
