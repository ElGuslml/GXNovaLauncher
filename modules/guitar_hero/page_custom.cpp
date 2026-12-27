// The Custom tab (GHWoRRecomp 2026-12-10, Gustavo: the community's content apart from what is imported from the official
// games). Two sections:
//  - Characters: GHWT:DE's custom characters. At the top the folder of mods (Choose… / Change…, Import / Import again,
//    Delete, the import's progress); under it the folder's characters, a row each (its mod's name, author and version,
//    whether it is in the game, its switch), and at their right the chosen one drawn in 3D from the pack the game reads
//    (character_preview.h), turning by itself, dragged with the mouse. Only characters already imported are drawn.
//  - Songs: Clone Hero's songs (page_custom_songs.cpp).
// The import itself is page_characters.cpp's (the sources' reading, its thread); GHWT:DE is no longer in Mods > Import or
// Mods > Characters.

#include "platform.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <SDL3/SDL_gamepad.h>
#include <imgui_internal.h>

#include "guitar_hero.h"
#include "game.h"
#include "launcher_log.h"
#include "mod_packs.h"
#include "ui/gfx.h"

namespace launcher {

using namespace ui;

namespace {

// A character's initials for its badge: the first letters of its first two words.
std::string Initials(const std::string& name) {
  std::string out;
  bool start = true;
  for (char c : name) {
    const bool letter = std::isalnum(uint8_t(c)) || (uint8_t(c) & 0x80);
    if (letter && start && (uint8_t(c) & 0x80) == 0) out += char(std::toupper(uint8_t(c)));
    start = !letter;
    if (out.size() == 2) break;
  }
  return out.empty() ? "?" : out;
}

// One row of the list: a mod of the folder, a character of the pack, or both.
struct Row {
  std::string name, by;           // its name; "author · version"
  const WtdeMod* mod = nullptr;   // in the folder
  const ImportedLook* look = nullptr;  // in the pack (the game has it)
  std::string key;                // custom_selected_'s: the look's id, else "mod:" and its folder
  std::string reason_kind;        // left out (not compatible): its step ("ini", "skin", ...); empty otherwise
  std::string reason;             // the import's own words (English)
};

}  // namespace

void GuitarHero::CustomCharactersCategory(const ImRect& rect) {
  ImGuiContext& g = *GImGui;
  // A left-out mod's reason, by the step it failed in.
  auto ReasonText = [this](const std::string& kind) -> std::string {
    return kind == "ini"        ? gt().custom_reason_ini
           : kind == "skin"     ? gt().custom_reason_skin
           : kind == "skeleton" ? gt().custom_reason_skeleton
           : kind == "textures" ? gt().custom_reason_textures
           : kind == "size"     ? gt().custom_reason_size
                                : gt().custom_reason_other;
  };
  custom_focus_kind_ = 0;
  preview_shown_ = false;
  if (!character_sources_ && !character_scan_.valid()) ReadCharacterSources();
  if (!mod_packs_read_) ReadModPacks();
  const CharacterSource* source = nullptr;
  if (character_sources_) {
    for (const CharacterSource& s : *character_sources_) {
      if (s.game == SourceGame::kGhwtde) source = &s;
    }
  }
  const bool importing = character_import_ != nullptr;
  const bool this_importing = importing && character_import_->game == SourceGame::kGhwtde;
  const std::string pack_folder = PackFolderName(SourceGame::kGhwtde);
  size_t pack_index = SIZE_MAX;
  bool pack_on = false;
  if (mod_packs_) {
    for (size_t i = 0; i < mod_packs_->packs.size(); ++i) {
      if (mod_packs_->packs[i].folder == pack_folder) pack_index = i, pack_on = mod_packs_->packs[i].on;
    }
  }
  const std::vector<std::string>& off = own_.imported_off;
  auto look_on = [&](const std::string& id) { return std::find(off.begin(), off.end(), id) == off.end(); };

  // The rows: the folder's mods in the import's order, each with its look when the pack has it; then the pack's looks
  // whose mod is no longer in the folder.
  std::vector<Row> rows;
  int in_game = 0;
  if (source) {
    for (const WtdeMod& m : source->mods) {
      Row r;
      r.mod = &m;
      r.name = m.name;
      r.by = m.author;
      if (!m.version.empty()) r.by += (r.by.empty() ? "" : " \xC2\xB7 ") + m.version;
      for (const ImportedLook& l : source->looks) {
        if (!m.problem && l.group == m.group) r.look = &l;
      }
      r.key = r.look ? r.look->id : "mod:" + m.folder;
      // Not compatible: its character.ini unreadable, or left out by the last import (the pack's left_out.txt).
      if (m.problem) {
        r.reason_kind = "ini";
      } else if (auto it = source->left_out.find(m.folder); !r.look && it != source->left_out.end()) {
        r.reason_kind = it->second.kind;
        r.reason = it->second.reason;
      }
      rows.push_back(std::move(r));
    }
    for (const ImportedLook& l : source->looks) {
      if (std::any_of(rows.begin(), rows.end(), [&](const Row& r) { return r.look == &l; })) continue;
      Row r;
      r.look = &l;
      r.name = l.group_name.empty() ? l.group : l.group_name;
      r.key = l.id;
      rows.push_back(std::move(r));
    }
    for (const Row& r : rows) in_game += r.look ? 1 : 0;
  }

  // What the frame asks for, done after it.
  bool browse = false, import = false, remove = false, cancel = false;
  std::optional<std::pair<std::string, bool>> switched;  // a look's id, on
  std::vector<std::array<ImGuiID, 2>> ids;
  ImGuiID first_id = 0;

  // --- The folder's card: its path and state at the left, its buttons at the right ---
  constexpr Type kLabel{Font::kSemiBold, 12, 0.08f};
  constexpr Type kPath{Font::kSemiBold, 16};
  constexpr Type kSmall{Font::kRegular, 14};
  const ImRect card(rect.Min, ImVec2(rect.Max.x, rect.Min.y + Px(this_importing ? 84.0f : 72.0f)));
  FillRect(card, col::kCard, 12.0f);
  const ButtonSpec primary{ButtonKind::kPrimary, Type{Font::kSemiBold, 15}, 40, 16, 10};
  const ButtonSpec ghost{ButtonKind::kGhost, Type{Font::kSemiBold, 15}, 40, 16, 10};
  const ButtonSpec danger{ButtonKind::kDanger, Type{Font::kSemiBold, 15}, 40, 14, 10, Icon::kTrash, 16, 2.0f};
  const bool chosen = !own_.ghwtde_folder.empty();
  const bool found = source && !source->found.empty();
  const bool imported = source && !source->looks.empty();
  struct Control {
    int kind;  // 0 choose, 1 import, 2 delete, 3 cancel
    const ButtonSpec* spec;
    const char* label;
    float x;
  };
  std::vector<Control> controls;
  float control_x = card.Max.x - Px(16.0f);
  auto place = [&](int kind, const ButtonSpec* spec, const char* label) {
    control_x -= ButtonWidth(*spec, label);
    controls.push_back({kind, spec, label, control_x});
    control_x -= Px(10.0f);
  };
  if (this_importing) {
    place(3, &ghost, t_.cancel);
  } else {
    if (imported) place(2, &danger, t_.mod_packs_remove);
    if (found) place(1, &primary, imported ? gt().custom_import_again : gt().custom_import);
    place(0, found ? &ghost : &primary, chosen ? gt().custom_change : gt().custom_choose);
  }
  const float button_y = card.Min.y + Px(16.0f);
  for (auto it = controls.rbegin(); it != controls.rend(); ++it) {
    const char* id = it->kind == 0 ? "##choose" : it->kind == 1 ? "##import" : it->kind == 2 ? "##delete" : "##cancel";
    const bool enabled = it->kind == 3 || !importing;
    if (Button(id, ImVec2(it->x, button_y), *it->spec, it->label, enabled)) {
      browse = browse || it->kind == 0;
      import = import || it->kind == 1;
      remove = remove || it->kind == 2;
      cancel = cancel || it->kind == 3;
    }
    if (enabled) {
      ids.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
      if (!first_id) first_id = ImGui::GetItemID();
    }
  }
  // Its buttons as one row for the controller (left and right between them).
  if (ids.size() > 1) {
    std::array<ImGuiID, 2> row = {ids.front()[0], ids.back()[0]};
    ids.clear();
    ids.push_back(row);
  }
  const float text_x = card.Min.x + Px(20.0f);
  const float text_width = std::max(Px(60.0f), control_x - Px(10.0f) - text_x);
  DrawLabel(kLabel, ImVec2(text_x, card.Min.y + Px(13.0f)), col::kLabel, Title(gt().custom_folder));
  const std::string path = chosen ? own_.ghwtde_folder : std::string(gt().custom_no_folder);
  DrawLabel(kPath, ImVec2(text_x, card.Min.y + Px(13.0f) + LineHeight(kLabel) + Px(2.0f)),
            chosen ? col::kText : col::kTextMuted, Ellipsize(kPath, path, text_width));
  std::string state;
  ImU32 state_color = col::kTextDim;
  char text[512];
  if (this_importing) {
    std::snprintf(text, sizeof(text), gt().characters_importing, int(character_import_->done), int(character_import_->total));
    state = text;
    state_color = col::kTextMuted;
  } else if (!characters_notice_.empty() && characters_notice_game_ == SourceGame::kGhwtde) {
    state = characters_notice_;
    state_color = characters_notice_error_ ? col::kError : col::kSuccess;
  } else if (!source) {
    state = "\xE2\x80\xA6";
  } else if (chosen && !found && !imported) {
    state = gt().custom_none;
  } else if (!chosen && !imported) {
    state = gt().characters_ghwtde_choose;
  } else if (imported && pack_index != SIZE_MAX && !pack_on) {
    state = gt().characters_off_in_packs;
    state_color = col::kGlyphY;
  } else if (imported && found && !source->outdated.empty()) {
    // An older importer brought them (import_versions.h): importing again has something new for them.
    std::snprintf(text, sizeof(text), gt().gx_import_update, gt().import_kind_characters);
    state = text;
    state_color = col::kAccent;
  } else {
    std::snprintf(text, sizeof(text), gt().custom_counts, int(rows.size()), in_game);
    state = text;
  }
  const float state_y = card.Min.y + Px(13.0f) + LineHeight(kLabel) + Px(2.0f) + LineHeight(kPath) + Px(1.0f);
  DrawLabel(kSmall, ImVec2(text_x, state_y), state_color, Ellipsize(kSmall, state, text_width));
  if (this_importing) {
    const int total = character_import_->total;
    const float bar_y = state_y + LineHeight(kSmall) + Px(6.0f);
    Progress(ImRect(ImVec2(text_x, bar_y), ImVec2(card.Max.x - Px(20.0f), bar_y + Px(4.0f))),
             total ? float(character_import_->done) / float(total) : 0.0f, col::kChip, col::kAccent);
  }

  // --- The list (left) and the preview (right), over the foot's note ---
  const float foot_height = Px(52.0f);
  const float top = card.Max.y + Px(16.0f);
  const float bottom = rect.Max.y - foot_height - Px(8.0f);
  const float list_width = std::clamp(rect.GetWidth() * 0.46f, Px(320.0f), Px(560.0f));
  const ImRect list(ImVec2(rect.Min.x, top), ImVec2(rect.Min.x + list_width, bottom));
  const ImRect panel(ImVec2(list.Max.x + Px(28.0f), top), ImVec2(rect.Max.x, bottom));

  // The selection: kept while it is in the list, else the first row.
  if (!rows.empty() && std::none_of(rows.begin(), rows.end(), [&](const Row& r) { return r.key == custom_selected_; })) {
    custom_selected_ = rows.front().key;
  }
  const Row* selected = nullptr;
  // The player's lists (Gustavo, 2026-12-10): a character in one at most, by its group; a section each, after GHWT:DE's
  // (the characters in none), as the game's menu orders them. Without lists, no sections.
  const std::vector<GuitarHeroOptions::CustomList>& lists = own_.custom_lists;
  auto group_of = [](const Row& r) -> std::string {
    return r.look ? r.look->group : r.mod && !r.mod->problem ? r.mod->group : std::string();
  };
  auto list_of = [&](const std::string& group) -> int {
    for (size_t l = 0; l < lists.size() && !group.empty(); ++l) {
      if (std::find(lists[l].groups.begin(), lists[l].groups.end(), group) != lists[l].groups.end()) return int(l);
    }
    return -1;
  };
  // The menus (CustomMenuWindow): a character's (GHWT:DE, the lists, a new one) and a list's.
  auto character_menu = [&](const ImRect& anchor, const std::string& group, ImGuiID back) {
    CustomMenu m;
    m.open = true;
    m.anchor = anchor;
    m.labels.push_back("GHWT:DE");
    m.icons.push_back(Icon::kGuitar);
    for (const GuitarHeroOptions::CustomList& l : lists) {
      m.labels.push_back(l.name);
      m.icons.push_back(Icon::kList);
    }
    m.labels.push_back(gt().custom_list_new);
    m.icons.push_back(Icon::kPlus);
    m.checked = list_of(group) + 1;
    const int count = int(lists.size());
    m.pick = [this, group, count, back](int i) {
      if (i == count + 1) {
        AskCustomListName(-1, group);
      } else {
        SetCustomList(group, i - 1);
        custom_reveal_ = group;
      }
      (void)back;
    };
    custom_menu_ = std::move(m);
  };
  auto list_menu = [&](const ImRect& anchor, int list, ImGuiID back) {
    CustomMenu m;
    m.open = true;
    m.anchor = anchor;
    m.labels = {gt().custom_list_rename, gt().custom_list_up, gt().custom_list_down, gt().custom_list_delete};
    m.icons = {Icon::kPencil, Icon::kArrowUp, Icon::kArrowDown, Icon::kTrash};
    const std::string name = lists[size_t(list)].name;
    m.pick = [this, list, name, back](int i) {
      std::vector<GuitarHeroOptions::CustomList>& all = own_.custom_lists;
      if (list >= int(all.size()) || all[size_t(list)].name != name) return;
      if (i == 0) {
        AskCustomListName(list, "");
      } else if (i == 1 || i == 2) {
        const int other = list + (i == 1 ? -1 : 1);
        if (other >= 0 && other < int(all.size())) {
          std::swap(all[size_t(list)], all[size_t(other)]);
          Changed();
        }
        custom_reveal_ = "list:" + name;
        (void)back;
      } else {
        char title[256];
        std::snprintf(title, sizeof(title), gt().custom_list_delete_title, name.c_str());
        AskConfirm(title, gt().custom_list_delete_text, gt().custom_list_delete, [this, name] {
          std::erase_if(own_.custom_lists, [&](const GuitarHeroOptions::CustomList& l) { return l.name == name; });
          Log("characters: list %s deleted", name.c_str());
          Changed();
        });
      }
    };
    custom_menu_ = std::move(m);
  };
  BeginScroll("##custom_characters", ImRect(list.Min, ImVec2(list.Max.x + Px(16.0f), list.Max.y)));
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  float row_y = origin.y;
  constexpr Type kName{Font::kSemiBold, 17};
  constexpr Type kBadge{Font::kDisplayMedium, 15};
  constexpr Type kChipText{Font::kSemiBold, 11, 0.04f};
  constexpr Type kSection{Font::kDisplayMedium, 19};
  for (int section = -1; section < int(lists.size()); ++section) {
    int members = 0;
    for (const Row& r : rows) members += list_of(group_of(r)) == section ? 1 : 0;
    // Its header: GHWT:DE's a title only (and none while there are no lists); a list's a row A opens its menu on.
    if (!lists.empty() && (section >= 0 || members > 0)) {
      const ImRect header(ImVec2(origin.x, row_y + (section >= 0 || row_y > origin.y ? Px(8.0f) : 0.0f)),
                          ImVec2(origin.x + list_width, row_y + Px(section >= 0 || row_y > origin.y ? 52.0f : 44.0f)));
      const std::string title = section < 0 ? std::string("GHWT:DE") : lists[size_t(section)].name;
      char count[64];
      std::snprintf(count, sizeof(count), members == 1 ? gt().custom_list_count_one : gt().custom_list_count, members);
      if (section >= 0) {
        ImGui::PushID(1000 + section);
        ItemState state = Item("##list", header, !importing);
        const ImGuiID id = ImGui::GetItemID();
        if (!importing) ids.push_back({id, id});
        if (!first_id && !importing) first_id = id;
        if (state.focused) {
          FocusRow(header, 10.0f);
          custom_focus_kind_ = 3;
        } else if (state.hovered) {
          FillRect(header, Fade(col::kFocus, 0.04f), 10.0f);
        }
        if (state.pressed) list_menu(header, section, id);
        if (!custom_reveal_.empty() && custom_reveal_ == "list:" + title) {
          custom_reveal_.clear();
          RequestFocus(id, g.NavCursorVisible || gamepad_used_ || SDL_HasGamepad());
          ImGui::SetCursorScreenPos(header.Min);
          ImGui::SetScrollHereY(0.4f);
        }
        DrawIcon(Icon::kChevronDown, ImVec2(header.Max.x - Px(12.0f) - Px(18.0f), header.GetCenter().y - Px(9.0f)), 18.0f,
                 state.focused || state.hovered ? col::kText : col::kTextDim, 2.0f);
        ImGui::PopID();
      }
      DrawIcon(section < 0 ? Icon::kGuitar : Icon::kList, ImVec2(header.Min.x + Px(12.0f), header.GetCenter().y - Px(9.0f)),
               18.0f, section < 0 ? col::kTextDim : col::kAccentLight, 1.9f);
      const float title_x = header.Min.x + Px(40.0f);
      const float count_width = MeasureText(kSmall, count).x;
      const float title_width = std::max(Px(40.0f), header.Max.x - Px(48.0f) - count_width - Px(12.0f) - title_x);
      const std::string shown = Ellipsize(kSection, title, title_width);
      DrawLabel(kSection, ImVec2(title_x, header.Min.y), col::kText, shown, header.GetHeight());
      DrawLabel(kSmall, ImVec2(title_x + MeasureText(kSection, shown).x + Px(12.0f), header.Min.y), col::kTextDim, count,
                header.GetHeight());
      row_y = header.Max.y + Px(4.0f);
    }
  for (size_t i = 0; i < rows.size(); ++i) {
    const Row& r = rows[i];
    if (list_of(group_of(r)) != section) continue;
    const bool is_selected = r.key == custom_selected_;
    if (is_selected) selected = &r;
    ImGui::PushID(int(i));
    const ImRect row(ImVec2(origin.x, row_y), ImVec2(origin.x + list_width, row_y + Px(64.0f)));
    const bool on = r.look && look_on(r.look->id);
    ImGui::SetNextItemAllowOverlap();
    ItemState state = Item("##row", row, !importing);
    const ImGuiID row_id = ImGui::GetItemID();
    if (!importing) ids.push_back({row_id, row_id});
    if (!first_id && !importing) first_id = row_id;
    // A mod not compatible has no list button (it is not in the game).
    const std::string group = r.reason_kind.empty() ? group_of(r) : std::string();
    // After a list change: this row focused and in view.
    if (!group.empty() && custom_reveal_ == group) {
      custom_reveal_.clear();
      custom_selected_ = r.key;
      RequestFocus(row_id, g.NavCursorVisible || gamepad_used_ || SDL_HasGamepad());
      ImGui::SetCursorScreenPos(row.Min);
      ImGui::SetScrollHereY(0.4f);
    }
    // Its list button, left of the state: the list it is in (GHWT:DE when none) beside the list-with-a-plus icon; a click
    // (or X) opens the menu to put it in another.
    const int in_list = list_of(group);
    const std::string list_name = in_list >= 0 ? lists[size_t(in_list)].name : std::string("GHWT:DE");
    constexpr Type kListText{Font::kSemiBold, 13};
    const std::string list_label = Ellipsize(kListText, list_name, Px(110.0f));
    float right = row.Max.x - Px(14.0f) - (r.look ? Px(52.0f) + Px(12.0f) : 0.0f);
    const float list_width_px = Px(10.0f) + Px(18.0f) + Px(6.0f) + MeasureText(kListText, list_label).x + Px(10.0f);
    const ImRect list_button(ImVec2(right - list_width_px, row.GetCenter().y - Px(15.0f)), ImVec2(right, row.GetCenter().y + Px(15.0f)));
    if (state.focused) {
      FocusRow(row, 12.0f);
      custom_focus_kind_ = r.look ? 1 : group.empty() ? 4 : 2;
      custom_selected_ = r.key;  // the controller's focus shows it
      if (!group.empty() && !importing && ButtonPressed(PadButton::kX)) character_menu(list_button, group, row_id);
    } else {
      FillRect(row, is_selected ? col::kCardRaised : Fade(col::kCard, 0.6f), 12.0f);
      if (state.hovered) FillRect(row, Fade(col::kFocus, 0.03f), 12.0f);
    }
    if (!group.empty()) {
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);  // the controller's X on the row does it
      ItemState button = Item("##list_button", list_button, !importing);
      ImGui::PopItemFlag();
      const bool lit = button.hovered || state.focused;
      FillRect(list_button, button.hovered ? Fade(col::kFocus, 0.10f) : in_list >= 0 ? Fade(col::kAccent, 0.12f) : col::kChip,
               15.0f);
      StrokeRect(list_button, in_list >= 0 ? Fade(col::kAccent, 0.45f) : col::kOutline, 15.0f);
      DrawIcon(Icon::kListPlus, ImVec2(list_button.Min.x + Px(10.0f), list_button.GetCenter().y - Px(9.0f)), 18.0f,
               lit ? col::kText : in_list >= 0 ? col::kAccentLight : col::kTextMuted, 2.0f);
      DrawLabel(kListText, ImVec2(list_button.Min.x + Px(34.0f), list_button.Min.y),
                in_list >= 0 ? col::kText : col::kTextMuted, list_label, list_button.GetHeight());
      if (button.pressed && !PressedByNav()) character_menu(list_button, group, row_id);
      state.pressed = state.pressed && !button.hovered;
      right = list_button.Min.x - Px(8.0f);
    }
    if (state.pressed) {
      if (PressedByNav() && r.look) {
        switched = {r.look->id, !on};
      } else {
        custom_selected_ = r.key;
      }
    }
    // The badge, the name and its line, the state, the switch.
    const ImRect badge(ImVec2(row.Min.x + Px(12.0f), row.GetCenter().y - Px(20.0f)),
                       ImVec2(row.Min.x + Px(52.0f), row.GetCenter().y + Px(20.0f)));
    FillRect(badge, col::kChip, 8.0f);
    const std::string initials = Initials(r.name);
    DrawLabel(kBadge, ImVec2(badge.GetCenter().x - MeasureText(kBadge, initials).x * 0.5f, badge.Min.y), col::kTextMuted,
              initials, badge.GetHeight());
    if (r.look) {
      bool value = on;
      if (Toggle("##on", ImVec2(row.Max.x - Px(14.0f) - Px(52.0f), row.GetCenter().y - Px(15.0f)), &value, !importing, false,
                 false)) {
        switched = {r.look->id, value};
      }
    }
    const bool incompatible = !r.reason_kind.empty();
    const char* chip = incompatible ? gt().custom_state_incompatible : r.look ? gt().custom_state_in_game : gt().custom_state_new;
    const ImU32 chip_color = incompatible ? col::kError : r.look ? col::kSuccess : col::kAccentLight;
    const std::string chip_text = Title(chip);
    const ImVec2 chip_size = MeasureText(kChipText, chip_text);
    const ImRect chip_box(ImVec2(right - chip_size.x - Px(12.0f), row.GetCenter().y - chip_size.y * 0.5f - Px(3.0f)),
                          ImVec2(right, row.GetCenter().y + chip_size.y * 0.5f + Px(3.0f)));
    FillRect(chip_box, Fade(chip_color, 0.13f), 4.0f);
    DrawLabel(kChipText, ImVec2(chip_box.Min.x + Px(6.0f), chip_box.Min.y + Px(3.0f)), chip_color, chip_text);
    const float name_x = badge.Max.x + Px(12.0f);
    const float name_width = std::max(Px(40.0f), chip_box.Min.x - Px(10.0f) - name_x);
    // Its line: why it is not compatible, else its author and version.
    const std::string line = incompatible ? ReasonText(r.reason_kind) : r.by;
    const bool sub = !line.empty();
    const float block = LineHeight(kName) + (sub ? Px(1.0f) + LineHeight(kSmall) : 0.0f);
    const float name_y = row.GetCenter().y - block * 0.5f;
    DrawLabel(kName, ImVec2(name_x, name_y), (r.look && !on) || incompatible ? col::kTextSoft : col::kText,
              Ellipsize(kName, r.name, name_width));
    if (sub) {
      DrawLabel(kSmall, ImVec2(name_x, name_y + LineHeight(kName) + Px(1.0f)), incompatible ? col::kError : col::kLabel,
                Ellipsize(kSmall, line, name_width));
    }
    ImGui::PopID();
    row_y = row.Max.y + Px(6.0f);
  }
  }
  ImGui::SetCursorScreenPos(origin);
  ImGui::Dummy(ImVec2(list_width, std::max(0.0f, row_y - origin.y)));
  EndScroll();

