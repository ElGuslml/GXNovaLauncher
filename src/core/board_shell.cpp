// GXNova's shell (Gustavo's redesign of 2026-12-11): the background, the bar of sections at the top, the hints at the
// bottom, the question before quitting and "Starting the game…". On the 1920 x 1080 board (ui/board.h); the screens not
// redrawn yet keep shell.cpp's.

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "app.h"
#include "game.h"
#include "launcher_version.h"
#include "pages.h"
#include "ui/backdrop.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

namespace {

// A hint's key, the mouse's only: a click on it (`width` pixels, its label too) is its button's press.
bool HintItem(const char* id, PadButton key, float x, float center_y, float width) {
  ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
  ItemState state = Item(id, ImRect(ImVec2(x - Px(6.0f), center_y - Px(22.0f)),
                                    ImVec2(x + width + Px(6.0f), center_y + Px(22.0f))));
  ImGui::PopItemFlag();
  DrawKey(key, x, center_y, KeyStyle::kHint);
  return state.pressed;
}

}  // namespace

void App::Background(ImVec2 size, float dim) {
  const ImRect window = BoardWindow(size);
  FillRect(window, col::kBackground);
  if (!DrawBackdrop(window)) {
    // A game without a picture: its art, cropped around its focus (game.h) where the window's shape cuts it.
    DrawArt(Art::kBackground, window, ImVec2(game::kArtFocusX, game::kArtFocusY));
  }
  // Darker at the left, where the text is, and at the top and the bottom.
  const float w = window.GetWidth();
  const float h = window.GetHeight();
  auto across = [&](float from, float to, float alpha_from, float alpha_to) {
    FillGradient(ImRect(ImVec2(window.Min.x + w * from, window.Min.y), ImVec2(window.Min.x + w * to, window.Max.y)),
                 Fade(col::kBackground, alpha_from), Fade(col::kBackground, alpha_to), false);
  };
  across(0.0f, 0.34f, 0.92f, 0.7f);
  across(0.34f, 0.58f, 0.7f, 0.15f);
  across(0.58f, 0.7f, 0.15f, 0.0f);
  auto down = [&](float from, float to, float alpha_from, float alpha_to) {
    FillGradient(ImRect(ImVec2(window.Min.x, window.Min.y + h * from), ImVec2(window.Max.x, window.Min.y + h * to)),
                 Fade(col::kBackground, alpha_from), Fade(col::kBackground, alpha_to), true);
  };
  down(0.0f, 0.18f, 0.7f, 0.0f);
  down(0.58f, 1.0f, 0.0f, 0.94f);
  if (dim > 0.0f) {
    FillRect(window, Fade(col::kDim, dim));
  }
}

void App::PageBackground(const ImRect& window) {
  FillRect(window, col::kBackground);
  if (!DrawBlurredBackdrop(window)) {
    DrawArt(Art::kBackground, window, ImVec2(game::kArtFocusX, game::kArtFocusY), 0.0f, 0, 0.04f);
  }
}

void App::PageBar(const ImRect& window, float margin, float bottom, bool version) {
  const std::vector<Hint> hints = PageHints();
  const BarPress press = BottomBar(window, hints, margin, bottom, version);
  if (press.pressed) {
    hint_next_ = true;
    hint_key_ = press.key;
  }
}

float App::SupportButton(float right, float cy) {
  constexpr Type kText{Font::kUiSemiBold, 17};
  const float w = Px(18.0f + 20.0f + 10.0f) + MeasureText(kText, t_.support).x + Px(18.0f);
  const ImRect r(ImVec2(right - w, cy - Px(24.0f)), ImVec2(right, cy + Px(24.0f)));
  ItemState state = Item("##support", r);
  header_items_.push_back(ImGui::GetItemID());
  if (!header_focus_) header_focus_ = header_items_.back();
  FillRect(r, col::kGlass, kPill);
  if (state.hovered) FillRect(r, Hex(0xFFFFFF, 20), kPill);
  StrokeRect(r, Hex(0xFFFFFF, state.hovered ? 64 : 20), kPill);
  DrawIcon(Icon::kHeartOpen, ImVec2(r.Min.x + Px(18.0f), cy - Px(10.0f)), 20.0f, ink::kRed, 2.0f);
  LabelMid(kText, r.Min.x + Px(48.0f), cy, ink::kWhite, t_.support);
  if (state.focused) FocusHalo(r, kPill, 3.0f, 3.0f);
  if (state.pressed) Donate();
  return r.Min.x;
}

