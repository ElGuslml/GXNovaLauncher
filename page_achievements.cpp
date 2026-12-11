// Achievements (GXNova's redesign, WoR-Logros), a screen of Home's, from the list the game writes for launchers
// (achievements.h): the filters under the title (X steps them) and the totals at the right, a grid of every achievement
// with the game's own icon, and under it a panel with the one chosen: its description and when it was unlocked. A
// secret one still locked is revealed (or hidden again) with A.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "app.h"
#include "pages.h"
#include "ui/backdrop.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

void DrawAchievementIcon(ImTextureID texture, const ImRect& box, bool unlocked, bool secret, float rounding) {
  ImDrawList* draw = ImGui::GetWindowDrawList();
  if (secret || texture == ImTextureID_Invalid) {
    FillRect(box, Hex(0xFFFFFF, 14), rounding);
    const Type mark_type{Font::kTitle, box.GetHeight() / Scale() * 0.46f};
    const char* mark = secret ? "?" : "G";
    LabelCenter(mark_type, box.GetCenter().x, box.GetCenter().y - LineHeight(mark_type) * 0.5f, Fade(col::kText, 0.45f), mark);
  } else {
    draw->AddImageRounded(texture, box.Min, box.Max, ImVec2(0, 0), ImVec2(1, 1),
                          unlocked ? IM_COL32_WHITE : IM_COL32(255, 255, 255, 115), Radius(rounding));
  }
}

