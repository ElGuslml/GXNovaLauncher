// The launcher's on-screen keyboard (keyboard.h). It follows the SDK's (recomp change 128,
// thirdparty/rexglue-sdk/src/ui/keyboard_prompt.cpp):
//
// - ten columns of four rows of characters, in four sets (small and capital letters; symbols and accented letters, small
//   and capital), over a row of Shift, the set, Space, the caret, Erase and Done;
// - D-pad or left stick move (they repeat), A presses a key, X erases (it repeats), Y is a space, LB / RB move the caret
//   (they repeat), LT is Shift, RT the other set, Start is Done, B cancels;
// - what is held when it opens does nothing until pressed again; the keyboard's keys wait 200 ms;
// - a physical keyboard types into it (Backspace, Delete, the arrows, Home, End, Enter, Escape), and the mouse presses
//   its keys and its Done and Cancel hints.

#include "ui/keyboard.h"

#include <SDL3/SDL_hints.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <utility>
#include <vector>

#include "ui/board.h"
#include "ui/ui.h"

namespace ui {
namespace {

constexpr int kColumns = 10;
constexpr int kCharRows = 4;
constexpr int kRows = kCharRows + 1;  // the last: the actions

constexpr double kRepeatDelay = 0.380;
constexpr double kRepeatInterval = 0.080;
constexpr double kKeyboardGrace = 0.200;
// ImGui's analog values: a stick from its dead zone (8000 of 32767) to full, a trigger from 0. The SDK's thresholds
// (20000 of 32767; 100 of 255) on them.
constexpr float kStickPushed = 0.48f;
constexpr float kTriggerPulled = 0.39f;
// The text's room in the field's buffer (TextField's 256 bytes).
constexpr size_t kMaxBytes = 255;

// [symbols][shift][row]: ten characters each.
constexpr const char32_t* kSets[2][2][kCharRows] = {
    {{U"1234567890", U"qwertyuiop", U"asdfghjkl'", U"zxcvbnm,.-"},
     {U"1234567890", U"QWERTYUIOP", U"ASDFGHJKL\"", U"ZXCVBNM!?_"}},
    {{U"!?@#$%&*()", U"áéíóúüñçß¿", U"àèìòùâêîôû", U"äëïö+=/:;¡"},
     {U"!?@#$%&*()", U"ÁÉÍÓÚÜÑÇß¿", U"ÀÈÌÒÙÂÊÎÔÛ", U"ÄËÏÖ+=/:;¡"}},
};

enum Action { kShift, kSet, kSpace, kCaretLeft, kCaretRight, kErase, kDone, kActionCount };
constexpr float kActionColumns[kActionCount] = {1.5f, 1.5f, 2.5f, 1.0f, 1.0f, 1.0f, 1.5f};

// What is held, a bit each: the controller's, then a physical keyboard's.
enum : uint32_t {
  kUp = 1u << 0,
  kDown = 1u << 1,
  kLeft = 1u << 2,
  kRight = 1u << 3,
  kPadA = 1u << 4,
  kPadB = 1u << 5,
  kPadX = 1u << 6,
  kPadY = 1u << 7,
  kPadLB = 1u << 8,
  kPadRB = 1u << 9,
  kPadLT = 1u << 10,
  kPadRT = 1u << 11,
  kPadStart = 1u << 12,
  kBackspace = 1u << 13,
  kDelete = 1u << 14,
  kArrowLeft = 1u << 15,
  kArrowRight = 1u << 16,
  kHome = 1u << 17,
  kEnd = 1u << 18,
  kEnter = 1u << 19,
  kEscape = 1u << 20,
};
constexpr int kBits = 21;
constexpr uint32_t kRepeats = kUp | kDown | kLeft | kRight | kPadX | kPadLB | kPadRB | kBackspace | kDelete |
                              kArrowLeft | kArrowRight;
constexpr uint32_t kKeyboardBits = kBackspace | kDelete | kArrowLeft | kArrowRight | kHome | kEnd | kEnter | kEscape;

struct Keyboard {
  bool open = false;
  ImGuiID field = 0;
  std::string title, description, error;
  std::string original;  // the field's text when it opened
  std::u32string text;
  size_t caret = 0;
  size_t max_chars = 0;