void App::TopBar(const ImRect& window) {
  const float cy = window.Min.y + Px(76.0f);

  // The sections, between LB and RB, in one pill.
  struct Section {
    const char* label;
    Page page;
  };
  std::vector<Section> sections = {{t_.nav_home, Page::kPlay}};
  if (game::kHasDlcPage) sections.push_back({t_.nav_dlc, Page::kDlc});
  sections.push_back({t_.nav_customize, Page::kModsImport});
  sections.push_back({t_.nav_controls, Page::kControls});
  sections.push_back({t_.nav_settings, Page::kDisplay});
  auto is_active = [&](Page page) {
    return page == Page::kPlay ? page_ == Page::kPlay || page_ == Page::kAchievements
                               : page_ != Page::kPlay && page_ != Page::kAchievements && OnTab(page);
  };
  constexpr Type kActive{Font::kUiBold, 18};
  constexpr Type kOther{Font::kUiSemiBold, 18};
  const float lb = KeyWidth(PadButton::kLB, KeyStyle::kBumper);
  const float rb = KeyWidth(PadButton::kRB, KeyStyle::kBumper);
  std::vector<float> widths;
  float width = Px(13.0f) + lb + Px(8.0f) + Px(4.0f) + Px(8.0f) + rb + Px(13.0f);
  for (const Section& section : sections) {
    const bool active = is_active(section.page);
    widths.push_back(MeasureText(active ? kActive : kOther, section.label).x + Px(active ? 48.0f : 44.0f));
    width += Px(4.0f) + widths.back();
  }
  const float left = window.Min.x + Px(72.0f);
  ImRect nav(ImVec2(left, cy - Px(31.0f)), ImVec2(left + width, cy + Px(31.0f)));
  FillRect(nav, col::kGlass, kPill);
  StrokeRect(nav, Hex(0xFFFFFF, 20), kPill);
  float x = nav.Min.x + Px(13.0f);
  DrawKey(PadButton::kLB, x, cy, KeyStyle::kBumper);
  x += lb + Px(8.0f);
  for (size_t i = 0; i < sections.size(); ++i) {
    const Section& section = sections[i];
    const bool active = is_active(section.page);
    x += Px(4.0f);
    ImRect tab(ImVec2(x, cy - Px(24.0f)), ImVec2(x + widths[i], cy + Px(24.0f)));
    ItemState state;
    // Home always (from Achievements and the profile's pages); the other sections are not redrawn yet: they open with
    // --launcher_old_pages only.
    if (IsBoardPage(section.page) || old_pages_) {
      ImGui::PushID(int(i));
      state = Item("##section", tab);
      header_items_.push_back(ImGui::GetItemID());
      if (active) header_focus_ = header_items_.back();
      ImGui::PopID();
      // Settings opens on its section shown last (General first).
      if (state.pressed) Navigate(section.page == Page::kDisplay ? settings_last_ : section.page, PressedByNav());
    }
    if (active) {
      FillRect(tab, ink::kWhite, kPill);
    } else if (state.hovered) {
      FillRect(tab, Hex(0xFFFFFF, 20), kPill);
    }
    LabelMid(active ? kActive : kOther, tab.Min.x + Px(active ? 24.0f : 22.0f), cy,
            active ? ink::kOnWhite : state.hovered ? ink::kWhite : ink::kTab, section.label);
    // Something new in the DLC tab (an imported game to import again, downloaded songs that lack something).
    if (section.page == Page::kDlc && !installing_ &&
        (module_->PageBadge(Page::kDlcImport) > 0 || module_->PageBadge(Page::kDlc) > 0)) {
      ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(tab.Max.x - Px(12.0f), tab.Min.y + Px(12.0f)), Px(4.5f),
                                                  col::kAccent);
    }
    if (state.focused) FocusHalo(tab, kPill, 3.0f, 3.0f);
    x = tab.Max.x;
  }
  DrawKey(PadButton::kRB, x + Px(12.0f), cy, KeyStyle::kBumper);

  // Right: the profile's avatar, Support and the connected controller, 14 apart.
  ImDrawList* draw = ImGui::GetWindowDrawList();
  x = window.Max.x - Px(72.0f);
  constexpr float kAvatar = 56.0f;
  if (const profiles::Profile* profile = installing_ ? nullptr : store_.Current()) {
    ImRect avatar(ImVec2(x - Px(kAvatar), cy - Px(kAvatar * 0.5f)), ImVec2(x, cy + Px(kAvatar * 0.5f)));
    ItemState state = Item("##avatar", avatar);
    header_items_.push_back(ImGui::GetItemID());
    if (state.pressed) {
      profiles_selected_ = profile->id;
      Navigate(Page::kProfiles, PressedByNav());
    }
    // On the profile's pages it is what is open: a light ring around it.
    const bool open = TabOf(page_) == Page::kCount;
    if (open) header_focus_ = header_items_.back();
    if (state.hovered && !open) draw->AddCircleFilled(avatar.GetCenter(), Px(kAvatar * 0.5f + 4.0f), Hex(0xFFFFFF, 31), 64);
    if (open && !state.focused) DrawHalo(avatar, kPill, 3.0f, 3.0f);
    DrawAvatar(avatar.Min, kAvatar, profile->avatar, AvatarTexture(*profile), profile->color);
    if (state.focused) FocusHalo(avatar, kPill, 3.0f, 3.0f);
    x = avatar.Min.x - Px(14.0f);
  }
  constexpr Type kText{Font::kUiSemiBold, 17};
  x = SupportButton(x, cy) - Px(14.0f);
  {
    const Device device = ConnectedDevice();
    const char* names[] = {t_.device_keyboard, t_.device_guitar, t_.device_drums, t_.device_gamepad};
    const char* name = names[device.kind];
    const float w = Px(18.0f + 10.0f + 10.0f) + MeasureText(kText, name).x + Px(18.0f);
    ImRect r(ImVec2(x - w, cy - Px(24.0f)), ImVec2(x, cy + Px(24.0f)));
    ItemState state;
    state = Item("##device", r);
    if (state.pressed) Navigate(Page::kControls, PressedByNav());
    FillRect(r, col::kGlass, kPill);
    StrokeRect(r, Hex(0xFFFFFF, state.hovered ? 64 : 20), kPill);
    draw->AddCircleFilled(ImVec2(r.Min.x + Px(23.0f), cy), Px(5.0f), device.connected ? ink::kGreen : ink::kFaint, 24);
    LabelMid(kText, r.Min.x + Px(38.0f), cy, col::kText, name);
    if (state.focused) FocusHalo(r, kPill, 3.0f, 3.0f);
  }
}

