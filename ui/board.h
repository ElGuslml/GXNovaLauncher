// GXNova's screens (Gustavo's redesign of 2026-12-11): the pieces of a screen laid out on a 1920 x 1080 board, drawn
// with ui.h's. The older pages keep their own 1280 x 760 units (ui::SetScale) until each is redrawn.

#pragma once

#include <imgui.h>
#include <imgui_internal.h>

#include <string_view>

#include "ui/ui.h"

namespace ui {

// While it lives, a dp is a pixel of the 1920 x 1080 board, scaled to a window `size` pixels large: whole on the screen
// whatever its shape (a wider or taller window has more room, its pieces are no larger).
class Board {
 public:
  explicit Board(ImVec2 size);
  ~Board();
  Board(const Board&) = delete;
  Board& operator=(const Board&) = delete;

 private:
  float before_;
};

// The window, `size` pixels large.
ImRect BoardWindow(ImVec2 size);

// The design's neutral colors, the same in every game (palette.h has the game's own).
namespace ink {
inline constexpr ImU32 kTab = Hex(0xB4BEC5);
inline constexpr ImU32 kLabel = Hex(0x93A0AA);   // a card's small capitals
inline constexpr ImU32 kQuiet = Hex(0xA9B4BC);   // second lines
inline constexpr ImU32 kFaint = Hex(0x7F8C96);   // the footer's version
inline constexpr ImU32 kSoft = Hex(0xCDD5DA);    // the hints
inline constexpr ImU32 kWhite = Hex(0xF2EEE6);   // the active tab, the panels' text
inline constexpr ImU32 kOnWhite = Hex(0x0A1018);
inline constexpr ImU32 kGreen = Hex(0x5BD69B);
inline constexpr ImU32 kRed = Hex(0xF2706B);
inline constexpr ImU32 kYellow = Hex(0xF5CF5B);
inline constexpr ImU32 kBlue = Hex(0x6AA6F2);
inline constexpr ImU32 kCyan = Hex(0x3FE0F0);
}  // namespace ink

// A pill's corners.
inline constexpr float kPill = 999.0f;

// A soft shadow or glow of `rect` (CSS box-shadow "0 dy blur color").
void DrawShadow(const ImRect& rect, float rounding_dp, float dy_dp, float blur_dp, ImU32 color);
// Drops the shadows' textures (ReleasePictures).
void ReleaseShadows();

// A rectangle fading from `from` to `to`, left to right or top to bottom.
void FillGradient(const ImRect& rect, ImU32 from, ImU32 to, bool vertical);

// A button of the controller (or its key) as the hints draw it: a face button an outlined disc `size` dp wide, its
// letter in the button's color; a bumper or a key a small outlined box (kBumper: the top bar's, a little larger).
enum class KeyStyle { kHint, kBumper, kButton, kOnAccent };
float KeyWidth(PadButton button, KeyStyle style);
// Its left edge at `x`, centred on `center_y` (pixels).
void DrawKey(PadButton button, float x, float center_y, KeyStyle style);

// A pill button: outlined, or the screen's main one (on the accent, with its halo while it has the focus, or always
// with `halo`). `key` a controller's button in a disc at its left, else `icon`.
struct PillSpec {
  bool primary = false;
  float height = 68;
  float font = 21;
  bool has_key = false;
  PadButton key = PadButton::kA;
  Icon icon = Icon::kNone;
  bool halo = false;
};
float PillWidth(const PillSpec& spec, std::string_view label);
ItemState PillButton(const char* id, ImVec2 pos, const PillSpec& spec, std::string_view label, bool enabled = true);

}  // namespace ui
