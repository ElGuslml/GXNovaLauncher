// A game's achievements in the profile (GXNova's redesign, WoR-Perfil-LogrosJuego): any game whose launcher ran, opened
// from the games; the profile at the left; back (B), its name and totals, the unlocked, locked or all achievements (X),
// and the list, each unlocked one with a star for the profile's showcase (at most profiles::kShowcaseMax; A on the
// row, or the star).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "app.h"
#include "launcher_version.h"
#include "pages.h"
#include "ui/backdrop.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

std::string FilterWord(const char* format) {
  std::string word = format;
  size_t at = word.find("(%d)");
  if (at != std::string::npos) word.erase(at, 4);
  while (!word.empty() && word.back() == ' ') word.pop_back();
  return word;
}

void App::ProfileGamePage(const ImRect& window) {
  profiles::Profile* profile = store_.Find(store_.current);
  if (!profile || profile_games_.empty()) {
    Navigate(profile ? Page::kProfile : Page::kPlay, false);
    return;
  }
  if (profile_game_ >= profile_games_.size()) {
    profile_game_ = 0;
  }
  ProfileGame& game = profile_games_[profile_game_];
  const Achievements* list = game.achievements ? &*game.achievements : nullptr;
  const int total = list ? int(list->items.size()) : 0;
  const int unlocked = list ? list->unlocked : 0;
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
  const ImRect section = ProfileAside(window, false);
  const float left = section.Min.x;
  float y = section.Min.y;

  // Back to the games (B).
  {
    constexpr Type kBack{Font::kUiBold, 16};
    const float label = MeasureText(kBack, t_.my_games).x;
    const float cy = y + Px(20.0f);
    const float key = KeyWidth(PadButton::kB, KeyStyle::kHint);
    const ImRect r(ImVec2(left, y), ImVec2(left + Px(4.0f + 20.0f + 10.0f) + label + Px(14.0f) + key + Px(10.0f), y + Px(40.0f)));
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ItemState state = Item("##back", r);
    ImGui::PopItemFlag();
    const ImU32 color = state.hovered ? col::kText : ink::kWarm;
    DrawIcon(Icon::kChevronLeft, ImVec2(left + Px(4.0f), cy - Px(10.0f)), 20.0f, color, 1.8f);
    LabelMid(kBack, left + Px(34.0f), cy, color, t_.my_games);
    DrawKey(PadButton::kB, left + Px(34.0f) + label + Px(14.0f), cy, KeyStyle::kHint);
    if (state.pressed) {
      profile_tab_ = 1;
      Navigate(Page::kProfile, false);
    }
    y += Px(50.0f);
  }

  // The game: its icon, its name, how much of it is done.
  {
    constexpr Type kStats{Font::kUiRegular, 16};
    constexpr Type kStrong{Font::kUiExtraBold, 16};
    GameTile(ImVec2(left, y), 64.0f, game);
    const float x = left + Px(82.0f);
    const float width = section.Max.x - x;
    Type name{Font::kTitle, 34, -0.02f};
    while (name.size > 22.0f && MeasureText(name, game.info.name).x > width) name.size -= 1.0f;
    DrawLabel(name, ImVec2(x, y), col::kText, Ellipsize(name, game.info.name, width), Px(34.0f * 1.1f));
    const int percent = total ? int(std::lround(double(unlocked) * 100.0 / double(total))) : 0;
    char stats[128], vitrine[48];
    std::snprintf(stats, sizeof(stats), t_.game_stats_line, unlocked, total, int(list ? list->gamerscore : 0),
                  int(list ? list->total_gamerscore : 0));
    std::snprintf(vitrine, sizeof(vitrine), t_.showcase_count, int(profile->showcase.size()));
    const std::string line = std::to_string(percent) + " % \xC2\xB7 " + stats + " \xC2\xB7 ";
    const float ly = y + Px(34.0f * 1.1f + 6.0f);
    DrawLabel(kStats, ImVec2(x, ly), ink::kWarm, line);
    DrawLabel(kStrong, ImVec2(x + MeasureText(kStats, line).x, ly), col::kAccent, vitrine);
    y += Px(34.0f * 1.1f + 6.0f) + LineHeight(kStats) + Px(22.0f);
  }

  // The filters (X), and why nothing more can be pinned.
  const bool full = profile->showcase.size() >= profiles::kShowcaseMax;
  {
    const Tab tabs[] = {{FilterWord(t_.filter_unlocked), ""}, {FilterWord(t_.filter_locked), ""}, {t_.filter_all_short, ""}};
    float end = left;
    const int picked = TextTabs("##filters", ImVec2(left, y), 19.0f, tabs, profile_game_filter_, &end);
    if (picked >= 0) profile_game_filter_ = picked;
    const float cy = y + TextTabsHeight(19.0f) * 0.5f;
    constexpr Type kHint{Font::kUiRegular, 15};
    const float key = KeyWidth(PadButton::kX, KeyStyle::kHint);
    DrawKey(PadButton::kX, end + Px(36.0f), cy, KeyStyle::kHint);
    LabelMid(kHint, end + Px(36.0f) + key + Px(8.0f), cy, ink::kWarmNote, t_.hint_filter);
    if (full && !store_.read_only) {
      LabelMid(kHint, section.Max.x - MeasureText(kHint, t_.showcase_full).x, cy, ink::kYellow, t_.showcase_full);
    }
    if (!popup && Pressed(PadButton::kX)) {
      profile_game_filter_ = (profile_game_filter_ + 1) % 3;
    }
    y += TextTabsHeight(19.0f) + Px(14.0f);
  }
  if (!list) {
    return;
  }

  std::vector<size_t> shown;
  for (size_t i = 0; i < list->items.size(); ++i) {
    const bool is_unlocked = list->items[i].unlocked != 0;
    if (profile_game_filter_ == 2 || (profile_game_filter_ == 0) == is_unlocked) {
      shown.push_back(i);
    }
  }
  // All: the unlocked ones first, each part in the game's order.
  std::stable_partition(shown.begin(), shown.end(), [&](size_t i) { return list->items[i].unlocked != 0; });
  const ImRect area(ImVec2(left, y), ImVec2(section.Max.x + Px(8.0f), section.Max.y));
  if (shown.empty()) {
    LabelCenter(Type{Font::kUiRegular, 20}, section.GetCenter().x, area.GetCenter().y - Px(40.0f), ink::kWarm,
                t_.achievements_filter_empty);
    return;
  }
  char title_hex[16];
  std::snprintf(title_hex, sizeof(title_hex), "%08X", game.info.title_id);
  page_focus_ = 0;  // the controller starts on the list (AchievementRow)
  BeginScroll("##profile_game_list", area);
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const float width = section.GetWidth() - Px(8.0f);
  const float height = Px(92.0f);
  const float step = height + Px(8.0f);
  for (size_t n = 0; n < shown.size(); ++n) {
    const size_t index = shown[n];
    const Achievement& a = list->items[index];
    const std::string key = std::string(title_hex) + ":" + std::to_string(a.id);
    auto pinned = std::find(profile->showcase.begin(), profile->showcase.end(), key);
    const bool is_pinned = pinned != profile->showcase.end();
    const float ry = origin.y + Px(2.0f) + step * float(n);
    if (AchievementRow(ImRect(ImVec2(origin.x, ry), ImVec2(origin.x + width, ry + height)), a, ProfileGameIcon(game, index),
                       is_pinned, !store_.read_only && (is_pinned || !full))) {
      if (is_pinned) {
        profile->showcase.erase(pinned);
      } else {
        profile->showcase.push_back(key);
      }
      profiles::SaveProfile(store_, *profile);
    }
  }
  ImGui::SetCursorScreenPos(origin);
  ImGui::Dummy(ImVec2(width, step * float(shown.size()) + Px(50.0f)));
  FadeScrollEnd(window, area);
  EndScroll();
}

