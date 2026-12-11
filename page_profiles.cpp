// The profiles (GXNova's redesign, WoR-Perfil-Quien, "¿Quién va a tocar?"): the top bar's avatar opens it. A card per
// profile (its avatar, name, level and when it was last used) and one to create another; under them the chosen card's
// actions: the current profile's page (the main action) and editing it (X), or switching to another. Y creates one.

#include <algorithm>
#include <cstdio>
#include <string>

#include "app.h"
#include "pages.h"
#include "ui/backdrop.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

void App::ProfilesPage(const ImRect& window) {
  const profiles::Profile* current = store_.Current();
  if (!current) {
    Navigate(Page::kPlay, false);
    return;
  }
  if (!store_.Find(profiles_selected_)) {
    profiles_selected_ = current->id;
  }
  ImGuiContext& g = *GImGui;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const float center = window.GetCenter().x;

  // The title and its line.
  constexpr Type kTitle{Font::kTitle, 56, -0.025f};
  constexpr Type kSubtitle{Font::kUiRegular, 21};
  float y = window.Min.y + Px(160.0f);
  LabelCenter(kTitle, center, y, col::kText, t_.profiles_title);
  y += LineHeight(kTitle) + Px(14.0f);
  LabelCenter(kSubtitle, center, y, ink::kWarm, t_.profiles_subtitle);
  y += LineHeight(kSubtitle) + Px(52.0f);

  // The cards: 300 x 380, 28 apart, narrower when they do not fit; the chosen one raised, in the accent.
  const size_t count = store_.profiles.size() + (store_.read_only ? 0 : 1);
  const float gap = Px(28.0f);
  const float width = std::min(Px(300.0f), (window.GetWidth() - Px(144.0f) - gap * float(count - 1)) / float(count));
  const float height = Px(380.0f);
  float x = center - (width * float(count) + gap * float(count - 1)) * 0.5f;
  constexpr Type kName{Font::kTitle, 28};
  constexpr Type kSub{Font::kUiRegular, 16};
  constexpr Type kMark{Font::kUiExtraBold, 15};
  const float avatar = std::min(150.0f, width / Scale() - 60.0f);
  const bool mouse_moved = ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f;
  for (const profiles::Profile& profile : store_.profiles) {
    const bool is_current = profile.id == current->id;
    const bool usable = !store_.read_only || is_current;
    const ImRect place(ImVec2(x, y), ImVec2(x + width, y + height));
    ImGui::PushID(profile.id.c_str());
    ItemState state = Item("##card", place, usable);
    const ImGuiID id = ImGui::GetItemID();
    ImGui::PopID();
    if (is_current) page_focus_ = id;
    // The focus, or the mouse, chooses the card; A (or a click) uses it: the current profile's page, or switching to
    // another.
    if ((g.NavId == id && id && g.NavCursorVisible) || (state.hovered && mouse_moved)) {
      profiles_selected_ = profile.id;
    }
    if (state.pressed) {
      profiles_selected_ = profile.id;
      if (is_current) {
        profile_tab_ = 0;
        Navigate(Page::kProfile, PressedByNav());
      } else {
        SwitchProfile(profile.id);
        current = store_.Current();
      }
    }
    const bool on = profiles_selected_ == profile.id;
    const float lift = on ? Px(-10.0f) : 0.0f;
    const ImRect card(ImVec2(place.Min.x, place.Min.y + lift), ImVec2(place.Max.x, place.Max.y + lift));
    if (on) {
      DrawShadow(card, 26.0f, 24.0f, 60.0f, Fade(col::kAccent, 0.22f));
      FillWithBackdrop(window, card, 26.0f);
    }
    DrawChoice(card, 26.0f, 3.0f, on);
    const float cx = card.GetCenter().x;
    float cy = card.Min.y + Px(39.0f);
    DrawAvatar(ImVec2(cx - Px(avatar) * 0.5f, cy), avatar, profile.avatar, AvatarTexture(profile), profile.color);
    cy += Px(150.0f + 18.0f);
    LabelCenter(kName, cx, cy, col::kText, Ellipsize(kName, profile.name, width - Px(40.0f)));
    cy += LineHeight(kName) + Px(12.0f);
    char level[48];
    auto score = profile_gamerscores_.find(profile.id);
    std::snprintf(level, sizeof(level), t_.level,
                  is_current ? Totals().Level() : score != profile_gamerscores_.end() ? int(score->second / 100) + 1 : 1);
    const std::string used = is_current ? std::string(t_.in_use) : Capitalized(WhenText(profile.last_used));
    LabelCenter(kSub, cx, cy, ink::kWarmQuiet,
                Ellipsize(kSub, std::string(level) + " \xC2\xB7 " + used, width - Px(40.0f)));
    // At the foot, what it is (the current one) or what A does.
    const char* mark = is_current ? t_.profile_current_tag : t_.profile_switch_tag;
    const float mark_width = MeasureText(kMark, mark).x + Px(32.0f);
    const float mark_height = LineHeight(kMark) + Px(14.0f);
    ImRect pill(ImVec2(cx - mark_width * 0.5f, card.Max.y - Px(29.0f) - mark_height), ImVec2(cx + mark_width * 0.5f, card.Max.y - Px(29.0f)));
    FillRect(pill, is_current ? col::kAccent : Hex(0xFFFFFF, 26), kPill);
    DrawLabel(kMark, ImVec2(pill.Min.x + Px(16.0f), pill.Min.y), is_current ? col::kOnAccent : Hex(0xE2D8D2), mark,
              pill.GetHeight());
    if (!usable) FillRect(card, Fade(col::kBackground, 0.6f), 26.0f);
    x += width + gap;
  }
  // A new one: a dashed card.
  if (!store_.read_only) {
    const ImRect card(ImVec2(x, y), ImVec2(x + width, y + height));
    ItemState state = Item("##create", card);
    FillRect(card, Fade(col::kGlassPanel, state.hovered ? 1.0f : 0.6f), 26.0f);
    DashedRect(card, state.focused ? col::kAccent : Hex(0xFFFFFF, state.hovered ? 102 : 56), 26.0f, 8.0f, 6.0f, 3.0f);
    if (state.focused) FillRect(card, Fade(col::kAccent, 0.08f), 26.0f);
    constexpr Type kCreate{Font::kTitle, 24};
    constexpr Type kNew{Font::kUiRegular, 15};
    const float cx = card.GetCenter().x;
    float cy = card.GetCenter().y - (Px(150.0f + 16.0f) + LineHeight(kCreate) + Px(16.0f + 36.0f)) * 0.5f;
    draw->AddCircleFilled(ImVec2(cx, cy + Px(75.0f)), Px(75.0f), Hex(0xFFFFFF, 15), 64);
    DrawIcon(Icon::kPlus, ImVec2(cx - Px(30.0f), cy + Px(45.0f)), 60.0f, ink::kWarm, 2.0f);
    cy += Px(150.0f + 16.0f);
    LabelCenter(kCreate, cx, cy, col::kText, Ellipsize(kCreate, t_.create_profile, width - Px(30.0f)));
    cy += LineHeight(kCreate) + Px(16.0f + 18.0f);
    const float key = KeyWidth(PadButton::kY, KeyStyle::kHint);
    const float line = key + Px(8.0f) + MeasureText(kNew, t_.new_player).x;
    DrawKey(PadButton::kY, cx - line * 0.5f, cy, KeyStyle::kHint);
    LabelMid(kNew, cx - line * 0.5f + key + Px(8.0f), cy, ink::kWarmQuiet, t_.new_player);
    if (state.pressed) {
      OpenProfileCreate();
    }
  }
  y += height + Px(44.0f);

  // The chosen card's actions: See my profile (A) and Edit profile (X) for the current one; Use another's (A).
  const profiles::Profile* selected = store_.Find(profiles_selected_);
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
  ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
  const PillSpec main = MainPill(PadButton::kA);
  if (selected && current && selected->id == current->id) {
    const PillSpec edit = SoftPill(PadButton::kX);
    const float see_width = PillWidth(main, t_.see_my_profile);
    const float total = see_width + Px(16.0f) + PillWidth(edit, t_.edit_profile);
    if (PillButton("##see", ImVec2(center - total * 0.5f, y), main, t_.see_my_profile).pressed) {
      profile_tab_ = 0;
      Navigate(Page::kProfile, false);
    }
    const bool edit_pressed = PillButton("##edit", ImVec2(center - total * 0.5f + see_width + Px(16.0f), y), edit,
                                         t_.edit_profile, !store_.read_only)
                                  .pressed;
    if (edit_pressed || (!popup && !store_.read_only && Pressed(PadButton::kX))) {
      OpenProfileEdit();
    }
  } else if (selected) {
    char use[128];
    std::snprintf(use, sizeof(use), t_.use_profile_of, selected->name.c_str());
    if (PillButton("##use", ImVec2(center - PillWidth(main, use) * 0.5f, y), main, use).pressed) {
      SwitchProfile(selected->id);
    }
  }
  ImGui::PopItemFlag();
  if (!popup && !store_.read_only && Pressed(PadButton::kY)) {
    OpenProfileCreate();
  }
  y += Px(52.0f + 22.0f);

  // The notes: a newer launcher's profiles, and who shares them.
  constexpr Type kNote{Font::kUiRegular, 16};
  auto note = [&](Icon icon, ImU32 color, const char* text) {
    const float note_width = Px(18.0f + 10.0f) + MeasureText(kNote, text).x;
    const float h = LineHeight(kNote);
    DrawIcon(icon, ImVec2(center - note_width * 0.5f, y + h * 0.5f - Px(9.0f)), 18.0f, color, 2.0f);
    DrawLabel(kNote, ImVec2(center - note_width * 0.5f + Px(28.0f), y), color, text);
    y += h + Px(22.0f);
  };
  if (store_.read_only) note(Icon::kLock, ink::kYellow, t_.profiles_newer);
  note(Icon::kInfo, ink::kWarmNote, t_.profiles_shared);
}

}  // namespace launcher