  // --- The preview ---
  FillRect(panel, col::kCard, 14.0f);
  constexpr Type kHint{Font::kRegular, 13};
  constexpr Type kTitle{Font::kDisplayMedium, 22};
  constexpr Type kLine{Font::kRegular, 15};
  const float info_height = Px(selected && selected->mod && !selected->by.empty() ? 74.0f : 56.0f);
  const ImRect view(panel.Min, ImVec2(panel.Max.x, panel.Max.y - info_height));
  const std::filesystem::path archive = ModsFolder(exe_dir_) / pack_folder / "files" / "data" / "pak" / "archive";
  const std::string stem = "cas_imported_" + std::string("ghwtde");
  if (selected && selected->look && !selected->look->mesh.empty()) {
    preview_.Show(selected->look->id, archive / (stem + ".pak.xen"), archive / (stem + ".pab.xen"), selected->look->mesh);
  } else {
    preview_.Show("", {}, {}, "");
  }
  std::string message;
  if (selected && selected->look) {
    // Turned by the mouse dragged over it, else by itself 3 s after.
    const double now = ImGui::GetTime();
    const bool over = ImGui::IsMouseHoveringRect(view.Min, view.Max) && !importing;
    if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) preview_dragging_ = true;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) preview_dragging_ = false;
    if (preview_dragging_) {
      preview_yaw_ -= ImGui::GetIO().MouseDelta.x * 0.012f;
      preview_touched_ = now;
    } else if (now - preview_touched_ > 3.0) {
      preview_yaw_ += ImGui::GetIO().DeltaTime * 0.55f;
    }
    preview_yaw_ = std::fmod(preview_yaw_, 6.2831853f);
    const int width = std::max(1, int(view.GetWidth())), height = std::max(1, int(view.GetHeight()));
    const ImVec4 c = ImGui::ColorConvertU32ToFloat4(col::kCard);
    const float clear[4] = {c.x, c.y, c.z, 1.0f};
    ID3D11ShaderResourceView* picture =
        preview_.Draw(gfx::Device(), gfx::Context(), width, height, preview_yaw_, 0.10f, clear);
    if (picture) {
      // The bottom corners square: the info strip continues it.
      ImGui::GetWindowDrawList()->AddImageRounded(ImTextureID(picture), view.Min, view.Max, ImVec2(0, 0), ImVec2(1, 1),
                                                  IM_COL32_WHITE, Px(14.0f), ImDrawFlags_RoundCornersTop);
      preview_shown_ = true;
      const std::string hint = gt().custom_preview_drag;
      DrawLabel(kHint, ImVec2(view.Max.x - Px(14.0f) - MeasureText(kHint, hint).x, view.Min.y + Px(12.0f)),
                col::kTextDim, hint);
    } else if (!preview_.error().empty()) {
      char failed[512];
      std::snprintf(failed, sizeof(failed), gt().custom_preview_failed, preview_.error().c_str());
      message = failed;
    } else {
      message = gt().custom_preview_loading;
      preview_shown_ = true;  // drawn again until it is ready
    }
  } else if (selected && !selected->reason_kind.empty()) {
    // Not compatible: why, and the import's own words for one who reports it.
    char left[768];
    std::snprintf(left, sizeof(left), gt().custom_preview_left_out, ReasonText(selected->reason_kind).c_str());
    message = left;
    if (!selected->reason.empty()) message += " (" + selected->reason + ")";
  } else if (selected) {
    message = gt().custom_preview_new;
  }
  if (!message.empty()) {
    DrawIcon(Icon::kInfo, ImVec2(view.GetCenter().x - Px(11.0f), view.GetCenter().y - Px(36.0f)), 22.0f, col::kTextDim, 1.9f);
    // One line centered, or a paragraph under the icon when it is longer than the view.
    const float w = std::min(view.GetWidth() - Px(40.0f), Px(380.0f));
    const float line_width = MeasureText(kLine, message).x;
    const float x = line_width <= w ? view.GetCenter().x - line_width * 0.5f : view.GetCenter().x - w * 0.5f;
    DrawParagraph(kLine, ImVec2(x, view.GetCenter().y), w, 1.4f, col::kTextMuted, message);
  }
  // The strip under it: the name, and its mod's author and version.
  const ImRect info(ImVec2(panel.Min.x, view.Max.y), panel.Max);
  FillRect(ImRect(info.Min, ImVec2(info.Max.x, info.Min.y + Snap(Px(1.0f)))), col::kHairline);
  if (selected) {
    const float iw = info.GetWidth() - Px(36.0f);
    DrawLabel(kTitle, ImVec2(info.Min.x + Px(18.0f), info.Min.y + Px(12.0f)), col::kText, Ellipsize(kTitle, selected->name, iw));
    if (!selected->by.empty()) {
      DrawLabel(kLine, ImVec2(info.Min.x + Px(18.0f), info.Min.y + Px(14.0f) + LineHeight(kTitle)), col::kTextMuted,
                Ellipsize(kLine, selected->by, iw));
    }
  }

  // --- The foot: what an import makes, and whose research it rests on ---
  const ImRect foot(ImVec2(rect.Min.x, rect.Max.y - foot_height), rect.Max);
  FillRect(ImRect(foot.Min, ImVec2(foot.Max.x, foot.Min.y + Snap(Px(1.0f)))), col::kHairline);
  {
    constexpr Type kNote{Font::kRegular, 14};
    const float note_x = foot.Min.x + Px(28.0f);
    const float note_width = foot.Max.x - note_x;
    const float note_y =
        foot.GetCenter().y - DrawParagraph(kNote, ImVec2(0, 0), note_width, 1.4f, 0, gt().custom_note, false) * 0.5f;
    DrawIcon(Icon::kInfo, ImVec2(foot.Min.x, note_y + (Px(14.0f) * 1.4f - Px(18.0f)) * 0.5f), 18.0f, col::kTextDim, 1.9f);
    DrawParagraph(kNote, ImVec2(note_x, note_y), note_width, 1.4f, col::kTextMuted, gt().custom_note);
  }

  // The controller: up and down through the card's buttons and the rows, left back to the categories.
  ColumnNav(ids);
  for (const auto& id : ids) {
    if (g.NavId == id[0] && g.NavMoveSubmitted && g.NavMoveDir == ImGuiDir_Left) {
      RequestFocus(category_focus_);
      ImGui::NavMoveRequestCancel();
    }
  }
  page_focus_ = first_id;
  settings_row_focus_ = first_id;
  if (std::any_of(ids.begin(), ids.end(), [&](const auto& id) { return id[0] == g.NavId || id[1] == g.NavId; })) {
    back_focus_ = category_focus_;
  }

  CustomMenuWindow();

  if (cancel && character_import_) {
    Log("characters: cancelling the import");
    character_import_->cancel = true;
  } else if (remove) {
    RemoveImportedCharacters(SourceGame::kGhwtde);
  } else if (import && source) {
    StartCharacterImport(SourceGame::kGhwtde, source->found);
  } else if (browse) {
    BrowseCharacterSource(SourceGame::kGhwtde);
  } else if (switched) {
    // Switched on while the pack is off in Mods > Packs: the pack on too, or the game would not show it.
    if (switched->second && pack_index != SIZE_MAX && !pack_on) SwitchModPack(pack_index, true);
    SetLooksOn({switched->first}, switched->second);
  }

  // Y: what the section does.
  if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) && ButtonPressed(PadButton::kY)) {
    OpenInfo(t_.more_info, t_.group_custom_characters, gt().custom_help,
             {gt().custom_help_folder, gt().custom_help_import, gt().custom_help_lists, gt().custom_help_switches,
              gt().custom_help_preview});
  }
}

