// Settings > Saves (GHWoRRecomp 2026-12-17, Gustavo: a backup each time the game starts, at most 10, any of them
// restored; achievements and playtime stay as they are): the profile and its last backup in two cards, the
// preferences (backing up at Play, Back up now, the folder), the backups, and the chosen one in the panel with Restore,
// Pin and Delete. A backup's row: A restores it, X pins or unpins it, Y deletes it. The backups are save_backups.h's.

#ifndef _WIN32
#include <windows.h>  // localtime_s (posix/)
#endif
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

#include <imgui_internal.h>

#include "app.h"
#include "game.h"
#include "launcher_log.h"
#include "pages.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

namespace {

constexpr ImU32 kPanelText = Hex(0xD8CEC8);
constexpr ImU32 kRowText = Hex(0xE9E1DC);

std::string SizeText(uint64_t bytes) {
  char text[32];
  if (bytes >= 1024 * 1024) {
    std::snprintf(text, sizeof(text), "%.1f MB", double(bytes) / (1024.0 * 1024.0));
  } else {
    std::snprintf(text, sizeof(text), "%.0f KB", std::max(1.0, double(bytes) / 1024.0));
  }
  return text;
}

std::string FolderName(const saves::Backup& backup) {
  std::u8string name = backup.folder.filename().u8string();
  return std::string(name.begin(), name.end());
}

}  // namespace

saves::Location App::SavesLocation() const {
  return saves::Locate(GameUserDataFolder(exe_dir_), game::kTitleId);
}

void App::LoadBackups() {
  backups_location_ = SavesLocation();
  backups_ = saves::List(backups_location_);
  backups_loaded_ = true;
}

void App::SavesMessage(std::string text, bool error) {
  saves_message_ = std::move(text);
  saves_message_error_ = error;
}

void App::BackupSavesBeforePlay() {
  // Under RecompLauncher with the game's file it backs the saves up itself, after each session (gxnova_mode.h).
  if (!settings_.o.save_backups || !ModuleOn(gxnova::Module::kSaveBackups)) return;
  const saves::Location location = SavesLocation();
  const auto start = std::chrono::steady_clock::now();
  const saves::Made made =
      saves::MakeBackup(location, saves::Kind::kAutomatic, kVersion, settings_.o.save_backups_kept);
  const char* what = made.result == saves::Made::Result::kMade        ? "made"
                     : made.result == saves::Made::Result::kUnchanged ? "not needed (no change since a backup)"
                     : made.result == saves::Made::Result::kNothing   ? "not needed (no saves yet)"
                                                                      : "FAILED";
  Log("saves' backup at Play: %s in %llu ms%s%s", what, static_cast<unsigned long long>(
          std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count()),
      made.error.empty() ? "" : ": ", made.error.c_str());
  backups_loaded_ = false;
}