App::BarPress App::BottomBar(const ImRect& window, std::span<const Hint> hints, float margin, float bottom,
                             bool version) {
  BarPress press;
  const float cy = window.Max.y - Px(bottom) - Px(18.0f);
  if (version) {
    constexpr Type kVersionType{Font::kMono, 15, 0.08f};
    LabelMid(kVersionType, window.Min.x + Px(margin), cy, ink::kFaint, "GXNOVA v" RECOMP_LAUNCHER_VERSION_STR);
  }
  constexpr Type kText{Font::kUiSemiBold, 18};
  const float gap = Px(10.0f);
  const float lb = KeyWidth(PadButton::kLB, KeyStyle::kHint);
  const float rb = KeyWidth(PadButton::kRB, KeyStyle::kHint);
  auto key_width = [&](HintKey key) {
    return key == HintKey::kBumpers  ? lb + gap + rb
           : key == HintKey::kArrows ? ArrowsWidth()
           : key == HintKey::kUpDown ? Px(32.0f)
                                     : KeyWidth(PadButton(int(key)), KeyStyle::kHint);
  };
  float width = 0.0f;
  for (size_t i = 0; i < hints.size(); ++i) {
    width += key_width(hints[i].key) + gap + MeasureText(kText, hints[i].label).x;
    if (i + 1 < hints.size()) width += Px(32.0f);
  }
  float x = window.Max.x - Px(margin) - width;
  for (size_t i = 0; i < hints.size(); ++i) {
    const Hint& hint = hints[i];
    const float label = MeasureText(kText, hint.label).x;
    ImGui::PushID(int(i));
    if (hint.key == HintKey::kBumpers) {
      if (HintItem("##lb", PadButton::kLB, x, cy, lb - Px(8.0f))) press = {true, HintKey::kLB};
      if (HintItem("##rb", PadButton::kRB, x + lb + gap, cy, rb + gap + label)) press = {true, HintKey::kRB};
    } else if (hint.key == HintKey::kArrows) {
      DrawArrows(x, cy);
    } else if (hint.key == HintKey::kUpDown) {
      DrawUpDown(x, cy);
    } else if (HintItem("##hint", PadButton(int(hint.key)), x, cy, key_width(hint.key) + gap + label)) {
      press = {true, hint.key};
    }
    ImGui::PopID();
    x += key_width(hint.key) + gap;
    LabelMid(kText, x, cy, ink::kSoft, hint.label);
    x += label + Px(32.0f);
  }
  return press;
}

