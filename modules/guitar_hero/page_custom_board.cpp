// GXNova's Custom > Characters page (GHWoRRecomp 2026-12-11, Gustavo: "puedes crear la vista de los import custom
// character"; his answers: the page is drawn by us in the style of Import's pages, it lives inside DLC > Custom, and it has
// the folder and its mods, the 3D preview and the player's lists). Page::kDlcCustomCharacters draws its own column, as a
// source game's page does: the way back to Custom, a card for GHWT:DE and the note on whose research the import rests; in
// the middle the folder's card (Choose… / Change…, Import / Import again, Delete, the import's progress) and under it the
// folder's mods, a row each (its name, author and version, whether it is in the game, the player's list it is in, its
// switch), the player's lists as sections after GHWT:DE's own; at the right the panel: the chosen character drawn in 3D
// from the pack the game reads (character_preview.h), turning by itself or dragged, and under it its facts and what A, X
// and Y do. The import, the sources' reading and the lists' storage are page_characters.cpp's and page_custom.cpp's (the
// older page of the same content, shown with --launcher_old_pages).

#include "platform.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

#include <SDL3/SDL_gamepad.h>
#include <imgui_internal.h>

#include "clonehero_import.h"
#include "guitar_hero.h"
#include "board_widgets.h"
#include "game.h"
#include "launcher_log.h"
#include "mod_packs.h"
#include "ui/backdrop.h"
#include "ui/board.h"
#include "ui/gfx.h"