  // The controller's cursor: a row, the key in it, and its middle in columns (kept when moving up and down).
  int row = 1;
  int index = 0;
  float nav_x = 0.5f;
  bool shift = false;
  bool symbols = false;
  bool triggers = true;

  bool primed = false;
  uint32_t previous = 0;
  double repeat_at[kBits] = {};
  double opened_at = 0.0;
  double edited_at = 0.0;
  float scroll = 0.0f;

  // This frame's.
  bool done = false;
  bool cancelled = false;
  bool refused = false;
  bool seen = false;  // its field was drawn

  bool by_mouse = false;  // the last key pressed was the mouse's

  // Where the keys and the two hints were drawn, for the mouse.
  ImRect keys[kRows][kColumns];
  ImRect done_hint, cancel_hint;
  ImVec2 mouse;  // the real one, hidden from everything else
  bool mouse_hidden = false;
};

Keyboard g_keyboard;

std::u32string Decode(std::string_view text) {
  std::u32string out;
  const char* s = text.data();
  const char* end = s + text.size();
  while (s < end) {
    unsigned int c = 0;
    s += ImTextCharFromUtf8(&c, s, end);
    if (!c) break;
    out.push_back(char32_t(c));
  }
  return out;
}

std::string Encode(std::u32string_view text) {
  std::string out;
  for (char32_t c : text) {
    char bytes[5];
    ImTextCharToUtf8(bytes, unsigned(c));
    out += bytes;
  }
  return out;
}

void Edited() {
  g_keyboard.edited_at = ImGui::GetTime();
  g_keyboard.error.clear();
}

void Insert(char32_t c) {
  Keyboard& k = g_keyboard;
  if (k.max_chars && k.text.size() >= k.max_chars) return;
  if (Encode(k.text).size() + Encode(std::u32string_view(&c, 1)).size() > kMaxBytes) return;
  k.text.insert(k.caret, 1, c);
  ++k.caret;
  Edited();
}

void Erase() {
  Keyboard& k = g_keyboard;
  if (k.caret == 0) return;
  k.text.erase(k.caret - 1, 1);
  --k.caret;
  Edited();
}

void EraseAfter() {
  Keyboard& k = g_keyboard;
  if (k.caret >= k.text.size()) return;
  k.text.erase(k.caret, 1);
  Edited();
}

void MoveCaret(int by) {
  Keyboard& k = g_keyboard;
  k.caret = size_t(std::clamp<long long>((long long)(k.caret) + by, 0, (long long)(k.text.size())));
  k.edited_at = ImGui::GetTime();
}

int KeysIn(int row) { return row < kCharRows ? kColumns : int(kActionCount); }

// A key's left edge and width, in columns.
void Span(int row, int index, float& x, float& width) {
  if (row < kCharRows) {
    x = float(index);
    width = 1.0f;
    return;
  }
  x = 0.0f;
  for (int i = 0; i < index; ++i) x += kActionColumns[i];
  width = kActionColumns[index];
}

void Move(int dx, int dy) {
  Keyboard& k = g_keyboard;
  if (dx) {
    const int count = KeysIn(k.row);
    k.index = (k.index + dx + count) % count;
    float x, width;
    Span(k.row, k.index, x, width);
    k.nav_x = x + width * 0.5f;
  }
  if (dy) {
    k.row = (k.row + dy + kRows) % kRows;
    // The new row's key over or under where the cursor was.
    k.index = KeysIn(k.row) - 1;
    for (int i = 0; i < KeysIn(k.row); ++i) {
      float x, width;
      Span(k.row, i, x, width);
      if (k.nav_x < x + width) {
        k.index = i;
        break;
      }
    }
  }
}

void Press(int row, int index) {
  Keyboard& k = g_keyboard;
  if (row < kCharRows) {
    Insert(kSets[k.symbols][k.shift][row][index]);
    return;
  }
  switch (index) {
    case kShift:
      k.shift = !k.shift;
      break;
    case kSet:
      k.symbols = !k.symbols;
      break;
    case kSpace:
      Insert(U' ');
      break;
    case kCaretLeft:
      MoveCaret(-1);
      break;
    case kCaretRight:
      MoveCaret(1);
      break;
    case kErase:
      Erase();
      break;
    case kDone:
      k.done = true;
      break;
  }
}

uint32_t Held() {
  uint32_t held = 0;
  auto down = [&](ImGuiKey key, uint32_t bit) {
    if (ImGui::IsKeyDown(key)) held |= bit;
  };
  // The left stick: its main direction only.
  const auto analog = [](ImGuiKey key) { return ImGui::GetKeyData(key)->AnalogValue; };
  const float x = analog(ImGuiKey_GamepadLStickRight) - analog(ImGuiKey_GamepadLStickLeft);
  const float y = analog(ImGuiKey_GamepadLStickUp) - analog(ImGuiKey_GamepadLStickDown);
  const bool horizontal = std::abs(x) > std::abs(y);
  if (!horizontal && y > kStickPushed) held |= kUp;
  if (!horizontal && y < -kStickPushed) held |= kDown;
  if (horizontal && x < -kStickPushed) held |= kLeft;
  if (horizontal && x > kStickPushed) held |= kRight;
  down(ImGuiKey_GamepadDpadUp, kUp);
  down(ImGuiKey_GamepadDpadDown, kDown);
  down(ImGuiKey_GamepadDpadLeft, kLeft);
  down(ImGuiKey_GamepadDpadRight, kRight);
  down(ImGuiKey_GamepadFaceDown, kPadA);
  down(ImGuiKey_GamepadFaceRight, kPadB);
  down(ImGuiKey_GamepadFaceLeft, kPadX);
  down(ImGuiKey_GamepadFaceUp, kPadY);
  down(ImGuiKey_GamepadL1, kPadLB);
  down(ImGuiKey_GamepadR1, kPadRB);
  down(ImGuiKey_GamepadStart, kPadStart);
  if (analog(ImGuiKey_GamepadL2) > kTriggerPulled) held |= kPadLT;
  if (analog(ImGuiKey_GamepadR2) > kTriggerPulled) held |= kPadRT;
  down(ImGuiKey_Backspace, kBackspace);
  down(ImGuiKey_Delete, kDelete);
  down(ImGuiKey_LeftArrow, kArrowLeft);
  down(ImGuiKey_RightArrow, kArrowRight);
  down(ImGuiKey_Home, kHome);
  down(ImGuiKey_End, kEnd);
  down(ImGuiKey_Enter, kEnter);
  down(ImGuiKey_KeypadEnter, kEnter);
  down(ImGuiKey_Escape, kEscape);
  return held;
}

// What was pressed this frame, a repeat included.
uint32_t Fired() {
  Keyboard& k = g_keyboard;
  const uint32_t held = Held();
  const double now = ImGui::GetTime();
  if (!k.primed) {
    // The first read only records what is held: the press that opened the keyboard.
    k.primed = true;
    k.previous = held;
    return 0;
  }
  uint32_t fired = 0;
  for (int i = 0; i < kBits; ++i) {
    const uint32_t bit = 1u << i;
    if (!(held & bit)) continue;
    if (!(k.previous & bit)) {
      fired |= bit;
      k.repeat_at[i] = now + kRepeatDelay;
    } else if ((kRepeats & bit) && now >= k.repeat_at[i]) {
      fired |= bit;
      k.repeat_at[i] = now + kRepeatInterval;
    }
  }
  k.previous = held;
  if (now - k.opened_at < kKeyboardGrace) fired &= ~kKeyboardBits;
  return fired;
}

void ReadInput() {
  Keyboard& k = g_keyboard;
  ImGuiIO& io = ImGui::GetIO();
  uint32_t fired = Fired();
  if (!k.triggers) fired &= ~(kPadLT | kPadRT);
  if (fired) k.by_mouse = false;
  if (fired & kUp) Move(0, -1);
  if (fired & kDown) Move(0, 1);
  if (fired & kLeft) Move(-1, 0);
  if (fired & kRight) Move(1, 0);
  if (fired & kPadA) Press(k.row, k.index);
  if (fired & kPadX) Erase();
  if (fired & kPadY) Insert(U' ');
  if (fired & kPadLB) MoveCaret(-1);
  if (fired & kPadRB) MoveCaret(1);
  if (fired & kPadLT) k.shift = !k.shift;
  if (fired & kPadRT) k.symbols = !k.symbols;
  if (ImGui::GetTime() - k.opened_at >= kKeyboardGrace) {
    for (const ImWchar c : io.InputQueueCharacters) {
      if (c >= 0x20 && c != 0x7F && !(c >= 0xD800 && c <= 0xDFFF)) Insert(char32_t(c));
    }
  }
  if (fired & kBackspace) Erase();
  if (fired & kDelete) EraseAfter();
  if (fired & kArrowLeft) MoveCaret(-1);
  if (fired & kArrowRight) MoveCaret(1);
  if (fired & kHome) MoveCaret(-int(k.text.size()));
  if (fired & kEnd) MoveCaret(int(k.text.size()));
  if (io.MouseClicked[ImGuiMouseButton_Left]) {
    const ImVec2 at = io.MousePos;
    k.by_mouse = true;
    for (int row = 0; row < kRows; ++row) {
      for (int index = 0; index < KeysIn(row); ++index) {
        if (!k.keys[row][index].Contains(at)) continue;
        float x, width;
        Span(row, index, x, width);
        k.row = row;
        k.index = index;
        k.nav_x = x + width * 0.5f;
        Press(row, index);
      }
    }
    if (k.done_hint.Contains(at)) k.done = true;
    if (k.cancel_hint.Contains(at)) k.cancelled = true;
  }
  if (fired & (kPadStart | kEnter)) k.done = true;
  if (fired & (kPadB | kEscape)) {
    k.cancelled = true;
    k.done = false;
  }
}

// Nothing under the keyboard sees what is pressed, typed or clicked: a key or a button held reads as held, not as
// pressed (ImGui's "pressed" is a key down for no time at all), and the mouse is nowhere.
void HideInput() {
  ImGuiIO& io = ImGui::GetIO();
  for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key) {
    ImGuiKeyData* data = ImGui::GetKeyData(ImGuiKey(key));
    if (data->Down) {
      data->DownDuration = data->DownDurationPrev = 0.001f;
    } else {
      data->DownDurationPrev = -1.0f;
    }
  }
  io.InputQueueCharacters.resize(0);
  for (int i = 0; i < ImGuiMouseButton_COUNT; ++i) {
    io.MouseClicked[i] = io.MouseDoubleClicked[i] = io.MouseReleased[i] = false;
    io.MouseClickedCount[i] = 0;
    if (io.MouseDown[i]) {
      io.MouseDownDuration[i] = io.MouseDownDurationPrev[i] = 0.001f;
    } else {
      io.MouseDownDurationPrev[i] = -1.0f;
    }
  }
  io.MouseWheel = io.MouseWheelH = 0.0f;
}

// --- The drawing, in the launcher's board units (board.h). ---

constexpr float kKeyWidth = 92.0f;
constexpr float kKeyHeight = 68.0f;
constexpr float kKeyGap = 10.0f;
constexpr float kPadding = 44.0f;
constexpr float kFieldHeight = 70.0f;
constexpr float kKeysWidth = kColumns * kKeyWidth + (kColumns - 1) * kKeyGap;
constexpr float kKeysHeight = kRows * kKeyHeight + (kRows - 1) * kKeyGap;
constexpr float kHintHeight = 38.0f;
constexpr float kHintGap = 10.0f;   // between lines
constexpr float kHintSpace = 30.0f;  // between hints
constexpr float kKeyRadius = 14.0f;
constexpr Type kHintType{Font::kUiSemiBold, 16};

struct Hint {
  PadButton button;
  const char* label;
  bool pair = false;  // LB and RB
  ImRect* clicked = nullptr;  // where the mouse presses it
};

float HintWidth(const Hint& hint) {
  float width = KeyWidth(hint.button, KeyStyle::kHint);
  if (hint.pair) width += Px(4.0f) + KeyWidth(PadButton::kRB, KeyStyle::kHint);
  return width + Px(10.0f) + MeasureText(kHintType, hint.label).x;
}

void DrawHint(const Hint& hint, float x, float center_y) {
  if (hint.clicked) {
    *hint.clicked = ImRect(ImVec2(x - Px(8.0f), center_y - Px(kHintHeight) * 0.5f),
                           ImVec2(x + HintWidth(hint) + Px(8.0f), center_y + Px(kHintHeight) * 0.5f));
    if (hint.clicked->Contains(g_keyboard.mouse)) FillRect(*hint.clicked, Hex(0xFFFFFF, 20), 10.0f);
  }
  DrawKey(hint.button, x, center_y, KeyStyle::kHint);
  x += KeyWidth(hint.button, KeyStyle::kHint);
  if (hint.pair) {
    x += Px(4.0f);
    DrawKey(PadButton::kRB, x, center_y, KeyStyle::kHint);
    x += KeyWidth(PadButton::kRB, KeyStyle::kHint);
  }
  LabelMid(kHintType, x + Px(10.0f), center_y, ink::kSoft, hint.label);
}

// The text with its caret, and how much of the field's room it fills. `ime`: where the caret is.
void DrawTextLine(const ImRect& field) {
  Keyboard& k = g_keyboard;
  constexpr Type kText{Font::kUiSemiBold, 26};
  constexpr Type kCount{Font::kMono, 16};
  FillRect(field, Hex(0xFFFFFF, 13), kKeyRadius);
  StrokeRect(field, col::kAccent, kKeyRadius, 2.0f);

  float right = field.Max.x - Px(20.0f);
  if (k.max_chars) {
    char counter[32];
    std::snprintf(counter, sizeof(counter), "%zu / %zu", k.text.size(), k.max_chars);
    const float width = MeasureText(kCount, counter).x;
    LabelMid(kCount, right - width, field.GetCenter().y, k.text.size() >= k.max_chars ? col::kAccent : ink::kWarmNote,
             counter);
    right -= width + Px(18.0f);
  }
  const float left = field.Min.x + Px(20.0f);
  const float room = std::max(1.0f, right - left);
  const std::string text = Encode(k.text);
  const float caret_x = MeasureText(kText, Encode(std::u32string_view(k.text).substr(0, k.caret))).x;
  const float text_width = MeasureText(kText, text).x;
  // The text scrolls so that the caret stays in the field.
  k.scroll = std::min(k.scroll, caret_x);
  k.scroll = std::max(k.scroll, caret_x - room + Px(3.0f));
  k.scroll = std::clamp(k.scroll, 0.0f, std::max(0.0f, text_width - room + Px(3.0f)));
  const float line = LineHeight(kText);
  const float top = field.GetCenter().y - line * 0.5f;
  ImDrawList* list = ImGui::GetWindowDrawList();
  list->PushClipRect(ImVec2(left, field.Min.y), ImVec2(right, field.Max.y), true);
  DrawLabel(kText, ImVec2(left - k.scroll, top), col::kText, text);
  // The caret: steady for half a second after an edit, then blinking.
  const float x = std::floor(left - k.scroll + caret_x);
  if (int((ImGui::GetTime() - k.edited_at) / 0.530) % 2 == 0) {
    list->AddRectFilled(ImVec2(x, top + line * 0.08f), ImVec2(x + std::max(1.0f, Px(2.0f)), top + line * 0.92f),
                        col::kAccent);
  }
  list->PopClipRect();

  // The keyboard's characters are asked for as ImGui's own fields ask: the window sends them only then.
  ImGuiPlatformImeData& ime = ImGui::GetCurrentContext()->PlatformImeData;
  ime.WantVisible = true;
  ime.WantTextInput = true;
  ime.InputPos = ImVec2(x, top);
  ime.InputLineHeight = line;
  ime.ViewportId = ImGui::GetMainViewport()->ID;
}

// A key's label, smaller when it does not fit.
void DrawKeyLabel(Type type, const ImRect& key, ImU32 color, std::string_view label) {
  const float room = key.GetWidth() - Px(12.0f);
  float width = MeasureText(type, label).x;
  if (width > room && width > 0.0f) {
    type.size *= room / width;
    width = MeasureText(type, label).x;
  }
  LabelMid(type, key.GetCenter().x - width * 0.5f, key.GetCenter().y, color, label);
}

void DrawKeys(ImVec2 at, const KeyboardTexts& texts) {
  Keyboard& k = g_keyboard;
  constexpr Type kChar{Font::kUiSemiBold, 27};
  constexpr Type kWord{Font::kUiBold, 19};
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float step = Px(kKeyWidth + kKeyGap);
  ImRect focused;
  for (int row = 0; row < kRows; ++row) {
    for (int index = 0; index < KeysIn(row); ++index) {
      float column, columns;
      Span(row, index, column, columns);
      const float y = at.y + float(row) * Px(kKeyHeight + kKeyGap);
      const ImRect key(Snap(ImVec2(at.x + column * step, y)),
                       Snap(ImVec2(at.x + (column + columns) * step - Px(kKeyGap), y + Px(kKeyHeight))));
      k.keys[row][index] = key;
      const bool selected = row == k.row && index == k.index;
      const bool hovered = key.Contains(k.mouse);
      const bool lit = row == kCharRows && ((index == kShift && k.shift) || (index == kSet && k.symbols));
      const bool done = row == kCharRows && index == kDone;
      ImU32 ink_color = col::kText;
      if (done) {
        FillRect(key, hovered ? Brighten(col::kAccent) : col::kAccent, kKeyRadius);
        ink_color = col::kOnAccent;
      } else {
        FillRect(key, Hex(0xFFFFFF, selected ? 46 : hovered ? 34 : 18), kKeyRadius);
        StrokeRect(key, lit ? col::kAccent : Hex(0xFFFFFF, 36), kKeyRadius, lit ? 2.0f : 1.0f);
        if (lit) FillRect(key, Fade(col::kAccent, 0.2f), kKeyRadius);
      }
      if (selected) focused = key;
      if (row < kCharRows) {
        DrawKeyLabel(kChar, key, ink_color, Encode(std::u32string_view(&kSets[k.symbols][k.shift][row][index], 1)));
        continue;
      }
      const ImVec2 c = key.GetCenter();
      const float u = Px(1.3f);
      switch (index) {
        case kShift:
          DrawKeyLabel(kWord, key, ink_color, texts.shift);
          break;
        case kSet:
          DrawKeyLabel(kWord, key, ink_color, k.symbols ? "abc" : "#+=");
          break;
        case kSpace:
          DrawKeyLabel(kWord, key, ink_color, texts.space);
          break;
        case kCaretLeft:
          list->AddTriangleFilled(ImVec2(c.x - 6 * u, c.y), ImVec2(c.x + 4 * u, c.y - 7 * u),
                                  ImVec2(c.x + 4 * u, c.y + 7 * u), ink_color);
          break;
        case kCaretRight:
          list->AddTriangleFilled(ImVec2(c.x + 6 * u, c.y), ImVec2(c.x - 4 * u, c.y + 7 * u),
                                  ImVec2(c.x - 4 * u, c.y - 7 * u), ink_color);
          break;
        case kErase: {
          // A box pointing left with a cross.
          const ImVec2 outline[] = {ImVec2(c.x - 12 * u, c.y), ImVec2(c.x - 5 * u, c.y - 8 * u),
                                    ImVec2(c.x + 11 * u, c.y - 8 * u), ImVec2(c.x + 11 * u, c.y + 8 * u),
                                    ImVec2(c.x - 5 * u, c.y + 8 * u)};
          list->AddPolyline(outline, 5, ink_color, ImDrawFlags_Closed, 1.6f * u);
          list->AddLine(ImVec2(c.x - 1 * u, c.y - 4 * u), ImVec2(c.x + 7 * u, c.y + 4 * u), ink_color, 1.6f * u);
          list->AddLine(ImVec2(c.x + 7 * u, c.y - 4 * u), ImVec2(c.x - 1 * u, c.y + 4 * u), ink_color, 1.6f * u);
          break;
        }
        case kDone:
          DrawKeyLabel(kWord, key, ink_color, texts.done);
          break;
      }
    }
  }
  // The launcher's focus on the cursor's key, over its neighbours.
  DrawHalo(focused, kKeyRadius, 2.0f, 3.0f);
}

void Draw(ImVec2 size, const KeyboardTexts& texts) {
  Keyboard& k = g_keyboard;
  constexpr Type kTitle{Font::kUiExtraBold, 28};
  constexpr Type kDescription{Font::kUiRegular, 18};
  constexpr Type kError{Font::kUiBold, 17};
  const Board board(size);
  const ImRect window = BoardWindow(size);
  ImGui::SetNextWindowPos(window.Min);
  ImGui::SetNextWindowSize(window.GetSize());
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::Begin("##on_screen_keyboard", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs |
                   ImGuiWindowFlags_NoFocusOnAppearing);
  ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());

