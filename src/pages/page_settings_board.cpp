// GXNova's Settings (Gustavo's 2026-12-11 design, WoR-Ajustes-*): the sections at the left (General, Display, Graphics,
// Effects, Audio, Updates; LT and RT change them, a dot on Updates while a new version waits), the section's rows in the
// middle, each its value at the right (the chosen row between the accent's arrows, left and right change it; a dot
// where it is not the default, "N changes" over them), and at the right the chosen row's panel: what it does, its
// values (a click picks one), the volume as a bar, why it is locked, what it changes elsewhere, and X to reset it to its
// default. The rows are page_settings.cpp's (SettingsRowsOf), the older pages' too. Every change is saved at once.

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include <imgui_internal.h>

#include "app.h"
#include "game.h"
#include "pages.h"
#include "settings_rows.h"
#include "ui/backdrop.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

namespace {

// The design's columns (dp): the sections at 72, 290 wide; the rows from 402 to the panel's left less 40; the panel
// 550 wide 72 from the right; all from 150 to 90 above the bottom.
constexpr float kTop = 150.0f;
constexpr float kBottom = 90.0f;
constexpr float kSideLeft = 72.0f;
constexpr float kSideWidth = 290.0f;
constexpr float kListLeft = 402.0f;
constexpr float kPanelWidth = 550.0f;
constexpr float kMargin = 72.0f;
constexpr float kPanelGap = 40.0f;

constexpr ImU32 kChipYellow = Hex(0xF5CF5B);
constexpr ImU32 kOnYellow = Hex(0x1A1206);
constexpr ImU32 kPanelText = Hex(0xD8CEC8);
constexpr ImU32 kRowText = Hex(0xE9E1DC);
constexpr ImU32 kChildMark = Hex(0x7F736D);

// A chip of a row's value ("EXPERIMENTAL" on yellow, "RECOMMENDED" on the accent): its width, and drawn with its left
// edge at `x`, centred on `cy`.
constexpr Type kChipType{Font::kMonoBold, 11, 0.1f};
float ChipWidth(const std::string& text) { return MeasureText(kChipType, text).x + Px(14.0f); }
void Chip(float x, float cy, const std::string& text, bool accent) {
  const float h = LineHeight(kChipType) + Px(6.0f);
  ImRect r(ImVec2(x, cy - h * 0.5f), ImVec2(x + ChipWidth(text), cy + h * 0.5f));
  FillRect(r, accent ? col::kAccent : kChipYellow, 6.0f);
  LabelMid(kChipType, x + Px(7.0f), cy, accent ? col::kOnAccent : kOnYellow, text);
}
// An outlined chip ("INFO ONLY", "DEFAULT").
float OutlineChipWidth(const Type& type, const std::string& text, float pad) { return MeasureText(type, text).x + Px(pad * 2.0f); }
void OutlineChip(const Type& type, float x, float cy, const std::string& text, float pad, float rounding, ImU32 border,
                 ImU32 color) {
  const float h = LineHeight(type) + Px(6.0f);
  ImRect r(ImVec2(x, cy - h * 0.5f), ImVec2(x + OutlineChipWidth(type, text, pad), cy + h * 0.5f));
  StrokeRect(r, border, rounding);
  LabelMid(type, x + Px(pad), cy, color, text);
}

// The row's tag (its value's), and whether it is on the accent (recommended) rather than yellow (experimental).
bool TagAccent(const OptionRow& row) {
  return row.tag_accent.empty() || row.tag_accent[size_t(std::clamp(row.index, 0, int(row.tag_accent.size()) - 1))];
}

// A note in the panel (what the row changes elsewhere, a warning, why it is locked): its icon and its text, 17 dp, in a
// tinted box. Returns its height; draws only when `draw`.
float NoteBox(const ImRect& area, float y, Icon icon, ImU32 icon_color, ImU32 fill, ImU32 text_color,
              const std::string& text, bool draw) {
  constexpr Type kText{Font::kUiRegular, 17};
  const float text_x = area.Min.x + Px(18.0f) + Px(20.0f) + Px(12.0f);
  const float width = area.Max.x - Px(18.0f) - text_x;
  const float text_h = DrawParagraph(kText, ImVec2(0, 0), width, 1.4f, 0, text, false);
  const float h = text_h + Px(32.0f);
  if (draw) {
    FillRect(ImRect(ImVec2(area.Min.x, y), ImVec2(area.Max.x, y + h)), fill, 14.0f);
    DrawIcon(icon, ImVec2(area.Min.x + Px(18.0f), y + Px(16.0f) + Px(2.0f)), 20.0f, icon_color, 2.0f);
    DrawParagraph(kText, ImVec2(text_x, y + Px(16.0f)), width, 1.4f, text_color, text);
  }
  return h;
}

}  // namespace

std::vector<App::SettingsSection> App::SettingsSections() const {
  // Effects where the game has screen effects to turn off.
  const bool has_effects = std::any_of(game::kToggles.begin(), game::kToggles.end(), [](const game::Toggle& toggle) {
    return toggle.group == game::ToggleGroup::kScreenEffects;
  });
  std::vector<SettingsSection> sections = {{Page::kGame, t_.nav_general, Icon::kSlidersH},
                                           {Page::kDisplay, t_.nav_display, Icon::kMonitor},
                                           {Page::kGraphics, t_.nav_graphics, Icon::kImage}};
  if (has_effects) sections.push_back({Page::kEffects, t_.nav_effects, Icon::kSparkles});
  sections.push_back({Page::kAudio, t_.nav_audio, Icon::kSpeaker});
  sections.push_back({Page::kSaves, t_.nav_saves, Icon::kDrive});
#ifdef _WIN32  // the releases the launcher updates to are for Windows
  sections.push_back({Page::kUpdates, t_.nav_updates, Icon::kDownload});
#endif
  return sections;
}