// A name for a list: trimmed, without the file's separators (| = ,) and in letters the game's fonts have (Latin);
// empty when it is not one.
static std::string CustomListName(const std::string& typed) {
  size_t a = 0, b = typed.size();
  while (a < b && std::isspace(uint8_t(typed[a]))) ++a;
  while (b > a && std::isspace(uint8_t(typed[b - 1]))) --b;
  const std::string name = typed.substr(a, b - a);
  for (size_t i = 0; i < name.size();) {
    uint32_t c = uint8_t(name[i]);
    const int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    if (n > 1) c &= (0xFF >> (n + 1));
    for (int k = 1; k < n && i + k < name.size(); ++k) c = (c << 6) | (uint8_t(name[i + k]) & 0x3F);
    i += size_t(n);
    if (c == '|' || c == '=' || c == ',' || c < 0x20 || c == 0xB7 || c > 0x24F) return {};
  }
  return name;
}

static bool SameName(const std::string& a, const std::string& b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           return std::tolower(uint8_t(x)) == std::tolower(uint8_t(y));
         });
}

void GuitarHero::SetCustomList(const std::string& group, int list) {
  std::vector<GuitarHeroOptions::CustomList>& lists = own_.custom_lists;
  for (GuitarHeroOptions::CustomList& l : lists) std::erase(l.groups, group);
  if (list >= 0 && list < int(lists.size())) lists[size_t(list)].groups.push_back(group);
  Log("characters: %s in %s", group.c_str(), list >= 0 && list < int(lists.size()) ? lists[size_t(list)].name.c_str() : "no list");
  Changed();
}

