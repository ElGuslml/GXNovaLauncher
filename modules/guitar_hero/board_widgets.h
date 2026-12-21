// The pieces of GXNova's board pages the module's pages share (page_import_board.cpp's DLC pages and
// page_custom_board.cpp's Custom > Characters): a row's look, the panel's heading writer and its keys' foot.

#pragma once

#include <initializer_list>
#include <string>
#include <utility>

#include <imgui_internal.h>

#include "ui/board.h"

namespace launcher {

inline constexpr ImU32 kPanelText = ui::Hex(0xD8CEC8);
inline constexpr ImU32 kRowText = ui::Hex(0xE9E1DC);

namespace board_widgets {

using namespace ui;

// A row's look: chosen with the controller a white border (the accent while its value changes), chosen or under the
// mouse a light fill.
// `focused`: the row has the controller's focus. A chosen row the focus has left (to a button, a column) keeps its fill
// but not the ring: one ring on the screen is the focus.
inline void RowLook(const ImRect& r, bool chosen, bool hovered, bool editing = false, bool focused = true) {
  const ImGuiContext& g = *GImGui;
  if (chosen && editing) {
    DrawShadow(r, 14.0f, 8.0f, 24.0f, Fade(col::kAccent, 0.15f));
    FillRect(r, Fade(col::kAccent, 0.14f), 14.0f);
    StrokeRect(r, col::kAccent, 14.0f, 2.0f);
  } else if (chosen && g.NavCursorVisible && focused) {
    FillRect(r, Hex(0xFFFFFF, 14), 14.0f);
    StrokeRect(r, Hex(0xFFFFFF, 220), 14.0f, 2.0f);
  } else if (chosen || hovered) {
    FillRect(r, Hex(0xFFFFFF, chosen ? 12 : 8), 14.0f);
  }
}

// The panel's heading: its kicker, its title and its paragraph; where it ends.
struct PanelWriter {
  ImRect inner;
  float y;
  void Kicker(const std::string& text) {
    constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
    DrawLabel(kKicker, ImVec2(inner.Min.x, y), col::kAccent, Ellipsize(kKicker, Upper(text), inner.GetWidth()));
    y += LineHeight(kKicker) + Px(12.0f);
  }
  void Title(const std::string& text, float size = 32.0f) {
    const Type type{Font::kTitle, size, -0.01f};
    y += DrawParagraph(type, ImVec2(inner.Min.x, y), inner.GetWidth(), 1.15f, col::kText, text);
    y += Px(12.0f);
  }
  void Text(const std::string& text, ImU32 color = kPanelText, float size = 20.0f) {
    if (text.empty()) return;
    const Type type{Font::kUiRegular, size};
    y += DrawParagraph(type, ImVec2(inner.Min.x, y), inner.GetWidth(), 1.45f, color, text);
    y += Px(18.0f);
  }
  void SmallCaps(const std::string& text) {
    constexpr Type kSmall{Font::kMono, 12, 0.16f};
    DrawLabel(kSmall, ImVec2(inner.Min.x, y), ink::kWarmNote, Upper(text));
    y += LineHeight(kSmall) + Px(10.0f);
  }
  void Fact(const std::string& name, const std::string& value) { y += PanelFact(inner, y, name, value); }
  // A note in the accent's tint (what it changes), or a quiet one; left out where it would reach `limit`.
  void Note(const std::string& text, bool accent, float limit) {
    if (text.empty()) return;
    const ImU32 icon = accent ? col::kAccent : ink::kWarmNote;
    const ImU32 fill = accent ? Fade(col::kAccent, 0.1f) : Hex(0xFFFFFF, 12);
    const float h = PanelNote(inner, y, Icon::kInfo, icon, fill, kRowText, text, false);
    if (y + h > limit) return;
    PanelNote(inner, y, Icon::kInfo, icon, fill, kRowText, text);
    y += h + Px(12.0f);
  }
};

// The panel's foot: a hairline and its keys with their words ("A Change  X All"); the top of it.
inline float PanelKeys(const ImRect& inner, std::initializer_list<std::pair<PadButton, const char*>> keys) {
  constexpr Type kKey{Font::kUiSemiBold, 18};
  const float cy = inner.Max.y - Px(18.0f);
  const float top = cy - Px(22.0f) - Px(18.0f);
  FillRect(ImRect(ImVec2(inner.Min.x, top), ImVec2(inner.Max.x, top + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20));
  float x = inner.Min.x;
  for (const auto& [key, label] : keys) {
    DrawKey(key, x, cy, KeyStyle::kHint, 30.0f);
    x += KeyWidth(key, KeyStyle::kHint, 30.0f) + Px(10.0f);
    LabelMid(kKey, x, cy, col::kText, label);
    x += MeasureText(kKey, label).x + Px(26.0f);
  }
  return top;
}

}  // namespace board_widgets

using board_widgets::PanelKeys;
using board_widgets::PanelWriter;
using board_widgets::RowLook;

}  // namespace launcher
