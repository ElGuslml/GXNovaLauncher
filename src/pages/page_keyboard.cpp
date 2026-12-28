// The Controls tab's keyboard (page_controls.cpp draws the tab): playing with the keyboard and the mouse (the SDK's
// mnk driver), the keys of each of the game's functions or Xbox 360 controls (keybind_*: a primary and a secondary key
// each) and the mouse's camera.
//
// The keys are the SDK's names (thirdparty/rexglue-sdk/src/ui/keybinds.cpp) of physical keys: the SDK maps
// SDL scancodes, as on a US keyboard (src/ui/sdl_virtual_key.cpp). The page shows each with its label in the
// user's layout. A bind may need Shift, Ctrl or Alt held ("Shift+Up"). One of them pressed and released alone is a
// key of its own, its side's ("LAlt", recomp change 67): the SDK then no longer takes that key for a modifier, and
// the page says so when another bind needs it held. A key the SDK's overlays use (F3, F4, ` while the debug keys are
// on; F7) plays only its control there (recomp change 68): the page says so too.

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "app.h"
#include "pages.h"

namespace launcher {

using namespace ui;

namespace {

// The keyboard's functions playing guitar: its own list where the game's controllers play on a layout of their own
// (game::kGuitarControlsApart, 3.33.2), else the game's. In Guitar Hero III's own engine with a play style
// (kHasGh3PadLayout) a keyboard strummed (`strummed`) has a guitar's functions: the arrows strum.
const std::vector<game::GameControlGroup>& KeyboardControls(uint32_t language, [[maybe_unused]] bool strummed) {
  if constexpr (game::kGuitarControlsApart) {
    if (game::kHasGh3PadLayout && strummed) return game::GameGuitarControlsFor(language);
    return game::GameKeyboardControlsFor(language);
  } else {
    return game::GameControlsFor(language);
  }
}

// The keyboard as the singer's controller (game::kHasMicrophones, its Instrument on Vocals, 3.41): no instrument's
// functions, an Xbox 360 controller's controls in their groups, as for a game without functions of its own. The
// singer sings into the microphone and needs the controller for the menus only.
const std::vector<game::GameControlGroup>& NoFunctions() {
  static const std::vector<game::GameControlGroup> none;
  return none;
}

constexpr uint8_t kShift = 1;
constexpr uint8_t kCtrl = 2;
constexpr uint8_t kAlt = 4;

// Shift, Ctrl and Alt as keys of their own: the SDK's names of each side, and either side's, with their labels.
struct ModifierKey {
  std::string_view name;
  uint8_t bit;
  int side;  // -1 left, 1 right, 0 either
};
constexpr ModifierKey kModifierKeys[] = {
    {"LShift", 1, -1}, {"RShift", 1, 1}, {"Shift", 1, 0}, {"LCtrl", 2, -1}, {"RCtrl", 2, 1},
    {"Ctrl", 2, 0},    {"Control", 2, 0}, {"LAlt", 4, -1}, {"RAlt", 4, 1}, {"Alt", 4, 0},
};

const char* ModifierWord(uint8_t bit, const Texts& t) {
  return bit == 1 ? t.key_shift : bit == 2 ? t.key_ctrl : t.key_alt;
}

const ModifierKey* FindModifierKey(std::string_view name) {
  for (const ModifierKey& key : kModifierKeys) {
    if (key.name == name) return &key;
  }
  return nullptr;
}

const char* SideName(SDL_Scancode scancode) {
  switch (scancode) {
    case SDL_SCANCODE_LSHIFT:
      return "LShift";
    case SDL_SCANCODE_RSHIFT:
      return "RShift";
    case SDL_SCANCODE_LCTRL:
      return "LCtrl";
    case SDL_SCANCODE_RCTRL:
      return "RCtrl";
    case SDL_SCANCODE_LALT:
      return "LAlt";
    case SDL_SCANCODE_RALT:
      return "RAlt";
    default:
      return nullptr;
  }
}

// A key's name after its modifier prefixes, and the modifiers they hold (ModifierBit's bits), as the SDK parses them.
std::string_view BareKey(std::string_view token, uint8_t* prefixes = nullptr) {
  uint8_t bits = 0;
  for (;;) {
    size_t plus = token.find('+');
    if (plus == std::string_view::npos || plus == 0) break;
    std::string_view head = token.substr(0, plus);
    uint8_t bit = head == "Shift" ? kShift : head == "Ctrl" || head == "Control" ? kCtrl : head == "Alt" ? kAlt : 0;
    if (!bit) break;
    bits |= bit;
    token.remove_prefix(plus + 1);
  }
  if (prefixes) *prefixes = bits;
  return token;
}

uint8_t ModifierBit(SDL_Scancode scancode) {
  switch (scancode) {
    case SDL_SCANCODE_LSHIFT:
    case SDL_SCANCODE_RSHIFT:
      return kShift;
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL:
      return kCtrl;
    case SDL_SCANCODE_LALT:
    case SDL_SCANCODE_RALT:
      return kAlt;
    default:
      return 0;
  }
}

// The SDK's key names by scancode: the ones keybinds.cpp parses that sdl_virtual_key.cpp produces.
const std::map<SDL_Scancode, std::string>& KeyNames() {
  static const std::map<SDL_Scancode, std::string> names = [] {
    std::map<SDL_Scancode, std::string> m;
    for (int i = 0; i < 26; ++i) m[SDL_Scancode(SDL_SCANCODE_A + i)] = std::string(1, char('A' + i));
    for (int i = 0; i < 9; ++i) m[SDL_Scancode(SDL_SCANCODE_1 + i)] = std::string(1, char('1' + i));
    m[SDL_SCANCODE_0] = "0";
    for (int i = 0; i < 12; ++i) m[SDL_Scancode(SDL_SCANCODE_F1 + i)] = "F" + std::to_string(i + 1);
    for (int i = 0; i < 12; ++i) m[SDL_Scancode(SDL_SCANCODE_F13 + i)] = "F" + std::to_string(i + 13);
    for (int i = 0; i < 9; ++i) m[SDL_Scancode(SDL_SCANCODE_KP_1 + i)] = "Numpad" + std::to_string(i + 1);
    m[SDL_SCANCODE_KP_0] = "Numpad0";
    m[SDL_SCANCODE_GRAVE] = "Backtick";
    m[SDL_SCANCODE_MINUS] = "Minus";
    m[SDL_SCANCODE_EQUALS] = "Plus";
    m[SDL_SCANCODE_COMMA] = "Comma";
    m[SDL_SCANCODE_PERIOD] = "Period";
    m[SDL_SCANCODE_SEMICOLON] = "Semicolon";
    m[SDL_SCANCODE_SLASH] = "Slash";
    m[SDL_SCANCODE_BACKSLASH] = "Backslash";
    m[SDL_SCANCODE_LEFTBRACKET] = "LBracket";
    m[SDL_SCANCODE_RIGHTBRACKET] = "RBracket";
    m[SDL_SCANCODE_APOSTROPHE] = "Quote";
    m[SDL_SCANCODE_RETURN] = "Return";
    m[SDL_SCANCODE_KP_ENTER] = "NumpadEnter";
    m[SDL_SCANCODE_SPACE] = "Space";
    m[SDL_SCANCODE_TAB] = "Tab";
    m[SDL_SCANCODE_BACKSPACE] = "Backspace";
    m[SDL_SCANCODE_DELETE] = "Delete";
    m[SDL_SCANCODE_INSERT] = "Insert";
    m[SDL_SCANCODE_HOME] = "Home";
    m[SDL_SCANCODE_END] = "End";
    m[SDL_SCANCODE_PAGEUP] = "PageUp";
    m[SDL_SCANCODE_PAGEDOWN] = "PageDown";
    m[SDL_SCANCODE_LEFT] = "Left";
    m[SDL_SCANCODE_RIGHT] = "Right";
    m[SDL_SCANCODE_UP] = "Up";
    m[SDL_SCANCODE_DOWN] = "Down";
    m[SDL_SCANCODE_KP_PLUS] = "NumpadPlus";
    m[SDL_SCANCODE_KP_MINUS] = "NumpadMinus";
    m[SDL_SCANCODE_KP_MULTIPLY] = "NumpadStar";
    m[SDL_SCANCODE_KP_DIVIDE] = "NumpadSlash";
    m[SDL_SCANCODE_PRINTSCREEN] = "PrintScreen";
    m[SDL_SCANCODE_PAUSE] = "Pause";
    m[SDL_SCANCODE_CAPSLOCK] = "CapsLock";
    m[SDL_SCANCODE_NUMLOCKCLEAR] = "NumLock";
    m[SDL_SCANCODE_SCROLLLOCK] = "ScrollLock";
    return m;
  }();
  return names;
}

// A key as the page shows it: text, and an arrow icon after it for the arrow keys.
struct KeyLabel {
  std::string text;
  Icon icon = Icon::kNone;
};

KeyLabel LabelOf(std::string_view token, const Texts& t) {
  KeyLabel label;
  // The modifiers first, as the SDK parses them.
  for (;;) {
    size_t plus = token.find('+');
    if (plus == std::string_view::npos || plus == 0) break;
    std::string_view head = token.substr(0, plus);
    const char* name = head == "Shift" ? t.key_shift
                       : head == "Ctrl" || head == "Control" ? t.key_ctrl
                       : head == "Alt" ? t.key_alt
                                       : nullptr;
    if (!name) break;
    label.text += std::string(name) + " + ";
    token.remove_prefix(plus + 1);
  }
  struct Named {
    std::string_view name;
    const char* Texts::*text;
  };
  static constexpr Named kNamed[] = {
      {"Space", &Texts::key_space},       {"Return", &Texts::key_enter},
      {"Backspace", &Texts::key_backspace}, {"Delete", &Texts::key_delete},
      {"Insert", &Texts::key_insert},     {"Home", &Texts::key_home},
      {"End", &Texts::key_end},           {"PageUp", &Texts::key_page_up},
      {"PageDown", &Texts::key_page_down}, {"CapsLock", &Texts::key_caps_lock},
      {"NumLock", &Texts::key_num_lock},  {"ScrollLock", &Texts::key_scroll_lock},
      {"PrintScreen", &Texts::key_print_screen}, {"Pause", &Texts::key_pause},
      {"LMB", &Texts::mouse_left},        {"RMB", &Texts::mouse_right},
      {"MMB", &Texts::mouse_middle},
  };
  for (const Named& named : kNamed) {
    if (token == named.name) {
      label.text += t.*named.text;
      return label;
    }
  }
  if (const ModifierKey* key = FindModifierKey(token)) {
    const char* word = ModifierWord(key->bit, t);
    char text[64];
    std::snprintf(text, sizeof(text), key->side < 0 ? t.key_left_side : key->side > 0 ? t.key_right_side : "%s", word);
    label.text += text;
    return label;
  }
  if (token == "Up" || token == "Down" || token == "Left" || token == "Right") {
    label.icon = token == "Up" ? Icon::kArrowUp : token == "Down" ? Icon::kArrowDown
                 : token == "Left" ? Icon::kArrowLeft : Icon::kArrowRight;
    return label;
  }
  if (token == "Tab" || token == "Escape") {
    label.text += token == "Tab" ? "Tab" : "Esc";
    return label;
  }
  if (token.starts_with("Numpad")) {
    std::string_view rest = token.substr(6);
    std::string key = rest == "Enter" ? t.key_enter : rest == "Plus" ? "+" : rest == "Minus" ? "-"
                      : rest == "Star" ? "*" : rest == "Slash" ? "/" : std::string(rest);
    label.text += std::string(t.key_numpad) + " " + key;
    return label;
  }
  if (token.size() >= 2 && token[0] == 'F' && token[1] >= '0' && token[1] <= '9') {
    label.text += token;
    return label;
  }
  // Letters, digits and punctuation: the character on that key in the user's layout.
  for (const auto& [scancode, name] : KeyNames()) {
    if (name == token) {
      SDL_Keycode key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
      const char* text = SDL_GetKeyName(key);
      label.text += text && *text ? text : name;
      return label;
    }
  }
  label.text += token;
  return label;
}

std::vector<std::string> Alternatives(const std::string& list) {
  std::vector<std::string> out;
  size_t start = 0;
  while (start <= list.size()) {
    size_t comma = list.find(',', start);
    std::string item = list.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
    size_t first = item.find_first_not_of(' ');
    size_t last = item.find_last_not_of(' ');
    out.push_back(first == std::string::npos ? std::string() : item.substr(first, last - first + 1));
    if (comma == std::string::npos) break;
    start = comma + 1;
  }
  return out;
}

std::string Join(const std::vector<std::string>& items) {
  std::string out;
  for (const std::string& item : items) {
    if (item.empty()) continue;
    if (!out.empty()) out += ",";
    out += item;
  }
  return out;
}

// The game's own tip for the keyboard on Guitar Hero III's layout, where its GameTexts declares one (page_controls.cpp's).
template <typename T>
const char* OwnGh3KeyboardTip(const T& own) {
  if constexpr (requires { own.gh3_keyboard_tip; }) return own.gh3_keyboard_tip;
  return nullptr;
}

// A, B, X and Y's colors for their rows' swatch; 0 (an empty ring) for the other controls.
ImU32 SwatchOf(Bind bind) {
  switch (bind) {
    case Bind::kA:
      return col::kGlyphA;
    case Bind::kB:
      return col::kGlyphB;
    case Bind::kX:
      return col::kGlyphX;
    case Bind::kY:
      return col::kGlyphY;
    default:
      return 0;
  }
}

}  // namespace

void App::StartListening(int bind, int slot) {
  listen_bind_ = bind;
  listen_slot_ = slot;
  listen_started_ = std::chrono::steady_clock::now();
  held_modifiers_ = 0;
  modifier_pressed_ = false;
  modifier_first_ = SDL_SCANCODE_UNKNOWN;
}

void App::StopListening() {
  listen_bind_ = -1;
  pad_listen_ = -1;
  song_listen_ = -1;
  if (WhammyCalibrating()) whammy_cal_.step = WhammyCalibration::kOff;
  held_modifiers_ = 0;
  modifier_pressed_ = false;
  modifier_first_ = SDL_SCANCODE_UNKNOWN;
}

// The keys a key being assigned goes into: a menus' control's (Bind), a song key's (kSongKeyBase + its index), a drum
// key's (kDrumKeyBase + its index).
std::string& App::ListenKeys(int target) {
  if (target >= kDrumKeyBase) return settings_.o.drum_keys[size_t(target - kDrumKeyBase)];
  if (target >= kSongKeyBase) return settings_.o.song_keys[size_t(target - kSongKeyBase)];
  return KeyBinds()[size_t(target)];
}

void App::Assign(std::string token) {
  std::string& list = ListenKeys(listen_bind_);
  std::vector<std::string> alternatives = Alternatives(list);
  while (int(alternatives.size()) <= listen_slot_) {
    alternatives.emplace_back();
  }
  alternatives[size_t(listen_slot_)] = token;
  list = Join(alternatives);
  StopListening();
  Changed();

  // What the key does besides (its notice in place of the hint, for a moment).
  std::string_view key = BareKey(token);
  char text[320] = "";
  if (const ModifierKey* modifier = FindModifierKey(key)) {
    // A modifier alone: the binds that need it held now work with the other side's key only.
    bool prefix_used = false;
    for (const std::string& keys : KeyBinds()) {
      for (const std::string& other : Alternatives(keys)) {
        uint8_t prefixes = 0;
        BareKey(other, &prefixes);
        prefix_used = prefix_used || (prefixes & modifier->bit) != 0;
      }
    }
    if (prefix_used) {
      std::snprintf(text, sizeof(text), t_.modifier_bound_alone, LabelOf(key, t_).text.c_str(),
                    ModifierWord(modifier->bit, t_));
    }
  } else if (settings_.o.debug_hotkeys && (key == "F3" || key == "F4" || key == "Backtick")) {
    std::snprintf(text, sizeof(text), t_.key_debug_bound, LabelOf(key, t_).text.c_str());
  } else if (key == "F7") {
    std::snprintf(text, sizeof(text), t_.key_achievements_bound, LabelOf(key, t_).text.c_str());
  }
  if (*text) {
    notice_ = text;
    notice_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(6);
  }
}

const char* App::BindName(int bind) {
  const bool sings = game::kHasMicrophones && Sings(kKeyboardKey);
  const std::vector<game::GameControlGroup>& groups =
      KeyboardDrums(settings_.o) ? game::GameDrumControlsFor(language_, KeyboardFourLanes(settings_.o))
      : sings                    ? NoFunctions()
                                 : KeyboardControls(language_, !settings_.o.gh3_keyboard);
  for (const game::GameControlGroup& group : groups) {
    for (const game::GameControl& control : group.controls) {
      if (control.bind == bind) return control.name;
    }
  }
  return t_.binds[bind];
}

std::string App::DebugKeysOnControls() {
  std::string out;
  // Without the keyboard's controller the keys are the overlays'.
  if (!settings_.o.mnk) return out;
  for (int b = 0; b < int(Bind::kCount); ++b) {
    for (const std::string& token : Alternatives(KeyBinds()[size_t(b)])) {
      std::string_view key = BareKey(token);
      if (key == "F3" || key == "F4" || key == "Backtick") {
        if (!out.empty()) out += ", ";
        out += LabelOf(key, t_).text + " (" + BindName(b) + ")";
      }
    }
  }
  return out;
}

bool App::OnKeyCapture(const SDL_Event& event) {
  if (listen_bind_ < 0) {
    return false;
  }
  auto prefix = [this] {
    std::string text;
    if (held_modifiers_ & kShift) text += "Shift+";
    if (held_modifiers_ & kCtrl) text += "Ctrl+";
    if (held_modifiers_ & kAlt) text += "Alt+";
    return text;
  };
  switch (event.type) {
    case SDL_EVENT_KEY_DOWN: {
      if (event.key.repeat) {
        return true;
      }
      // Escape is a key like any other (3.41, Gustavo: "quiero que me dejes asignar ESC"): a game's Start, or B. The
      // assignment is cancelled by waiting (kListenTimeout) or B on a controller.
      if (event.key.scancode == SDL_SCANCODE_ESCAPE) {
        Assign(prefix() + "Escape");
        return true;
      }
      if (uint8_t bit = ModifierBit(event.key.scancode)) {
        if (!held_modifiers_) modifier_first_ = event.key.scancode;
        held_modifiers_ |= bit;
        modifier_pressed_ = true;
        return true;
      }
      auto it = KeyNames().find(event.key.scancode);
      if (it != KeyNames().end()) {
        Assign(prefix() + it->second);
      }
      return true;  // a key the game cannot use: still waiting
    }
    case SDL_EVENT_KEY_UP:
      if (uint8_t bit = ModifierBit(event.key.scancode)) {
        held_modifiers_ &= uint8_t(~bit);
        if (!held_modifiers_ && modifier_pressed_) {
          // Shift, Ctrl or Alt pressed and released alone: the key, its side's (the first pressed).
          modifier_pressed_ = false;
          if (const char* name = SideName(modifier_first_)) Assign(name);
        }
      }
      return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
      const char* name = event.button.button == SDL_BUTTON_LEFT     ? "LMB"
                         : event.button.button == SDL_BUTTON_RIGHT  ? "RMB"
                         : event.button.button == SDL_BUTTON_MIDDLE ? "MMB"
                                                                    : nullptr;
      if (name) {
        Assign(prefix() + name);
      }
      return true;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
      return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
      if (event.gbutton.button == SDL_GAMEPAD_BUTTON_EAST) {
        StopListening();
      }
      return true;
    default:
      return false;
  }
}

float App::KeyRows(ImVec2 origin, float width) {
  Options& o = settings_.o;
  ImGuiContext& g = *GImGui;
  bool changed = false;
  float y = origin.y;
  constexpr float kRow = kMappingRow;
  if (listen_bind_ >= 0 && std::chrono::steady_clock::now() - listen_started_ > kListenTimeout) StopListening();
  // A group's title (launcher 3.18: a plain label, "the mockup's .msec"), 16 dp above it and 6 under.
  constexpr Type kGroup{Font::kSemiBold, 14};
  auto group = [&](const char* title) {
    y += Px(16.0f);
    DrawLabel(kGroup, ImVec2(origin.x + Px(16.0f), y), col::kTextMuted, title);
    y += LineHeight(kGroup) + Px(6.0f);
  };
  // A switch: playing with the keyboard and the mouse at all, the game's own (game.h, kKeyboardTapTarget: the frets
  // strum as they are pressed), the mouse's camera.
  auto switch_row = [&](const char* id, const char* label, bool* value) {
    ImRect r(ImVec2(origin.x, y), ImVec2(origin.x + width, y + Px(kRow)));
    if (SwitchRow(id, r, label, value)) {
      changed = true;
    }
    if (!mapping_first_) {
      mapping_first_ = ImGui::GetItemID();
    }
    mapping_rows_.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
    y += Px(kRow);
  };
  switch_row("##mnk", t_.mnk, &o.mnk);
  const game::GameTexts& own = game::GameTextsFor(language_);
  const bool drums = KeyboardDrums(o);
  // The keyboard playing guitar (not drums, not the vocals): its play style (launcher 3.33, game::kHasGh3PadLayout:
  // the SDK's keyboard_guitar_layout), as a controller's on its page. As in Guitar Hero III, a fret pressed plays; as
  // an Xbox 360 guitar, the arrows strum.
  const bool keyboard_guitar = !drums && !(game::kHasMicrophones && Sings(kKeyboardKey));
  const bool gh3 = game::kHasGh3PadLayout && keyboard_guitar && o.gh3_keyboard;
  if (game::kHasGh3PadLayout && keyboard_guitar) {
    if (SelectorRow("keyboard_play_style", ImVec2(origin.x, y), width, t_.play_style,
                    {t_.play_style_controller, t_.play_style_guitar}, o.gh3_keyboard ? 0 : 1) >= 0) {
      o.gh3_keyboard = !o.gh3_keyboard;
      changed = true;
    }
    y += Px(kRow);
  }
  // The frets' strum: guitar only (not drums, not the singer's controller), nor on Guitar Hero III's layout, which
  // has no strum.
  if (*game::kKeyboardTapTarget && own.keyboard_tap_title && keyboard_guitar && !gh3) {
    switch_row("##tap", own.keyboard_tap_title, &o.keyboard_tap);
  }
  // What the keyboard's controller plays (page_microphone.cpp): the instrument, drums or the vocals; drums' kit.
  if (game::kHasMicrophones || game::kHasDrums) {
    y += PartRow(ImVec2(origin.x, y), width, kKeyboardKey);
  }
  if (drums) {
    y += KitRow(ImVec2(origin.x, y), width, kKeyboardKey, false);
  }
  // The singer's controller (3.41): its keys from one of kPadLayouts, or the player's own (the last value then, which
  // picks nothing).
  if (KeyboardSings(o)) {
    const auto name = [&](const PadLayout& layout) -> const char* {
      const std::string_view id = layout.id;
      return id == "recommended" ? t_.pad_layout_recommended
             : id == "menus"     ? t_.pad_layout_menus
             : id == "pcsx2" ? t_.pad_layout_pcsx2
             : id == "retro" ? t_.pad_layout_retro
             : id == "xenia" ? t_.pad_layout_xenia
                             : layout.id;
    };
    std::vector<std::string> names;
    for (const PadLayout& layout : kPadLayouts) names.push_back(name(layout));
    const int current = PadLayoutOf(o);
    if (current < 0) names.push_back(t_.pad_layout_custom);
    const int picked = SelectorRow("pad_layout", ImVec2(origin.x, y), width, t_.pad_layout, names,
                                   current < 0 ? int(names.size()) - 1 : current);
    if (picked >= 0 && size_t(picked) < kPadLayouts.size() && picked != current) {
      ApplyPadLayout(o, picked);
      changed = true;
    }
    y += Px(kMappingRow);
  }
  std::array<std::string, int(Bind::kCount)>& binds = KeyBinds();

  // The rows: the game's functions in its groups (game.h, GameControlsFor), then the controls no function is on; or
  // the Xbox 360 controls in theirs. Each has a primary and a secondary key.
  struct Row {
    int bind;
    const game::GameControl* function;  // null: the Xbox 360 control itself
  };
  struct Group {
    const char* title;
    std::vector<Row> rows;
  };
  std::vector<Group> groups;
  const bool sings = game::kHasMicrophones && Sings(kKeyboardKey);
  const std::vector<game::GameControlGroup>& functions = drums   ? game::GameDrumControlsFor(language_, KeyboardFourLanes(o))
                                                         : sings ? NoFunctions()
                                                                 : KeyboardControls(language_, !settings_.o.gh3_keyboard);
  if (functions.empty()) {
    auto range = [](const char* title, Bind first, Bind last) {
      Group group{title, {}};
      for (int b = int(first); b <= int(last); ++b) group.rows.push_back({b, nullptr});
      return group;
    };
    groups.push_back(range(t_.group_movement, Bind::kLStickUp, Bind::kLStickPress));
    groups.push_back(range(t_.group_camera, Bind::kRStickUp, Bind::kRStickPress));
    groups.push_back(range(t_.group_buttons, Bind::kA, Bind::kRightTrigger));
    groups.push_back(range(t_.group_dpad, Bind::kDpadUp, Bind::kBack));
  } else {
    bool used[int(Bind::kCount)] = {};
    for (const game::GameControlGroup& g_group : functions) {
      Group group{g_group.title, {}};
      for (const game::GameControl& control : g_group.controls) {
        group.rows.push_back({control.bind, &control});
        used[control.bind] = true;
      }
      groups.push_back(std::move(group));
    }
    Group other{t_.group_other, {}};
    for (int b = 0; b < int(Bind::kCount); ++b) {
      if (!used[b]) other.rows.push_back({b, nullptr});
    }
    if (!other.rows.empty()) groups.push_back(std::move(other));
  }
  constexpr float kSlot = 128.0f;
  for (const Group& group_rows : groups) {
    group(group_rows.title);
    for (const Row& row : group_rows.rows) {
      int b = row.bind;
      ImRect r(ImVec2(origin.x, y), ImVec2(origin.x + width, y + Px(kRow)));
      ImRect slots[2];
      slots[1] = MappingChipRect(r, kSlot);
      slots[0] = MappingChipRect(r, kSlot, 16.0f + kSlot + 8.0f);
      ImU32 swatch = row.function ? (*row.function->chip ? 0 : Hex(row.function->chip_color)) : SwatchOf(Bind(b));
      // The row shows the focus when either of its keys has it.
      bool focused = false;
      for (int slot = 0; slot < 2; ++slot) {
        ImGui::PushID(b * 2 + slot);
        focused = focused || RowFocused(ImGui::GetID("##slot"));
        ImGui::PopID();
      }
      MappingRow(r, swatch, row.function ? row.function->name : t_.binds[b], slots[0].Min.x - Px(16.0f),
                 listen_bind_ == b, focused);
      std::vector<std::string> alternatives = Alternatives(binds[size_t(b)]);
      std::array<ImGuiID, 2> keys{};
      for (int slot = 0; slot < 2; ++slot) {
        std::string token = slot < int(alternatives.size()) ? alternatives[size_t(slot)] : std::string();
        bool listening = listen_bind_ == b && listen_slot_ == slot;
        ChipLook look;
        if (listening) {
          // With Shift, Ctrl or Alt held: "Shift + …", waiting for the key.
          std::string text;
          if (held_modifiers_ & kShift) text += std::string(t_.key_shift) + " + ";
          if (held_modifiers_ & kCtrl) text += std::string(t_.key_ctrl) + " + ";
          if (held_modifiers_ & kAlt) text += std::string(t_.key_alt) + " + ";
          look.text = held_modifiers_ ? text + "\xE2\x80\xA6" : std::string(t_.press_key);
          look.listening = true;
        } else if (token.empty()) {
          look.text = t_.unbound;
          look.empty = true;
        } else {
          KeyLabel label = LabelOf(token, t_);
          look.text = label.text;
          look.icon = label.icon;
        }
        ImGui::PushID(b * 2 + slot);
        ItemState state = MappingChip("##slot", slots[slot], look);
        ImGui::PopID();
        keys[size_t(slot)] = ImGui::GetItemID();
        if (state.pressed) {
          if (listening) {
            StopListening();
          } else {
            StartListening(b, slot);
          }
        } else if (!listening && !token.empty() && ClearPressed(state)) {
          alternatives.resize(std::max<size_t>(alternatives.size(), 2));
          alternatives[size_t(slot)].clear();
          binds[size_t(b)] = Join(alternatives);
          changed = true;
        }
      }
      mapping_rows_.push_back(keys);
      y += Px(kRow);
    }
  }

  // The mouse: its camera, and how fast it turns (a chip stepped with left and right, or clicked on either half).
  group(t_.group_mouse);
  switch_row("##mouse", t_.mouse_camera, &o.mnk_mouse);
  {
    ImRect r(ImVec2(origin.x, y), ImVec2(origin.x + width, y + Px(kRow)));
    ImRect chip = MappingChipRect(r, 160.0f);
    MappingRow(r, 0, t_.mouse_sensitivity, chip.Min.x - Px(16.0f), false, RowFocused(ImGui::GetID("##sensitivity")));
    char value[32];
    std::snprintf(value, sizeof(value), "%.1f×", double(o.mnk_sensitivity));
    ChipLook look;
    look.text = value;
    look.enabled = o.mnk_mouse;
    ItemState state = MappingChip("##sensitivity", chip, look);
    ImGuiID id = o.mnk_mouse ? ImGui::GetItemID() : 0;
    if (id) mapping_rows_.push_back({id, id});
    auto step = [&](float delta) {
      o.mnk_sensitivity = std::clamp(std::round((o.mnk_sensitivity + delta) * 10.0f) / 10.0f, 0.1f, 5.0f);
      changed = true;
    };
    if (id && g.NavId == id && g.NavMoveSubmitted && (g.NavMoveDir == ImGuiDir_Left || g.NavMoveDir == ImGuiDir_Right)) {
      step(g.NavMoveDir == ImGuiDir_Left ? -0.1f : 0.1f);
      ImGui::NavMoveRequestCancel();
    }
    if (state.pressed) {
      bool down = !PressedByNav() && ImGui::GetIO().MousePos.x < chip.GetCenter().x;
      step(down ? -0.1f : 0.1f);
    }
    ImU32 arrows = o.mnk_mouse ? col::kTextSoft : col::kTextDim;
    DrawIcon(Icon::kChevronLeft, ImVec2(chip.Min.x + Px(8.0f), chip.GetCenter().y - Px(8.0f)), 16.0f, arrows, 2.2f);
    DrawIcon(Icon::kChevronRight, ImVec2(chip.Max.x - Px(24.0f), chip.GetCenter().y - Px(8.0f)), 16.0f, arrows, 2.2f);
    y += Px(kRow);
  }

  if (changed) {
    Changed();
  }
  return y - origin.y;
}

void App::KeyControlRows(std::vector<ControlRow>& rows) {
  Options& o = settings_.o;
  const Options defaults{};
  const game::GameTexts& own = game::GameTextsFor(language_);
  std::string section;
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
  auto switch_row = [&](const char* id, const char* label, const char* desc, bool* value, bool default_value) {
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = id;
    row.label = label;
    row.desc = desc ? desc : "";
    row.values = {t_.on, t_.off};
    row.index = *value ? 0 : 1;
    row.default_index = default_value ? 0 : 1;
    row.apply = [this, value](int index) {
      *value = index == 0;
      Changed();
    };
    push(std::move(row));
  };
  switch_row("mnk", t_.mnk, t_.mnk_hint, &o.mnk, defaults.mnk);
  const bool drums = KeyboardDrums(o);
  const bool sings = game::kHasMicrophones && Sings(kKeyboardKey);
  const bool keyboard_guitar = !drums && !sings;
  const bool gh3 = game::kHasGh3PadLayout && keyboard_guitar && o.gh3_keyboard;
  // What it plays (the instrument, drums or the vocals); a drum kit's lanes.
  if (game::kHasMicrophones || game::kHasDrums) {
    std::vector<Part> parts = {kPartInstrument};
    if (game::kHasDrums) parts.push_back(kPartDrums);
    if (game::kHasMicrophones) parts.push_back(kPartVocals);
    const Part part = PartOf(o.device_subtypes, kKeyboardKey);
    const bool four = FourLanes(o.device_subtypes, kKeyboardKey);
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
    row.apply = [this, parts, four](int index) {
      settings_.o.device_subtypes = WithPart(settings_.o.device_subtypes, kKeyboardKey, parts[size_t(index)], four);
      FitDrumKeys(settings_.o);
      Changed();
    };
    push(std::move(row));
  }
  if (drums && game::kHasFourLaneDrums) {
    const bool four = FourLanes(o.device_subtypes, kKeyboardKey);
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = "kit";
    row.label = t_.drum_kit;
    row.desc = t_.help_tip_drum_kit;
    row.values = {t_.drum_kit_five, t_.drum_kit_four};
    row.index = four ? 1 : 0;
    row.default_index = 0;
    row.apply = [this](int index) {
      Options& opts = settings_.o;
      const bool now_four = index == 1;
      opts.device_subtypes = WithPart(opts.device_subtypes, kKeyboardKey, kPartDrums, now_four);
      if (DrumKeysAreDefault(opts, !now_four)) ResetDrumKeys(opts, now_four);
      Changed();
    };
    push(std::move(row));
  }
  // Auto strum (GXNova, Gustavo 2026-12-11): on, a fret key pressed plays (Guitar Hero III's controller code, in the
  // game); off, strummed with the strum keys.
  if (game::kHasGh3PadLayout && keyboard_guitar) {
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = "auto_strum";
    row.label = t_.auto_strum;
    row.desc = t_.auto_strum_help;
    row.affects = t_.auto_strum_affects;
    row.values = {t_.on, t_.off};
    row.index = o.gh3_keyboard ? 0 : 1;
    row.default_index = defaults.gh3_keyboard ? 0 : 1;
    row.apply = [this](int index) {
      settings_.o.gh3_keyboard = index == 0;
      Changed();
    };
    push(std::move(row));
  }
  // The frets strum as they are pressed (game.h's kKeyboardTapTarget), in a game without Auto strum.
  if (*game::kKeyboardTapTarget && own.keyboard_tap_title && !game::kHasGh3PadLayout && keyboard_guitar) {
    switch_row("tap", own.keyboard_tap_title, own.keyboard_tap_hint, &o.keyboard_tap, defaults.keyboard_tap);
  }
  // The singer's controller: its keys from one of kPadLayouts, or the player's own.
  if (KeyboardSings(o)) {
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = "pad_layout";
    row.label = t_.pad_layout;
    row.desc = t_.help_tip_pad_layout;
    for (const PadLayout& layout : kPadLayouts) {
      const std::string_view id = layout.id;
      row.values.push_back(id == "recommended" ? t_.pad_layout_recommended
                           : id == "menus"     ? t_.pad_layout_menus
                           : id == "pcsx2"     ? t_.pad_layout_pcsx2
                           : id == "retro"     ? t_.pad_layout_retro
                           : id == "xenia"     ? t_.pad_layout_xenia
                                               : layout.id);
    }
    const int current = PadLayoutOf(o);
    if (current < 0) row.values.push_back(t_.pad_layout_custom);
    const int layouts = int(kPadLayouts.size());
    row.index = current < 0 ? int(row.values.size()) - 1 : current;
    row.default_index = 0;
    row.apply = [this, layouts](int index) {
      if (index < layouts && index != PadLayoutOf(settings_.o)) {
        ApplyPadLayout(settings_.o, index);
        Changed();
      }
    };
    push(std::move(row));
  }

  // A row of keys: two alternatives each, `target` its keys (ListenKeys), `defaults_text` its default keys.
  auto key_row = [&](const std::string& id, int target, const std::string& label, ImU32 dot, const std::string& desc,
                     const std::string& default_keys) {
    ControlRow row;
    row.kind = ControlRow::Kind::kBind;
    row.keys = true;
    row.id = id;
    row.label = label;
    row.dot = dot;
    row.desc = desc;
    std::vector<std::string> alternatives = Alternatives(ListenKeys(target));
    for (int slot = 0; slot < 2; ++slot) {
      const std::string token = slot < int(alternatives.size()) ? alternatives[size_t(slot)] : std::string();
      ControlSlot chip;
      if (!token.empty()) {
        KeyLabel label_of = LabelOf(token, t_);
        chip.text = label_of.text;
        chip.icon = label_of.icon;
      }
      row.slots.push_back(chip);
    }
    std::string def;
    for (const std::string& token : Alternatives(default_keys)) {
      if (token.empty()) continue;
      KeyLabel label_of = LabelOf(token, t_);
      def += (def.empty() ? "" : " / ") + (label_of.text.empty() ? token : label_of.text);
    }
    row.default_text = def.empty() ? std::string(t_.unbound) : def;
    if (listen_bind_ == target) {
      row.listening = listen_slot_;
      if (held_modifiers_) {
        std::string text;
        if (held_modifiers_ & kShift) text += std::string(t_.key_shift) + " + ";
        if (held_modifiers_ & kCtrl) text += std::string(t_.key_ctrl) + " + ";
        if (held_modifiers_ & kAlt) text += std::string(t_.key_alt) + " + ";
        row.listen_text = text + "\xE2\x80\xA6";
      }
    }
    row.listen = [this, target](int slot) { StartListening(target, slot); };
    row.clear = [this, target](int slot) {
      std::string& keys = ListenKeys(target);
      std::vector<std::string> list = Alternatives(keys);
      list.resize(std::max<size_t>(list.size(), 2));
      list[size_t(slot)].clear();
      keys = Join(list);
      Changed();
    };
    push(std::move(row));
  };
  auto describe = [&](const std::string& name) {
    char desc[256];
    std::snprintf(desc, sizeof(desc), t_.bind_desc_key, name.c_str());
    return std::string(desc);
  };

  // A game without keys for songs apart (not game::kHasGh3PadLayout: the options file has none of them) has one set of
  // keys for the menus and the game: the game's functions on them, below.
  const bool one_set = !game::kHasGh3PadLayout && !sings;
  // In a song (not the singer's): the song's keys in the game's groups, each by the control its function is on.
  Options d = o;
  ResetSongKeys(d);
  if (!sings && !one_set) {
    start_section(t_.section_song);
    const std::vector<game::GameControlGroup>& functions =
        drums ? game::GameDrumControlsFor(language_, KeyboardFourLanes(o)) : KeyboardControls(language_, !settings_.o.gh3_keyboard);
    auto song_index = [&](int bind) {
      if (drums) {  // kDrumKeyNames: red yellow blue orange green kick star
        switch (Bind(bind)) {
          case Bind::kB: return 0;
          case Bind::kY: return 1;
          case Bind::kX: return 2;
          case Bind::kRightShoulder: return 3;
          case Bind::kA: return 4;
          case Bind::kLeftShoulder: return 5;
          case Bind::kBack: return 6;
          default: return -1;
        }
      }
      switch (Bind(bind)) {  // kSongKeyNames: green red yellow blue orange open star whammy strum_up strum_down tilt
        case Bind::kA: return 0;
        case Bind::kB: return 1;
        case Bind::kY: return 2;
        case Bind::kX: return 3;
        case Bind::kLeftShoulder: return 4;
        case Bind::kBack: return 6;
        case Bind::kRStickRight: return 7;
        case Bind::kDpadUp: return 8;
        case Bind::kDpadDown: return 9;
        default: return -1;
      }
    };
    for (const game::GameControlGroup& function_group : functions) {
      bool started = false;
      for (const game::GameControl& control : function_group.controls) {
        const int index = song_index(control.bind);
        if (index < 0) continue;
        if (!drums && (index == 8 || index == 9) && gh3) continue;  // no strum: a fret plays
        if (!started) {
          start_group(function_group.title);
          started = true;
        }
        const int target = (drums ? kDrumKeyBase : kSongKeyBase) + index;
        const std::string& default_keys = drums ? d.drum_keys[size_t(index)] : d.song_keys[size_t(index)];
        key_row(std::string(drums ? "drum:" : "song:") + std::to_string(index), target, control.name,
                *control.chip ? 0 : Hex(control.chip_color), describe(control.name), default_keys);
        if (!drums && index == 4 && gh3 && game::kHasOpenNote) {
          key_row("song:open", kSongKeyBase + 5, t_.song_actions[5], Hex(0x9B6BD6), describe(t_.song_actions[5]),
                  d.song_keys[5]);
        }
        if (!drums && index == 7) {
          key_row("song:tilt", kSongKeyBase + 10, t_.tilt_name, 0, t_.tilt_key_desc, d.song_keys[10]);
        }
      }
    }
  }

  // In the menus (or the singer's whole controller): the Xbox 360 controls' keys in their groups.
  if (!sings && !one_set) start_section(t_.section_menus);
  Options menus_defaults = o;
  if (KeyboardDrums(menus_defaults)) {
    ResetDrumKeys(menus_defaults, KeyboardFourLanes(menus_defaults));
  } else if (KeyboardSings(menus_defaults)) {
    ApplyPadLayout(menus_defaults, 0);
  } else {
    ResetKeyboard(menus_defaults);
  }
  const std::array<std::string, int(Bind::kCount)>& default_binds =
      KeyboardDrums(menus_defaults) ? menus_defaults.drum_binds
      : KeyboardSings(menus_defaults) ? menus_defaults.pad_binds
                                      : menus_defaults.binds;
  auto range = [&](const char* title, Bind first, Bind last, const char* note) {
    start_group(title, note ? note : "");
    for (int b = int(first); b <= int(last); ++b) {
      key_row("key:" + std::to_string(b), b, t_.binds[b], SwatchOf(Bind(b)), describe(t_.binds[b]),
              default_binds[size_t(b)]);
    }
  };
  const std::vector<game::GameControlGroup>& one_set_functions =
      !one_set ? NoFunctions()
      : drums  ? game::GameDrumControlsFor(language_, KeyboardFourLanes(o))
               : KeyboardControls(language_, !settings_.o.gh3_keyboard);
  if (one_set_functions.empty()) {
    range(t_.group_buttons, Bind::kA, Bind::kRightTrigger, sings || one_set ? nullptr : t_.nav_note);
    range(t_.group_dpad, Bind::kDpadUp, Bind::kBack, nullptr);
    range(t_.group_movement, Bind::kLStickUp, Bind::kLStickPress, nullptr);
    range(t_.group_camera, Bind::kRStickUp, Bind::kRStickPress, nullptr);
  } else {
    // The game's functions in its groups, then the controls no function is on.
    bool used[int(Bind::kCount)] = {};
    for (const game::GameControlGroup& function_group : one_set_functions) {
      start_group(function_group.title);
      for (const game::GameControl& control : function_group.controls) {
        key_row("key:" + std::to_string(control.bind), control.bind, control.name,
                *control.chip ? 0 : Hex(control.chip_color), describe(control.name), default_binds[size_t(control.bind)]);
        used[control.bind] = true;
      }
    }
    start_group(t_.group_other);
    for (int b = 0; b < int(Bind::kCount); ++b) {
      if (used[b]) continue;
      key_row("key:" + std::to_string(b), b, t_.binds[b], SwatchOf(Bind(b)), describe(t_.binds[b]),
              default_binds[size_t(b)]);
    }
  }

  // The mouse: its camera, and how fast it turns.
  start_group(t_.group_mouse);
  switch_row("mouse", t_.mouse_camera, t_.mouse_camera, &o.mnk_mouse, defaults.mnk_mouse);
  {
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = "sensitivity";
    row.label = t_.mouse_sensitivity;
    row.desc = t_.mouse_sensitivity;
    row.wrap = false;
    row.locked = !o.mnk_mouse;
    for (int v = 1; v <= 50; ++v) {
      char value[16];
      std::snprintf(value, sizeof(value), "%.1f\xC3\x97", v / 10.0);
      row.values.push_back(value);
    }
    row.index = std::clamp(int(std::lround(o.mnk_sensitivity * 10.0f)) - 1, 0, 49);
    row.default_index = std::clamp(int(std::lround(defaults.mnk_sensitivity * 10.0f)) - 1, 0, 49);
    row.apply = [this](int index) {
      settings_.o.mnk_sensitivity = float(index + 1) / 10.0f;
      Changed();
    };
    push(std::move(row));
  }
}

}  // namespace launcher