  // The legend's lines: as many hints as fit in each.
  std::vector<Hint> hints;
  if (CurrentGlyphStyle() == GlyphStyle::kKeyboard) {
    hints = {{PadButton::kStart, texts.done, false, &k.done_hint}, {PadButton::kB, texts.cancel, false, &k.cancel_hint}};
  } else {
    hints = {{PadButton::kA, texts.select}, {PadButton::kX, texts.erase}, {PadButton::kY, texts.space},
             {PadButton::kLB, texts.cursor, true}};
    if (k.triggers) {
      hints.push_back({PadButton::kLT, texts.shift});
      hints.push_back({PadButton::kRT, texts.symbols});
    }
    hints.push_back({PadButton::kStart, texts.done, false, &k.done_hint});
    hints.push_back({PadButton::kB, texts.cancel, false, &k.cancel_hint});
  }
  const float inner = Px(kKeysWidth);
  std::vector<std::pair<size_t, size_t>> lines;  // [first, last): one, or two halves
  {
    float all = 0.0f;
    for (const Hint& hint : hints) all += HintWidth(hint) + (all > 0.0f ? Px(kHintSpace) : 0.0f);
    if (all <= inner) {
      lines.emplace_back(0, hints.size());
    } else {
      const size_t half = (hints.size() + 1) / 2;
      lines.emplace_back(0, half);
      lines.emplace_back(half, hints.size());
    }
  }