namespace launcher {

using namespace ui;

namespace {

constexpr float kTop = 150.0f;
constexpr float kBottom = 90.0f;
constexpr float kSideLeft = 72.0f;
constexpr float kSideWidth = 290.0f;
constexpr float kListLeft = 402.0f;
constexpr float kPanelWidth = 550.0f;
constexpr float kMargin = 72.0f;
constexpr float kPanelGap = 40.0f;

// A character's initials for its badge: the first letters of its first two words.
std::string InitialsOf(const std::string& name) {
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
struct CharRow {
  std::string name, author, version;
  const WtdeMod* mod = nullptr;        // in the folder
  const ImportedLook* look = nullptr;  // in the pack (the game has it)
  std::string key;                     // custom_selected_'s: the look's id, else "mod:" and its folder
  std::string reason_kind;             // left out (not compatible): its step ("ini", "skin", ...); empty otherwise
  std::string reason;                  // the import's own words (English)
};

}  // namespace

void GuitarHero::CustomCharactersBoard(const ImRect& window) {
  ImGuiContext& g = *GImGui;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  import_board_hints_ = 0;
  custom_focus_kind_ = 0;
  preview_shown_ = false;
  if (!character_sources_ && !character_scan_.valid()) ReadCharacterSources();
  if (!mod_packs_read_) ReadModPacks();

  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || app_.confirm_.open || app_.info_.open ||
                     app_.text_sheet_.open || app_.game_running_;
  const float top = window.Min.y + Px(kTop);
  const float bottom = window.Max.y - Px(kBottom);
  const float left = window.Min.x + Px(kListLeft);
  const ImRect panel(ImVec2(window.Max.x - Px(kMargin + kPanelWidth), top), ImVec2(window.Max.x - Px(kMargin), bottom));
  const float right = panel.Min.x - Px(kPanelGap);
  const bool mouse_moved = app_.mouse_moved_frame_ >= ImGui::GetFrameCount() - 1 &&
                           (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f);

  // A left-out mod's reason, by the step it failed in.
  auto reason_text = [this](const std::string& kind) -> std::string {
    return kind == "ini"        ? gt().custom_reason_ini
           : kind == "skin"     ? gt().custom_reason_skin
           : kind == "skeleton" ? gt().custom_reason_skeleton
           : kind == "textures" ? gt().custom_reason_textures
           : kind == "size"     ? gt().custom_reason_size
                                : gt().custom_reason_other;
  };

  // --- What there is: the folder's source, the pack and the rows ---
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

  // The folder's mods in the import's order, each with its look when the pack has it; then the pack's looks whose mod is
  // no longer in the folder.
  std::vector<CharRow> rows;
  int in_game = 0;
  if (source) {
    for (const WtdeMod& m : source->mods) {
      CharRow r;
      r.mod = &m;
      r.name = m.name;
      r.author = m.author;
      r.version = m.version;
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
      if (std::any_of(rows.begin(), rows.end(), [&](const CharRow& r) { return r.look == &l; })) continue;
      CharRow r;
      r.look = &l;
      r.name = l.group_name.empty() ? l.group : l.group_name;
      r.key = l.id;
      rows.push_back(std::move(r));
    }
    for (const CharRow& r : rows) in_game += r.look ? 1 : 0;
  }
  const bool chosen_folder = !own_.ghwtde_folder.empty();
  const bool found = source && !source->found.empty();
  const bool imported = source && !source->looks.empty();

  // What the frame asks for, done after it.
  bool browse = false, do_import = false, remove = false, cancel = false;
  std::optional<std::pair<std::string, bool>> switched;  // a look's id, on
  std::vector<std::array<ImGuiID, 2>> ids;
  ImGuiID first_id = 0;
  std::vector<ImGuiID> card_buttons;  // the folder card's buttons, from the left
  ImGuiID field_nav_id = 0;           // the search field, once drawn

  // --- The column: the way back and the note (the views are drawn after the lists' menus) ---
  float note_h = 0.0f;
  {
    const float x = window.Min.x + Px(kSideLeft);
    const float w = Px(kSideWidth);
    {
      constexpr Type kBack{Font::kUiSemiBold, 18};
      const ImRect r(ImVec2(x, top + Px(4.0f)), ImVec2(x + Px(20.0f) + MeasureText(kBack, t_.gx_dlc_custom).x + Px(28.0f),
                                                       top + Px(40.0f)));
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      const ItemState state = Item("##back", r);
      ImGui::PopItemFlag();
      if (state.hovered) FillRect(r, Hex(0xFFFFFF, 10), 10.0f);
      DrawIcon(Icon::kChevronLeft, ImVec2(r.Min.x + Px(6.0f), r.GetCenter().y - Px(9.0f)), 18.0f, ink::kWarm, 2.0f);
      LabelMid(kBack, r.Min.x + Px(32.0f), r.GetCenter().y, col::kText, t_.gx_dlc_custom);
      if (state.pressed) Navigate(Page::kDlcCustom, false);
    }
    // The note: what an import makes, and whose research it rests on.
    constexpr Type kFoot{Font::kUiRegular, 15};
    note_h = DrawParagraph(kFoot, ImVec2(0, 0), w, 1.4f, 0, gt().custom_note, false);
    DrawParagraph(kFoot, ImVec2(x + Px(8.0f), bottom - note_h), w - Px(8.0f), 1.4f, ink::kWarmNote, gt().custom_note);
  }

  // --- The title and the folder's card ---
  constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
  constexpr Type kTitleType{Font::kTitle, 44, -0.02f};
  constexpr Type kIntro{Font::kUiRegular, 20};
  DrawLabel(kKicker, ImVec2(left, top), col::kAccent, "GHWT:DE");
  float y = top + LineHeight(kKicker) + Px(10.0f);
  DrawLabel(kTitleType, ImVec2(left, y), col::kText, gt().gx_custom_characters, Px(44.0f * 1.1f));
  y += Px(44.0f * 1.1f + 6.0f);
  y += DrawParagraph(kIntro, ImVec2(left, y), right - left, 1.4f, ink::kWarmQuiet, gt().gx_custom_characters_text);
  y += Px(18.0f);
  {
    const ImRect card(ImVec2(left, y), ImVec2(right, y + Px(this_importing ? 128.0f : 104.0f)));
    FillRect(card, Hex(0xFFFFFF, 8), 18.0f);
    StrokeRect(card, Hex(0xFFFFFF, 18), 18.0f);
    const float cy = card.Min.y + Px(52.0f);
    const ImRect square(ImVec2(card.Min.x + Px(22.0f), cy - Px(28.0f)), ImVec2(card.Min.x + Px(78.0f), cy + Px(28.0f)));
    FillRect(square, Fade(col::kAccent, 0.14f), 14.0f);
    DrawIcon(Icon::kFolder, ImVec2(square.GetCenter().x - Px(13.0f), square.GetCenter().y - Px(13.0f)), 26.0f, col::kAccent,
             1.8f);

    // Its buttons at the right: Cancel while it imports; else Delete, Import (again) and Choose… / Change….
    struct Control {
      int kind;  // 0 choose, 1 import, 2 delete, 3 cancel
      const char* label;
      PillLook look;
      Icon icon;
    };
    std::vector<Control> controls;
    if (this_importing) {
      controls.push_back({3, t_.cancel, PillLook::kSoft, Icon::kNone});
    } else {
      controls.push_back({0, chosen_folder ? gt().custom_change : gt().custom_choose, found ? PillLook::kSoft : PillLook::kPrimary,
                          Icon::kFolder});
      if (found) {
        controls.push_back({1, imported ? gt().custom_import_again : gt().custom_import, PillLook::kPrimary,
                            imported ? Icon::kNone : Icon::kDownload});
      }
      if (imported) controls.push_back({2, t_.mod_packs_remove, PillLook::kDanger, Icon::kTrash});
    }
    float x = card.Max.x - Px(22.0f);
    std::vector<std::pair<int, ImGuiID>> placed;
    for (const Control& c : controls) {
      PillSpec spec = SoftPill(PadButton::kA);
      spec.look = c.look;
      spec.has_key = false;
      spec.icon = c.icon;
      spec.height = 44.0f;
      spec.font = 17.0f;
      spec.pad = 20.0f;
      const float w = PillWidth(spec, c.label);
      const char* id = c.kind == 0 ? "##choose" : c.kind == 1 ? "##import" : c.kind == 2 ? "##delete" : "##cancel";
      const bool enabled = c.kind == 3 || !importing;
      const ItemState state = PillButton(id, ImVec2(x - w, cy - Px(22.0f)), spec, c.label, enabled);
      if (state.pressed && enabled) {
        browse = browse || c.kind == 0;
        do_import = do_import || c.kind == 1;
        remove = remove || c.kind == 2;
        cancel = cancel || c.kind == 3;
      }
      if (enabled) placed.push_back({c.kind, ImGui::GetItemID()});
      x -= w + Px(12.0f);
    }
    // The buttons as one row for the controller (left and right between them), the first drawn at the right.
    if (!placed.empty()) {
      for (auto it = placed.rbegin(); it != placed.rend(); ++it) card_buttons.push_back(it->second);
      first_id = placed.back().second;
    }
    const float text_x = square.Max.x + Px(22.0f);
    const float text_width = std::max(Px(60.0f), x - Px(8.0f) - text_x);
    constexpr Type kLabel{Font::kMono, 12, 0.14f};
    constexpr Type kPath{Font::kMonoMedium, 17};
    constexpr Type kState{Font::kUiRegular, 16};
    float ty = card.Min.y + Px(22.0f);
    DrawLabel(kLabel, ImVec2(text_x, ty), ink::kWarmNote, Upper(gt().gx_cc_folder_kicker));
    ty += LineHeight(kLabel) + Px(4.0f);
    const std::string path = chosen_folder ? own_.ghwtde_folder : std::string(gt().custom_no_folder);
    DrawLabel(kPath, ImVec2(text_x, ty), chosen_folder ? col::kText : ink::kWarm, Ellipsize(kPath, path, text_width));
    ty += LineHeight(kPath) + Px(4.0f);
    std::string state;
    ImU32 state_color = ink::kWarmQuiet;
    char text[512];
    if (this_importing) {
      std::snprintf(text, sizeof(text), gt().characters_importing, int(character_import_->done), int(character_import_->total));
      state = text;
    } else if (!characters_notice_.empty() && characters_notice_game_ == SourceGame::kGhwtde) {
      state = characters_notice_;
      state_color = characters_notice_error_ ? ink::kRed : ink::kGreen;
    } else if (!source) {
      state = "\xE2\x80\xA6";
    } else if (chosen_folder && !found && !imported) {
      state = gt().custom_none;
    } else if (!chosen_folder && !imported) {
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
    DrawLabel(kState, ImVec2(text_x, ty), state_color, Ellipsize(kState, state, text_width));
    if (this_importing) {
      const int total = character_import_->total;
      const ImRect bar(ImVec2(text_x, card.Max.y - Px(26.0f)), ImVec2(card.Max.x - Px(22.0f), card.Max.y - Px(22.0f)));
      FillRect(bar, Hex(0xFFFFFF, 30), 2.0f);
      const float fraction = total ? float(character_import_->done) / float(total) : 0.0f;
      FillRect(ImRect(bar.Min, ImVec2(bar.Min.x + bar.GetWidth() * fraction, bar.Max.y)), col::kAccent, 2.0f);
    }
    y = card.Max.y + Px(22.0f);
  }

  // --- The search, under the card ---
  if (!rows.empty()) {
    const ImRect field(ImVec2(left, y), ImVec2(right, y + Px(56.0f)));
    BoardField("##custom_characters_search", field, &custom_search_, 48, gt().gx_cc_search);
    const ImGuiID field_id = ImGui::GetItemID();
    ids.push_back({field_id, field_id});
    field_nav_id = field_id;
    if (g.NavId == field_id || ImGui::GetActiveID() == field_id) custom_focus_kind_ = 5;
    y = field.Max.y + Px(14.0f);
  }

  // --- The rows ---
  const std::vector<GuitarHeroOptions::CustomList>& lists = own_.custom_lists;
  auto group_of = [](const CharRow& r) -> std::string {
    return r.look ? r.look->group : r.mod && !r.mod->problem ? r.mod->group : std::string();
  };
  auto list_of = [&](const std::string& group) -> int {
    for (size_t l = 0; l < lists.size() && !group.empty(); ++l) {
      if (std::find(lists[l].groups.begin(), lists[l].groups.end(), group) != lists[l].groups.end()) return int(l);
    }
    return -1;
  };
  // The view (the column's choice: all, GHWT:DE's own, a list) and the search decide which rows are shown. A view whose
  // list is gone goes back to all.
  if (custom_view_ == "ghwtde" ? lists.empty()
      : !custom_view_.empty() && std::none_of(lists.begin(), lists.end(), [&](const GuitarHeroOptions::CustomList& l) {
          return custom_view_ == "list:" + l.name;
        })) {
    custom_view_.clear();
  }
  const std::string typed = custom_search_.empty() ? std::string() : SearchText(custom_search_);
  auto visible = [&](const CharRow& r) {
    if (!custom_view_.empty()) {
      const int l = list_of(group_of(r));
      if (custom_view_ == "ghwtde" ? l >= 0 : l < 0 || custom_view_ != "list:" + lists[size_t(l)].name) return false;
    }
    return typed.empty() || SearchText(r.name + "\n" + r.author).find(typed) != std::string::npos;
  };
  const CharRow* first_visible = nullptr;
  int shown_rows = 0;
  // The first one in the order the rows are drawn (GHWT:DE's own, then each list), not the folder's.
  for (int section = -1; section < int(lists.size()); ++section) {
    for (const CharRow& r : rows) {
      if (list_of(group_of(r)) != section || !visible(r)) continue;
      if (!first_visible) first_visible = &r;
      ++shown_rows;
    }
  }
  if (first_visible && std::none_of(rows.begin(), rows.end(), [&](const CharRow& r) { return r.key == custom_selected_ && visible(r); })) {
    custom_selected_ = first_visible->key;
  }
  const CharRow* selected = nullptr;
  // The menus (CustomMenuWindow): a character's (GHWT:DE, the lists, a new one) and a list's.
  auto character_menu = [&](const ImRect& anchor, const std::string& group) {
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
    m.pick = [this, group, count](int i) {
      if (i == count + 1) {
        AskCustomListName(-1, group);
      } else {
        SetCustomList(group, i - 1);
        custom_reveal_ = group;
      }
    };
    custom_menu_ = std::move(m);
  };
  auto list_menu = [&](const ImRect& anchor, int list) {
    CustomMenu m;
    m.open = true;
    m.anchor = anchor;
    m.labels = {gt().custom_list_rename, gt().custom_list_up, gt().custom_list_down, gt().custom_list_delete};
    m.icons = {Icon::kPencil, Icon::kArrowUp, Icon::kArrowDown, Icon::kTrash};
    const std::string name = lists[size_t(list)].name;
    m.pick = [this, list, name](int i) {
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

  // --- The column's views: all, GHWT:DE's own, each list, a new one ---
  {
    const float x = window.Min.x + Px(kSideLeft);
    const float w = Px(kSideWidth);
    const ImRect varea(ImVec2(x, top + Px(60.0f)), ImVec2(x + w + Px(8.0f), std::max(top + Px(120.0f), bottom - note_h - Px(24.0f))));
    BeginScroll("##custom_characters_views", varea);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    float vy = o.y + Px(2.0f);
    std::vector<std::array<ImGuiID, 2>> view_ids;
    constexpr Type kViewName{Font::kUiSemiBold, 18};
    constexpr Type kViewCount{Font::kUiRegular, 14};
    struct View {
      std::string key, title;
      int count;
      Icon icon;
      int list;  // its index in the lists, -1 for the first two
    };
    std::vector<View> views;
    views.push_back({"", gt().gx_cc_all, int(rows.size()), Icon::kPackage, -1});
    if (!lists.empty()) {
      int own = 0;
      for (const CharRow& r : rows) own += list_of(group_of(r)) < 0 ? 1 : 0;
      views.push_back({"ghwtde", "GHWT:DE", own, Icon::kGuitar, -1});
    }
    for (size_t l = 0; l < lists.size(); ++l) {
      int n = 0;
      for (const CharRow& r : rows) n += list_of(group_of(r)) == int(l) ? 1 : 0;
      views.push_back({"list:" + lists[l].name, lists[l].name, n, Icon::kList, int(l)});
    }
    app_.side_ids_.clear();
    app_.side_active_id_ = 0;
    for (size_t v = 0; v <= views.size(); ++v) {
      const bool is_new = v == views.size();
      ImGui::PushID(2000 + int(v));
      const ImRect entry(ImVec2(o.x, vy), ImVec2(o.x + w, vy + Px(is_new ? 52.0f : 62.0f)));
      const ItemState state = Item("##view", entry, !importing);
      const ImGuiID id = ImGui::GetItemID();
      if (!importing) {
        view_ids.push_back({id, id});
        app_.side_ids_.push_back(id);
        if (!is_new && custom_view_ == views[v].key) app_.side_active_id_ = id;
      }
      const float cy = entry.GetCenter().y;
      if (is_new) {
        FillRect(entry, state.hovered || state.focused ? Hex(0xFFFFFF, 12) : Hex(0xFFFFFF, 5), 14.0f);
        StrokeRect(entry, state.focused ? Hex(0xFFFFFF, 90) : Hex(0xFFFFFF, 28), 14.0f);
        DrawIcon(Icon::kPlus, ImVec2(entry.Min.x + Px(16.0f), cy - Px(9.0f)), 18.0f, col::kAccent, 2.0f);
        LabelMid(kViewName, entry.Min.x + Px(46.0f), cy, ink::kWarm, Ellipsize(kViewName, gt().custom_list_new, w - Px(62.0f)));
        if (state.focused) custom_focus_kind_ = 6;
        if (state.pressed && !importing) AskCustomListName(-1, "");
      } else {
        const View& view = views[v];
        const bool current = custom_view_ == view.key;
        // The view shown has a lighter fill and an accent bar; the ring is the focus's alone.
        FillRect(entry, current ? Hex(0xFFFFFF, 18) : Hex(0xFFFFFF, 8), 14.0f);
        if (current) FillRect(ImRect(ImVec2(entry.Min.x + Px(2.0f), entry.Min.y + Px(14.0f)), ImVec2(entry.Min.x + Px(5.0f), entry.Max.y - Px(14.0f))), col::kAccent, 2.0f);
        RowLook(entry, state.focused, state.hovered);
        if (state.focused) custom_focus_kind_ = view.list >= 0 ? 7 : 6;
        // After a list was made or renamed while its view is shown: focus it.
        if (current && view.list >= 0 && custom_reveal_ == view.key) {
          custom_reveal_.clear();
          RequestFocus(id, g.NavCursorVisible || gamepad_used_ || SDL_HasGamepad());
          ImGui::SetCursorScreenPos(entry.Min);
          ImGui::SetScrollHereY(0.4f);
        }
        const float title_x = entry.Min.x + Px(46.0f);
        const float room = entry.Max.x - Px(view.list >= 0 ? 52.0f : 16.0f) - title_x;
        DrawIcon(view.icon, ImVec2(entry.Min.x + Px(16.0f), cy - Px(9.0f)), 18.0f, current ? col::kAccent : ink::kWarmNote, 1.9f);
        LabelMid(kViewName, title_x, cy - Px(11.0f), current ? col::kText : ink::kWarm, Ellipsize(kViewName, view.title, room));
        char count[64];
        std::snprintf(count, sizeof(count), view.count == 1 ? gt().custom_list_count_one : gt().custom_list_count, view.count);
        LabelMid(kViewCount, title_x, cy + Px(13.0f), ink::kWarmQuiet, count);
        // A list's menu (rename, move, delete): its chevron, the right button, or X on the controller.
        bool menu = false;
        if (view.list >= 0) {
          DrawIcon(Icon::kChevronDown, ImVec2(entry.Max.x - Px(14.0f) - Px(18.0f), cy - Px(9.0f)), 18.0f,
                   state.focused || state.hovered ? col::kText : ink::kWarmNote, 2.0f);
          const bool on_chevron = ImGui::IsMouseHoveringRect(ImVec2(entry.Max.x - Px(52.0f), entry.Min.y), entry.Max);
          menu = (state.pressed && on_chevron && !PressedByNav()) || (state.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) ||
                 (state.focused && !importing && ButtonPressed(PadButton::kX));
        }
        if (menu && !importing) {
          list_menu(entry, view.list);
        } else if (state.pressed) {
          custom_view_ = view.key;
          custom_reveal_.clear();
        }
      }
      ImGui::PopID();
      vy = entry.Max.y + Px(8.0f);
    }
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(w, std::max(0.0f, vy - o.y + Px(8.0f))));
    FadeScrollEnd(window, varea);
    ColumnNav(view_ids);
    EndScroll();
  }

  const ImRect area(ImVec2(left, y), ImVec2(right + Px(16.0f), bottom));
  const float row_width = right - left;
  BeginScroll("##custom_characters_rows", area);
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  float row_y = origin.y + Px(2.0f);
  constexpr Type kName{Font::kUiBold, 19};
  constexpr Type kSub{Font::kUiRegular, 15};
  constexpr Type kBadge{Font::kDisplayMedium, 16};
  constexpr Type kChipText{Font::kUiSemiBold, 12, 0.04f};
  constexpr Type kSection{Font::kMonoBold, 13, 0.16f};
  constexpr Type kSectionNote{Font::kMonoMedium, 13, 0.06f};
  constexpr Type kListText{Font::kUiSemiBold, 14};
  for (int section = -1; section < int(lists.size()); ++section) {
    int members = 0;
    for (const CharRow& r : rows) members += list_of(group_of(r)) == section && visible(r) ? 1 : 0;
    // Its header: GHWT:DE's a title only (and none while there are no lists); a list's a row A opens its menu on.
    if (!lists.empty() && custom_view_.empty() && (section >= 0 ? members > 0 || typed.empty() : members > 0)) {
      const bool first_header = row_y <= origin.y + Px(2.0f);
      const ImRect header(ImVec2(origin.x, row_y + (first_header ? 0.0f : Px(12.0f))),
                          ImVec2(origin.x + row_width, row_y + (first_header ? 0.0f : Px(12.0f)) + Px(44.0f)));
      const std::string title = section < 0 ? std::string("GHWT:DE") : lists[size_t(section)].name;
      char count[64];
      std::snprintf(count, sizeof(count), members == 1 ? gt().custom_list_count_one : gt().custom_list_count, members);
      const float cy = header.GetCenter().y;
      if (section >= 0) {
        ImGui::PushID(1000 + section);
        const ItemState state = Item("##list", header, !importing);
        const ImGuiID id = ImGui::GetItemID();
        if (!importing) ids.push_back({id, id});
        if (!first_id && !importing) first_id = id;
        if (state.focused) {
          RowLook(header, true, false);
          custom_focus_kind_ = 3;
        } else if (state.hovered) {
          FillRect(header, Hex(0xFFFFFF, 8), 14.0f);
        }
        if (state.pressed) list_menu(header, section);
        if (!custom_reveal_.empty() && custom_reveal_ == "list:" + title) {
          custom_reveal_.clear();
          RequestFocus(id, g.NavCursorVisible || gamepad_used_ || SDL_HasGamepad());
          ImGui::SetCursorScreenPos(header.Min);
          ImGui::SetScrollHereY(0.4f);
        }
        DrawIcon(Icon::kChevronDown, ImVec2(header.Max.x - Px(14.0f) - Px(18.0f), cy - Px(9.0f)), 18.0f,
                 state.focused || state.hovered ? col::kText : ink::kWarmNote, 2.0f);
        ImGui::PopID();
      }
      DrawIcon(section < 0 ? Icon::kGuitar : Icon::kList, ImVec2(header.Min.x + Px(16.0f), cy - Px(9.0f)), 18.0f,
               section < 0 ? ink::kWarmNote : col::kAccent, 1.9f);
      const float title_x = header.Min.x + Px(46.0f);
      const float count_w = MeasureText(kSectionNote, count).x;
      const std::string shown = Ellipsize(kSection, Upper(title), std::max(Px(40.0f), header.Max.x - Px(60.0f) - count_w - title_x));
      LabelMid(kSection, title_x, cy, ink::kWarmNote, shown);
      LabelMid(kSectionNote, title_x + MeasureText(kSection, shown).x + Px(14.0f), cy, ink::kWarmOff, count);
      row_y = header.Max.y + Px(4.0f);
    }
    for (size_t i = 0; i < rows.size(); ++i) {
      const CharRow& r = rows[i];
      if (list_of(group_of(r)) != section || !visible(r)) continue;
      ImGui::PushID(int(i));
      const ImRect row(ImVec2(origin.x, row_y), ImVec2(origin.x + row_width, row_y + Px(76.0f)));
      const bool on = r.look && look_on(r.look->id);
      ImGui::SetNextItemAllowOverlap();
      const ItemState state = Item("##row", row, !importing);
      const ImGuiID row_id = ImGui::GetItemID();
      if (!importing) ids.push_back({row_id, row_id});
      if (!first_id && !importing) first_id = row_id;
      // The chosen row: the controller's focus on it, or the mouse moving over it, or a press.
      if (g.NavId == row_id && g.NavCursorVisible) custom_selected_ = r.key;
      if (state.hovered && mouse_moved && custom_selected_ != r.key) {
        custom_selected_ = r.key;
        RequestFocus(row_id, false);
      }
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
      const bool is_selected = r.key == custom_selected_;
      if (is_selected) selected = &r;
      FillRect(row, Hex(0xFFFFFF, 8), 14.0f);
      RowLook(row, is_selected, state.hovered, false, state.focused);
      const float cy = row.GetCenter().y;

      // Its switch at the right (a character in the game), left of it the list button and the state's chip.
      float right_edge = row.Max.x - Px(20.0f);
      if (r.look) {
        bool value = on;
        if (Toggle("##on", ImVec2(right_edge - Px(52.0f), cy - Px(15.0f)), &value, !importing, false, false)) {
          switched = {r.look->id, value};
        }
        right_edge -= Px(52.0f) + Px(16.0f);
      }
      const int in_list = list_of(group);
      if (!group.empty()) {
        const std::string list_name = in_list >= 0 ? lists[size_t(in_list)].name : std::string("GHWT:DE");
        const std::string list_label = Ellipsize(kListText, list_name, Px(110.0f));
        const float lw = Px(12.0f) + Px(18.0f) + Px(8.0f) + MeasureText(kListText, list_label).x + Px(14.0f);
        const ImRect list_button(ImVec2(right_edge - lw, cy - Px(17.0f)), ImVec2(right_edge, cy + Px(17.0f)));
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);  // the controller's X on the row does it
        const ItemState button = Item("##list_button", list_button, !importing);
        ImGui::PopItemFlag();
        const bool lit = button.hovered || state.focused;
        FillRect(list_button, button.hovered ? Hex(0xFFFFFF, 26) : in_list >= 0 ? Fade(col::kAccent, 0.14f) : Hex(0xFFFFFF, 14),
                 17.0f);
        StrokeRect(list_button, in_list >= 0 ? Fade(col::kAccent, 0.5f) : Hex(0xFFFFFF, 28), 17.0f);
        DrawIcon(Icon::kListPlus, ImVec2(list_button.Min.x + Px(12.0f), cy - Px(9.0f)), 18.0f,
                 lit ? col::kText : in_list >= 0 ? col::kAccent : ink::kWarm, 2.0f);
        LabelMid(kListText, list_button.Min.x + Px(38.0f), cy, in_list >= 0 ? col::kText : ink::kWarmQuiet, list_label);
        if (state.focused && !importing && ButtonPressed(PadButton::kX)) character_menu(list_button, group);
        if (button.pressed && !PressedByNav()) character_menu(list_button, group);
        right_edge = list_button.Min.x - Px(12.0f);
      }
      if (state.focused) custom_focus_kind_ = r.look ? 1 : group.empty() ? 4 : 2;
      if (state.pressed && !(!group.empty() && ImGui::IsMouseHoveringRect(ImVec2(right_edge, row.Min.y), ImVec2(row.Max.x, row.Max.y)) &&
                              !PressedByNav())) {
        if (PressedByNav() && r.look) {
          switched = {r.look->id, !on};
        } else {
          custom_selected_ = r.key;
        }
      }
      // The badge, the name and its line, the state's chip.
      const ImRect badge(ImVec2(row.Min.x + Px(16.0f), cy - Px(22.0f)), ImVec2(row.Min.x + Px(60.0f), cy + Px(22.0f)));
      FillRect(badge, Hex(0xFFFFFF, 18), 10.0f);
      const std::string initials = InitialsOf(r.name);
      LabelMid(kBadge, badge.GetCenter().x - MeasureText(kBadge, initials).x * 0.5f, cy, ink::kWarm, initials);
      const bool incompatible = !r.reason_kind.empty();
      const char* chip = incompatible ? gt().custom_state_incompatible : r.look ? gt().custom_state_in_game : gt().custom_state_new;
      const ImU32 chip_color = incompatible ? ink::kRed : r.look ? ink::kGreen : col::kAccent;
      const std::string chip_text = Title(chip);
      const ImVec2 chip_size = MeasureText(kChipText, chip_text);
      const ImRect chip_box(ImVec2(right_edge - chip_size.x - Px(16.0f), cy - chip_size.y * 0.5f - Px(4.0f)),
                            ImVec2(right_edge, cy + chip_size.y * 0.5f + Px(4.0f)));
      FillRect(chip_box, Fade(chip_color, 0.14f), 6.0f);
      LabelMid(kChipText, chip_box.Min.x + Px(8.0f), cy, chip_color, chip_text);
      const float name_x = badge.Max.x + Px(16.0f);
      const float name_width = std::max(Px(40.0f), chip_box.Min.x - Px(12.0f) - name_x);
      std::string sub = r.author;
      if (!r.version.empty()) sub += (sub.empty() ? "" : " \xC2\xB7 ") + r.version;
      if (incompatible) sub = reason_text(r.reason_kind);
      LabelMid(kName, name_x, cy - (sub.empty() ? 0.0f : Px(11.0f)), (r.look && !on) || incompatible ? ink::kWarmQuiet : col::kText,
               Ellipsize(kName, r.name, name_width));
      if (!sub.empty()) {
        LabelMid(kSub, name_x, cy + Px(14.0f), incompatible ? ink::kRed : ink::kWarmQuiet, Ellipsize(kSub, sub, name_width));
      }
      ImGui::PopID();
      row_y = row.Max.y + Px(6.0f);
    }
  }
  if (shown_rows == 0 && !rows.empty()) {
    constexpr Type kNone{Font::kUiRegular, 18};
    DrawParagraph(kNone, ImVec2(origin.x + Px(8.0f), origin.y + Px(12.0f)), row_width - Px(16.0f), 1.4f, ink::kWarmQuiet,
                  gt().gx_cc_no_match);
    row_y = origin.y + Px(60.0f);
  }
  custom_reveal_.clear();  // what a row or header could show has been shown by now
  ImGui::SetCursorScreenPos(origin);
  ImGui::Dummy(ImVec2(row_width, std::max(0.0f, row_y - origin.y + Px(24.0f))));
  FadeScrollEnd(window, area);
  // The folder card's buttons are a row of their own: left and right step along it (left from the first leaves for the
  // views), down goes to the search (else the first row), and up from the search back to the button last used.
  if (g.NavMoveSubmitted && !card_buttons.empty()) {
    static ImGuiID last_button = 0;
    const auto at = std::find(card_buttons.begin(), card_buttons.end(), g.NavId);
    if (at != card_buttons.end()) {
      last_button = g.NavId;
      if (g.NavMoveDir == ImGuiDir_Left && at != card_buttons.begin()) {
        RequestFocus(*(at - 1));
        ImGui::NavMoveRequestCancel();
      } else if (g.NavMoveDir == ImGuiDir_Right) {
        if (at + 1 != card_buttons.end()) RequestFocus(*(at + 1));
        ImGui::NavMoveRequestCancel();
      } else if (g.NavMoveDir == ImGuiDir_Down) {
        if (!ids.empty()) RequestFocus(ids.front()[0]);
        ImGui::NavMoveRequestCancel();
      } else if (g.NavMoveDir == ImGuiDir_Up) {
        if (app_.header_focus_) RequestFocus(app_.header_focus_);
        ImGui::NavMoveRequestCancel();
      }
    } else if (field_nav_id && g.NavId == field_nav_id && g.NavMoveDir == ImGuiDir_Up) {
      const bool known = std::find(card_buttons.begin(), card_buttons.end(), last_button) != card_buttons.end();
      RequestFocus(known ? last_button : card_buttons.front());
      ImGui::NavMoveRequestCancel();
    }
  }
  ColumnNav(ids);
  EndScroll();
  page_focus_ = first_id;
  settings_row_focus_ = first_id;
  back_focus_ = 0;  // B: back to Custom
  app_.SideColumnNav();  // left from the rows or the folder card: the view shown; right from a view: the rows

  // --- The panel: the chosen character ---
  ui::DrawPanel(panel, 24.0f);
  const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)),
                     ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(30.0f)));
  const float keys_top =
      PanelKeys(inner, custom_focus_kind_ == 1 ? std::initializer_list<std::pair<PadButton, const char*>>{
                                                     {PadButton::kA, t_.hint_change}, {PadButton::kX, gt().custom_list_move}}
                       : custom_focus_kind_ == 3 ? std::initializer_list<std::pair<PadButton, const char*>>{
                                                       {PadButton::kA, gt().custom_list_options}}
                       : custom_focus_kind_ == 5 ? std::initializer_list<std::pair<PadButton, const char*>>{
                                                       {PadButton::kA, t_.hint_edit}}
                       : custom_focus_kind_ == 6 ? std::initializer_list<std::pair<PadButton, const char*>>{
                                                       {PadButton::kA, t_.hint_select}}
                       : custom_focus_kind_ == 7 ? std::initializer_list<std::pair<PadButton, const char*>>{
                                                       {PadButton::kA, t_.hint_select}, {PadButton::kX, gt().custom_list_options}}
                                                 : std::initializer_list<std::pair<PadButton, const char*>>{
                                                       {PadButton::kX, gt().custom_list_move}});
  // The preview, over the panel's top: the pack's character drawn, turned by the mouse dragged over it, else by itself 3 s
  // after.
  const float view_height = Px(360.0f);
  const ImRect view(ImVec2(panel.Min.x + Px(14.0f), panel.Min.y + Px(14.0f)),
                    ImVec2(panel.Max.x - Px(14.0f), panel.Min.y + Px(14.0f) + view_height));
  const std::filesystem::path archive = ModsFolder(exe_dir_) / pack_folder / "files" / "data" / "pak" / "archive";
  const std::string stem = "cas_imported_ghwtde";
  if (selected && selected->look && !selected->look->mesh.empty()) {
    preview_.Show(selected->look->id, archive / (stem + ".pak.xen"), archive / (stem + ".pab.xen"), selected->look->mesh);
  } else {
    preview_.Show("", {}, {}, "");
  }
  std::string message;
  constexpr Type kHint{Font::kUiRegular, 14};
  constexpr Type kLine{Font::kUiRegular, 17};
  if (selected && selected->look) {
    const double now = ImGui::GetTime();
    const bool over = ImGui::IsMouseHoveringRect(view.Min, view.Max) && !importing && !popup;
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
    const ImVec4 c = ImGui::ColorConvertU32ToFloat4(Hex(0x17120F));
    const float clear[4] = {c.x, c.y, c.z, 1.0f};
    ID3D11ShaderResourceView* picture = preview_.Draw(gfx::Device(), gfx::Context(), width, height, preview_yaw_, 0.10f, clear);
    if (picture) {
      draw->AddImageRounded(ImTextureID(picture), view.Min, view.Max, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, Px(16.0f),
                            ImDrawFlags_RoundCornersAll);
      preview_shown_ = true;
      const std::string hint = gt().custom_preview_drag;
      DrawLabel(kHint, ImVec2(view.Max.x - Px(14.0f) - MeasureText(kHint, hint).x, view.Min.y + Px(12.0f)), Hex(0xFFFFFF, 110),
                hint);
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
    char left_out[768];
    std::snprintf(left_out, sizeof(left_out), gt().custom_preview_left_out, reason_text(selected->reason_kind).c_str());
    message = left_out;
    if (!selected->reason.empty()) message += " (" + selected->reason + ")";
  } else if (selected) {
    message = gt().custom_preview_new;
  }
  if (!(selected && selected->look && preview_shown_ && message.empty())) {
    FillRect(view, Hex(0xFFFFFF, 10), 16.0f);
  }
  if (!message.empty()) {
    DrawIcon(Icon::kInfo, ImVec2(view.GetCenter().x - Px(12.0f), view.GetCenter().y - Px(50.0f)), 24.0f, ink::kWarmNote, 1.9f);
    const float w = std::min(view.GetWidth() - Px(48.0f), Px(400.0f));
    DrawParagraph(kLine, ImVec2(view.GetCenter().x - w * 0.5f, view.GetCenter().y - Px(12.0f)), w, 1.4f, ink::kWarmQuiet, message);
  }
  // Under it: what it is, its facts and the state.
  if (selected) {
    PanelWriter w{inner, view.Max.y + Px(18.0f)};
    const bool incompatible = !selected->reason_kind.empty();
    w.Kicker(incompatible ? gt().custom_state_incompatible : selected->look ? gt().custom_state_in_game : gt().custom_state_new);
    w.Title(selected->name, 28.0f);
    if (w.y < keys_top - Px(60.0f) && !selected->author.empty()) w.Fact(gt().gx_cc_author, selected->author);
    if (w.y < keys_top - Px(60.0f) && !selected->version.empty()) w.Fact(gt().gx_cc_version, selected->version);
    if (w.y < keys_top - Px(60.0f) && selected->look) {
      w.Fact(gt().gx_cc_status, look_on(selected->look->id) ? gt().gx_on_word : t_.off);
      const std::string group = group_of(*selected);
      const int in_list = list_of(group);
      w.Fact(gt().gx_cc_list, in_list >= 0 ? lists[size_t(in_list)].name : std::string("GHWT:DE"));
    }
  } else if (!rows.empty()) {
    PanelWriter w{inner, view.Max.y + Px(18.0f)};
    w.Kicker(gt().gx_custom_characters);
  }

  // The lists' and characters' menus.
  CustomMenuWindow();

  if (cancel && character_import_) {
    Log("characters: cancelling the import");
    character_import_->cancel = true;
  } else if (remove) {
    RemoveImportedCharacters(SourceGame::kGhwtde);
  } else if (do_import && source) {
    StartCharacterImport(SourceGame::kGhwtde, source->found);
  } else if (browse) {
    BrowseCharacterSource(SourceGame::kGhwtde);
  } else if (switched) {
    // Switched on while the pack is off in Mods > Packs: the pack on too, or the game would not show it.
    if (switched->second && pack_index != SIZE_MAX && !pack_on) SwitchModPack(pack_index, true);
    SetLooksOn({switched->first}, switched->second);
  }

  // Y: what the section does.
  if (!popup && ButtonPressed(PadButton::kY)) {
    OpenInfo(t_.more_info, t_.group_custom_characters, gt().custom_help,
             {gt().custom_help_folder, gt().custom_help_import, gt().custom_help_lists, gt().custom_help_switches,
              gt().custom_help_preview});
  }
}

}  // namespace launcher