void App::ConfirmWindow(ImVec2 size) {
  if (!confirm_.open) {
    return;
  }
  constexpr const char* kPopup = "##confirm";
  // The press that asked (B, Escape, A on a button) is still down this frame: the dialog's own keys from the next.
  const bool first = !confirm_.opened;
  if (first) {
    ImGui::OpenPopup(kPopup);
  }
  ImGui::SetNextWindowPos(ImGui::GetMainViewport()->Pos);
  ImGui::SetNextWindowSize(size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, IM_COL32(0, 0, 0, 0));
  if (ImGui::BeginPopupModal(kPopup, nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoBackground)) {
    Board board(size);
    const ImRect window = BoardWindow(size);
    FillRect(window, col::kVeil);
    constexpr Type kTitle{Font::kTitle, 36, -0.02f};
    constexpr Type kText{Font::kUiRegular, 20};
    const float padding = Px(53.0f);
    const float inner = Px(800.0f) - padding * 2.0f;
    const float title_height = DrawParagraph(kTitle, ImVec2(0, 0), inner, 1.2f, 0, confirm_.title, false);
    const float text_height =
        confirm_.text.empty() ? 0.0f : DrawParagraph(kText, ImVec2(0, 0), inner, 1.5f, 0, confirm_.text, false);
    const float buttons_height = confirm_.buttons > 0 ? Px(36.0f + 68.0f + 45.0f) : Px(49.0f);
    const float height = Px(49.0f + 72.0f + 26.0f) + title_height + (text_height > 0.0f ? Px(14.0f) + text_height : 0.0f) +
                         buttons_height;
    const ImVec2 middle = window.GetCenter();
    ImRect card(Snap(ImVec2(middle.x - Px(400.0f), middle.y - height * 0.5f)),
                Snap(ImVec2(middle.x + Px(400.0f), middle.y + height * 0.5f)));
    DrawShadow(card, 28.0f, 40.0f, 120.0f, Hex(0x000000, 179));
    // Not the design's #0B0B0C: over the picture that gives #0D0B0C, which something outside the launcher turns black on
    // some PCs (palette.h, kGhostFill).
    FillRect(card, Hex(0x0F0C0D, 247), 28.0f);
    StrokeRect(card, Hex(0xFFFFFF, 31), 28.0f);
    float y = card.Min.y + Px(49.0f);
    const ImVec2 disc(middle.x, y + Px(36.0f));
    ImGui::GetWindowDrawList()->AddCircleFilled(disc, Px(36.0f), Fade(col::kAccent, 0.16f), 64);
    if (confirm_.busy) {
      const float start = float(ImGui::GetTime()) * 5.0f;
      ImGui::GetWindowDrawList()->PathArcTo(disc, Px(17.0f), start, start + 4.7f, 32);
      ImGui::GetWindowDrawList()->PathStroke(col::kAccent, ImDrawFlags_None, Px(3.0f));
    } else {
      DrawIcon(confirm_.icon, ImVec2(disc.x - Px(17.0f), disc.y - Px(17.0f)), 34.0f, col::kAccent, 2.0f);
    }
    y += Px(72.0f + 26.0f);
    y += DrawParagraph(kTitle, ImVec2(card.Min.x + padding, y), inner, 1.2f, col::kText, confirm_.title, true, 0.5f);
    if (text_height > 0.0f) {
      y += Px(14.0f);
      y += DrawParagraph(kText, ImVec2(card.Min.x + padding, y), inner, 1.5f, Hex(0xCFC4BE), confirm_.text, true, 0.5f);
    }
    y += Px(36.0f);
    // No buttons: a step that runs; its owner changes or closes the dialog. The veil and the keys do nothing meanwhile.
    if (confirm_.buttons <= 0) {
      confirm_.opened = true;
      ImGui::EndPopup();
      ImGui::PopStyleColor();
      ImGui::PopStyleVar(3);
      return;
    }
    const bool with_cancel = confirm_.buttons >= 2;
    PillSpec cancel_spec;
    cancel_spec.has_key = true;
    cancel_spec.key = PadButton::kB;
    PillSpec accept_spec;
    accept_spec.look = PillLook::kPrimary;
    accept_spec.glow = true;
    accept_spec.pad = 32.0f;
    accept_spec.font = 22.0f;
    accept_spec.has_key = true;
    accept_spec.key = PadButton::kA;
    // The main one has the ring while nothing shows the focus (Enter presses it).
    accept_spec.halo = !GImGui->NavCursorVisible;
    const std::string cancel_label = confirm_.cancel_label.empty() ? std::string(t_.cancel) : confirm_.cancel_label;
    const float cancel_width = with_cancel ? PillWidth(cancel_spec, cancel_label) + Px(18.0f) : 0.0f;
    const float accept_width = PillWidth(accept_spec, confirm_.action);
    const float x = middle.x - (cancel_width + accept_width) * 0.5f;
    bool cancel = with_cancel && PillButton("##confirm_cancel", ImVec2(x, y), cancel_spec, cancel_label).pressed;
    if (first && with_cancel) {
      ImGui::SetKeyboardFocusHere();
    }
    bool accept = PillButton("##confirm_action", ImVec2(x + cancel_width, y), accept_spec, confirm_.action).pressed;
    if (first && !with_cancel) {
      ImGui::SetItemDefaultFocus();
    }
    std::vector<Hint> hints = {{HintKey::kA, confirm_.action.c_str()}};
    if (with_cancel) hints.push_back({HintKey::kB, cancel_label.c_str()});
    const BarPress press = BottomBar(window, hints, 72.0f, 30.0f, false);
    if (press.pressed && press.key == HintKey::kA) accept = true;
    if (press.pressed && press.key == HintKey::kB && with_cancel) cancel = true;
    // Enter while nothing shows the focus (the mouse asked): ImGui's own presses the focused button only when it shows.
    if (!GImGui->NavCursorVisible &&
        (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) {
      accept = true;
    }
    // B, Escape, or a click on the veil outside the card (not on the hints): Cancel, where there is one.
    if (with_cancel &&
        (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) ||
         (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !card.Contains(ImGui::GetIO().MousePos) &&
          ImGui::GetIO().MousePos.y < window.Max.y - Px(80.0f)))) {
      cancel = true;
    }
    if (first) accept = cancel = false;
    confirm_.opened = true;
    if (accept || cancel) {
      std::function<void()> action = accept ? std::move(confirm_.accept) : std::move(confirm_.decline);
      confirm_ = ConfirmDialog{};
      ImGui::CloseCurrentPopup();
      if (action) action();
    }
    ImGui::EndPopup();
  }
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(3);
}