  const float title_height = k.title.empty() ? 0.0f : LineHeight(kTitle);
  const float description_height =
      k.description.empty() ? 0.0f : DrawParagraph(kDescription, ImVec2(0, 0), inner, 1.45f, 0, k.description, false);
  float header = title_height + description_height;
  if (title_height > 0.0f && description_height > 0.0f) header += Px(8.0f);
  if (header > 0.0f) header += Px(20.0f);
  const float error_height =
      k.error.empty() ? 0.0f : Px(12.0f) + DrawParagraph(kError, ImVec2(0, 0), inner, 1.4f, 0, k.error, false);
  const float legend = float(lines.size()) * Px(kHintHeight) + float(lines.size() - 1) * Px(kHintGap);
  const float height = Px(kPadding) * 2.0f + header + Px(kFieldHeight) + error_height + Px(20.0f) + Px(kKeysHeight) +
                       Px(24.0f) + legend;
  const float width = inner + Px(kPadding) * 2.0f;
  const ImVec2 min(Snap(window.Min.x + (window.GetWidth() - width) * 0.5f),
                   Snap(window.Min.y + std::max(0.0f, (window.GetHeight() - height) * 0.5f)));
  const ImRect card(min, ImVec2(min.x + width, min.y + height));

  FillRect(window, col::kVeil);
  DrawShadow(card, 28.0f, 40.0f, 120.0f, Hex(0x000000, 179));
  FillRect(card, Hex(0x0F0C0D, 247), 28.0f);
  StrokeRect(card, Hex(0xFFFFFF, 31), 28.0f);