void App::SettingsBoard(const ImRect& window) {
  ImGuiContext& g = *GImGui;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  if (page_ == Page::kOnline) page_ = Page::kGame;  // under General here
  // GXNova's Customize tab: the same board, its own sections.
  const bool mods = IsModsPage(page_);
  if (mods) {
    module_->Prepare(page_);
    mods_last_ = page_;
  } else {
    settings_last_ = page_;
  }
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || confirm_.open || info_.open ||
                     text_sheet_.open || game_running_;
  const float top = window.Min.y + Px(kTop);
  const float bottom = window.Max.y - Px(kBottom);

  // --- The sections ---
  const std::vector<SettingsSection> sections = mods ? ModsSections() : SettingsSections();
  {
    // "LT SECTIONS RT".
    const float cy = top + Px(13.0f);
    float x = window.Min.x + Px(kSideLeft + 8.0f);
    DrawKey(PadButton::kLT, x, cy, KeyStyle::kHint);
    x += KeyWidth(PadButton::kLT, KeyStyle::kHint) + Px(10.0f);
    constexpr Type kLabel{Font::kMono, 13, 0.14f};
    const std::string label = Upper(t_.hint_sections);
    LabelMid(kLabel, x, cy, ink::kWarmNote, label);
    x += MeasureText(kLabel, label).x + Px(10.0f);
    DrawKey(PadButton::kRT, x, cy, KeyStyle::kHint);

    float y = top + Px(46.0f);
    // The sections are reachable with the D-pad too (left from the rows, A opens one); LT / RT still step through them.
    side_ids_.clear();
    side_active_id_ = 0;
    for (const SettingsSection& section : sections) {
      const ImRect r(ImVec2(window.Min.x + Px(kSideLeft), y), ImVec2(window.Min.x + Px(kSideLeft + kSideWidth), y + Px(60.0f)));
      ImGui::PushID(int(section.page));
      const ItemState state = Item("##settings_section", r);
      ImGui::PopID();
      const bool on = page_ == section.page;
      side_ids_.push_back(ImGui::GetItemID());
      if (on) side_active_id_ = ImGui::GetItemID();
      if (state.focused) FocusRow(r, 14.0f);
      if (on) {
        FillRect(r, Fade(col::kAccent, 0.16f), 14.0f);
      } else if (state.hovered) {
        FillRect(r, Hex(0xFFFFFF, 10), 14.0f);
      }
      DrawIcon(section.icon, ImVec2(r.Min.x + Px(20.0f), r.GetCenter().y - Px(11.0f)), 22.0f,
               on ? col::kAccent : state.hovered ? col::kText : ink::kWarmQuiet, 1.8f);
      LabelMid(on ? Type{Font::kUiBold, 19} : Type{Font::kUiSemiBold, 19}, r.Min.x + Px(56.0f), r.GetCenter().y,
               on ? col::kText : state.hovered ? col::kText : ink::kWarmQuiet, section.label);
      if (section.page == Page::kUpdates && NewerRelease()) {
        draw->AddCircleFilled(ImVec2(r.Max.x - Px(25.0f), r.GetCenter().y), Px(5.0f), kChipYellow, 24);
      }
      if (state.pressed && !on) Navigate(section.page, GImGui->NavCursorVisible);
      y += Px(66.0f);
    }
    // LT and RT: the section before or after (not while a dialog or a sheet is open).
    if (!popup) {
      const int count = int(sections.size());
      int at = 0;
      while (at < count && sections[size_t(at)].page != page_) ++at;
      int step = ButtonPressed(PadButton::kLT) ? -1 : ButtonPressed(PadButton::kRT) ? 1 : 0;
      if (step && at < count) {
        Navigate(sections[size_t((at + step + count) % count)].page, true);
      }
    }
  }

  // Customize > Packs: a page of its own beside the same sections (page_mod_packs_board.cpp).
  if (page_ == Page::kModsPacks) {
    ModPacksBoard(window);
    SideColumnNav();
    return;
  }
  const float list_left = window.Min.x + Px(kListLeft);
  // Customize > Highway (WoR-Personalizar-Highway): the rows up to 1002, the module's preview at their right and under
  // it a short panel; the gallery over both (Module::BoardOverlay).
  const bool preview = mods && module_->RowsWidth(page_) > 0.0f;
  const ImRect preview_rect(ImVec2(window.Min.x + Px(1044.0f), top), ImVec2(window.Max.x - Px(kMargin), top + Px(600.0f)));
  const ImRect panel = preview ? ImRect(ImVec2(preview_rect.Min.x, preview_rect.Max.y + Px(18.0f)), ImVec2(preview_rect.Max.x, bottom))
                               : ImRect(ImVec2(window.Max.x - Px(kMargin + kPanelWidth), top), ImVec2(window.Max.x - Px(kMargin), bottom));
  const float list_right = preview ? window.Min.x + Px(1002.0f) : panel.Min.x - Px(kPanelGap);
  if (mods && module_->BoardOverlay(page_, ImRect(ImVec2(list_left, top), ImVec2(window.Max.x - Px(kMargin), bottom)))) {
    return;
  }
  // General > Background: its gallery over the rows and the panel.
  if (page_ == Page::kGame && backgrounds_.open) {
    BackgroundsBoard(ImRect(ImVec2(list_left, top), ImVec2(window.Max.x - Px(kMargin), bottom)));
    return;
  }
  // A module off in this mode (gxnova_mode.h: under RecompLauncher, which does it): the section stays, its intro says
  // who does it now, and nothing else is drawn.
  const bool updates_off = page_ == Page::kUpdates && !ModuleOn(gxnova::Module::kUpdates);
  const bool saves_off = page_ == Page::kSaves && !ModuleOn(gxnova::Module::kSaveBackups);
  const char* title = page_ == Page::kModsHighway ? t_.group_highway
                      : page_ == Page::kModsGameplay ? t_.group_gameplay
                      : page_ == Page::kModsTiming ? t_.group_timing
                      : page_ == Page::kModsStage ? t_.group_stage
                      : page_ == Page::kGame       ? t_.nav_general
                      : page_ == Page::kDisplay  ? t_.nav_display
                      : page_ == Page::kGraphics ? t_.nav_graphics
                      : page_ == Page::kEffects  ? t_.nav_effects
                      : page_ == Page::kAudio    ? t_.nav_audio
                      : page_ == Page::kSaves    ? t_.nav_saves
                                                 : t_.nav_updates;
  const char* intro = page_ == Page::kModsHighway ? t_.gx_intro_highway
                      : page_ == Page::kModsGameplay ? t_.gx_intro_gameplay
                      : page_ == Page::kModsTiming ? t_.gx_intro_timing
                      : page_ == Page::kModsStage ? t_.gx_intro_stage
                      : page_ == Page::kGame       ? t_.board_intro_general
                      : page_ == Page::kDisplay  ? t_.settings_intro_display
                      : page_ == Page::kGraphics ? t_.settings_intro_graphics
                      : page_ == Page::kEffects  ? t_.board_intro_effects
                      : page_ == Page::kAudio    ? t_.board_intro_audio
                      : page_ == Page::kSaves    ? (saves_off ? t_.gx_saves_by_recomplauncher : t_.board_intro_saves)
                                                 : (updates_off ? t_.gx_updates_by_recomplauncher
                                                                : t_.board_intro_updates);

  // --- The rows, and the defaults' (a reset's values, the changes' count) ---
  Options& o = settings_.o;
  std::vector<OptionRow> rows;
  const bool own_board = page_ == Page::kUpdates || page_ == Page::kSaves;
  if (!own_board) SettingsRowsOf(page_, o, rows);
  std::vector<int> defaults(rows.size(), -1);
  {
    Options d = o;
    ResetDisplay(d);
    ResetGraphics(d);
    d.native = d.native && settings_.has_vulkan && game::kHasNativeXRenderer;
    ResetEffects(d);
    ResetAudio(d);
    ResetGame(d);
    ResetOnline(d);
    ResetModsHighway(d);
    ResetModsGameplay(d);
    ResetModsTiming(d);
    ResetModsStage(d);
    ResetModsSound(d);
    ResetModsTools(d);
    d.ui_glyphs = 0;
    std::vector<OptionRow> default_rows;
    if (!own_board) SettingsRowsOf(page_, d, default_rows);
    for (size_t i = 0; i < rows.size(); ++i) {
      if (rows[i].default_index >= 0) {
        defaults[i] = rows[i].default_index;
        continue;
      }
      for (const OptionRow& dr : default_rows) {
        if (dr.id != rows[i].id || dr.values.empty()) continue;
        const std::string& text = dr.values[size_t(std::clamp(dr.index, 0, int(dr.values.size()) - 1))];
        for (size_t v = 0; v < rows[i].values.size(); ++v) {
          if (rows[i].values[v] == text) defaults[i] = int(v);
        }
        break;
      }
    }
  }
  // Whether a row's value can change here, and whether it differs from its default.
  auto changeable = [&](const OptionRow& row) {
    return !row.locked && !row.info && !row.activate && !row.fold && row.values.size() > 1;
  };
  auto modified = [&](size_t i) { return changeable(rows[i]) && defaults[i] >= 0 && rows[i].index != defaults[i]; };
  int changes = 0;
  for (size_t i = 0; i < rows.size(); ++i) changes += modified(i) ? 1 : 0;

  // --- The title, its intro and the changes ---
  constexpr Type kTitleType{Font::kTitle, 44, -0.02f};
  constexpr Type kIntro{Font::kUiRegular, 20};
  constexpr Type kChanges{Font::kUiRegular, 16};
  DrawLabel(kTitleType, ImVec2(list_left, top), col::kText, title, Px(44.0f * 1.1f));
  float header_bottom = top + Px(44.0f * 1.1f + 8.0f);
  {
    char count[64];
    if (changes == 0) {
      std::snprintf(count, sizeof(count), "%s", t_.changes_none);
    } else if (changes == 1) {
      std::snprintf(count, sizeof(count), "%s", t_.changes_one);
    } else {
      std::snprintf(count, sizeof(count), t_.changes_many, changes);
    }
    const bool updates = own_board;
    const float count_width = updates ? 0.0f : MeasureText(kChanges, count).x + Px(16.0f);
    const float intro_width = list_right - list_left - count_width - Px(24.0f);
    header_bottom += DrawParagraph(kIntro, ImVec2(list_left, header_bottom), intro_width, 1.4f, ink::kWarmQuiet, intro);
    if (!updates) {
      const float cy = header_bottom - Px(4.0f) - LineHeight(kChanges) * 0.5f;
      const float x = list_right - MeasureText(kChanges, count).x;
      draw->AddCircleFilled(ImVec2(x - Px(12.0f), cy), Px(4.0f), changes ? col::kAccent : ink::kWarmOff, 16);
      LabelMid(kChanges, x, cy, ink::kWarmQuiet, count);
    }
  }

  if (updates_off || saves_off) {
    // Saves under RecompLauncher: the data of a folder played standalone before, brought in (data_import.h).
    if (saves_off && ModuleOn(gxnova::Module::kDataMove) && data_found_.Any()) {
      const float y = header_bottom + Px(28.0f);
      if (PillButton("##data_import", ImVec2(list_left, y), MainPill(PadButton::kA, 56.0f, 18.0f), t_.gx_data_button)
              .pressed) {
        OfferDataImport(false);
      }
    }
    SideColumnNav();
    return;
  }
  // Settings > Updates: its own card and rows (page_updates.cpp).
  if (page_ == Page::kUpdates) {
    UpdatesBoard(window, ImRect(ImVec2(list_left, header_bottom), ImVec2(list_right, bottom)), panel);
    SideColumnNav();
    return;
  }
  // Settings > Saves: its own cards and rows (page_saves.cpp).
  if (page_ == Page::kSaves) {
    SavesBoard(window, ImRect(ImVec2(list_left, header_bottom), ImVec2(list_right, bottom)), panel);
    SideColumnNav();
    return;
  }

  // --- The rows ---
  // The chosen one: the controller's focus, the mouse's, or the last one (by its id, as rows come and go).
  std::string& chosen_id = settings_board_row_[size_t(int(page_)) % std::size(settings_board_row_)];
  int selected = 0;
  for (size_t i = 0; i < rows.size(); ++i) {
    if (rows[i].id == chosen_id) selected = int(i);
  }
  const ImRect area(ImVec2(list_left, header_bottom + Px(22.0f)), ImVec2(list_right + Px(16.0f), bottom));
  BeginScroll("##settings_board_rows", area);
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const float row_left = origin.x + Px(2.0f);
  const float row_right = origin.x + (list_right - list_left) - Px(2.0f);
  float y = origin.y + Px(2.0f);
  std::vector<std::array<ImGuiID, 2>> row_ids;
  std::vector<ImGuiID> ids(rows.size(), 0);
  std::vector<std::string> kickers(rows.size());
  bool changed = false;
  const bool mouse_moved = mouse_moved_frame_ >= ImGui::GetFrameCount() - 1 &&
                           (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f);
  std::string group;
  std::string parent;
  auto step = [&](int i, int delta) {
    OptionRow& row = rows[size_t(i)];
    if (!changeable(row)) return;
    const int count = int(row.values.size());
    row.index = row.slider ? std::clamp(row.index + delta, 0, count - 1) : (row.index + delta + count) % count;
    row.apply(row.index);
    changed = true;
  };
  constexpr Type kGroup{Font::kMonoBold, 13, 0.16f};
  constexpr Type kGroupNote{Font::kMonoMedium, 13, 0.06f};
  constexpr Type kLabelIdle{Font::kUiSemiBold, 20};
  constexpr Type kLabelOn{Font::kUiBold, 20};
  constexpr Type kValueIdle{Font::kUiSemiBold, 18};
  constexpr Type kValueOn{Font::kUiBold, 19};
  constexpr Type kNote{Font::kUiRegular, 16};
  constexpr Type kInfoChip{Font::kMono, 12, 0.1f};
  for (int i = 0; i < int(rows.size()); ++i) {
    OptionRow& row = rows[size_t(i)];
    if (!row.group.empty()) {
      group = row.group;
      const float cy = y + Px(18.0f) + LineHeight(kGroup) * 0.5f;
      const std::string name = Upper(row.group);
      LabelMid(kGroup, row_left + Px(20.0f), cy, ink::kWarmNote, name);
      if (!row.group_note.empty()) {
        LabelMid(kGroupNote, row_left + Px(20.0f) + MeasureText(kGroup, name).x + Px(12.0f), cy, ink::kWarmOff,
                 row.group_note);
      }
      y += Px(18.0f) + LineHeight(kGroup) + Px(8.0f) + Px(4.0f);
    }
    if (!row.child) parent = row.title;
    // The panel's kicker: the group, and why the row is as it is.
    {
      std::string kicker = Upper(group.empty() ? std::string(title) : group);
      if (row.info) {
        kicker += " \xC2\xB7 " + Upper(t_.info_only);
      } else if (row.locked) {
        kicker += " \xC2\xB7 " + Upper(t_.locked_word);
      } else if (row.child) {
        char depends[160];
        std::snprintf(depends, sizeof(depends), t_.depends_on, parent.c_str());
        kicker += " \xC2\xB7 " + Upper(depends);
      }
      kickers[size_t(i)] = kicker;
    }

    const ImRect r(ImVec2(row_left, y), ImVec2(row_right, y + Px(58.0f)));
    ImGui::PushID(row.id.c_str());
    ImGui::SetNextItemAllowOverlap();
    const ItemState state = Item("##row", r);
    const ImGuiID id = ImGui::GetItemID();
    ids[size_t(i)] = id;
    row_ids.push_back({id, id});
    // Chosen: the controller's focus here, or the mouse moving over it.
    if (g.NavId == id) selected = i;
    if (state.hovered && mouse_moved && selected != i) {
      selected = i;
      RequestFocus(id, false);
    }
    const bool on = selected == i;
    // A row's value is changed after A (Gustavo, 2026-12-11): A starts it, then left and right (the D-pad or a stick)
    // step it and up and down stay, until A or B (App::Frame). Without it left and right do nothing.
    const bool editing = changeable(row) && RowEditing(id);
    if (state.pressed) {
      selected = i;
      if (row.fold) {
        // A group that folds (Customize > Stage's venues): A or a click opens or closes it.
        row.fold();
      } else if (row.activate) {
        row.activate();
      } else if (PressedByNav() && changeable(row)) {
        SetRowEditing(editing ? 0 : id);
      }
    }
    // X on a group that folds, chosen: all its rows on, or off when all are (the footer's hint).
    if (row.fold && on && !popup && Pressed(PadButton::kX)) {
      row.index = row.index == 0 ? 1 : 0;
      row.apply(row.index);
      changed = true;
    }
    if (g.NavId == id && g.NavMoveSubmitted) {
      if (g.NavMoveDir == ImGuiDir_Left || g.NavMoveDir == ImGuiDir_Right) {
        // Not changing the row: left goes on to the sections (SideColumnNav below), right stays.
        if (editing) step(i, g.NavMoveDir == ImGuiDir_Left ? -1 : 1);
        if (editing || g.NavMoveDir == ImGuiDir_Right) ImGui::NavMoveRequestCancel();
      } else if (editing) {
        ImGui::NavMoveRequestCancel();
      }
    }

    if (on && editing) {
      DrawShadow(r, 14.0f, 10.0f, 30.0f, Fade(col::kAccent, 0.15f));
      FillRect(r, Fade(col::kAccent, 0.14f), 14.0f);
      StrokeRect(r, col::kAccent, 14.0f, 2.0f);
    } else if (on) {
      FillRect(r, Hex(0xFFFFFF, 14), 14.0f);
      // The ring only while the focus is on the row (or the mouse drives it), not once it moved to the sections.
      if (state.focused || !g.NavCursorVisible) StrokeRect(r, Hex(0xFFFFFF, 220), 14.0f, 2.0f);
    } else if (state.hovered) {
      FillRect(r, Hex(0xFFFFFF, 8), 14.0f);
    }
    const float cy = r.GetCenter().y;
    float label_x = r.Min.x + Px(20.0f);
    if (row.fold) {
      // A group that folds: its chevron before its title.
      DrawIcon(row.open ? Icon::kChevronDown : Icon::kChevronRight, ImVec2(label_x, cy - Px(10.0f)), 20.0f,
               on ? col::kText : ink::kWarmQuiet, 2.0f);
      label_x += Px(20.0f + 12.0f);
    }
    if (row.child) {
      constexpr Type kMark{Font::kMono, 18};
      LabelMid(kMark, label_x + Px(18.0f), cy, on ? ink::kWarmNote : kChildMark, "\xE2\x94\x94");
      label_x += Px(18.0f + 20.0f + 12.0f);
    }

    // The value at the right, then the label in what it leaves.
    float x = r.Max.x - Px(20.0f);
    const std::string tag = row.Tag();
    if (row.info) {
      const Type value_type{on ? Font::kMonoMedium : Font::kMono, 18};
      const std::string value = Ellipsize(value_type, row.Value(), r.GetWidth() * 0.4f);
      x -= MeasureText(value_type, value).x;
      LabelMid(value_type, x, cy, on ? col::kText : ink::kWarmQuiet, value);
      const std::string chip = Upper(t_.info_only);
      x -= Px(12.0f) + OutlineChipWidth(kInfoChip, chip, 7.0f);
      OutlineChip(kInfoChip, x, cy, chip, 7.0f, 6.0f, Hex(0xFFFFFF, on ? 51 : 41), ink::kWarmNote);
    } else if (row.locked) {
      const std::string value = Ellipsize(Type{Font::kUiSemiBold, 18}, row.Value(), r.GetWidth() * 0.35f);
      const ImU32 note_color = on ? ink::kWarmNote : ink::kWarmOff;
      x -= MeasureText(Type{Font::kUiSemiBold, 18}, value).x;
      LabelMid(Type{Font::kUiSemiBold, 18}, x, cy, note_color, value);
      if (!row.lock_note.empty()) {
        x -= Px(10.0f) + MeasureText(kNote, row.lock_note).x;
        LabelMid(kNote, x, cy, note_color, row.lock_note);
      }
      x -= Px(10.0f) + Px(18.0f);
      DrawIcon(Icon::kLock, ImVec2(x, cy - Px(9.0f)), 18.0f, note_color, 2.0f);
    } else {
      const Type& value_type = on ? kValueOn : kValueIdle;
      const float gap = Px(on ? 14.0f : 12.0f);
      // The arrows: the accent's while the row is changed, faint for the mouse's clicks otherwise.
      const bool arrows = on && changeable(row) && (editing || !g.NavCursorVisible);
      const ImU32 arrow_color = editing ? col::kAccent : Hex(0xFFFFFF, 150);
      constexpr Type kArrow{Font::kUiBold, 22};
      if (arrows) {
        // "‹ value ›": each arrow a step, by its own click.
        const float aw = MeasureText(kArrow, "\xE2\x80\xBA").x;
        ImRect next(ImVec2(x - aw - Px(6.0f), cy - Px(18.0f)), ImVec2(x + Px(6.0f), cy + Px(18.0f)));
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        if (Item("##next", next).pressed) step(i, 1);
        ImGui::PopItemFlag();
        LabelMid(kArrow, x - aw, cy - Px(1.0f), arrow_color, "\xE2\x80\xBA");
        x -= aw + gap;
      }
      // A group that folds shows how many of its rows are on ("13 of 13 on"), not one value for all of them.
      std::string value = Ellipsize(value_type, row.fold && !row.count.empty() ? row.count : row.Value(),
                                    r.GetWidth() * 0.42f);
      if (row.icon != Icon::kNone) {
        x -= Px(18.0f);
        DrawIcon(row.icon, ImVec2(x, cy - Px(9.0f)), 18.0f, row.icon == Icon::kCheck ? col::kAccent : ink::kWarm, 1.9f);
        x -= Px(10.0f);
      }
      x -= MeasureText(value_type, value).x;
      LabelMid(value_type, x, cy, on ? col::kText : ink::kWarm, value);
      if (arrows) {
        const float aw = MeasureText(kArrow, "\xE2\x80\xB9").x;
        x -= gap + aw;
        ImRect prev(ImVec2(x - Px(6.0f), cy - Px(18.0f)), ImVec2(x + aw + Px(6.0f), cy + Px(18.0f)));
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        if (Item("##prev", prev).pressed) step(i, -1);
        ImGui::PopItemFlag();
        LabelMid(kArrow, x, cy - Px(1.0f), arrow_color, "\xE2\x80\xB9");
      }
      if (modified(size_t(i))) {
        x -= gap + Px(8.0f);
        // On the list's own draw list: clipped with its rows when they scroll under the title.
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(x + Px(4.0f), cy), Px(4.0f), col::kAccent, 16);
      }
      if (row.slider && row.values.size() > 1) {
        x -= gap + Px(140.0f);
        const float fraction = float(row.index) / float(row.values.size() - 1);
        ImRect track(ImVec2(x, cy - Px(3.0f)), ImVec2(x + Px(140.0f), cy + Px(3.0f)));
        FillRect(track, Hex(0xFFFFFF, 36), 3.0f);
        FillRect(ImRect(track.Min, ImVec2(track.Min.x + track.GetWidth() * fraction, track.Max.y)), col::kAccent, 3.0f);
      }
      if (!tag.empty()) {
        const std::string chip = Upper(tag);
        x -= gap + ChipWidth(chip);
        Chip(x, cy, chip, TagAccent(row));
      }
    }
    const Type& label_type = on ? kLabelOn : kLabelIdle;
    LabelMid(label_type, label_x, cy, on ? col::kText : kRowText,
             Ellipsize(label_type, row.title, std::max(Px(60.0f), x - Px(24.0f) - label_x)));
    ImGui::PopID();
    y = r.Max.y + Px(4.0f);
  }
  ImGui::SetCursorScreenPos(origin);
  ImGui::Dummy(ImVec2(row_right - origin.x, y - origin.y + Px(80.0f)));
  ColumnNav(row_ids);
  FadeScrollEnd(window, area);
  EndScroll();
  if (!rows.empty()) {
    selected = std::clamp(selected, 0, int(rows.size()) - 1);
    chosen_id = rows[size_t(selected)].id;
    page_focus_ = ids[size_t(selected)];  // LB/RB onto this tab, LT/RT onto this section: the chosen row
    // The module's rows (Customize > Highway): its gallery and folder list come back to the row, its hints follow it.
    settings_row_focus_ = page_focus_;
    settings_row_id_ = chosen_id;
  }

  // --- Customize > Highway: the preview, and under it a short panel (what the row is; its keys at the right) ---
  if (preview) {
    module_->DrawPanel(page_, preview_rect);
    DrawPanel(panel, 22.0f);
    if (!rows.empty()) {
      const int i = selected;
      OptionRow& row = rows[size_t(i)];
      const ImRect inner(ImVec2(panel.Min.x + Px(30.0f), panel.Min.y + Px(26.0f)),
                         ImVec2(panel.Max.x - Px(30.0f), panel.Max.y - Px(22.0f)));
      const float keys_w = Px(290.0f);
      const float text_w = inner.GetWidth() - keys_w - Px(28.0f);
      constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
      constexpr Type kTitle{Font::kTitle, 28, -0.01f};
      constexpr Type kDesc{Font::kUiRegular, 18};
      float py = inner.Min.y;
      DrawLabel(kKicker, ImVec2(inner.Min.x, py), col::kAccent, Ellipsize(kKicker, kickers[size_t(i)], text_w));
      py += LineHeight(kKicker) + Px(10.0f);
      DrawLabel(kTitle, ImVec2(inner.Min.x, py), col::kText, Ellipsize(kTitle, row.title, text_w));
      py += LineHeight(kTitle) + Px(8.0f);
      // Its help, as many whole sentences as fit (Y has all of it).
      const std::string help = row.Help();
      std::string desc;
      for (size_t at = 0; at < help.size();) {
        size_t end = help.find(". ", at);
        end = end == std::string::npos ? help.size() : end + 1;
        const std::string more = desc + help.substr(at, end - at);
        if (!desc.empty() && DrawParagraph(kDesc, ImVec2(0, 0), text_w, 1.4f, 0, more, false) > inner.Max.y - py) break;
        desc = more;
        at = end;
      }
      draw->PushClipRect(ImVec2(inner.Min.x, py), ImVec2(inner.Min.x + text_w, inner.Max.y), true);
      DrawParagraph(kDesc, ImVec2(inner.Min.x, py), text_w, 1.4f, kPanelText, desc);
      draw->PopClipRect();
      const float kx = inner.Max.x - keys_w;
      FillRect(ImRect(ImVec2(kx - Px(14.0f), inner.Min.y), ImVec2(kx - Px(14.0f) + Snap(Px(1.0f)), inner.Max.y)),
               Hex(0xFFFFFF, 20));
      constexpr Type kKey{Font::kUiSemiBold, 18};
      const bool can_reset = changeable(row) && defaults[size_t(i)] >= 0 && row.index != defaults[size_t(i)];
      const char* action = row.id == "highway_image"    ? t_.gx_open_gallery
                           : row.id == "highway_folder" ? t_.gx_choose_folder
                           : changeable(row)            ? t_.hint_change
                                                        : nullptr;
      float ky = inner.Min.y + Px(26.0f);
      bool reset = false;
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      auto key_line = [&](const char* id, PadButton key, const char* label, bool enabled) {
        const float w = KeyWidth(key, KeyStyle::kHint, 30.0f) + Px(12.0f) + MeasureText(kKey, label).x;
        const ImRect hit(ImVec2(kx + Px(8.0f), ky - Px(19.0f)), ImVec2(kx + Px(18.0f) + w, ky + Px(19.0f)));
        const ItemState state = Item(id, hit, enabled);
        if (state.hovered) FillRect(hit, Hex(0xFFFFFF, 10), 10.0f);
        DrawKey(key, kx + Px(12.0f), ky, enabled ? KeyStyle::kHint : KeyStyle::kOff, 30.0f);
        LabelMid(kKey, kx + Px(12.0f) + KeyWidth(key, KeyStyle::kHint, 30.0f) + Px(12.0f), ky,
                 enabled ? col::kText : ink::kWarmOff, label);
        ky += Px(48.0f);
        return state.pressed;
      };
      if (action && key_line("##panel_a", PadButton::kA, action, true)) {
        if (row.activate) {
          row.activate();
        } else if (changeable(row)) {
          RequestFocus(ids[size_t(i)]);
          SetRowEditing(ids[size_t(i)]);
        }
      }
      if (changeable(row)) reset = key_line("##panel_x", PadButton::kX, t_.hint_reset, can_reset);
      ImGui::PopItemFlag();
      if (defaults[size_t(i)] >= 0 && changeable(row)) {
        constexpr Type kDefault{Font::kUiRegular, 15};
        const std::string text = std::string(t_.gx_default_is) + row.values[size_t(defaults[size_t(i)])];
        LabelMid(kDefault, kx + Px(12.0f), ky - Px(8.0f), ink::kWarmNote, Ellipsize(kDefault, text, keys_w - Px(16.0f)));
      }
      const bool popup_now = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || confirm_.open || info_.open;
      if (can_reset && (reset || (!popup_now && Pressed(PadButton::kX)))) {
        row.index = defaults[size_t(i)];
        row.apply(row.index);
        changed = true;
      }
    }
    if (changed) Changed();
    SideColumnNav();
    return;
  }

  // --- The panel: the chosen row ---
  DrawPanel(panel, 24.0f);
  if (!rows.empty()) {
    const int i = selected;
    OptionRow& row = rows[size_t(i)];
    const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)),
                       ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(30.0f)));
    float py = inner.Min.y;
    constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
    constexpr Type kPanelTitle{Font::kTitle, 30, -0.01f};
    constexpr Type kDesc{Font::kUiRegular, 20};
    constexpr Type kSmallCaps{Font::kMono, 12, 0.16f};
    DrawLabel(kKicker, ImVec2(inner.Min.x, py), col::kAccent, Ellipsize(kKicker, kickers[size_t(i)], inner.GetWidth()));
    py += LineHeight(kKicker) + Px(12.0f);
    py += DrawParagraph(kPanelTitle, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.2f, col::kText, row.title);
    py += Px(14.0f);
    const std::string desc = row.Help();
    py += DrawParagraph(kDesc, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.45f, kPanelText, desc);

    // The reset at the foot.
    const bool can_reset = changeable(row) && defaults[size_t(i)] >= 0 && row.index != defaults[size_t(i)];
    const float foot = inner.Max.y - Px(30.0f) - Px(18.0f);
    bool reset = false;
    if (can_reset) {
      FillRect(ImRect(ImVec2(inner.Min.x, foot), ImVec2(inner.Max.x, foot + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20));
      const float cy = inner.Max.y - Px(15.0f);
      constexpr Type kReset{Font::kUiSemiBold, 17};
      constexpr Type kResetValue{Font::kUiBold, 17};
      const std::string value = row.values[size_t(defaults[size_t(i)])];
      const float key = KeyWidth(PadButton::kX, KeyStyle::kHint, 30.0f);
      const float w = key + Px(10.0f) + MeasureText(kReset, t_.reset_to).x + Px(6.0f) + MeasureText(kResetValue, value).x;
      ImRect hit(ImVec2(inner.Min.x - Px(4.0f), cy - Px(19.0f)), ImVec2(inner.Min.x + w + Px(6.0f), cy + Px(19.0f)));
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      const ItemState state = Item("##reset_row", hit);
      ImGui::PopItemFlag();
      if (state.hovered) FillRect(hit, Hex(0xFFFFFF, 10), 10.0f);
      DrawKey(PadButton::kX, inner.Min.x, cy, KeyStyle::kHint, 30.0f);
      float tx = inner.Min.x + key + Px(10.0f);
      LabelMid(kReset, tx, cy, kPanelText, t_.reset_to);
      tx += MeasureText(kReset, t_.reset_to).x + Px(6.0f);
      LabelMid(kResetValue, tx, cy, col::kText, value);
      reset = state.pressed;
    }
    if (can_reset && (reset || (!popup && Pressed(PadButton::kX)))) {
      row.index = defaults[size_t(i)];
      row.apply(row.index);
      changed = true;
    }
    const float limit = can_reset ? foot - Px(14.0f) : inner.Max.y;

    // What the row is now: why it is locked, what it tells, its bar, or its values.
    if (row.info) {
      py += Px(22.0f);
      constexpr Type kNow{Font::kMono, 12, 0.14f};
      constexpr Type kNowValue{Font::kMonoBold, 22};
      constexpr Type kNowNote{Font::kUiRegular, 16};
      const std::string sub = row.Sub();
      const float note_h = sub.empty() ? 0.0f : DrawParagraph(kNowNote, ImVec2(0, 0), inner.GetWidth() - Px(36.0f), 1.4f, 0, sub, false);
      const float h = Px(18.0f) * 2.0f + LineHeight(kNow) + Px(8.0f) + LineHeight(kNowValue) + (note_h > 0 ? Px(8.0f) + note_h : 0.0f);
      FillRect(ImRect(ImVec2(inner.Min.x, py), ImVec2(inner.Max.x, py + h)), Hex(0xFFFFFF, 13), 14.0f);
      float by = py + Px(18.0f);
      DrawLabel(kNow, ImVec2(inner.Min.x + Px(18.0f), by), ink::kWarmNote, Upper(t_.right_now));
      by += LineHeight(kNow) + Px(8.0f);
      DrawLabel(kNowValue, ImVec2(inner.Min.x + Px(18.0f), by), col::kText,
                Ellipsize(kNowValue, row.Value(), inner.GetWidth() - Px(36.0f)));
      by += LineHeight(kNowValue) + Px(8.0f);
      if (note_h > 0) DrawParagraph(kNowNote, ImVec2(inner.Min.x + Px(18.0f), by), inner.GetWidth() - Px(36.0f), 1.4f, ink::kWarmQuiet, sub);
      py += h;
    } else if (row.locked) {
      py += Px(22.0f);
      py += NoteBox(inner, py, Icon::kLock, ink::kWarmNote, Hex(0xFFFFFF, 13), kPanelText, row.Sub(), true);
    } else if (row.slider && row.values.size() > 1) {
      // The bar: its value large, the steps, the default; a click or a drag on it sets it.
      py += Px(28.0f);
      constexpr Type kBig{Font::kTitle, 34};
      constexpr Type kEnds{Font::kMono, 13};
      const float h = Px(22.0f) * 2.0f + LineHeight(kBig) + Px(14.0f) + Px(12.0f) + Px(14.0f) + LineHeight(kEnds);
      const ImRect box(ImVec2(inner.Min.x, py), ImVec2(inner.Max.x, py + h));
      FillRect(box, Hex(0xFFFFFF, 13), 16.0f);
      float by = box.Min.y + Px(22.0f);
      const std::string big = row.Value();
      DrawLabel(kBig, ImVec2(box.Max.x - Px(22.0f) - MeasureText(kBig, big).x, by), col::kText, big);
      DrawLabel(kSmallCaps, ImVec2(box.Min.x + Px(22.0f), by + LineHeight(kBig) - LineHeight(kSmallCaps) - Px(6.0f)),
                ink::kWarmNote, Upper(t_.slider_steps));
      by += LineHeight(kBig) + Px(14.0f);
      const ImRect track(ImVec2(box.Min.x + Px(22.0f), by), ImVec2(box.Max.x - Px(22.0f), by + Px(12.0f)));
      const int count = int(row.values.size());
      const float fraction = float(row.index) / float(count - 1);
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      const ItemState bar = Item("##slider", ImRect(ImVec2(track.Min.x - Px(14.0f), track.Min.y - Px(10.0f)),
                                                    ImVec2(track.Max.x + Px(14.0f), track.Max.y + Px(10.0f))));
      ImGui::PopItemFlag();
      if (bar.held) {
        const float at = std::clamp((ImGui::GetIO().MousePos.x - track.Min.x) / track.GetWidth(), 0.0f, 1.0f);
        const int index = int(at * float(count - 1) + 0.5f);
        if (index != row.index) {
          row.index = index;
          row.apply(index);
          changed = true;
        }
      }
      FillRect(track, Hex(0xFFFFFF, 36), 6.0f);
      FillRect(ImRect(track.Min, ImVec2(track.Min.x + track.GetWidth() * fraction, track.Max.y)), col::kAccent, 6.0f);
      const ImVec2 knob(track.Min.x + track.GetWidth() * fraction, track.GetCenter().y);
      draw->AddCircleFilled(knob, Px(14.0f), col::kAccent, 32);
      draw->AddCircleFilled(knob, Px(10.0f), col::kText, 32);
      by = track.Max.y + Px(14.0f);
      DrawLabel(kEnds, ImVec2(track.Min.x, by), ink::kWarmNote, row.values.front());
      DrawLabel(kEnds, ImVec2(track.Max.x - MeasureText(kEnds, row.values.back()).x, by), ink::kWarmNote, row.values.back());
      if (defaults[size_t(i)] >= 0) {
        const std::string def = Upper(t_.default_chip) + " " + row.values[size_t(defaults[size_t(i)])];
        DrawLabel(kEnds, ImVec2(track.GetCenter().x - MeasureText(kEnds, def).x * 0.5f, by), ink::kWarmNote, def);
      }
      py = box.Max.y;
    } else if (changeable(row)) {
      // "OPTIONS · ← → TO CHANGE", then the values (a click picks one), as many as fit around the chosen one.
      py += Px(28.0f);
      float x = inner.Min.x;
      const std::string options = Upper(t_.panel_options) + "  \xC2\xB7  ";
      LabelMid(kSmallCaps, x, py + LineHeight(kSmallCaps) * 0.5f, ink::kWarmNote, options);
      x += MeasureText(kSmallCaps, options).x;
      DrawIcon(Icon::kArrowLeft, ImVec2(x, py + LineHeight(kSmallCaps) * 0.5f - Px(6.0f)), 12.0f, ink::kWarmNote, 2.2f);
      DrawIcon(Icon::kArrowRight, ImVec2(x + Px(14.0f), py + LineHeight(kSmallCaps) * 0.5f - Px(6.0f)), 12.0f,
               ink::kWarmNote, 2.2f);
      LabelMid(kSmallCaps, x + Px(34.0f), py + LineHeight(kSmallCaps) * 0.5f, ink::kWarmNote, Upper(t_.panel_to_change));
      py += LineHeight(kSmallCaps) + Px(12.0f);
      // The notes under the values need their room.
      float notes = 0.0f;
      if (!row.affects.empty()) notes += Px(22.0f) + NoteBox(inner, 0, Icon::kInfo, 0, 0, 0, row.affects, false);
      if (!row.warn.empty()) notes += Px(14.0f) + NoteBox(inner, 0, Icon::kWarning, 0, 0, 0, row.warn, false);
      const int count = int(row.values.size());
      // As many as fit above the footer (a long help leaves fewer; ← → still reach the others).
      const int fit = std::max(1, int((limit - notes - py + Px(6.0f)) / Px(54.0f)));
      const int shown = std::min(count, fit);
      const int first = std::clamp(row.index - shown / 2, 0, count - shown);
      constexpr Type kOption{Font::kUiMedium, 18};
      constexpr Type kOptionOn{Font::kUiBold, 18};
      constexpr Type kDefault{Font::kMono, 11, 0.1f};
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      for (int v = first; v < first + shown; ++v) {
        const ImRect r(ImVec2(inner.Min.x, py), ImVec2(inner.Max.x, py + Px(48.0f)));
        ImGui::PushID(v);
        const ItemState state = Item("##option", r);
        ImGui::PopID();
        const bool picked = v == row.index;
        if (picked) {
          FillRect(r, Hex(0xFFFFFF, 18), 12.0f);
        } else if (state.hovered) {
          FillRect(r, Hex(0xFFFFFF, 9), 12.0f);
        }
        const ImVec2 dot(r.Min.x + Px(16.0f) + Px(10.0f), r.GetCenter().y);
        if (picked) {
          draw->AddCircle(dot, Px(7.0f), col::kAccent, 32, Px(6.0f));
        } else {
          draw->AddCircle(dot, Px(9.0f), Hex(0xF2EEE6, 89), 32, Px(2.0f));
        }
        float right = r.Max.x - Px(16.0f);
        if (v == defaults[size_t(i)]) {
          const std::string chip = Upper(t_.default_chip);
          right -= OutlineChipWidth(kDefault, chip, 9.0f);
          OutlineChip(kDefault, right, r.GetCenter().y, chip, 9.0f, kPill, Hex(0xFFFFFF, 51), ink::kWarmQuiet);
          right -= Px(10.0f);
        }
        // A value's tag where it says something the warning under the list does not: "RECOMMENDED", "YOUR SCREEN".
        if (v < int(row.tags.size()) && !row.tags[size_t(v)].empty() && v < int(row.tag_accent.size()) &&
            row.tag_accent[size_t(v)]) {
          const std::string chip = Upper(row.tags[size_t(v)]);
          const bool accent = true;
          right -= ChipWidth(chip);
          Chip(right, r.GetCenter().y, chip, accent);
          right -= Px(10.0f);
        }
        const float text_x = r.Min.x + Px(16.0f + 20.0f + 14.0f);
        LabelMid(picked ? kOptionOn : kOption, text_x, r.GetCenter().y, picked ? col::kText : ink::kWarm,
                 Ellipsize(picked ? kOptionOn : kOption, row.values[size_t(v)], right - text_x - Px(8.0f)));
        if (state.pressed && !picked) {
          row.index = v;
          row.apply(v);
          changed = true;
        }
        py = r.Max.y + Px(6.0f);
      }
      ImGui::PopItemFlag();
      py -= Px(6.0f);
    }
    if (!row.affects.empty() && !row.locked) {
      py += Px(22.0f);
      py += NoteBox(inner, py, Icon::kInfo, col::kAccent, Fade(col::kAccent, 0.1f), kRowText, row.affects, py < limit);
    }
    if (!row.warn.empty() && !row.locked) {
      py += Px(row.affects.empty() ? 22.0f : 14.0f);
      py += NoteBox(inner, py, Icon::kWarning, kChipYellow, Fade(kChipYellow, 0.1f), Hex(0xF1E6C8), row.warn, py < limit);
    }
  }

  SideColumnNav();
  if (changed) {
    // The launcher's language: its texts change from the next frame.
    if (uint32_t language = TextsLanguage(o.launcher_language); language != language_) SetLanguage(language);
    Changed();
  }
}

}  // namespace launcher