void GuitarHero::AskCustomListName(int list, std::string group) {
  const bool rename = list >= 0 && list < int(own_.custom_lists.size());
  const std::string old_name = rename ? own_.custom_lists[size_t(list)].name : std::string();
  OpenTextSheet(t_.group_custom_characters, rename ? gt().custom_list_rename_title : gt().custom_list_new_title,
                gt().custom_list_sheet_text, old_name, "", 24, [this, list, rename, old_name, group](const std::string& typed) {
                  std::vector<GuitarHeroOptions::CustomList>& lists = own_.custom_lists;
                  const std::string name = CustomListName(typed);
                  if (typed.find_first_not_of(" \t") == std::string::npos) return std::string(gt().custom_list_error_empty);
                  if (name.empty()) return std::string(gt().custom_list_error_letters);
                  for (const GuitarHeroOptions::CustomList& l : lists) {
                    if (SameName(l.name, name) && !(rename && l.name == old_name)) return std::string(gt().custom_list_error_taken);
                  }
                  if (rename) {
                    for (GuitarHeroOptions::CustomList& l : lists) {
                      if (l.name == old_name) l.name = name;
                    }
                    Log("characters: list %s renamed %s", old_name.c_str(), name.c_str());
                    custom_reveal_ = "list:" + name;
                    if (custom_view_ == "list:" + old_name) custom_view_ = "list:" + name;
                  } else {
                    for (GuitarHeroOptions::CustomList& l : lists) std::erase(l.groups, group);
                    lists.push_back({name, group.empty() ? std::vector<std::string>{} : std::vector<std::string>{group}});
                    custom_reveal_ = group.empty() ? "list:" + name : group;
                    if (group.empty()) custom_view_ = "list:" + name;  // a new list from the column: shown
                    Log("characters: list %s made%s%s", name.c_str(), group.empty() ? "" : " with ", group.c_str());
                  }
                  Changed();
                  return std::string();
                });
  (void)list;
}