  const float left = card.Min.x + Px(kPadding);
  float y = card.Min.y + Px(kPadding);
  if (title_height > 0.0f) {
    DrawLabel(kTitle, ImVec2(left, y), col::kText, Ellipsize(kTitle, k.title, inner));
    y += title_height + (description_height > 0.0f ? Px(8.0f) : 0.0f);
  }
  if (description_height > 0.0f) {
    DrawParagraph(kDescription, ImVec2(left, y), inner, 1.45f, ink::kWarm, k.description);
    y += description_height;
  }
  if (header > 0.0f) y += Px(20.0f);
  DrawTextLine(ImRect(ImVec2(left, y), ImVec2(left + inner, y + Px(kFieldHeight))));
  y += Px(kFieldHeight);
  if (error_height > 0.0f) {
    DrawParagraph(kError, ImVec2(left, y + Px(12.0f)), inner, 1.4f, col::kError, k.error);
    y += error_height;
  }
  y += Px(20.0f);
  DrawKeys(ImVec2(left, y), texts);
  y += Px(kKeysHeight) + Px(24.0f);

  k.done_hint = k.cancel_hint = ImRect();
  for (const auto& [first, last] : lines) {
    float line_width = 0.0f;
    for (size_t i = first; i < last; ++i) line_width += HintWidth(hints[i]) + (i > first ? Px(kHintSpace) : 0.0f);
    float x = left + std::max(0.0f, (inner - line_width) * 0.5f);
    for (size_t i = first; i < last; ++i) {
      DrawHint(hints[i], x, y + Px(kHintHeight) * 0.5f);
      x += HintWidth(hints[i]) + Px(kHintSpace);
    }
    y += Px(kHintHeight + kHintGap);
  }