void App::AchievementsPage(const ImRect& window) {
  const float left = window.Min.x + Px(120.0f);
  const float right = window.Max.x - Px(120.0f);
  constexpr Type kTitle{Font::kTitle, 52, -0.02f};
  float y = window.Min.y + Px(140.0f);
  DrawLabel(kTitle, ImVec2(left, y), col::kText, t_.achievements_title, Px(52.0f * 1.1f));
  y += Px(52.0f * 1.1f + 18.0f);
  achievement_focus_secret_ = 0;

  if (!achievements_ || achievements_->items.empty()) {
    // Nothing to list before the game has written the list (it is being asked to, or could not).
    constexpr Type kEmpty{Font::kTitle, 30};
    constexpr Type kText{Font::kUiRegular, 19};
    const float width = Px(640.0f);
    const float text_h = DrawParagraph(kText, ImVec2(0, 0), width, 1.5f, 0, t_.achievements_empty, false);
    const float cx = window.GetCenter().x;
    float cy = window.GetCenter().y - (Px(64.0f + 32.0f) + LineHeight(kEmpty) + text_h) * 0.5f;
    DrawIcon(Icon::kCup, ImVec2(cx - Px(32.0f), cy), 64.0f, col::kAccent, 1.6f);
    cy += Px(80.0f);
    LabelCenter(kEmpty, cx, cy, col::kText, t_.achievements_empty_title);
    cy += LineHeight(kEmpty) + Px(16.0f);
    DrawParagraph(kText, ImVec2(cx - width * 0.5f, cy), width, 1.5f, ink::kWarm, t_.achievements_empty, true, 0.5f);
    return;
  }
  const Achievements& list = *achievements_;
  const int total = int(list.items.size());

  // The filters.
  const float tabs_h = TextTabsHeight(20.0f);
  {
    const Tab tabs[] = {{t_.filter_all_short, ""},
                        {FilterWord(t_.filter_unlocked), std::to_string(list.unlocked)},
                        {FilterWord(t_.filter_locked), std::to_string(total - list.unlocked)}};
    float end = left;
    const int picked = TextTabs("##filters", ImVec2(left, y), 20.0f, tabs, achievement_filter_, &end);
    if (picked >= 0) achievement_filter_ = picked;
    constexpr Type kHint{Font::kUiRegular, 15};
    const float cy = y + tabs_h * 0.5f;
    const float key = KeyWidth(PadButton::kX, KeyStyle::kHint);
    DrawKey(PadButton::kX, end + Px(36.0f), cy, KeyStyle::kHint);
    LabelMid(kHint, end + Px(36.0f) + key + Px(8.0f), cy, ink::kWarmNote, t_.hint_filter);
    if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) && Pressed(PadButton::kX)) {
      achievement_filter_ = (achievement_filter_ + 1) % 3;
    }
  }
  y += tabs_h;

  // The totals: how many, the gamerscore and its bar.
  {
    constexpr Type kCount{Font::kTitle, 34};
    constexpr Type kWord{Font::kUiRegular, 14};
    constexpr Type kScore{Font::kUiBold, 17};
    const std::string count = std::to_string(list.unlocked) + " / " + std::to_string(total);
    const float count_w = std::max(MeasureText(kCount, count).x, MeasureText(kWord, t_.achievements_unlocked_word).x);
    const float inner_h = Px(36.0f) + LineHeight(kWord);
    const float width = Px(27.0f) + count_w + Px(26.0f + 1.0f + 26.0f + 260.0f + 27.0f);
    const ImRect panel(ImVec2(right - width, y - inner_h - Px(38.0f)), ImVec2(right, y));
    DrawPanel(panel);
    const float cy = panel.GetCenter().y;
    float x = panel.Min.x + Px(27.0f);
    DrawLabel(kCount, ImVec2(x, cy - inner_h * 0.5f), col::kText, count, Px(34.0f));
    DrawLabel(kWord, ImVec2(x, cy - inner_h * 0.5f + Px(36.0f)), ink::kWarmNote, t_.achievements_unlocked_word);
    x += count_w + Px(26.0f);
    FillRect(ImRect(ImVec2(x, cy - Px(26.0f)), ImVec2(x + Snap(Px(1.0f)), cy + Px(26.0f))), Hex(0xFFFFFF, 26));
    x += Px(27.0f);
    const float col_h = LineHeight(kScore) + Px(20.0f);
    const float ty = cy - col_h * 0.5f;
    const float fraction = float(list.unlocked) / float(total);
    const std::string percent = std::to_string(int(std::lround(fraction * 100.0f))) + " %";
    DrawLabel(kScore, ImVec2(x, ty), col::kText, std::to_string(list.gamerscore) + " / " + std::to_string(list.total_gamerscore) + " G");
    DrawLabel(kScore, ImVec2(x + Px(260.0f) - MeasureText(kScore, percent).x, ty), col::kAccent, percent);
    const float by = ty + LineHeight(kScore) + Px(10.0f);
    const ImRect bar(ImVec2(x, by), ImVec2(x + Px(260.0f), by + Px(10.0f)));
    FillRect(bar, Hex(0xFFFFFF, 31), 5.0f);
    if (fraction > 0.0f) {
      FillRect(ImRect(bar.Min, ImVec2(bar.Min.x + std::max(bar.GetHeight(), bar.GetWidth() * fraction), bar.Max.y)), col::kAccent, 5.0f);
    }
  }

  // Those of the filter, and the one chosen.
  std::vector<size_t> shown;
  for (size_t i = 0; i < list.items.size(); ++i) {
    const bool unlocked = list.items[i].unlocked != 0;
    if (achievement_filter_ == 0 || (achievement_filter_ == 1) == unlocked) {
      shown.push_back(i);
    }
  }
  // All: the unlocked ones first, each part in the game's order.
  std::stable_partition(shown.begin(), shown.end(), [&](size_t i) { return list.items[i].unlocked != 0; });
  if (std::find(shown.begin(), shown.end(), achievement_selected_) == shown.end()) {
    achievement_selected_ = shown.empty() ? list.items.size() : shown.front();
  }

  constexpr Type kPanelName{Font::kUiExtraBold, 22};
  constexpr Type kPanelText{Font::kUiRegular, 17};
  const float panel_h = Px(46.0f) + LineHeight(kPanelName) + Px(6.0f) + Px(17.0f * 1.45f);
  const ImRect panel(ImVec2(left, window.Max.y - Px(80.0f) - panel_h), ImVec2(right, window.Max.y - Px(80.0f)));
  const ImRect area(ImVec2(left, y + Px(24.0f)), ImVec2(right, panel.Min.y - Px(16.0f)));
  if (shown.empty()) {
    LabelCenter(Type{Font::kUiRegular, 20}, area.GetCenter().x, area.GetCenter().y - Px(14.0f), ink::kWarm, t_.achievements_filter_empty);
    return;
  }

  // The grid.
  {
    ImGuiContext& g = *GImGui;
    const bool mouse_moved = ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f;
    BeginScroll("##achievement_grid", area);
    const ImVec2 origin(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y + Px(2.0f));
    const float width = area.GetWidth() - Px(14.0f);  // the scroll bar's place
    const float gap = Px(16.0f);
    const int columns = std::max(1, int((width + gap) / (Px(390.0f) + gap)));
    const float card_w = std::floor((width - gap * float(columns - 1)) / float(columns));
    const float card_h = Px(150.0f);
    constexpr Type kName{Font::kUiExtraBold, 18};
    constexpr Type kMeta{Font::kUiBold, 15};
    constexpr Type kTag{Font::kMono, 11, 0.08f};
    for (size_t n = 0; n < shown.size(); ++n) {
      const size_t index = shown[n];
      const Achievement& a = list.items[index];
      const bool unlocked = a.unlocked != 0;
      const bool secret_locked = !unlocked && a.secret();
      bool hidden = secret_locked && !revealed_achievements_.count(a.id);
      const float x = origin.x + float(n % size_t(columns)) * (card_w + gap);
      const float cy = origin.y + float(n / size_t(columns)) * (card_h + gap) + card_h * 0.5f;
      const ImRect card(ImVec2(x, cy - card_h * 0.5f), ImVec2(x + card_w, cy + card_h * 0.5f));
      ImGui::PushID(int(a.id));
      ItemState state = Item("##card", card);
      const ImGuiID id = ImGui::GetItemID();
      ImGui::PopID();
      const bool was_selected = achievement_selected_ == index;
      if ((g.NavId == id && g.NavCursorVisible) || (state.hovered && mouse_moved) || state.pressed) {
        achievement_selected_ = index;
      }
      const bool on = achievement_selected_ == index;
      if (on) {
        page_focus_ = id;  // the controller starts on the chosen card
        if (secret_locked) achievement_focus_secret_ = hidden ? 1 : 2;
      }
      // A (or a click on the chosen card) reveals a secret one still locked, or hides it again.
      if (state.pressed && secret_locked && (PressedByNav() || was_selected || HintClicked(HintKey::kA))) {
        if (hidden) {
          revealed_achievements_.insert(a.id);
        } else {
          revealed_achievements_.erase(a.id);
        }
        hidden = !hidden;
      }
      FillRect(card, col::kGlassPanel, 20.0f);
      if (on) FillRect(card, Hex(0xFFFFFF, 31), 20.0f);
      StrokeRect(card, on ? col::kAccent : Hex(0xFFFFFF, 18), 20.0f, 2.0f);
      const ImRect icon(ImVec2(card.Min.x + Px(20.0f), cy - Px(48.0f)), ImVec2(card.Min.x + Px(116.0f), cy + Px(48.0f)));
      DrawAchievementIcon(AchievementIcon(index), icon, unlocked, hidden, 18.0f);
      // The name on two lines at most; under it the points, a lock, and whether it is a secret.
      const float tx = icon.Max.x + Px(18.0f);
      const float tw = card.Max.x - Px(22.0f) - tx;
      const std::string name = hidden ? std::string(t_.achievement_secret) : a.label;
      const float name_h = std::min(DrawParagraph(kName, ImVec2(0, 0), tw, 1.25f, 0, name, false), Px(18.0f * 1.25f * 2.0f));
      const float meta_h = LineHeight(kMeta);
      const float ty = cy - (name_h + Px(8.0f) + meta_h) * 0.5f;
      ImGui::PushClipRect(ImVec2(tx, ty), ImVec2(tx + tw, ty + name_h), true);
      DrawParagraph(kName, ImVec2(tx, ty), tw, 1.25f, unlocked ? col::kText : ink::kWarm, name);
      ImGui::PopClipRect();
      const float my = ty + name_h + Px(8.0f) + meta_h * 0.5f;
      const std::string points = std::to_string(a.gamerscore) + " G";
      LabelMid(kMeta, tx, my, ink::kWarm, points);
      float mx = tx + MeasureText(kMeta, points).x + Px(10.0f);
      if (!unlocked) {
        DrawIcon(Icon::kLock, ImVec2(mx, my - Px(7.5f)), 15.0f, ink::kWarmOff, 2.0f);
        mx += Px(25.0f);
      }
      if (secret_locked) {
        const char* tag = hidden ? t_.secret_tag : t_.secret_revealed_tag;
        const float tag_w = MeasureText(kTag, tag).x + Px(16.0f);
        if (mx + tag_w <= card.Max.x - Px(14.0f)) {
          const float half = LineHeight(kTag) * 0.5f + Px(3.0f);
          StrokeRect(ImRect(ImVec2(mx, my - half), ImVec2(mx + tag_w, my + half)), Hex(0xFFFFFF, 56), 6.0f);
          LabelMid(kTag, mx + Px(8.0f), my, Hex(0xE2D8D2), tag);
        }
      }
    }
    const size_t rows = (shown.size() + size_t(columns) - 1) / size_t(columns);
    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y - Px(2.0f)));
    ImGui::Dummy(ImVec2(width, float(rows) * (card_h + gap) + Px(30.0f)));
    FadeScrollEnd(window, area);
    EndScroll();
  }

  // The chosen one: its name and description; its points and when it was unlocked.
  DrawPanel(panel);
  if (achievement_selected_ < list.items.size()) {
    const Achievement& a = list.items[achievement_selected_];
    const bool unlocked = a.unlocked != 0;
    const bool hidden = !unlocked && a.secret() && !revealed_achievements_.count(a.id);
    constexpr Type kPoints{Font::kTitle, 26};
    constexpr Type kWhen{Font::kUiRegular, 15};
    const float cy = panel.GetCenter().y;
    const float x_right = panel.Max.x - Px(29.0f);
    const std::string points = std::to_string(a.gamerscore) + " G";
    std::string when = t_.still_locked;
    if (unlocked) {
      const std::string date = UnlockDate(a.unlocked);
      char text[128];
      std::snprintf(text, sizeof(text), t_.unlocked_on, date.c_str());
      when = date.empty() ? std::string(t_.unlocked) : std::string(text);
    }
    const float block = LineHeight(kPoints) + Px(6.0f) + LineHeight(kWhen);
    const float when_w = MeasureText(kWhen, when).x;
    const float points_w = MeasureText(kPoints, points).x;
    DrawLabel(kPoints, ImVec2(x_right - points_w, cy - block * 0.5f), col::kAccent, points);
    DrawLabel(kWhen, ImVec2(x_right - when_w, cy - block * 0.5f + LineHeight(kPoints) + Px(6.0f)), ink::kWarm, when);
    const float x = panel.Min.x + Px(29.0f);
    const float w = x_right - std::max(when_w, points_w) - Px(28.0f) - x;
    // A locked one's text for players who have not got it, where the game has one; a secret one's only once revealed.
    std::string description;
    if (hidden) {
      description = t_.achievement_secret_hint;
    } else if (unlocked || revealed_achievements_.count(a.id)) {
      description = a.description;
    } else {
      description = a.unachieved_description;
    }
    if (description.empty()) description = a.description;
    const float ty = panel.Min.y + Px(23.0f);
    DrawLabel(kPanelName, ImVec2(x, ty), col::kText, Ellipsize(kPanelName, hidden ? std::string(t_.achievement_secret) : a.label, w));
    DrawLabel(kPanelText, ImVec2(x, ty + LineHeight(kPanelName) + Px(6.0f)), Hex(0xD8CEC8), Ellipsize(kPanelText, description, w));
  }
}

}  // namespace launcher