void GuitarHero::SuggestCustomLists(const std::vector<std::pair<std::string, std::string>>& folders,
                             const std::filesystem::path& root) {
  std::map<std::string, std::vector<std::string>> by_folder;   // lower case -> its characters' groups
  for (const auto& [group, folder] : folders) by_folder[folder].push_back(group);
  std::vector<GuitarHeroOptions::CustomList>& lists = own_.custom_lists;
  auto in_a_list = [&](const std::string& group) {
    return std::any_of(lists.begin(), lists.end(), [&](const GuitarHeroOptions::CustomList& l) {
      return std::find(l.groups.begin(), l.groups.end(), group) != l.groups.end();
    });
  };
  int made = 0, put = 0;
  for (const auto& [folder, groups] : by_folder) {
    if (groups.size() < 2) continue;  // a folder of one character is its mod's own (a zip unpacked in a folder)
    // Its name as the folder has it (the sources list paths in lower case).
    std::string shown = folder;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
      const std::u8string u8 = entry.path().filename().u8string();
      const std::string name(u8.begin(), u8.end());
      std::string lower = name;
      for (char& c : lower) c = char(std::tolower(uint8_t(c)));
      if (lower == folder) shown = name;
    }
    std::string name = CustomListName(shown);
    if (name.empty()) name = CustomListName(folder);
    if (name.empty()) continue;
    if (name.size() > 24) name.resize(24);
    auto list = std::find_if(lists.begin(), lists.end(), [&](const GuitarHeroOptions::CustomList& l) { return SameName(l.name, name); });
    for (const std::string& group : groups) {
      if (in_a_list(group)) continue;
      if (list == lists.end()) {
        lists.push_back({name, {}});
        list = lists.end() - 1;
        ++made;
      }
      list->groups.push_back(group);
      ++put;
    }
  }
  if (!made && !put) return;
  Log("characters: GHWT:DE: %d lists made from the folders, %d characters put in lists", made, put);
  if (made) {
    char text[256];
    std::snprintf(text, sizeof(text), gt().custom_list_suggested, made);
    characters_notice_ += (characters_notice_.empty() ? "" : " ") + std::string(text);
  }
  Changed();
}