  ImGui::End();
  ImGui::PopStyleVar(3);
}

}  // namespace

void OpenKeyboard(ImGuiID field, std::string_view title, std::string_view description, std::string_view text,
                  size_t max_chars) {
  Keyboard& k = g_keyboard;
  k = Keyboard{};
  k.open = true;
  k.field = field;
  k.title = title;
  k.description = description;
  k.original = text;
  k.text = Decode(text);
  if (max_chars && k.text.size() > max_chars) k.text.resize(max_chars);
  k.caret = k.text.size();
  k.max_chars = max_chars;
  k.opened_at = k.edited_at = ImGui::GetTime();
  k.mouse = ImVec2(-FLT_MAX, -FLT_MAX);
  k.seen = true;
  // ImGui's field must not go on typing under it (it keeps its own copy of the text while active).
  if (ImGui::GetActiveID() == field) ImGui::ClearActiveID();
  // Steam's and Windows' own on-screen keyboards stay away when text is asked for.
  SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
  // The press that opened it is nobody else's.
  HideInput();
}

bool KeyboardOpen() { return g_keyboard.open; }

bool TakeKeyboardText(ImGuiID field, std::string* value) {
  Keyboard& k = g_keyboard;
  if (!k.open || k.field != field) return false;
  k.seen = true;
  if (!k.done && !k.cancelled) return false;
  std::string text = k.cancelled ? k.original : Encode(k.text);
  if (text == *value) return false;
  *value = std::move(text);
  return true;
}

