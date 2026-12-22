// GXNova's screens (Gustavo's redesign of 2026-12-11): the pieces of a screen laid out on a 1920 x 1080 board, drawn
// with ui.h's. The older pages keep their own 1280 x 760 units (ui::SetScale) until each is redrawn.

#pragma once

#include <imgui.h>
#include <imgui_internal.h>

#include <span>
#include <string>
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
// On the game's dark tint (the profile's pages): second lines, notes, faint.
inline constexpr ImU32 kWarm = Hex(0xCFC4BE);
inline constexpr ImU32 kWarmQuiet = Hex(0xBCB0AA);
inline constexpr ImU32 kWarmNote = Hex(0xA99D97);
inline constexpr ImU32 kWarmOff = Hex(0x8F837D);
}  // namespace ink

// A line of text centred on `center_y`; a line centred on `center_x`, its line box's top at `y`.
void LabelMid(const Type& type, float x, float center_y, ImU32 color, std::string_view text);
void LabelCenter(const Type& type, float center_x, float y, ImU32 color, std::string_view text);

// A pill's corners.
inline constexpr float kPill = 999.0f;

// A soft shadow or glow of `rect` (CSS box-shadow "0 dy blur color").
void DrawShadow(const ImRect& rect, float rounding_dp, float dy_dp, float blur_dp, ImU32 color);
// Drops the shadows' textures (ReleasePictures).
void ReleaseShadows();

// A rectangle fading from `from` to `to`, left to right or top to bottom.
void FillGradient(const ImRect& rect, ImU32 from, ImU32 to, bool vertical);

// A panel over the background: dark glass with a hairline.
void DrawPanel(const ImRect& rect, float rounding_dp = 22);
// A card that is chosen (`on`: the accent's border and tint) or not; its border `border` dp wide.
void DrawChoice(const ImRect& rect, float rounding_dp, float border_dp, bool on, bool hovered = false);

// A button of the controller (or its key) as the hints draw it: a face button an outlined disc, its letter in the
// button's color; a bumper or a key a small outlined box (kBumper: the top bar's, a little larger). kButton: a pill
// button's; kOnAccent: on an accent one; kOff: on a disabled one. `disc`: a face button's size in dp (0: the style's).
enum class KeyStyle { kHint, kBumper, kButton, kOnAccent, kOff };
float KeyWidth(PadButton button, KeyStyle style, float disc = 0);
// Its left edge at `x`, centred on `center_y` (pixels).
void DrawKey(PadButton button, float x, float center_y, KeyStyle style, float disc = 0);
// The hints' "left and right": two chevrons in a box.
float ArrowsWidth();
// Up and down in the same box (GXNova's "Navigate").
void DrawUpDown(float x, float center_y);
void DrawArrows(float x, float center_y);

// A pill button; with the focus it gets its halo. `key`: a controller's button at its left (has_key), else `icon`.
enum class PillLook {
  kOutline,      // an outline on dark glass (a dialog's Cancel)
  kSoft,         // a thin outline (a page's second button)
  kPrimary,      // on the accent
  kDanger,       // outlined and written in red
  kDangerSolid,  // on red (pressed once already)
  kDashed,       // what cannot be done here: dashed, grey
};
struct PillSpec {
  PillLook look = PillLook::kOutline;
  float height = 68;
  float font = 21;
  float disc = 44;  // the key's
  float gap = 14;   // between the key (or the icon) and the label
  float pad = 30;   // right of the label
  bool has_key = false;
  PadButton key = PadButton::kA;
  Icon icon = Icon::kNone;
  bool glow = false;  // kPrimary: its light around it
  bool halo = false;  // the focus's halo without the focus (the screen's default)
};
// A page's second button (52 dp high) and its main one, with a controller's button.
PillSpec SoftPill(PadButton key);
PillSpec MainPill(PadButton key, float height = 52, float font = 17);
float PillWidth(const PillSpec& spec, std::string_view label);
ItemState PillButton(const char* id, ImVec2 pos, const PillSpec& spec, std::string_view label, bool enabled = true);

// Words with the accent under the chosen one (a list's filters), `size` dp high, 30 dp apart, their top left at `pos`;
// the mouse's only. `end` gets where they end (pixels). What was pressed, or -1.
struct Tab {
  std::string label;
  std::string count;  // after it, faint
};
int TextTabs(const char* id, ImVec2 pos, float size, std::span<const Tab> tabs, int selected, float* end = nullptr);
float TextTabsHeight(float size);

// A text field: `value` (UTF-8) typed in place, at most `max_chars` characters, `hint` while empty; the accent around it
// while it is typed in or has the focus. True when the text changed.
bool BoardField(const char* id, const ImRect& rect, std::string* value, size_t max_chars, std::string_view hint);

// A note in a panel (what something changes elsewhere, a warning): its icon and its text, 17 dp, in a tinted box
// `area` wide from `y`. Returns its height; draws only when `draw`.
float PanelNote(const ImRect& area, float y, Icon icon, ImU32 icon_color, ImU32 fill, ImU32 text_color,
                std::string_view text, bool draw = true);
// A fact of a panel: its name at the left, its value at the right (ellipsized from its start when `path`), a hairline
// under it; the row's height (48 dp).
float PanelFact(const ImRect& area, float y, std::string_view name, std::string_view value, bool path = false);
// A game's square (GXNova's DLC tab): its letters ("WOR", "GH5") on its color, `rect` large. The known games' by their
// title ID, another's from its name's capitals on grey.
struct GameBadgeLook {
  std::string letters;
  ImU32 fill = 0;
  ImU32 text = 0;
};
GameBadgeLook GameBadgeOf(uint32_t title_id, std::string_view name);
void DrawGameBadge(const ImRect& rect, const GameBadgeLook& look, float rounding_dp = 10.0f);
// An outlined chip ("WITH MOCAP"), its left edge at `x`, centred on `center_y`; its width (pixels). `fill` 0: none.
float OutlineChip(const Type& type, float x, float center_y, std::string_view text, ImU32 border, ImU32 color,
                  ImU32 fill = 0, float pad_dp = 8.0f);

}  // namespace ui