bool App::AchievementRow(const ImRect& row, const Achievement& a, ImTextureID texture, bool pinned, bool pin_enabled) {
  // A card: the icon, the name and the description, the points and the date, and the star (or a lock). The one with the
  // focus, or under the mouse, in the accent.
  constexpr Type kName{Font::kUiExtraBold, 18};
  constexpr Type kText{Font::kUiRegular, 15};
  constexpr Type kScore{Font::kUiExtraBold, 17};
  constexpr Type kDate{Font::kUiRegular, 13};
  const bool unlocked = a.unlocked != 0;
  const bool hidden = !unlocked && a.secret();
  const bool can_pin = unlocked && pin_enabled;
  const float cy = row.GetCenter().y;
  ImGui::PushID(int(a.id));
  // The star is registered before the row under it (the first item under the mouse takes it); the controller's A on the
  // row does the same.
  const ImVec2 middle(row.Max.x - Px(44.0f), cy);
  const ImRect star(ImVec2(middle.x - Px(24.0f), cy - Px(24.0f)), ImVec2(middle.x + Px(24.0f), cy + Px(24.0f)));
  ItemState star_state;
  if (unlocked) {
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    star_state = Item("star", star, can_pin);
    ImGui::PopItemFlag();
  }
  ItemState state = Item("row", row);
  if (!page_focus_) page_focus_ = ImGui::GetItemID();
  const bool pressed = star_state.pressed || (state.pressed && PressedByNav() && can_pin);
  DrawChoice(row, 18.0f, 2.0f, state.focused, state.hovered || star_state.hovered);

  const ImRect icon(ImVec2(row.Min.x + Px(20.0f), cy - Px(32.0f)), ImVec2(row.Min.x + Px(84.0f), cy + Px(32.0f)));
  DrawAchievementIcon(texture, icon, unlocked, hidden, 14.0f);

  if (unlocked) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (pinned) {
      draw->AddCircleFilled(middle, Px(24.0f), Fade(ink::kYellow, 0.14f), 48);
    } else if (star_state.hovered) {
      draw->AddCircleFilled(middle, Px(24.0f), Hex(0xFFFFFF, 20), 48);
    }
    draw->AddCircle(middle, Px(23.5f), Hex(0xFFFFFF, 41), 48, std::max(1.0f, Px(1.0f)));
    const ImVec2 at(middle.x - Px(11.0f), cy - Px(11.0f));
    if (pinned) DrawIcon(Icon::kStar, at, 22.0f, ink::kYellow, 0.0f, true);
    DrawIcon(Icon::kStar, at, 22.0f, pinned ? ink::kYellow : can_pin ? ink::kWarm : Fade(ink::kWarm, 0.4f), 1.8f);
  } else {
    DrawIcon(Icon::kLock, ImVec2(middle.x - Px(10.0f), cy - Px(10.0f)), 20.0f, Hex(0x6F6560), 2.0f);
  }

  // The points and the date.
  const float right = star.Min.x - Px(18.0f);
  const std::string score = std::to_string(a.gamerscore) + " G";
  std::string date = t_.locked;
  if (unlocked) {
    const std::string day = UnlockDate(a.unlocked);
    char text[128];
    std::snprintf(text, sizeof(text), t_.unlocked_on, day.c_str());
    date = day.empty() ? std::string(t_.unlocked) : std::string(text);
  }
  const float date_w = MeasureText(kDate, date).x;
  const float block = LineHeight(kScore) + Px(4.0f) + LineHeight(kDate);
  DrawLabel(kScore, ImVec2(right - MeasureText(kScore, score).x, cy - block * 0.5f), col::kAccent, score);
  DrawLabel(kDate, ImVec2(right - date_w, cy - block * 0.5f + LineHeight(kScore) + Px(4.0f)), ink::kWarmNote, date);

  // The name and the description.
  const float tx = icon.Max.x + Px(18.0f);
  const float tw = right - std::max(date_w, MeasureText(kScore, score).x) - Px(18.0f) - tx;
  const char* name = hidden ? t_.achievement_secret : a.label.c_str();
  const std::string& locked_text = a.unachieved_description.empty() ? a.description : a.unachieved_description;
  const char* description = hidden ? t_.achievement_secret_hint : unlocked ? a.description.c_str() : locked_text.c_str();
  const float ty = cy - (LineHeight(kName) + Px(4.0f) + LineHeight(kText)) * 0.5f;
  DrawLabel(kName, ImVec2(tx, ty), unlocked ? col::kText : ink::kWarm, Ellipsize(kName, name, tw));
  DrawLabel(kText, ImVec2(tx, ty + LineHeight(kName) + Px(4.0f)), ink::kWarmQuiet, Ellipsize(kText, description, tw));
  ImGui::PopID();
  return pressed;
}

}  // namespace launcher