bool KeyboardDone(ImGuiID field) {
  const Keyboard& k = g_keyboard;
  return k.open && k.field == field && k.done;
}

void KeyboardRefuse(std::string_view error) {
  Keyboard& k = g_keyboard;
  if (!k.open) return;
  k.refused = true;
  k.error = error;
}

void CloseKeyboard() {
  if (!g_keyboard.open) return;
  // With the navigation off under the keyboard ImGui forgets that the focus shows: back to the field, seen.
  if (!g_keyboard.by_mouse) ImGui::SetNavCursorVisible(true);
  g_keyboard = Keyboard{};
  SDL_ResetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD);
}

void KeyboardBeginFrame(bool triggers) {
  Keyboard& k = g_keyboard;
  if (!k.open) return;
  k.triggers = triggers;
  k.done = k.cancelled = k.refused = k.seen = false;
  ImGuiIO& io = ImGui::GetIO();
  k.mouse = io.MousePos;
  ReadInput();
  HideInput();
  io.MousePos = ImVec2(-FLT_MAX, -FLT_MAX);
  k.mouse_hidden = true;
}

void KeyboardEndFrame(ImVec2 size, const KeyboardTexts& texts) {
  Keyboard& k = g_keyboard;
  if (!k.open) return;
  if (k.mouse_hidden) {
    ImGui::GetIO().MousePos = k.mouse;
    k.mouse_hidden = false;
  }
  if (k.cancelled || (k.done && !k.refused) || !k.seen) {
    CloseKeyboard();
    return;
  }
  k.done = false;
  // The focus of what is under it is not drawn over it.
  DropFocus();
  Draw(size, texts);
}

}  // namespace ui
