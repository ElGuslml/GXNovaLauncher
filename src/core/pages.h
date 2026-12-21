// Layout pieces the pages share (page_*.cpp).

#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "texts.h"
#include "ui/ui.h"

namespace launcher {

// A frame rate's label: "60 FPS", "120 FPS (experimental)".
inline std::string FrameRateText(int fps, const char* experimental) {
  std::string text = std::to_string(fps) + " FPS";
  if (fps > 60) text += std::string(" (") + experimental + ")";
  return text;
}

// An achievement's icon in `box`: the game's own, faint while locked; a question mark for a secret one still locked
// (page_achievements.cpp).
void DrawAchievementIcon(ImTextureID texture, const ImRect& box, bool unlocked, bool secret, float rounding);
// A filter's word: "Unlocked (%d)" without its count (every language's text ends in " (%d)").
std::string FilterWord(const char* format);

// The Controls tab's rows (page_controls.cpp; the keyboard's in page_keyboard.cpp, the microphone's in
// page_microphone.cpp), launcher 3.18: flat rows 44 dp high with a hairline under them, a function's swatch (a fret's
// color, or 0 for none) and name, cut at `label_right`; faintly on accent while its chip waits for a button or a key;
// with the focus's fill and outline when `focused` (its chip, switch or value has the focus: RowFocused).
constexpr float kMappingRow = 44.0f;
void MappingRow(const ImRect& row, ImU32 swatch, std::string_view label, float label_right, bool listening,
                bool focused);
// The controller's focus is on the item `id` (an item registered later in this frame, its id from ImGui::GetID).
bool RowFocused(ImGuiID id);
// A row's chip: what presses the function.
struct ChipLook {
  std::string text;
  ui::Icon icon = ui::Icon::kNone;  // after the text: an arrow, a PlayStation symbol
  ImU32 icon_color = ui::col::kText;
  bool listening = false;  // waiting for a button or a key: on accent, pulsing
  bool empty = false;      // nothing presses it: dashed
  bool enabled = true;     // false: what cannot be moved (the D-pad, a stick), not focusable
};
// 156 dp wide (German's "Steuerkreuz hoch"), 32 high, 16 dp from the row's right edge (the keyboard's two 128 wide, 8
// apart).
ImRect MappingChipRect(const ImRect& row, float width = 156.0f, float right_inset = 16.0f);
ui::ItemState MappingChip(const char* id, const ImRect& rect, const ChipLook& look);
// A row that is a switch (launcher 3.18): the whole row is its item, A or a click toggles it. True when toggled.
bool SwitchRow(const char* id, const ImRect& row, std::string_view label, bool* value, bool enabled = true);
// X on a controller, Delete or Backspace on the focused chip, or a right click on it: clear it.
bool ClearPressed(const ui::ItemState& state);

// The mockup's buttons with a controller key (shell.cpp): the main one on accent with the key in a dark disc and its
// label in capitals (the caller's), the others dark with a thin border and the key in its color, or written in the
// error color (Cancel). Disabled: grey, without its key, not focusable.
enum class KeyLook { kPrimary, kGhost, kDanger };
struct KeyButtonSpec {
  KeyLook look = KeyLook::kGhost;
  char key = 0;  // 'A', 'B', 'X', 'Y', or 0 for none
  ui::Type type{ui::Font::kSemiBold, 16};
  float height = 60;
  float padding = 24;
  float radius = 10;
  float disc = 24;  // the key's disc
  float gap = 10;
};
float KeyButtonWidth(const KeyButtonSpec& spec, std::string_view label);
ui::ItemState KeyButton(const char* id, ImVec2 pos, const KeyButtonSpec& spec, std::string_view label,
                        bool enabled = true);

// The profile's pages (page_profile.cpp): a profile's color; an avatar (a built-in one's key, or "photo" and its
// picture) on a dark disc with a ring `ring_dp` wide; a list of names in a text ("Mon,Tue,..."); a text with its first
// letter in capitals.
ImU32 ProfileColor(int index);
void DrawAvatarDisc(const ImRect& disc, std::string_view avatar, ImTextureID photo, ImU32 ring, float ring_dp);
std::vector<std::string> SplitNames(const char* list, size_t count);
std::string Capitalized(std::string text);
// Its forms: a field's label with its count at the right ("Name   6 / 15"); the avatars as tiles, each a disc `disc` dp
// wide with its name, the chosen one in the accent, then the photo's (`photo` its picture, or none); the profile's
// colors as circles. The pickers return what was pressed: an avatar's index, kAvatars.size() for the photo, a color's
// index; -1 for nothing.
void FieldLabel(ImVec2 pos, float width, std::string_view title, std::string_view count);
int AvatarPicker(const char* id, ImVec2 pos, float disc, int selected, ImTextureID photo, const Texts& t);
float AvatarPickerHeight(float disc);  // pixels
int ColorPicker(const char* id, ImVec2 pos, float size, float gap, int selected);

// A card whose height is known after its rows: its background goes under them through a draw list channel.
class Card {
 public:
  Card() {
    ImGui::GetWindowDrawList()->ChannelsSplit(2);
    ImGui::GetWindowDrawList()->ChannelsSetCurrent(1);
  }
  void End(const ImRect& rect, ImU32 color = ui::col::kCard, float rounding = 12.0f) {
    ImGui::GetWindowDrawList()->ChannelsSetCurrent(0);
    ui::FillRect(rect, color, rounding);
    ImGui::GetWindowDrawList()->ChannelsMerge();
  }
};

}  // namespace launcher