void GuitarHero::CustomMenuWindow() {
  // As Mods > Highway's folder menu: a card under the anchor's right side, the controller's focus on its first item
  // (or the one checked), up and down move, A or a click picks, B, Escape or a click outside closes it.
  constexpr const char* kPopup = "##custom_menu";
  if (!custom_menu_.open) return;
  if (!custom_menu_.opened) ImGui::OpenPopup(kPopup);
  const int count = int(custom_menu_.labels.size());
  const float row_height = Px(44.0f);
  const float padding = Px(6.0f);
  const int shown = std::min(count, 9);
  const ImVec2 size(Px(custom_menu_.width), padding * 2.0f + row_height * float(shown));
  ImVec2 pos(custom_menu_.anchor.Max.x - size.x, custom_menu_.anchor.Max.y + Px(6.0f));
  ImGuiViewport* viewport = ImGui::GetMainViewport();
  const float bottom = viewport->Pos.y + viewport->Size.y - Snap(Px(52.0f));
  if (pos.y + size.y > bottom) pos.y = custom_menu_.anchor.Min.y - Px(6.0f) - size.y;
  pos.x = std::max(pos.x, viewport->Pos.x + Px(8.0f));
  ImGui::SetNextWindowPos(Snap(pos));
  ImGui::SetNextWindowSize(size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
  if (!ImGui::BeginPopup(kPopup, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
    ImGui::PopStyleVar(4);
    if (custom_menu_.opened) custom_menu_ = CustomMenu{};  // closed by a click outside it
    return;
  }
  const bool first = !custom_menu_.opened;
  custom_menu_.opened = true;
  const ImVec2 origin = ImGui::GetWindowPos();
  const ImRect card(origin, ImVec2(origin.x + size.x, origin.y + size.y));
  FillRect(card, col::kCardRaised, 12.0f);
  StrokeRect(card, col::kHairline, 12.0f);
  // More items than fit: they scroll (the focus keeps the one in focus in view).
  ImGui::SetCursorScreenPos(ImVec2(card.Min.x + padding, card.Min.y + padding));
  ImGui::BeginChild("##custom_menu_items", ImVec2(size.x - padding * 2.0f, row_height * float(shown)), ImGuiChildFlags_None,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground);
  const ImVec2 items = ImGui::GetCursorScreenPos();
  constexpr Type kItem{Font::kSemiBold, 15};
  int picked = -1;
  const int focus_on = custom_menu_.checked >= 0 ? custom_menu_.checked : 0;
  // A controller's X opens some of these menus and is also ImGui's menu button: its release moves the focus from the
  // items' child window to the popup itself, so the items take it again then.
  const bool take_focus = first || ImGui::IsKeyReleased(ImGuiKey_GamepadFaceLeft);
  for (int i = 0; i < count; ++i) {
    const ImRect r(ImVec2(items.x, items.y + row_height * float(i)),
                   ImVec2(items.x + size.x - padding * 2.0f, items.y + row_height * float(i + 1)));
    if (take_focus && i == focus_on) {
      ImGui::SetKeyboardFocusHere();
      ImGui::SetScrollHereY(0.5f);
    }
    ImGui::PushID(i);
    ItemState state = Item("##item", r);
    ImGui::PopID();
    if (state.focused || state.hovered) {
      FillRect(r, state.focused ? Fade(col::kAccent, 0.16f) : Fade(col::kFocus, 0.06f), 8.0f);
    }
    DrawIcon(custom_menu_.icons[size_t(i)], ImVec2(r.Min.x + Px(14.0f), r.GetCenter().y - Px(9.0f)), 18.0f,
             state.focused ? col::kText : col::kTextMuted, 1.9f);
    const bool checked = i == custom_menu_.checked;
    DrawLabel(kItem, ImVec2(r.Min.x + Px(44.0f), r.Min.y), state.focused || state.hovered || checked ? col::kText : col::kTextSoft,
              Ellipsize(kItem, custom_menu_.labels[size_t(i)], r.GetWidth() - Px(54.0f) - (checked ? Px(26.0f) : 0.0f)),
              r.GetHeight());
    if (checked) {
      DrawIcon(Icon::kCheck, ImVec2(r.Max.x - Px(12.0f) - Px(18.0f), r.GetCenter().y - Px(9.0f)), 18.0f, col::kAccent, 2.2f);
    }
    if (state.pressed) picked = i;
  }
  ImGui::Dummy(ImVec2(1.0f, row_height * float(count) - (ImGui::GetCursorScreenPos().y - items.y)));
  ImGui::EndChild();
  const bool cancel = !first && (ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
                                 ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false));
  if (picked >= 0 || cancel) {
    std::function<void(int)> pick = std::move(custom_menu_.pick);
    custom_menu_ = CustomMenu{};
    ImGui::CloseCurrentPopup();
    if (picked >= 0 && pick) pick(picked);
  }
  ImGui::EndPopup();
  ImGui::PopStyleVar(4);
}

}  // namespace launcher