void App::StartingOverlay(ImVec2 size) {
  // A window over the page. The launcher has let the controllers go (the game is opening them): the mouse and Escape
  // reach it, and cancel the start (main.cpp).
  Board board(size);
  const ImRect window = BoardWindow(size);
  ImGui::SetNextWindowPos(window.Min);
  ImGui::SetNextWindowSize(size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::Begin("##starting", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing);
  ImGui::PopStyleVar(2);
  ImDrawList* draw = ImGui::GetWindowDrawList();
  draw->AddRectFilled(window.Min, window.Max, Fade(col::kBackground, 0.85f));
  // The keyboard's key for Cancel, whatever the player used: the controllers are the game's already.
  SetGlyphStyle(GlyphStyle::kKeyboard);
  constexpr Type kText{Font::kTitle, 40, -0.02f};
  const float text_height = LineHeight(kText);
  const ImVec2 middle = window.GetCenter();
  float y = middle.y - (Px(96.0f + 30.0f) + text_height + Px(30.0f + 68.0f)) * 0.5f;
  // A turning ring.
  constexpr float kPi = 3.14159265f;
  const float radius = Px(48.0f - 3.5f);
  const ImVec2 center(middle.x, y + Px(48.0f));
  draw->AddCircle(center, radius, Hex(0xFFFFFF, 36), 96, Px(7.0f));
  const float start = float(std::fmod(ImGui::GetTime() / 0.9, 1.0)) * kPi * 2.0f - kPi * 0.75f;
  draw->PathArcTo(center, radius, start, start + kPi * 0.5f, 32);
  draw->PathStroke(col::kAccent, ImDrawFlags_None, Px(7.0f));
  y += Px(96.0f + 30.0f);
  DrawLabel(kText, ImVec2(middle.x - MeasureText(kText, t_.starting_game).x * 0.5f, y), col::kText, t_.starting_game);
  y += text_height + Px(30.0f);
  PillSpec cancel;
  cancel.has_key = true;
  cancel.key = PadButton::kB;
  const float width = PillWidth(cancel, t_.cancel);
  if (PillButton("##cancel_start", ImVec2(middle.x - width * 0.5f, y), cancel, t_.cancel, !cancel_start_).pressed) {
    cancel_start_ = true;
  }
  const Hint hints[] = {{HintKey::kB, t_.cancel}};
  if (BottomBar(window, hints, 72.0f, 30.0f, false).pressed) {
    cancel_start_ = true;
  }
  ui::SetGlyphStyle(glyph_style_, view_label_);
  ImGui::End();
}

}  // namespace launcher
