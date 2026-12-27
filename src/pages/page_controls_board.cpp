// GXNova's Controls (Gustavo's 2026-12-11 design, WoR-Controles-Control-lista and WoR-Controles-Guitarra): the devices
// at the left (the controllers, the keyboard, the microphone, Xbox One guitars while GameInput is missing), the chosen
// one's rows in the middle (control_rows.h: each device's page builds them) under its name and "Reset buttons", and at
// the right the chosen row's panel: its buttons or keys (up to two, A assigns the focused one within 6 s, X clears
// it), its values, a sensor's live position and its calibration's steps (10 s each), the microphone's level. Y opens
// the device's tips. Every change is saved at once.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include <imgui_internal.h>

#include "app.h"
#include "controllers.h"
#include "game.h"
#include "pages.h"
#include "ui/backdrop.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

namespace {

// The design's columns (dp): the devices 72 to 392, the rows from 422 to the panel's left less 40, the panel 550
// wide 72 from the right; all from 150 to 90 above the bottom.
constexpr float kTop = 150.0f;
constexpr float kBottom = 90.0f;
constexpr float kDevicesLeft = 72.0f;
constexpr float kDevicesWidth = 320.0f;
constexpr float kListLeft = 422.0f;
constexpr float kPanelWidth = 550.0f;
constexpr float kMargin = 72.0f;
constexpr float kPanelGap = 40.0f;
constexpr float kSlotWidth = 150.0f;
constexpr float kSlotGap = 8.0f;

constexpr ImU32 kPanelText = Hex(0xD8CEC8);
constexpr ImU32 kRowText = Hex(0xE9E1DC);
constexpr ImU32 kChipYellow = Hex(0xF5CF5B);

// A note in the panel (what the row changes elsewhere, why it cannot move): its icon and its text in a tinted box.
// Returns its height; draws only when `draw`.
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

// An outlined chip ("FIXED", "DEFAULT").
float OutlineChipWidth(const Type& type, const std::string& text, float pad) { return MeasureText(type, text).x + Px(pad * 2.0f); }
void OutlineChip(const Type& type, float x, float cy, const std::string& text, float pad, ImU32 border, ImU32 color) {
  const float h = LineHeight(type) + Px(6.0f);
  ImRect r(ImVec2(x, cy - h * 0.5f), ImVec2(x + OutlineChipWidth(type, text, pad), cy + h * 0.5f));
  StrokeRect(r, border, 6.0f);
  LabelMid(type, x + Px(pad), cy, color, text);
}

// A countdown: a ring that empties, the seconds in it.
void CountdownRing(ImVec2 center, float radius_dp, float fraction, int seconds, ImU32 color) {
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const float radius = Px(radius_dp);
  draw->AddCircle(center, radius, Fade(color, 0.25f), 48, Px(2.0f));
  const float start = -IM_PI * 0.5f;
  draw->PathArcTo(center, radius, start, start + IM_PI * 2.0f * std::clamp(fraction, 0.0f, 1.0f), 48);
  draw->PathStroke(color, 0, Px(2.0f));
  const Type type{Font::kMonoBold, std::max(11.0f, radius_dp * 0.75f)};
  const std::string text = std::to_string(seconds);
  LabelMid(type, center.x - MeasureText(type, text).x * 0.5f, center.y, color, text);
}

// A slot's content (a button's label, an icon, or "+" when empty) centred in `r`.
void SlotLabel(const ImRect& r, const ControlSlot& slot, const Type& type, bool dim) {
  ImU32 color = slot.color ? slot.color : col::kText;
  if (dim) color = Fade(color, 0.55f);
  const float icon = slot.icon != Icon::kNone ? Px(18.0f) : 0.0f;
  const float gap = icon > 0.0f && !slot.text.empty() ? Px(6.0f) : 0.0f;
  const std::string text = Ellipsize(type, slot.text, r.GetWidth() - Px(20.0f) - icon - gap);
  const float w = MeasureText(type, text).x + gap + icon;
  const float x = r.GetCenter().x - w * 0.5f;
  LabelMid(type, x, r.GetCenter().y, color, text);
  if (icon > 0.0f) DrawIcon(slot.icon, ImVec2(x + w - icon, r.GetCenter().y - Px(9.0f)), 18.0f, color, 2.0f);
}

// The microphone's level over its three zones (green, yellow from -18 dB, red from -6 dB), the zones drawn faint.
void LevelBar(const ImRect& track, float db) {
  auto at = [&](float value) { return track.Min.x + track.GetWidth() * std::clamp((value + 60.0f) / 60.0f, 0.0f, 1.0f); };
  const float end = at(db);
  struct Zone {
    float from, to;
    ImU32 color;
  };
  const Zone zones[] = {{-60.0f, -18.0f, col::kSuccess}, {-18.0f, -6.0f, col::kGlyphY}, {-6.0f, 0.0f, col::kError}};
  for (int z = 0; z < 3; ++z) {
    const float left = at(zones[z].from);
    const float right = at(zones[z].to);
    const ImDrawFlags corners = z == 0 ? ImDrawFlags_RoundCornersLeft : z == 2 ? ImDrawFlags_RoundCornersRight : ImDrawFlags_RoundCornersNone;
    FillRect(ImRect(ImVec2(left, track.Min.y), ImVec2(right, track.Max.y)), Fade(zones[z].color, 0.22f), 4.0f, corners);
    const float live = std::min(right, end);
    if (live > left) FillRect(ImRect(ImVec2(left, track.Min.y), ImVec2(live, track.Max.y)), zones[z].color, 4.0f, corners);
  }
}

}  // namespace