void App::SavesBoard(const ImRect& window, const ImRect& column, const ImRect& panel) {
  (void)window;
  Options& o = settings_.o;
  ImGuiContext& g = *GImGui;
  if (!backups_loaded_) LoadBackups();
  const saves::Location location = backups_location_;
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || confirm_.open || info_.open;
  constexpr Type kSmallCaps{Font::kMono, 12, 0.16f};
  constexpr Type kGroup{Font::kMonoBold, 13, 0.16f};
  constexpr Type kLabel{Font::kUiSemiBold, 20};
  constexpr Type kValue{Font::kUiSemiBold, 18};
  constexpr Type kChip{Font::kMonoBold, 11, 0.1f};
  std::vector<std::array<ImGuiID, 2>> ids;
  bool changed = false;

  auto when = [&](int64_t created) {
    constexpr uint64_t kUnixEpoch = 116'444'736'000'000'000ULL;
    std::string text = FormatDate(uint64_t(created) * 10'000'000ULL + kUnixEpoch, language_);
    std::time_t seconds = std::time_t(created);
    std::tm local = {};
    if (localtime_s(&local, &seconds) == 0) {
      char time_text[16];
      std::snprintf(time_text, sizeof(time_text), ", %02d:%02d", local.tm_hour, local.tm_min);
      text += time_text;
    }
    return text;
  };
  auto kind_name = [&](saves::Kind kind) {
    switch (kind) {
      case saves::Kind::kManual: return t_.saves_kind_manual;
      case saves::Kind::kBeforeRestore: return t_.saves_kind_before_restore;
      case saves::Kind::kBeforeVersion: return t_.saves_kind_before_version;
      default: return t_.saves_kind_auto;
    }
  };
  // The actions, each asked first where it cannot be undone.
  auto restore = [&](const saves::Backup& backup) {
    if (game_running_) {
      SavesMessage(t_.saves_game_running, true);
      return;
    }
    char text[1024];
    std::snprintf(text, sizeof(text), t_.saves_restore_text, when(backup.created).c_str());
    AskConfirm(t_.saves_restore_title, text, t_.saves_restore, [this, backup] {
      if (game_running_) {
        SavesMessage(t_.saves_game_running, true);
        return;
      }
      const saves::Restored restored = saves::Restore(SavesLocation(), backup, kVersion);
      Log("saves: restoring %s: %s%s", FolderName(backup).c_str(), restored.ok ? "done" : "FAILED: ",
          restored.error.c_str());
      if (restored.ok) {
        SavesMessage(t_.saves_restored, false);
      } else {
        char failed[1024];
        std::snprintf(failed, sizeof(failed), t_.saves_failed, restored.error.c_str());
        SavesMessage(failed, true);
      }
      LoadBackups();
    });
  };
  auto toggle_pin = [&](const saves::Backup& backup) {
    saves::SetPinned(backup, !backup.pinned);
    LoadBackups();
  };
  auto remove = [&](const saves::Backup& backup) {
    char text[1024];
    std::snprintf(text, sizeof(text), t_.saves_delete_text, when(backup.created).c_str());
    AskConfirm(t_.saves_delete_title, text, t_.saves_delete, [this, backup] {
      saves::Delete(backup);
      Log("saves: backup %s deleted", FolderName(backup).c_str());
      LoadBackups();
    }, Icon::kTrash);
  };

  // The whole column scrolls, as Settings > Updates': `list` is its content, moving with the scroll.
  BeginScroll("##saves_column", ImRect(column.Min, ImVec2(column.Max.x + Px(16.0f), column.Max.y)));
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const ImRect list(origin, ImVec2(origin.x + column.GetWidth(), origin.y + column.GetHeight()));

  // --- The two cards: whose saves, the last backup ---
  float y = list.Min.y + Px(26.0f);
  {
    const float w = (list.GetWidth() - Px(16.0f)) * 0.5f;
    std::string owner = t_.saves_installation;
    if (location.profile) {
      if (const profiles::Profile* current = store_.Current()) owner = current->name;
    }
    std::string last = t_.saves_none_yet;
    if (!backups_.empty()) last = when(backups_.front().created);
    const std::string values[] = {owner, last};
    const char* labels[] = {t_.saves_profile, t_.saves_last};
    for (int c = 0; c < 2; ++c) {
      const float left = list.Min.x + (w + Px(16.0f)) * float(c);
      const ImRect card(ImVec2(left, y), ImVec2(left + w, y + Px(88.0f)));
      FillRect(card, Hex(0x100706, 179), 16.0f);
      StrokeRect(card, Hex(0xFFFFFF, 20), 16.0f);
      constexpr Type kCardValue{Font::kUiBold, 24};
      const float block = LineHeight(kSmallCaps) + Px(6.0f) + LineHeight(kCardValue);
      const float top = card.GetCenter().y - block * 0.5f;
      DrawLabel(kSmallCaps, ImVec2(card.Min.x + Px(24.0f), top), ink::kWarmNote, Upper(labels[c]));
      DrawLabel(kCardValue, ImVec2(card.Min.x + Px(24.0f), top + LineHeight(kSmallCaps) + Px(6.0f)), col::kText,
                Ellipsize(kCardValue, values[c], card.GetWidth() - Px(48.0f)));
    }
    y += Px(88.0f + 12.0f);
  }
  // What the last action did.
  if (!saves_message_.empty()) {
    constexpr Type kMessage{Font::kUiSemiBold, 17};
    const float cy = y + Px(14.0f);
    DrawIcon(saves_message_error_ ? Icon::kAlert : Icon::kCheckCircle, ImVec2(list.Min.x + Px(20.0f), cy - Px(10.0f)),
             20.0f, saves_message_error_ ? ink::kRed : ink::kGreen, 2.0f);
    LabelMid(kMessage, list.Min.x + Px(52.0f), cy, saves_message_error_ ? ink::kRed : kRowText,
             Ellipsize(kMessage, saves_message_, list.GetWidth() - Px(60.0f)));
    y += Px(32.0f);
  }

  // --- The preferences ---
  y += Px(8.0f);
  DrawLabel(kGroup, ImVec2(list.Min.x + Px(20.0f), y), ink::kWarmNote, Upper(t_.preferences));
  y += LineHeight(kGroup) + Px(8.0f);
  auto row_frame = [&](const char* id, ItemState& state, float height) {
    const ImRect r(ImVec2(list.Min.x, y), ImVec2(list.Max.x, y + Px(height)));
    state = Item(id, r);
    if (state.focused) {
      FillRect(r, Fade(col::kAccent, 0.14f), 14.0f);
      StrokeRect(r, col::kAccent, 14.0f, 2.0f);
    } else if (state.hovered) {
      FillRect(r, Hex(0xFFFFFF, 8), 14.0f);
    }
    ids.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
    if (!page_focus_) page_focus_ = ImGui::GetItemID();
    y = r.Max.y + Px(4.0f);
    return r;
  };
  {
    ItemState state;
    const ImRect r = row_frame("##save_backups_auto", state, 62.0f);
    const float cy = r.GetCenter().y;
    if (state.pressed) {
      o.save_backups = !o.save_backups;
      changed = true;
    }
    const bool value = o.save_backups;
    const ImRect sw(ImVec2(r.Max.x - Px(20.0f) - Px(52.0f), cy - Px(15.0f)), ImVec2(r.Max.x - Px(20.0f), cy + Px(15.0f)));
    FillRect(sw, value ? col::kAccent : Hex(0xFFFFFF, 41), kPill);
    draw->AddCircleFilled(ImVec2(value ? sw.Max.x - Px(15.0f) : sw.Min.x + Px(15.0f), cy), Px(11.0f),
                          value ? col::kOnAccent : ink::kWarm, 32);
    const char* shown = value ? t_.on : t_.off;
    const float vx = sw.Min.x - Px(12.0f) - MeasureText(kValue, shown).x;
    LabelMid(kValue, vx, cy, ink::kWarm, shown);
    LabelMid(kLabel, r.Min.x + Px(20.0f), cy, state.focused ? col::kText : kRowText,
             Ellipsize(kLabel, t_.saves_auto, vx - Px(24.0f) - r.Min.x - Px(20.0f)));
  }
  auto action_row = [&](const char* id, Icon icon, const char* label, const char* value) {
    ItemState state;
    const ImRect r = row_frame(id, state, 62.0f);
    const float cy = r.GetCenter().y;
    constexpr Type kOpen{Font::kUiRegular, 17};
    DrawIcon(icon, ImVec2(r.Max.x - Px(20.0f) - Px(20.0f), cy - Px(10.0f)), 20.0f, ink::kWarm, 2.0f);
    float label_right = r.Max.x - Px(60.0f);
    if (value && *value) {
      const float vx = r.Max.x - Px(52.0f) - MeasureText(kOpen, value).x;
      LabelMid(kOpen, vx, cy, ink::kWarm, value);
      label_right = vx - Px(16.0f);
    }
    LabelMid(kLabel, r.Min.x + Px(20.0f), cy, state.focused ? col::kText : kRowText,
             Ellipsize(kLabel, label, label_right - r.Min.x - Px(20.0f)));
    return state.pressed;
  };
  if (action_row("##save_backup_now", Icon::kPlus, t_.saves_backup_now, t_.saves_backup_now_value)) {
    const saves::Made made = saves::MakeBackup(location, saves::Kind::kManual, kVersion, o.save_backups_kept);
    Log("saves: Back up now: %d%s%s", int(made.result), made.error.empty() ? "" : ": ", made.error.c_str());
    switch (made.result) {
      case saves::Made::Result::kMade:
        SavesMessage(t_.saves_made, false);
        break;
      case saves::Made::Result::kUnchanged:
        SavesMessage(t_.saves_unchanged_pinned, false);
        break;
      case saves::Made::Result::kNothing:
        SavesMessage(t_.saves_nothing, true);
        break;
      default: {
        char failed[1024];
        std::snprintf(failed, sizeof(failed), t_.saves_failed, made.error.c_str());
        SavesMessage(failed, true);
        break;
      }
    }
    LoadBackups();
  }
  if (action_row("##save_backups_folder", Icon::kFolder, t_.saves_open_folder, nullptr)) {
    std::error_code ec;
    std::filesystem::create_directories(location.backups, ec);
    OpenFolder(location.backups);
  }

  // --- The backups ---
  y += Px(14.0f);
  {
    char title[128];
    std::snprintf(title, sizeof(title), t_.saves_list, int(backups_.size()));
    DrawLabel(kGroup, ImVec2(list.Min.x + Px(20.0f), y), ink::kWarmNote, Upper(title));
    y += LineHeight(kGroup) + Px(8.0f);
  }
  const saves::Backup* chosen = nullptr;
  for (const saves::Backup& backup : backups_) {
    if (FolderName(backup) == saves_chosen_) chosen = &backup;
  }
  saves_focus_backup_ = false;
  if (backups_.empty()) {
    y += Px(8.0f) + DrawParagraph(Type{Font::kUiRegular, 18}, ImVec2(list.Min.x + Px(20.0f), y + Px(8.0f)),
                                  list.GetWidth() - Px(40.0f), 1.4f, ink::kWarmQuiet, t_.saves_empty);
  } else {
    float ry = y + Px(2.0f);
    const bool mouse_moved = ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f;
    const saves::Backup* act_restore = nullptr;
    const saves::Backup* act_pin = nullptr;
    const saves::Backup* act_delete = nullptr;
    for (const saves::Backup& backup : backups_) {
      const std::string name = FolderName(backup);
      const ImRect r(ImVec2(list.Min.x + Px(2.0f), ry), ImVec2(list.Max.x - Px(2.0f), ry + Px(66.0f)));
      ImGui::PushID(name.c_str());
      const ItemState state = Item("##backup", r);
      const ImGuiID id = ImGui::GetItemID();
      ImGui::PopID();
      ids.push_back({id, id});
      if (g.NavId == id || (state.hovered && mouse_moved)) saves_chosen_ = name;
      const bool on = saves_chosen_ == name;
      if (g.NavId == id && state.focused) saves_focus_backup_ = true;
      if (on) {
        FillRect(r, state.focused ? Fade(col::kAccent, 0.14f) : Hex(0xFFFFFF, 14), 14.0f);
        if (state.focused) StrokeRect(r, col::kAccent, 14.0f, 2.0f);
      } else if (state.hovered) {
        FillRect(r, Hex(0xFFFFFF, 8), 14.0f);
      }
      // The date and its kind under it; at the right the size and, pinned, its chip.
      constexpr Type kDate{Font::kUiSemiBold, 19};
      constexpr Type kSub{Font::kUiRegular, 15};
      const float top = r.GetCenter().y - (LineHeight(kDate) + Px(2.0f) + LineHeight(kSub)) * 0.5f;
      float right = r.Max.x - Px(20.0f);
      const std::string size = SizeText(backup.bytes);
      right -= MeasureText(kValue, size).x;
      LabelMid(kValue, right, r.GetCenter().y, ink::kWarm, size);
      if (backup.pinned) {
        const std::string pin = Upper(t_.saves_pinned);
        right -= Px(14.0f) + MeasureText(kChip, pin).x + Px(16.0f);
        OutlineChip(kChip, right, r.GetCenter().y, pin, col::kAccent, col::kAccent, 0, 8.0f);
      }
      DrawLabel(kDate, ImVec2(r.Min.x + Px(20.0f), top), on ? col::kText : kRowText,
                Ellipsize(kDate, when(backup.created), right - Px(16.0f) - r.Min.x - Px(20.0f)));
      std::string sub = kind_name(backup.kind);
      if (!backup.version.empty()) sub += " \xC2\xB7 v" + backup.version;
      DrawLabel(kSub, ImVec2(r.Min.x + Px(20.0f), top + LineHeight(kDate) + Px(2.0f)), ink::kWarmQuiet,
                Ellipsize(kSub, sub, right - Px(16.0f) - r.Min.x - Px(20.0f)));
      // A restores (asked first); a click only chooses it, the panel's buttons act.
      if (state.pressed && PressedByNav()) act_restore = &backup;
      if (state.focused && !popup) {
        if (Pressed(PadButton::kX)) act_pin = &backup;
        if (Pressed(PadButton::kY)) act_delete = &backup;
      }
      ry = r.Max.y + Px(4.0f);
    }
    y = ry;
    if (act_restore) restore(*act_restore);
    if (act_pin) toggle_pin(*act_pin);
    if (act_delete) remove(*act_delete);
  }
  // The column's height for its scroll, then out of it.
  ImGui::SetCursorScreenPos(origin);
  ImGui::Dummy(ImVec2(1.0f, y - origin.y + Px(24.0f)));
  EndScroll();
  ColumnNav(ids);

  // --- The panel: the chosen backup, or how the backups work ---
  DrawPanel(panel, 24.0f);
  {
    const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)),
                       ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(30.0f)));
    constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
    constexpr Type kTitle{Font::kTitle, 30, -0.01f};
    constexpr Type kDesc{Font::kUiRegular, 19};
    float py = inner.Min.y;
    chosen = nullptr;
    for (const saves::Backup& backup : backups_) {
      if (FolderName(backup) == saves_chosen_) chosen = &backup;
    }
    if (!chosen) {
      DrawLabel(kKicker, ImVec2(inner.Min.x, py), col::kAccent, Upper(t_.nav_saves));
      py += LineHeight(kKicker) + Px(12.0f);
      py += DrawParagraph(kTitle, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.2f, col::kText, t_.saves_panel_title);
      py += Px(14.0f);
      char about[1024];
      std::snprintf(about, sizeof(about), t_.saves_panel_about, o.save_backups_kept);
      py += DrawParagraph(kDesc, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.45f, kPanelText, about);
      py += Px(18.0f);
      PanelNote(inner, py, Icon::kInfo, col::kAccent, Fade(col::kAccent, 0.1f), kPanelText, t_.saves_panel_kept);
    } else {
      const saves::Backup backup = *chosen;
      DrawLabel(kKicker, ImVec2(inner.Min.x, py), col::kAccent,
                Upper(std::string(t_.saves_backup_kicker) + " \xC2\xB7 " + kind_name(backup.kind)));
      py += LineHeight(kKicker) + Px(12.0f);
      py += DrawParagraph(kTitle, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.2f, col::kText, when(backup.created));
      py += Px(16.0f);
      py += PanelFact(inner, py, t_.saves_fact_size, SizeText(backup.bytes));
      py += PanelFact(inner, py, t_.saves_fact_files, std::to_string(backup.files));
      if (!backup.version.empty()) py += PanelFact(inner, py, t_.saves_fact_version, "v" + backup.version);
      py += PanelFact(inner, py, t_.saves_pinned, backup.pinned ? t_.on : t_.off);
      py += Px(18.0f);
      py += PanelNote(inner, py, Icon::kInfo, col::kAccent, Fade(col::kAccent, 0.1f), kPanelText, t_.saves_restore_note);
      py += Px(20.0f);
      // Restore, Pin, Delete (the mouse's; the controller's are A, X and Y on the row).
      PillSpec main = MainPill(PadButton::kA, 56.0f, 18.0f);
      PillSpec soft_x = SoftPill(PadButton::kX);
      PillSpec soft_y = SoftPill(PadButton::kY);
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      float bx = inner.Min.x;
      const bool can_restore = !game_running_;
      if (PillButton("##saves_restore", ImVec2(bx, py), main, t_.saves_restore, can_restore).pressed) restore(backup);
      py += Px(56.0f + 12.0f);
      const char* pin = backup.pinned ? t_.saves_unpin : t_.saves_pin;
      if (PillButton("##saves_pin", ImVec2(bx, py), soft_x, pin).pressed) toggle_pin(backup);
      bx += PillWidth(soft_x, pin) + Px(12.0f);
      if (PillButton("##saves_delete", ImVec2(bx, py), soft_y, t_.saves_delete).pressed) remove(backup);
      ImGui::PopItemFlag();
    }
  }
  if (changed) Changed();
}

}  // namespace launcher