void App::ControlsBoard(const ImRect& window) {
  ImGuiContext& g = *GImGui;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  using Clock = std::chrono::steady_clock;
  const Clock::time_point now = Clock::now();
  // A button or a key not pressed in time: the assignment ends unchanged (6 s).
  if ((listen_bind_ >= 0 || pad_listen_ >= 0 || song_listen_ >= 0) && now - listen_started_ > kListenTimeout) {
    StopListening();
  }
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || confirm_.open || info_.open ||
                     text_sheet_.open || game_running_;
  const float top = window.Min.y + Px(kTop);
  const float bottom = window.Max.y - Px(kBottom);
  const float listen_left = std::max(0.0f, std::chrono::duration<float>(kListenTimeout - (now - listen_started_)).count());

  // --- The devices ---
  std::vector<ControlDevice> devices = ControlDevices();
  int chosen = 0;
  for (size_t i = 0; i < devices.size(); ++i) {
    if (devices[i].chosen) chosen = int(i);
  }
  const bool focus_rows = controls_focus_mapping_ && g.ActiveId == 0;
  if (focus_rows) controls_focus_mapping_ = false;
  std::vector<ImGuiID> device_ids;
  ImGuiID chosen_device_id = 0;
  {
    const ImRect card(ImVec2(window.Min.x + Px(kDevicesLeft), top),
                      ImVec2(window.Min.x + Px(kDevicesLeft + kDevicesWidth), bottom));
    DrawPanel(card, 24.0f);
    constexpr Type kCaps{Font::kMonoBold, 13, 0.2f};
    DrawLabel(kCaps, ImVec2(card.Min.x + Px(23.0f), card.Min.y + Px(26.0f)), ink::kWarmNote, Upper(t_.devices_title));
    float y = card.Min.y + Px(60.0f);
    constexpr Type kName{Font::kUiSemiBold, 18};
    constexpr Type kStatus{Font::kUiRegular, 15};
    bool separated = false;
    for (size_t i = 0; i < devices.size(); ++i) {
      const ControlDevice& d = devices[i];
      // A hairline between the controllers and the rest.
      if (!separated && d.kind != ControlDevice::Kind::kPad && d.kind != ControlDevice::Kind::kMidi) {
        separated = true;
        if (i > 0) {
          FillRect(ImRect(ImVec2(card.Min.x + Px(20.0f), y + Px(2.0f)), ImVec2(card.Max.x - Px(20.0f), y + Px(2.0f) + Snap(Px(1.0f)))),
                   Hex(0xFFFFFF, 18));
          y += Px(16.0f);
        }
      }
      const ImRect r(ImVec2(card.Min.x + Px(15.0f), y), ImVec2(card.Max.x - Px(15.0f), y + Px(76.0f)));
      ImGui::PushID(int(i) + 1);
      const ItemState state = Item("##device", r);
      ImGui::PopID();
      const ImGuiID id = ImGui::GetItemID();
      device_ids.push_back(id);
      const bool on = int(i) == chosen;
      if (on) chosen_device_id = id;
      if (state.pressed) {
        ChooseControlDevice(d);
        if (d.kind != ControlDevice::Kind::kGameInput) controls_focus_mapping_ = PressedByNav();
      }
      if (on) {
        FillRect(r, Fade(col::kAccent, 0.14f), 14.0f);
        StrokeRect(r, col::kAccent, 14.0f, 2.0f);
      } else {
        FillRect(r, state.hovered ? Hex(0xFFFFFF, 16) : Hex(0xFFFFFF, 9), 14.0f);
      }
      if (state.focused) FocusHalo(r, 14.0f, on ? 5.0f : 3.0f, 2.0f);
      const ImRect tile(ImVec2(r.Min.x + Px(15.0f), r.GetCenter().y - Px(23.0f)), ImVec2(r.Min.x + Px(61.0f), r.GetCenter().y + Px(23.0f)));
      FillRect(tile, on ? col::kAccent : Hex(0xFFFFFF, 16), 10.0f);
      DrawIcon(d.icon, ImVec2(tile.GetCenter().x - Px(12.0f), tile.GetCenter().y - Px(12.0f)), 24.0f,
               on ? col::kOnAccent : ink::kWarm, 1.8f);
      const float tx = tile.Max.x + Px(14.0f);
      const float right = r.Max.x - Px(34.0f);
      const float block = LineHeight(kName) + Px(2.0f) + LineHeight(kStatus);
      const float ty = r.GetCenter().y - block * 0.5f;
      DrawLabel(kName, ImVec2(tx, ty), col::kText, Ellipsize(kName, d.name, right - tx));
      DrawLabel(kStatus, ImVec2(tx, ty + LineHeight(kName) + Px(2.0f)), ink::kWarmQuiet, Ellipsize(kStatus, d.status, right - tx));
      if (d.dot) draw->AddCircleFilled(ImVec2(r.Max.x - Px(20.0f), r.GetCenter().y), Px(5.0f), d.dot, 20);
      y = r.Max.y + Px(8.0f);
    }
    // "Connect another guitar…" at the foot, over a hairline.
    constexpr Type kNote{Font::kUiRegular, 16};
    const float note_w = card.GetWidth() - Px(30.0f + 26.0f);
    const float note_h = DrawParagraph(kNote, ImVec2(0, 0), note_w, 1.4f, 0, t_.connect_more, false);
    const float note_y = card.Max.y - Px(24.0f) - note_h;
    FillRect(ImRect(ImVec2(card.Min.x + Px(15.0f), note_y - Px(20.0f)), ImVec2(card.Max.x - Px(15.0f), note_y - Px(20.0f) + Snap(Px(1.0f)))),
             Hex(0xFFFFFF, 18));
    DrawIcon(Icon::kPlus, ImVec2(card.Min.x + Px(24.0f), note_y + Px(3.0f)), 12.0f, ink::kWarmNote, 2.0f);
    DrawParagraph(kNote, ImVec2(card.Min.x + Px(44.0f), note_y), note_w, 1.4f, ink::kWarmQuiet, t_.connect_more);

    // Up and down through the devices; right chooses the focused one and goes to its rows.
    std::vector<std::array<ImGuiID, 2>> column;
    for (ImGuiID d : device_ids) column.push_back({d, d});
    ColumnNav(column);
    auto focused = std::find(device_ids.begin(), device_ids.end(), g.NavId);
    if (focused != device_ids.end() && g.NavMoveSubmitted && g.NavMoveDir == ImGuiDir_Right) {
      const ControlDevice& d = devices[size_t(focused - device_ids.begin())];
      if (d.kind != ControlDevice::Kind::kGameInput) {
        ChooseControlDevice(d);
        controls_focus_mapping_ = true;
      }
      ImGui::NavMoveRequestCancel();
    }
    page_focus_ = chosen_device_id;
  }
  if (devices.empty()) return;
  const ControlDevice& device = devices[size_t(chosen)];

  // --- The rows ---
  std::vector<ControlRow> rows;
  switch (device.kind) {
    case ControlDevice::Kind::kPad:
      PadControlRows(device, rows);
      break;
    case ControlDevice::Kind::kKeyboard:
      KeyControlRows(rows);
      break;
    case ControlDevice::Kind::kMicrophone:
      MicControlRows(rows);
      break;
    case ControlDevice::Kind::kMidi:
      MidiControlRows(device, rows);
      break;
    default:
      break;
  }
  const float list_left = window.Min.x + Px(kListLeft);
  const ImRect panel(ImVec2(window.Max.x - Px(kMargin + kPanelWidth), top), ImVec2(window.Max.x - Px(kMargin), bottom));
  const float list_right = panel.Min.x - Px(kPanelGap);

  // The header: "ASSIGNMENT", the device's name, "Everything is saved at once", and Reset at the right.
  constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
  constexpr Type kTitle{Font::kTitle, 44, -0.02f};
  constexpr Type kSaved{Font::kUiRegular, 16};
  DrawLabel(kKicker, ImVec2(list_left, top + Px(4.0f)), col::kAccent, Upper(t_.controls_kicker));
  bool reset = false;
  ImGuiID reset_id = 0;
  float title_right = list_right;
  if (device.kind != ControlDevice::Kind::kGameInput) {
    PillSpec spec;
    spec.look = PillLook::kSoft;
    spec.height = 48.0f;
    spec.font = 17.0f;
    spec.pad = 22.0f;
    spec.icon = Icon::kReset;
    const char* reset_label = device.kind == ControlDevice::Kind::kMicrophone ? t_.hint_reset : t_.reset_buttons;
    const float w = PillWidth(spec, reset_label);
    const ImVec2 pos(list_right - w, top + Px(20.0f));
    reset = PillButton("##reset_buttons", pos, spec, reset_label).pressed;
    reset_id = ImGui::GetItemID();
    title_right = pos.x - Px(20.0f);
  }
  DrawLabel(kTitle, ImVec2(list_left, top + Px(22.0f)), col::kText, Ellipsize(kTitle, device.name, title_right - list_left));
  const float saved_y = top + Px(22.0f + 44.0f * 1.1f + 8.0f);
  DrawIcon(Icon::kCheck, ImVec2(list_left, saved_y + Px(2.0f)), 16.0f, col::kAccent, 2.2f);
  DrawLabel(kSaved, ImVec2(list_left + Px(24.0f), saved_y), ink::kWarmQuiet, t_.saved_at_once);
  const float rows_top = saved_y + LineHeight(kSaved) + Px(24.0f);

  // Xbox One guitars without GameInput: what it is, and Install.
  if (device.kind == ControlDevice::Kind::kGameInput) {
    constexpr Type kText{Font::kUiRegular, 20};
    float y = rows_top;
    // Under RecompLauncher the launcher does not start an installer that asks for an administrator (its rules,
    // gxnova_mode.h): the player runs it from the game's folder.
    const bool install = ModuleOn(gxnova::Module::kGameInputInstall);
    y += DrawParagraph(kText, ImVec2(list_left, y), list_right - list_left, 1.45f, kPanelText,
                       install ? t_.gameinput_text : t_.gx_gameinput_by_hand);
    if (install) {
      if (PillButton("##gameinput", ImVec2(list_left, y + Px(28.0f)), MainPill(PadButton::kA, 56.0f, 18.0f), t_.gameinput_action).pressed &&
          GameInputStatus() != GameInputState::kInstalling) {
        InstallGameInput();
      }
    } else if (PillButton("##gameinput_folder", ImVec2(list_left, y + Px(28.0f)), MainPill(PadButton::kA, 56.0f, 18.0f),
                          t_.gx_open_game_folder).pressed) {
      OpenFolder(exe_dir_);
    }
    controls_hints_ = 0;
    DrawPanel(panel, 24.0f);
    return;
  }

  // The chosen row: the controller's focus, the mouse's, or the last one (by its id, as rows come and go).
  int selected = 0;
  for (size_t i = 0; i < rows.size(); ++i) {
    if (rows[i].id == controls_board_row_) selected = int(i);
  }
  int slot_selected = controls_board_slot_;
  const ImRect area(ImVec2(list_left, rows_top), ImVec2(list_right + Px(16.0f), bottom));
  BeginScroll("##controls_board_rows", area);
  ImDrawList* row_draw = ImGui::GetWindowDrawList();  // the list's own, clipped to it
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const float row_left = origin.x + Px(2.0f);
  const float row_right = origin.x + (list_right - list_left) - Px(2.0f);
  float y = origin.y + Px(2.0f);
  std::vector<std::array<ImGuiID, 2>> row_ids;
  std::vector<std::array<ImGuiID, 2>> ids(rows.size(), {0, 0});
  std::vector<std::string> groups(rows.size());
  const bool mouse_moved = mouse_moved_frame_ >= ImGui::GetFrameCount() - 1 &&
                           (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f);
  std::string group;
  auto step = [&](ControlRow& row, int delta) {
    if (row.kind != ControlRow::Kind::kChoice || row.locked || row.values.size() < 2 || !row.apply) return;
    const int count = int(row.values.size());
    const int next = row.wrap ? (row.index + delta + count) % count : std::clamp(row.index + delta, 0, count - 1);
    if (next == row.index) return;
    row.index = next;
    row.apply(next);
  };
  constexpr Type kGroup{Font::kMonoBold, 13, 0.16f};
  constexpr Type kGroupNote{Font::kMonoMedium, 13, 0.04f};
  constexpr Type kLabelIdle{Font::kUiSemiBold, 20};
  constexpr Type kLabelOn{Font::kUiBold, 20};
  constexpr Type kValueIdle{Font::kUiSemiBold, 18};
  constexpr Type kValueOn{Font::kUiBold, 19};
  constexpr Type kSlotType{Font::kUiBold, 16};
  constexpr Type kSlotWait{Font::kUiSemiBold, 13};
  constexpr Type kSmallChip{Font::kMono, 12, 0.1f};
  for (int i = 0; i < int(rows.size()); ++i) {
    ControlRow& row = rows[size_t(i)];
    // A section ("In a song", "In the menus"): its title larger, over a hairline.
    if (!row.section.empty()) {
      constexpr Type kSection{Font::kTitle, 22, -0.01f};
      y += Px(i == 0 ? 8.0f : 26.0f);
      DrawLabel(kSection, ImVec2(row_left + Px(20.0f), y), col::kText, row.section);
      y += LineHeight(kSection) + Px(8.0f);
      FillRect(ImRect(ImVec2(row_left + Px(20.0f), y), ImVec2(row_right - Px(20.0f), y + Snap(Px(1.0f)))), Hex(0xFFFFFF, 22));
      y += Px(2.0f);
    }
    if (!row.group.empty()) {
      group = row.group;
      const float cy = y + Px(18.0f) + LineHeight(kGroup) * 0.5f;
      const std::string name = Upper(row.group);
      LabelMid(kGroup, row_left + Px(20.0f), cy, ink::kWarmNote, name);
      if (!row.group_note.empty()) {
        LabelMid(kGroupNote, row_left + Px(20.0f) + MeasureText(kGroup, name).x + Px(14.0f), cy, ink::kWarmOff, row.group_note);
      }
      y += Px(18.0f) + LineHeight(kGroup) + Px(12.0f);
    }
    groups[size_t(i)] = group;
    const ImRect r(ImVec2(row_left, y), ImVec2(row_right, y + Px(58.0f)));
    const float cy = r.GetCenter().y;
    ImGui::PushID(row.id.c_str());
    // The items: a bind's slots each, else the row itself.
    std::vector<ImRect> slot_rects;
    std::vector<ItemState> slot_states;
    std::vector<ImGuiID> slot_ids;
    ItemState row_state;
    ImGuiID first_id = 0;
    ImGuiID last_id = 0;
    if (row.kind == ControlRow::Kind::kBind) {
      const int n = int(row.slots.size()) + (row.axis_slot ? 1 : 0);
      for (int s = 0; s < n; ++s) {
        const float right = r.Max.x - Px(16.0f) - float(n - 1 - s) * Px(kSlotWidth + kSlotGap);
        slot_rects.push_back(ImRect(ImVec2(right - Px(kSlotWidth), cy - Px(20.0f)), ImVec2(right, cy + Px(20.0f))));
      }
      // The row's own area takes the mouse too: its first slot.
      for (int s = 0; s < n; ++s) {
        ImGui::PushID(s);
        slot_states.push_back(Item("##slot", slot_rects[size_t(s)]));
        const ImGuiID id = ImGui::GetItemID();
        ImGui::PopID();
        slot_ids.push_back(id);
        if (s == 0) first_id = id;
        last_id = id;
        if (g.NavId == id) {
          selected = i;
          slot_selected = s;
        }
      }
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      row_state = Item("##row_area", ImRect(r.Min, ImVec2(slot_rects.front().Min.x - Px(4.0f), r.Max.y)));
      ImGui::PopItemFlag();
    } else {
      ImGui::SetNextItemAllowOverlap();
      row_state = Item("##row", r);
      first_id = last_id = ImGui::GetItemID();
      if (g.NavId == first_id) {
        selected = i;
        slot_selected = 0;
      }
    }
    ids[size_t(i)] = {first_id, last_id};
    // Moved onto by the controller: kept clear of the list's faded ends.
    if (g.NavCursorVisible && g.NavId != 0 && ImGui::GetActiveID() == 0 &&
        (g.NavId == first_id || g.NavId == last_id ||
         std::find(slot_ids.begin(), slot_ids.end(), g.NavId) != slot_ids.end())) {
      const float clear_bottom = area.Max.y - Px(90.0f);
      const float clear_top = area.Min.y + Px(24.0f);
      if (r.Max.y > clear_bottom) {
        ImGui::SetScrollY(ImGui::GetScrollY() + (r.Max.y - clear_bottom));
      } else if (r.Min.y < clear_top) {
        ImGui::SetScrollY(std::max(0.0f, ImGui::GetScrollY() - (clear_top - r.Min.y)));
      }
    }
    row_ids.push_back({first_id, last_id});
    // A pad hit: its row is the chosen one, unless a value is being changed.
    if (row.reveal && !popup && !AnyRowEditing()) {
      if (selected != i && controls_in_rows_) RequestFocus(first_id, g.NavCursorVisible);
      selected = i;
      slot_selected = 0;
      if (r.Max.y > area.Max.y - Px(90.0f)) {
        ImGui::SetScrollY(ImGui::GetScrollY() + (r.Max.y - (area.Max.y - Px(90.0f))));
      } else if (r.Min.y < area.Min.y + Px(24.0f)) {
        ImGui::SetScrollY(std::max(0.0f, ImGui::GetScrollY() - (area.Min.y + Px(24.0f) - r.Min.y)));
      }
    }
    // The mouse moving over it chooses it.
    bool hovered = row_state.hovered;
    for (size_t s = 0; s < slot_states.size(); ++s) {
      if (slot_states[s].hovered) {
        hovered = true;
        if (mouse_moved && (selected != i || slot_selected != int(s))) {
          selected = i;
          slot_selected = int(s);
          RequestFocus(slot_ids[s], false);
        }
      }
    }
    if (row_state.hovered && mouse_moved && selected != i) {
      selected = i;
      slot_selected = 0;
      RequestFocus(first_id, false);
    }
    const bool on = selected == i;
    // The ring only while the focus is in this row (or the mouse drives it): moving to the devices or the sections
    // leaves the chosen row with its fill, not a second ring.
    bool row_focused = row_state.focused;
    for (const ItemState& ss : slot_states) row_focused = row_focused || ss.focused;
    const bool lit = on && (row_focused || !g.NavCursorVisible);

    // Pressed: a slot assigns (again: stops waiting); a value steps; a sensor calibrates.
    for (size_t s = 0; s < slot_states.size(); ++s) {
      if (slot_states[s].pressed && s == row.slots.size()) {
        // The axis: its calibration (again: stops it).
        selected = i;
        slot_selected = int(s);
        if (row.calibrate) row.calibrate();
      } else if (slot_states[s].pressed && row.listen) {
        selected = i;
        slot_selected = int(s);
        if (row.listening == int(s)) {
          StopListening();
        } else {
          row.listen(int(s));
        }
      }
    }
    // A value is changed after A (Gustavo, 2026-12-11): A starts it, left and right step it, up and down stay, until A
    // or B (App::Frame); a click on the row steps it.
    const bool choice = row.kind == ControlRow::Kind::kChoice && !row.locked && row.values.size() > 1;
    const bool editing = choice && RowEditing(first_id);
    if (row_state.pressed) {
      selected = i;
      if (choice && PressedByNav()) {
        SetRowEditing(editing ? 0 : first_id);
      } else if (row.kind == ControlRow::Kind::kChoice) {
        step(row, 1);
      } else if (row.kind == ControlRow::Kind::kSensor && row.calibrate) {
        row.calibrate();
      } else if (row.kind == ControlRow::Kind::kBind && row.listen && !PressedByNav()) {
        slot_selected = 0;
        row.listen(0);
      }
    }
    // Left and right change a value; left from a row's first item goes back to the devices.
    if (editing && g.NavId == first_id && g.NavMoveSubmitted) {
      if (g.NavMoveDir == ImGuiDir_Left || g.NavMoveDir == ImGuiDir_Right) {
        step(row, g.NavMoveDir == ImGuiDir_Left ? -1 : 1);
      }
      ImGui::NavMoveRequestCancel();
    } else if (g.NavMoveSubmitted && (g.NavMoveDir == ImGuiDir_Left || g.NavMoveDir == ImGuiDir_Right)) {
      if (g.NavMoveDir == ImGuiDir_Left && g.NavId == first_id) {
        RequestFocus(chosen_device_id);
        ImGui::NavMoveRequestCancel();
      } else if (g.NavMoveDir == ImGuiDir_Right && g.NavId == last_id) {
        ImGui::NavMoveRequestCancel();
      }
    }

    // The focus white; the accent while the row is at work (a value changed, a button awaited, a calibration).
    const bool busy = editing || row.listening >= 0 || row.calibrating;
    if (on && busy) {
      DrawShadow(r, 14.0f, 10.0f, 30.0f, Fade(col::kAccent, 0.15f));
      FillRect(r, Fade(col::kAccent, 0.14f), 14.0f);
      StrokeRect(r, col::kAccent, 14.0f, 2.0f);
    } else if (on) {
      FillRect(r, Hex(0xFFFFFF, 14), 14.0f);
      if (lit) StrokeRect(r, Hex(0xFFFFFF, 220), 14.0f, 2.0f);
    } else if (hovered) {
      FillRect(r, Hex(0xFFFFFF, 8), 14.0f);
    }
    if (row.flash > 0.0f) FillRect(r, Fade(row.dot ? row.dot : col::kAccent, 0.35f * row.flash), 14.0f);
    float label_x = r.Min.x + Px(20.0f);
    if (row.child) {
      LabelMid(Type{Font::kMono, 18}, label_x + Px(18.0f), cy, ink::kWarmOff, "\xE2\x94\x94");
      label_x += Px(18.0f + 20.0f + 12.0f);
    }
    if (row.dot) {
      row_draw->AddCircleFilled(ImVec2(label_x + Px(6.0f), cy), Px(6.0f), row.dot, 20);
      label_x += Px(26.0f);
    }

    // The right side: its slots, its value, its state.
    float x = r.Max.x - Px(20.0f);
    switch (row.kind) {
      case ControlRow::Kind::kBind: {
        for (size_t s = 0; s < slot_rects.size(); ++s) {
          const ImRect& sr = slot_rects[s];
          if (s == row.slots.size()) {
            // The axis: calibrated ("Axis RX"), being calibrated, or to calibrate; its position live under it.
            const bool focus_here = lit && slot_selected == int(s) && g.NavCursorVisible;
            if (row.calibrating) {
              FillRect(sr, Fade(col::kAccent, 0.16f), 10.0f);
              StrokeRect(sr, col::kAccent, 10.0f, 2.0f);
            } else if (row.assigned) {
              FillRect(sr, slot_states[s].hovered ? Hex(0xFFFFFF, 26) : Hex(0xFFFFFF, 16), 10.0f);
              StrokeRect(sr, Hex(0xFFFFFF, 22), 10.0f);
            } else {
              DashedRect(sr, slot_states[s].hovered || focus_here ? Hex(0xFFFFFF, 90) : Hex(0xFFFFFF, 50), 10.0f);
            }
            const std::string text = row.calibrating ? std::to_string(int(std::ceil(row.seconds_left))) + " s"
                                     : row.assigned ? row.axis
                                                    : std::string(t_.hint_calibrate);
            const Type axis_type{row.assigned || row.calibrating ? Font::kUiBold : Font::kUiSemiBold, 15};
            const std::string shown = Ellipsize(axis_type, text, sr.GetWidth() - Px(20.0f));
            LabelMid(axis_type, sr.GetCenter().x - MeasureText(axis_type, shown).x * 0.5f, cy - Px(2.0f),
                     row.calibrating ? col::kAccent : row.assigned ? col::kText : ink::kWarmNote, shown);
            const ImRect bar(ImVec2(sr.Min.x + Px(10.0f), sr.Max.y - Px(6.0f)), ImVec2(sr.Max.x - Px(10.0f), sr.Max.y - Px(4.0f)));
            FillRect(bar, Hex(0xFFFFFF, 24), 1.0f);
            FillRect(ImRect(bar.Min, ImVec2(bar.Min.x + bar.GetWidth() * std::clamp(row.level, 0.0f, 1.0f), bar.Max.y)),
                     col::kAccent, 1.0f);
            if (focus_here && !row.calibrating) StrokeRect(sr, col::kText, 10.0f, 2.0f);
            continue;
          }
          const ControlSlot& slot = row.slots[s];
          const bool waiting = row.listening == int(s);
          if (waiting) {
            FillRect(sr, Fade(col::kAccent, 0.16f), 10.0f);
            StrokeRect(sr, col::kAccent, 10.0f, 2.0f);
            const std::string text = row.listen_text.empty() ? std::string(row.keys ? t_.press_key : t_.press_button) : row.listen_text;
            const float fraction = std::chrono::duration<float>(now - listen_started_).count() / float(kListenTimeout.count());
            DrawParagraph(kSlotWait, ImVec2(sr.Min.x + Px(12.0f), cy - LineHeight(kSlotWait)), sr.GetWidth() - Px(44.0f), 1.0f,
                          col::kText, text);
            LabelMid(kSlotWait, sr.Max.x - Px(26.0f), cy, col::kAccent, std::to_string(int(std::ceil(listen_left))) + " s");
            FillRect(ImRect(ImVec2(sr.Min.x + Px(10.0f), sr.Max.y - Px(5.0f)),
                            ImVec2(sr.Min.x + Px(10.0f) + (sr.GetWidth() - Px(20.0f)) * (1.0f - std::clamp(fraction, 0.0f, 1.0f)),
                                   sr.Max.y - Px(3.0f))),
                     col::kAccent, 1.0f);
          } else if (slot.empty()) {
            DashedRect(sr, slot_states[s].hovered || (lit && slot_selected == int(s)) ? Hex(0xFFFFFF, 90) : Hex(0xFFFFFF, 50), 10.0f);
            LabelMid(Type{Font::kUiSemiBold, 20}, sr.GetCenter().x - Px(5.0f), cy, ink::kWarmNote, "+");
          } else {
            FillRect(sr, slot_states[s].hovered ? Hex(0xFFFFFF, 26) : Hex(0xFFFFFF, 16), 10.0f);
            StrokeRect(sr, Hex(0xFFFFFF, 22), 10.0f);
            SlotLabel(sr, slot, kSlotType, false);
          }
          if (lit && slot_selected == int(s) && !waiting && g.NavCursorVisible) StrokeRect(sr, col::kText, 10.0f, 2.0f);
        }
        x = slot_rects.front().Min.x - Px(16.0f);
        break;
      }
      case ControlRow::Kind::kChoice: {
        const Type& value_type = on ? kValueOn : kValueIdle;
        const bool arrows = on && choice && (editing || !g.NavCursorVisible);
        const ImU32 arrow_color = editing ? col::kAccent : Hex(0xFFFFFF, 150);
        constexpr Type kArrow{Font::kUiBold, 22};
        const float gap = Px(on ? 14.0f : 12.0f);
        if (arrows) {
          const float aw = MeasureText(kArrow, "\xE2\x80\xBA").x;
          ImRect next(ImVec2(x - aw - Px(6.0f), cy - Px(18.0f)), ImVec2(x + Px(6.0f), cy + Px(18.0f)));
          ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
          if (Item("##next", next).pressed) step(row, 1);
          ImGui::PopItemFlag();
          LabelMid(kArrow, x - aw, cy - Px(1.0f), arrow_color, "\xE2\x80\xBA");
          x -= aw + gap;
        }
        const std::string value = Ellipsize(value_type, row.values.empty() ? std::string() : row.values[size_t(std::clamp(row.index, 0, int(row.values.size()) - 1))],
                                            r.GetWidth() * 0.42f);
        x -= MeasureText(value_type, value).x;
        LabelMid(value_type, x, cy, row.locked ? ink::kWarmOff : on ? col::kText : ink::kWarm, value);
        if (arrows) {
          const float aw = MeasureText(kArrow, "\xE2\x80\xB9").x;
          x -= gap + aw;
          ImRect prev(ImVec2(x - Px(6.0f), cy - Px(18.0f)), ImVec2(x + aw + Px(6.0f), cy + Px(18.0f)));
          ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
          if (Item("##prev", prev).pressed) step(row, -1);
          ImGui::PopItemFlag();
          LabelMid(kArrow, x, cy - Px(1.0f), arrow_color, "\xE2\x80\xB9");
        }
        if (row.default_index >= 0 && row.index != row.default_index && !row.locked) {
          x -= gap + Px(8.0f);
          row_draw->AddCircleFilled(ImVec2(x + Px(4.0f), cy), Px(4.0f), col::kAccent, 16);
        }
        x -= Px(12.0f);
        break;
      }
      case ControlRow::Kind::kFixed: {
        const std::string chip = Upper(t_.fixed_chip);
        x -= OutlineChipWidth(kSmallChip, chip, 7.0f);
        OutlineChip(kSmallChip, x, cy, chip, 7.0f, Hex(0xFFFFFF, 41), ink::kWarmNote);
        const Type value_type{Font::kUiSemiBold, 18};
        const std::string value = Ellipsize(value_type, row.value, r.GetWidth() * 0.35f);
        x -= Px(12.0f) + MeasureText(value_type, value).x;
        LabelMid(value_type, x, cy, ink::kWarmQuiet, value);
        x -= Px(12.0f);
        break;
      }
      case ControlRow::Kind::kSensor: {
        const ImRect track(ImVec2(x - Px(150.0f), cy - Px(4.0f)), ImVec2(x, cy + Px(4.0f)));
        FillRect(track, Hex(0xFFFFFF, 30), 4.0f);
        FillRect(ImRect(track.Min, ImVec2(track.Min.x + track.GetWidth() * std::clamp(row.level, 0.0f, 1.0f), track.Max.y)),
                 row.calibrating ? col::kAccent : ink::kWarm, 4.0f);
        x = track.Min.x - Px(16.0f);
        const Type status_type{Font::kUiSemiBold, 17};
        const std::string status = Ellipsize(status_type, row.status, r.GetWidth() * 0.4f);
        x -= MeasureText(status_type, status).x;
        LabelMid(status_type, x, cy, row.calibrating ? col::kAccent : row.failed ? ink::kRed : ink::kWarmQuiet, status);
        x -= Px(12.0f);
        break;
      }
      case ControlRow::Kind::kLevel: {
        const float w = std::min(Px(320.0f), r.GetWidth() * 0.45f);
        LevelBar(ImRect(ImVec2(x - w, cy - Px(4.0f)), ImVec2(x, cy + Px(4.0f))), row.db);
        x -= w + Px(16.0f);
        break;
      }
    }
    const Type& label_type = on ? kLabelOn : kLabelIdle;
    LabelMid(label_type, label_x, cy, row.kind == ControlRow::Kind::kFixed ? ink::kWarmQuiet : on ? col::kText : kRowText,
             Ellipsize(label_type, row.label, std::max(Px(60.0f), x - Px(12.0f) - label_x)));
    ImGui::PopID();
    y = r.Max.y + Px(6.0f);
  }
  ImGui::SetCursorScreenPos(origin);
  ImGui::Dummy(ImVec2(row_right - origin.x, y - origin.y + Px(80.0f)));
  // Reset above the rows: up from the first reaches it, up from it the header.
  if (reset_id) row_ids.insert(row_ids.begin(), {reset_id, reset_id});
  ColumnNav(row_ids);
  const bool in_rows = g.NavWindow == ImGui::GetCurrentWindow() || (reset_id && g.NavId == reset_id);
  if (in_rows) back_focus_ = chosen_device_id;  // B: back to the list
  if (in_rows) controls_in_rows_ = true;
  if (std::find(device_ids.begin(), device_ids.end(), g.NavId) != device_ids.end()) controls_in_rows_ = false;
  FadeScrollEnd(window, area);
  EndScroll();
  if (!rows.empty()) {
    selected = std::clamp(selected, 0, int(rows.size()) - 1);
    controls_board_row_ = rows[size_t(selected)].id;
    if (rows[size_t(selected)].kind == ControlRow::Kind::kBind) {
      slot_selected = std::clamp(slot_selected, 0, int(rows[size_t(selected)].slots.size()) -
                                                           (rows[size_t(selected)].axis_slot ? 0 : 1));
    } else {
      slot_selected = 0;
    }
    controls_board_slot_ = slot_selected;
    const ImGuiID row_focus = ids[size_t(selected)][size_t(std::min(slot_selected, 1))];
    if (focus_rows) RequestFocus(row_focus);
    // Back to the window (or onto this tab): where the focus was, the chosen row or the chosen device.
    if (controls_in_rows_) page_focus_ = row_focus;
  }
  if (reset) ResetControlDevice(device);

  // --- The panel: the chosen row ---
  DrawPanel(panel, 24.0f);
  const bool focus_in_devices = std::find(device_ids.begin(), device_ids.end(), g.NavId) != device_ids.end();
  controls_hints_ = 0;
  if (!rows.empty()) {
    ControlRow& row = rows[size_t(selected)];
    const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)),
                       ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(30.0f)));
    float py = inner.Min.y;
    constexpr Type kPanelKicker{Font::kMonoBold, 13, 0.16f};
    constexpr Type kPanelTitle{Font::kTitle, 30, -0.01f};
    constexpr Type kDesc{Font::kUiRegular, 20};
    constexpr Type kSmallCaps{Font::kMono, 12, 0.16f};
    const std::string kicker = Upper(groups[size_t(selected)].empty() ? std::string(t_.controls_kicker) : groups[size_t(selected)]);
    DrawLabel(kPanelKicker, ImVec2(inner.Min.x, py), col::kAccent, Ellipsize(kPanelKicker, kicker, inner.GetWidth()));
    py += LineHeight(kPanelKicker) + Px(12.0f);
    py += DrawParagraph(kPanelTitle, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.2f, col::kText, row.label);
    py += Px(14.0f);
    py += DrawParagraph(kDesc, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.45f, kPanelText, row.desc);

    // The foot: its keys (A, X; B while calibrating), each clickable.
    const float foot = inner.Max.y - Px(30.0f) - Px(18.0f);
    struct FootKey {
      PadButton button;
      std::string label;
      int action;  // 0 assign or calibrate, 1 clear, 2 cancel
    };
    std::vector<FootKey> keys;
    // A bind's axis (its third slot) behaves as a sensor.
    const bool on_axis = row.kind == ControlRow::Kind::kBind && row.axis_slot &&
                         (slot_selected == int(row.slots.size()) || row.calibrating);
    const bool sensor = row.kind == ControlRow::Kind::kSensor || on_axis;
    if (sensor) {
      keys.push_back({PadButton::kA, row.calibrating ? t_.calibrating : t_.hint_calibrate, 0});
      if (row.calibrating) {
        keys.push_back({PadButton::kB, t_.cancel, 2});
      } else if (row.uncalibrate) {
        keys.push_back({PadButton::kX, t_.hint_automatic, 1});
      }
    } else if (row.kind == ControlRow::Kind::kBind) {
      keys.push_back({PadButton::kA, t_.hint_assign, 0});
      if (!row.slots[size_t(slot_selected)].empty()) keys.push_back({PadButton::kX, t_.hint_clear, 1});
    } else if (row.kind == ControlRow::Kind::kSensor) {
      keys.push_back({PadButton::kA, row.calibrating ? t_.calibrating : t_.hint_calibrate, 0});
      if (row.calibrating) {
        keys.push_back({PadButton::kB, t_.cancel, 2});
      } else if (row.uncalibrate) {
        keys.push_back({PadButton::kX, t_.hint_automatic, 1});
      }
    } else if (row.kind == ControlRow::Kind::kChoice && !row.locked && row.default_index >= 0 && row.index != row.default_index) {
      keys.push_back({PadButton::kX, std::string(t_.reset_to) + " " + row.values[size_t(row.default_index)], 1});
    }
    float limit = inner.Max.y;
    if (!keys.empty()) {
      FillRect(ImRect(ImVec2(inner.Min.x, foot), ImVec2(inner.Max.x, foot + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20));
      const float fcy = inner.Max.y - Px(15.0f);
      constexpr Type kFoot{Font::kUiSemiBold, 17};
      float fx = inner.Min.x;
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      for (const FootKey& key : keys) {
        const float kw = KeyWidth(key.button, KeyStyle::kHint, 30.0f);
        const float w = kw + Px(10.0f) + MeasureText(kFoot, key.label).x;
        ImRect hit(ImVec2(fx - Px(4.0f), fcy - Px(19.0f)), ImVec2(fx + w + Px(6.0f), fcy + Px(19.0f)));
        ImGui::PushID(key.action);
        const ItemState state = Item("##foot", hit);
        ImGui::PopID();
        if (state.hovered) FillRect(hit, Hex(0xFFFFFF, 10), 10.0f);
        DrawKey(key.button, fx, fcy, KeyStyle::kHint, 30.0f);
        LabelMid(kFoot, fx + kw + Px(10.0f), fcy, kPanelText, key.label);
        if (state.pressed) {
          if (key.action == 0) {
            if (sensor && row.calibrate) {
              row.calibrate();
            } else if (row.kind == ControlRow::Kind::kBind && row.listen) {
              row.listen(slot_selected);
            }
          } else if (key.action == 1) {
            if (sensor && row.uncalibrate) {
              row.uncalibrate();
            } else if (row.kind == ControlRow::Kind::kBind && row.clear) {
              row.clear(slot_selected);
            }
            if (row.kind == ControlRow::Kind::kChoice && row.apply) row.apply(row.default_index);
          } else {
            StopListening();
          }
        }
        fx += w + Px(28.0f);
      }
      ImGui::PopItemFlag();
      limit = foot - Px(14.0f);
    }
    // X: the focused slot cleared, a sensor back to automatic, a value back to its default (not while waiting).
    if (!popup && !Listening() && !pad_release_wait_ && !focus_in_devices && Pressed(PadButton::kX)) {
      if (on_axis) {
        if (row.uncalibrate) row.uncalibrate();
      } else if (row.kind == ControlRow::Kind::kBind && row.clear && !row.slots[size_t(slot_selected)].empty()) {
        row.clear(slot_selected);
      } else if (row.kind == ControlRow::Kind::kSensor && row.uncalibrate) {
        row.uncalibrate();
      } else if (row.kind == ControlRow::Kind::kChoice && !row.locked && row.default_index >= 0 &&
                 row.index != row.default_index && row.apply) {
        row.apply(row.default_index);
      }
    }

    // A sensor's panel: its live position, its calibration's steps (the one now with its seconds), a failure.
    auto draw_sensor = [&]() {
        // The live position: its axis, its bar, its ends.
        py += Px(24.0f);
        constexpr Type kEnds{Font::kUiRegular, 14};
        const float h = Px(18.0f) * 2.0f + LineHeight(kSmallCaps) + Px(14.0f) + Px(12.0f) + Px(10.0f) + LineHeight(kEnds);
        const ImRect box(ImVec2(inner.Min.x, py), ImVec2(inner.Max.x, py + h));
        FillRect(box, Hex(0xFFFFFF, 13), 14.0f);
        float by = box.Min.y + Px(18.0f);
        DrawLabel(kSmallCaps, ImVec2(box.Min.x + Px(18.0f), by), ink::kWarmNote, Upper(t_.live_position));
        const std::string axis = Upper(row.axis);
        DrawLabel(kSmallCaps, ImVec2(box.Max.x - Px(18.0f) - MeasureText(kSmallCaps, axis).x, by), ink::kWarmNote, axis);
        by += LineHeight(kSmallCaps) + Px(14.0f);
        const ImRect track(ImVec2(box.Min.x + Px(18.0f), by), ImVec2(box.Max.x - Px(18.0f), by + Px(12.0f)));
        FillRect(track, Hex(0xFFFFFF, 30), 6.0f);
        FillRect(ImRect(track.Min, ImVec2(track.Min.x + track.GetWidth() * std::clamp(row.level, 0.0f, 1.0f), track.Max.y)),
                 col::kAccent, 6.0f);
        by = track.Max.y + Px(10.0f);
        DrawLabel(kEnds, ImVec2(track.Min.x, by), ink::kWarmNote, row.min_label);
        DrawLabel(kEnds, ImVec2(track.Max.x - MeasureText(kEnds, row.max_label).x, by), ink::kWarmNote, row.max_label);
        py = box.Max.y + Px(20.0f);
        // The steps: done ticked, the one now in a box with its seconds, the next ones faint.
        constexpr Type kStep{Font::kUiMedium, 17};
        constexpr Type kStepOn{Font::kUiBold, 19};
        for (int s = 0; s < 3; ++s) {
          const bool done = row.step_now > s || (row.step_now == 2 && s == 2);
          const bool now_step = row.calibrating && row.step_now == s;
          const Type& type = now_step ? kStepOn : kStep;
          const float text_x = inner.Min.x + Px(now_step ? 60.0f : 44.0f);
          const float text_w = inner.Max.x - Px(now_step ? 70.0f : 0.0f) - text_x - Px(now_step ? 18.0f : 0.0f);
          const float th = DrawParagraph(type, ImVec2(0, 0), text_w, 1.3f, 0, row.steps[size_t(s)], false);
          const float sh = now_step ? std::max(Px(72.0f), th + Px(28.0f)) : std::max(Px(32.0f), th + Px(6.0f));
          const ImRect sr(ImVec2(inner.Min.x, py), ImVec2(inner.Max.x, py + sh));
          if (now_step) {
            FillRect(sr, Fade(col::kAccent, 0.08f), 14.0f);
            StrokeRect(sr, col::kAccent, 14.0f, 2.0f);
          }
          const ImVec2 num(sr.Min.x + Px(now_step ? 30.0f : 14.0f), sr.GetCenter().y);
          const ImU32 color = now_step ? col::kText : done ? ink::kWarmNote : ink::kWarmOff;
          draw->AddCircleFilled(num, Px(13.0f), done ? Fade(col::kSuccess, 0.2f) : now_step ? Fade(col::kAccent, 0.3f) : Hex(0xFFFFFF, 14), 24);
          if (done) {
            DrawIcon(Icon::kCheck, ImVec2(num.x - Px(8.0f), num.y - Px(8.0f)), 16.0f, col::kSuccess, 2.4f);
          } else {
            const std::string n = std::to_string(s + 1);
            LabelMid(Type{Font::kMonoBold, 13}, num.x - MeasureText(Type{Font::kMonoBold, 13}, n).x * 0.5f, num.y,
                     now_step ? col::kText : ink::kWarmOff, n);
          }
          DrawParagraph(type, ImVec2(text_x, sr.GetCenter().y - th * 0.5f), text_w, 1.3f, color, row.steps[size_t(s)]);
          if (now_step) {
            CountdownRing(ImVec2(sr.Max.x - Px(36.0f), sr.GetCenter().y), 20.0f, row.seconds_left / 10.0f,
                          int(std::ceil(row.seconds_left)), col::kAccent);
          }
          py = sr.Max.y + Px(10.0f);
        }
        constexpr Type kNoteType{Font::kUiRegular, 15};
        char note[256];
        std::snprintf(note, sizeof(note), t_.step_time, t_.whammy_failed);
        py += DrawParagraph(kNoteType, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.4f, ink::kWarmOff, note);
        if (row.failed) {
          py += Px(14.0f);
          py += NoteBox(inner, py, Icon::kWarning, kChipYellow, Fade(kChipYellow, 0.1f), Hex(0xF1E6C8), t_.whammy_failed, py < limit);
        }
    };

    switch (row.kind) {
      case ControlRow::Kind::kBind: {
        controls_hints_ = on_axis ? (row.calibrating ? 6 : 3) : row.listening >= 0 ? 5 : 1;
        py += Px(26.0f);
        const bool two = row.slots.size() > 1;
        const char* caps = row.keys ? (two ? t_.keys_two : t_.key_one) : (two ? t_.slots_two : t_.slot_one);
        if (!on_axis) {
          DrawLabel(kSmallCaps, ImVec2(inner.Min.x, py), ink::kWarmNote, Upper(caps));
          py += LineHeight(kSmallCaps) + Px(12.0f);
        }
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        for (size_t s = 0; s < (on_axis ? size_t(0) : row.slots.size()); ++s) {
          const ImRect b(ImVec2(inner.Min.x, py), ImVec2(inner.Max.x, py + Px(64.0f)));
          ImGui::PushID(int(s));
          const ItemState state = Item("##panel_slot", b);
          ImGui::PopID();
          const bool waiting = row.listening == int(s);
          const bool this_one = int(s) == slot_selected;
          FillRect(b, waiting ? Fade(col::kAccent, 0.10f) : state.hovered ? Hex(0xFFFFFF, 20) : Hex(0xFFFFFF, 13), 14.0f);
          if (waiting || (this_one && two)) StrokeRect(b, waiting ? col::kAccent : Hex(0xFFFFFF, 40), 14.0f, waiting ? 2.0f : 1.0f);
          const char* name = two ? (s == 0 ? t_.slot_primary : t_.slot_secondary) : (row.keys ? t_.key_one : t_.slot_one);
          LabelMid(kSmallCaps, b.Min.x + Px(18.0f), b.GetCenter().y, ink::kWarmNote, Upper(name));
          const float right = b.Max.x - Px(18.0f);
          if (waiting) {
            const float ring = Px(22.0f);
            const float fraction = listen_left / float(kListenTimeout.count());
            CountdownRing(ImVec2(right - ring, b.GetCenter().y), 22.0f, fraction, int(std::ceil(listen_left)), col::kAccent);
            const std::string text = row.listen_text.empty() ? std::string(row.keys ? t_.press_key : t_.press_button) : row.listen_text;
            const Type wait{Font::kUiBold, 19};
            LabelMid(wait, right - ring * 2.0f - Px(14.0f) - MeasureText(wait, text).x, b.GetCenter().y, col::kAccent, text);
          } else if (row.slots[s].empty()) {
            const Type none{Font::kUiMedium, 19};
            LabelMid(none, right - MeasureText(none, t_.unbound).x, b.GetCenter().y, ink::kWarmNote, t_.unbound);
          } else {
            const Type value{Font::kUiBold, 20};
            const float w = std::min(b.GetWidth() * 0.6f, MeasureText(value, row.slots[s].text).x + Px(row.slots[s].icon != Icon::kNone ? 28.0f : 4.0f));
            SlotLabel(ImRect(ImVec2(right - w - Px(10.0f), b.Min.y), ImVec2(right + Px(10.0f), b.Max.y)), row.slots[s], value, false);
          }
          if (state.pressed && row.listen) {
            slot_selected = int(s);
            controls_board_slot_ = slot_selected;
            if (waiting) {
              StopListening();
            } else {
              row.listen(int(s));
            }
          }
          py = b.Max.y + Px(10.0f);
        }
        ImGui::PopItemFlag();
        if (!on_axis) {
          py += Px(2.0f);
          constexpr Type kDefault{Font::kUiRegular, 16};
          char def[256];
          std::snprintf(def, sizeof(def), t_.default_is, row.default_text.c_str());
          DrawLabel(kDefault, ImVec2(inner.Min.x, py), ink::kWarmQuiet, Ellipsize(kDefault, def, inner.GetWidth()));
          py += LineHeight(kDefault) + Px(14.0f);
        }
        // The axis: its box (a click calibrates), then while it is chosen or calibrating its position and steps.
        if (row.axis_slot) {
          const ImRect b(ImVec2(inner.Min.x, py), ImVec2(inner.Max.x, py + Px(64.0f)));
          ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
          const ItemState state = Item("##panel_axis", b);
          ImGui::PopItemFlag();
          FillRect(b, row.calibrating ? Fade(col::kAccent, 0.10f) : state.hovered ? Hex(0xFFFFFF, 20) : Hex(0xFFFFFF, 13), 14.0f);
          if (row.calibrating || on_axis) StrokeRect(b, row.calibrating ? col::kAccent : Hex(0xFFFFFF, 40), 14.0f, row.calibrating ? 2.0f : 1.0f);
          LabelMid(kSmallCaps, b.Min.x + Px(18.0f), b.GetCenter().y, ink::kWarmNote, Upper(t_.axis_slot));
          const Type value{Font::kUiBold, 19};
          const std::string shown = Ellipsize(value, row.status, b.GetWidth() * 0.6f);
          LabelMid(value, b.Max.x - Px(18.0f) - MeasureText(value, shown).x, b.GetCenter().y,
                   row.calibrating ? col::kAccent : row.failed ? ink::kRed : col::kText, shown);
          if (state.pressed && row.calibrate) {
            slot_selected = int(row.slots.size());
            controls_board_slot_ = slot_selected;
            row.calibrate();
          }
          py = b.Max.y;
          if (on_axis || row.calibrating) {
            draw_sensor();
            break;
          }
        }
        if (!row.affects.empty()) {
          py += Px(22.0f);
          py += NoteBox(inner, py, Icon::kInfo, col::kAccent, Fade(col::kAccent, 0.1f), kRowText, row.affects, py < limit);
        }
        break;
      }
      case ControlRow::Kind::kChoice: {
        controls_hints_ = 2;
        if (row.locked || row.values.size() < 2) break;
        py += Px(28.0f);
        float x = inner.Min.x;
        const std::string options = Upper(t_.panel_options) + "  \xC2\xB7  ";
        LabelMid(kSmallCaps, x, py + LineHeight(kSmallCaps) * 0.5f, ink::kWarmNote, options);
        x += MeasureText(kSmallCaps, options).x;
        DrawIcon(Icon::kArrowLeft, ImVec2(x, py + LineHeight(kSmallCaps) * 0.5f - Px(6.0f)), 12.0f, ink::kWarmNote, 2.2f);
        DrawIcon(Icon::kArrowRight, ImVec2(x + Px(14.0f), py + LineHeight(kSmallCaps) * 0.5f - Px(6.0f)), 12.0f, ink::kWarmNote, 2.2f);
        LabelMid(kSmallCaps, x + Px(34.0f), py + LineHeight(kSmallCaps) * 0.5f, ink::kWarmNote, Upper(t_.panel_to_change));
        py += LineHeight(kSmallCaps) + Px(12.0f);
        const float notes = row.affects.empty() ? 0.0f : Px(22.0f) + NoteBox(inner, 0, Icon::kInfo, 0, 0, 0, row.affects, false);
        const int count = int(row.values.size());
        const int fit = std::max(1, int((limit - notes - py + Px(6.0f)) / Px(54.0f)));
        const int shown = std::min(count, fit);
        const int first = std::clamp(row.index - shown / 2, 0, count - shown);
        constexpr Type kOption{Font::kUiMedium, 18};
        constexpr Type kOptionOn{Font::kUiBold, 18};
        constexpr Type kDefaultChip{Font::kMono, 11, 0.1f};
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        for (int v = first; v < first + shown; ++v) {
          const ImRect o(ImVec2(inner.Min.x, py), ImVec2(inner.Max.x, py + Px(48.0f)));
          ImGui::PushID(v);
          const ItemState state = Item("##option", o);
          ImGui::PopID();
          const bool picked = v == row.index;
          if (picked) {
            FillRect(o, Hex(0xFFFFFF, 18), 12.0f);
          } else if (state.hovered) {
            FillRect(o, Hex(0xFFFFFF, 9), 12.0f);
          }
          const ImVec2 dot(o.Min.x + Px(26.0f), o.GetCenter().y);
          if (picked) {
            draw->AddCircle(dot, Px(7.0f), col::kAccent, 32, Px(6.0f));
          } else {
            draw->AddCircle(dot, Px(9.0f), Hex(0xF2EEE6, 89), 32, Px(2.0f));
          }
          float right = o.Max.x - Px(16.0f);
          if (v == row.default_index) {
            const std::string chip = Upper(t_.default_chip);
            right -= OutlineChipWidth(kDefaultChip, chip, 9.0f);
            OutlineChip(kDefaultChip, right, o.GetCenter().y, chip, 9.0f, Hex(0xFFFFFF, 51), ink::kWarmQuiet);
            right -= Px(10.0f);
          }
          const float text_x = o.Min.x + Px(50.0f);
          LabelMid(picked ? kOptionOn : kOption, text_x, o.GetCenter().y, picked ? col::kText : ink::kWarm,
                   Ellipsize(picked ? kOptionOn : kOption, row.values[size_t(v)], right - text_x - Px(8.0f)));
          if (state.pressed && !picked && row.apply) row.apply(v);
          py = o.Max.y + Px(6.0f);
        }
        ImGui::PopItemFlag();
        py -= Px(6.0f);
        if (!row.affects.empty()) {
          py += Px(22.0f);
          py += NoteBox(inner, py, Icon::kInfo, col::kAccent, Fade(col::kAccent, 0.1f), kRowText, row.affects, py < limit);
        }
        break;
      }
      case ControlRow::Kind::kFixed: {
        controls_hints_ = 4;
        py += Px(22.0f);
        py += NoteBox(inner, py, Icon::kLock, ink::kWarmNote, Hex(0xFFFFFF, 13), kPanelText,
                      std::string(t_.fixed_panel) + " " + row.value + ".", true);
        break;
      }
      case ControlRow::Kind::kSensor: {
        controls_hints_ = row.calibrating ? 6 : 3;
        draw_sensor();
        break;
      }
      case ControlRow::Kind::kLevel: {
        controls_hints_ = 4;
        py += Px(28.0f);
        const ImRect track(ImVec2(inner.Min.x, py), ImVec2(inner.Max.x, py + Px(14.0f)));
        LevelBar(track, row.db);
        constexpr Type kEnds{Font::kMono, 13};
        DrawLabel(kEnds, ImVec2(inner.Min.x, track.Max.y + Px(10.0f)), ink::kWarmNote, "-60 dB");
        DrawLabel(kEnds, ImVec2(inner.Max.x - MeasureText(kEnds, "0 dB").x, track.Max.y + Px(10.0f)), ink::kWarmNote, "0 dB");
        break;
      }
    }
  }
  if (focus_in_devices) controls_hints_ = 0;

  // Y: the device's tips (not the Y just assigned, still held).
  if (!popup && !Listening() && !pad_release_wait_ && ButtonPressed(PadButton::kY)) OpenControlTips(device);
}

}  // namespace launcher
