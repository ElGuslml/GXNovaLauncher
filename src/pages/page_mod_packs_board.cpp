// GXNova's Customize > Packs (Gustavo's 2026-12-11 design, WoR-Personalizar-Paquetes): the Mods folder's card (how many
// packs and how many on, Open the Mods folder, Add mod…; a .zip or a folder dropped on the window adds one too), a row
// per pack (its name, version and author; its description or what keeps it from being used: to prepare, made for other
// files or another game, broken, replacing files another pack on replaces; while it is prepared its progress and
// Cancel; its switch and Delete) and the chosen pack's panel (its state, the files it replaces, its size, its notes).
// The packs are mod_packs.h's, switched and deleted as page_mod_packs.cpp does.

#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include <imgui_internal.h>

#include "app.h"
#include "game.h"
#include "launcher_log.h"
#include "pages.h"
#include "ui/backdrop.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

namespace {

constexpr float kTop = 150.0f;
constexpr float kBottom = 90.0f;
constexpr float kListLeft = 402.0f;
constexpr float kPanelWidth = 550.0f;
constexpr float kMargin = 72.0f;
constexpr float kPanelGap = 40.0f;
constexpr ImU32 kPanelText = Hex(0xD8CEC8);
constexpr ImU32 kRowText = Hex(0xE9E1DC);

std::string Formatted(const char* format, const std::string& a) {
  char text[1024];
  std::snprintf(text, sizeof(text), format, a.c_str());
  return text;
}

std::string SizeText(uint64_t bytes, const char* decimal_separator) {
  char text[32];
  if (bytes >= 1024ull * 1024 * 1024) {
    std::snprintf(text, sizeof(text), "%.1f GB", double(bytes) / (1024.0 * 1024.0 * 1024.0));
  } else {
    std::snprintf(text, sizeof(text), "%.0f MB", std::max(1.0, double(bytes) / (1024.0 * 1024.0)));
  }
  std::string out = text;
  std::replace(out.begin(), out.end(), '.', decimal_separator[0]);
  return out;
}

// A text of mod.toml in the launcher's language (name_es, description_de), else its own.
const std::string& Localized(const std::map<std::string, std::string>& texts, const std::string& fallback,
                             uint32_t language) {
  const char* key = language == 3 ? "de" : language == 4 ? "fr" : language == 5 ? "es" : language == 6 ? "it" : nullptr;
  if (key) {
    auto it = texts.find(key);
    if (it != texts.end() && !it->second.empty()) return it->second;
  }
  return fallback;
}

std::string LastPart(const std::string& path) {
  const size_t slash = path.find_last_of("\\/");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

}  // namespace

void App::ModPacksBoard(const ImRect& window) {
  ImGuiContext& g = *GImGui;
  mod_packs_focus_kind_ = 0;
  if (!mod_packs_read_) ReadModPacks();
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || confirm_.open || info_.open ||
                     text_sheet_.open || game_running_;
  const float top = window.Min.y + Px(kTop);
  const float bottom = window.Max.y - Px(kBottom);
  const float left = window.Min.x + Px(kListLeft);
  const ImRect panel(ImVec2(window.Max.x - Px(kMargin + kPanelWidth), top), ImVec2(window.Max.x - Px(kMargin), bottom));
  const float right = panel.Min.x - Px(kPanelGap);
  const bool scanning = mod_packs_scan_.valid();
  const bool adding = mod_pack_adding_.valid();
  const ModPackPreparation::Progress preparing = mod_pack_preparation_.Get();
  const bool running = preparing.state == ModPackPreparation::State::kRunning;
  const size_t count = mod_packs_ ? mod_packs_->packs.size() : 0;
  const bool mouse_moved = mouse_moved_frame_ >= ImGui::GetFrameCount() - 1 &&
                           (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f);
  std::string& chosen = mod_packs_chosen_;
  ImGuiID chosen_id = 0;
  auto choose = [&](const std::string& key, const ItemState& state, ImGuiID id) {
    if (g.NavId == id && g.NavCursorVisible) chosen = key;
    if (state.hovered && mouse_moved && chosen != key) {
      chosen = key;
      RequestFocus(id, false);
    }
    if (state.pressed) chosen = key;
    if (chosen == key) chosen_id = id;
  };
  std::vector<std::array<ImGuiID, 2>> nav;

  // --- The title, its line ---
  constexpr Type kTitleType{Font::kTitle, 44, -0.02f};
  constexpr Type kIntro{Font::kUiRegular, 20};
  DrawLabel(kTitleType, ImVec2(left, top), col::kText, t_.group_packs, Px(44.0f * 1.1f));
  float y = top + Px(44.0f * 1.1f + 8.0f);
  y += DrawParagraph(kIntro, ImVec2(left, y), right - left, 1.4f, ink::kWarmQuiet, t_.gx_intro_packs);

  // --- The Mods folder's card ---
  {
    const ImRect card(ImVec2(left, y + Px(22.0f)), ImVec2(right, y + Px(22.0f + 106.0f)));
    FillRect(card, Hex(0xFFFFFF, 9), 18.0f);
    StrokeRect(card, Hex(0xFFFFFF, 22), 18.0f);
    const float cy = card.GetCenter().y;
    const ImRect tile(ImVec2(card.Min.x + Px(22.0f), cy - Px(26.0f)), ImVec2(card.Min.x + Px(74.0f), cy + Px(26.0f)));
    FillRect(tile, Fade(col::kAccent, 0.16f), 12.0f);
    if (adding || !mod_packs_) {
      ImDrawList* draw = ImGui::GetWindowDrawList();
      const float start = float(ImGui::GetTime()) * 5.0f;
      draw->PathArcTo(tile.GetCenter(), Px(11.0f), start, start + 4.7f, 32);
      draw->PathStroke(col::kAccent, ImDrawFlags_None, Px(2.4f));
    } else {
      DrawIcon(Icon::kPackage, ImVec2(tile.GetCenter().x - Px(13.0f), tile.GetCenter().y - Px(13.0f)), 26.0f, col::kAccent,
               1.9f);
    }
    // Add mod… and Open the Mods folder at the right.
    PillSpec spec = MainPill(PadButton::kA, 48.0f, 17.0f);
    spec.has_key = false;
    spec.icon = Icon::kPlus;
    spec.pad = 22.0f;
    const float add_w = PillWidth(spec, t_.gx_add_mod);
    const ImVec2 add_pos(card.Max.x - Px(22.0f) - add_w, cy - Px(24.0f));
    const ItemState add = PillButton("##packs_add", add_pos, spec, t_.gx_add_mod, !adding && !running);
    const ImGuiID add_id = ImGui::GetItemID();
    if (add.pressed) BrowseModPack();
    choose("add", add, add_id);
    constexpr Type kLink{Font::kUiSemiBold, 17};
    const float link_w = MeasureText(kLink, t_.mod_packs_open_folder).x;
    const ImRect link(ImVec2(add_pos.x - Px(24.0f) - link_w, cy - Px(16.0f)), ImVec2(add_pos.x - Px(24.0f), cy + Px(16.0f)));
    const ItemState open = Item("##packs_open", link);
    const ImGuiID open_id = ImGui::GetItemID();
    LabelMid(kLink, link.Min.x, cy, open.hovered || open.focused ? Brighten(col::kAccent) : col::kAccent,
             t_.mod_packs_open_folder);
    FillRect(ImRect(ImVec2(link.Min.x, cy + Px(12.0f)), ImVec2(link.Max.x, cy + Px(13.5f))), col::kAccent);
    if (open.focused) FocusHalo(link, 6.0f, 4.0f, 2.0f);
    if (open.pressed) {
      std::error_code ec;
      std::filesystem::create_directories(ModsFolder(exe_dir_), ec);
      OpenFolder(ModsFolder(exe_dir_));
    }
    choose("open", open, open_id);
    nav.push_back({add_id, add_id});
    // How many, and how to add one.
    const float tx = tile.Max.x + Px(20.0f);
    const float tw = link.Min.x - Px(20.0f) - tx;
    std::string head;
    ImU32 head_color = col::kText;
    if (adding) {
      head = Formatted(t_.mod_packs_adding, LastPart(mod_pack_adding_path_));
    } else if (!mod_packs_notice_.empty()) {
      head = mod_packs_notice_;
      head_color = mod_packs_notice_error_ ? ink::kRed : ink::kGreen;
    } else if (!mod_packs_) {
      head = t_.mod_packs_reading;
    } else if (count == 0) {
      head = t_.mod_packs_none;
    } else {
      char text[128];
      std::snprintf(text, sizeof(text), t_.gx_packs_count, int(count), int(mod_packs_->On()));
      head = text;
    }
    constexpr Type kHead{Font::kUiBold, 20};
    constexpr Type kSub{Font::kUiRegular, 15};
    const float sub_h = DrawParagraph(kSub, ImVec2(0, 0), tw, 1.35f, 0, t_.gx_packs_drop, false);
    const float block = LineHeight(kHead) + Px(4.0f) + sub_h;
    DrawLabel(kHead, ImVec2(tx, cy - block * 0.5f), head_color, Ellipsize(kHead, head, tw));
    DrawParagraph(kSub, ImVec2(tx, cy - block * 0.5f + LineHeight(kHead) + Px(4.0f)), tw, 1.35f, ink::kWarmQuiet,
                  t_.gx_packs_drop);
    y = card.Max.y + Px(18.0f);
  }

  // --- The packs ---
  constexpr Type kFoot{Font::kUiRegular, 15};
  const float foot_h = DrawParagraph(kFoot, ImVec2(0, 0), right - left - Px(12.0f), 1.45f, 0, t_.gx_packs_foot, false);
  const float foot_top = bottom - foot_h - Px(22.0f);
  const ImRect area(ImVec2(left, y), ImVec2(right + Px(16.0f), foot_top - Px(8.0f)));
  size_t switched = SIZE_MAX, removed = SIZE_MAX;
  bool switched_on = false, cancel = false;
  std::vector<size_t> clash(count, SIZE_MAX);
  if (count) {
    std::map<std::string, size_t> owner;
    for (size_t i = 0; i < count; ++i) {
      const ModPack& pack = mod_packs_->packs[i];
      if (!pack.on) continue;
      for (const std::string& file : pack.files) {
        auto [it, added] = owner.emplace(file, i);
        if (!added && it->second != i) {
          if (clash[i] == SIZE_MAX) clash[i] = it->second;
          if (clash[it->second] == SIZE_MAX) clash[it->second] = i;
        }
      }
    }
  }
  // A pack's second line: its state when there is something to say (an icon and a color), else its description.
  struct Line {
    std::string text;
    ImU32 color = 0;
    Icon icon = Icon::kNone;
  };
  auto line_of = [&](size_t i) {
    const ModPack& pack = mod_packs_->packs[i];
    Line line{Localized(pack.descriptions, pack.description, language_), kPanelText, Icon::kNone};
    switch (pack.state) {
      case ModPack::State::kNeedsPreparing:
        line = {t_.gx_pack_to_prepare, ink::kWarmQuiet, Icon::kInfo};
        break;
      case ModPack::State::kOtherFiles:
        line = {t_.gx_pack_other_files, ink::kYellow, Icon::kWarning};
        break;
      case ModPack::State::kOtherGame:
        line = {t_.gx_pack_other_game, ink::kRed, Icon::kWarning};
        break;
      case ModPack::State::kBroken:
        line = {t_.gx_pack_broken, ink::kRed, Icon::kWarning};
        break;
      case ModPack::State::kUnavailable:
        line = {t_.mod_packs_unavailable, ink::kYellow, Icon::kWarning};
        break;
      case ModPack::State::kReady:
        if (clash[i] != SIZE_MAX) {
          const ModPack& other = mod_packs_->packs[clash[i]];
          line = {Formatted(t_.gx_pack_clash, Localized(other.names, other.name, language_)), ink::kYellow, Icon::kWarning};
        }
        break;
    }
    return line;
  };
  if (count == 0) {
    constexpr Type kEmptyTitle{Font::kUiBold, 20};
    constexpr Type kEmpty{Font::kUiRegular, 16};
    const char* title = mod_packs_ ? t_.mod_packs_empty_title : "\xE2\x80\xA6";
    const float cy = area.GetCenter().y - Px(20.0f);
    LabelMid(kEmptyTitle, (left + right) * 0.5f - MeasureText(kEmptyTitle, title).x * 0.5f, cy, ink::kWarm, title);
    if (mod_packs_) {
      LabelMid(kEmpty, (left + right) * 0.5f - MeasureText(kEmpty, t_.mod_packs_empty_text).x * 0.5f, cy + Px(32.0f),
               ink::kWarmOff, t_.mod_packs_empty_text);
    }
  } else {
    BeginScroll("##packs_board", area);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float row_left = origin.x + Px(2.0f);
    const float row_right = origin.x + (right - left) - Px(2.0f);
    float ry = origin.y + Px(2.0f);
    for (size_t i = 0; i < count; ++i) {
      const ModPack& pack = mod_packs_->packs[i];
      const bool this_preparing = running && preparing.folder == pack.folder;
      const bool can_switch = pack.on || pack.state == ModPack::State::kReady || pack.state == ModPack::State::kNeedsPreparing;
      const bool enabled = !scanning && !adding;
      const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(this_preparing ? 100.0f : 84.0f)));
      ImGui::PushID(pack.folder.c_str());
      ImGui::SetNextItemAllowOverlap();
      const ItemState state = Item("##pack", r, enabled);
      const ImGuiID id = ImGui::GetItemID();
      if (enabled) nav.push_back({id, id});
      choose("pack:" + pack.folder, state, id);
      const bool on = chosen == "pack:" + pack.folder;
      FillRect(r, Hex(0xFFFFFF, on ? 14 : state.hovered ? 11 : 8), 16.0f);
      if (on && g.NavCursorVisible && g.NavId == id) {
        StrokeRect(r, Hex(0xFFFFFF, 220), 16.0f, 2.0f);
      } else {
        StrokeRect(r, Hex(0xFFFFFF, on ? 40 : 16), 16.0f);
      }
      if (state.focused) mod_packs_focus_kind_ = this_preparing ? 2 : 1;
      if (state.pressed && enabled) {
        if (this_preparing) {
          cancel = true;
        } else if (can_switch) {
          switched = i;
          switched_on = !pack.on;
        }
      }
      // Delete (a round button) and the switch at the right.
      const float cy = r.Min.y + Px(42.0f);
      const ImRect bin(ImVec2(r.Max.x - Px(20.0f) - Px(42.0f), cy - Px(21.0f)), ImVec2(r.Max.x - Px(20.0f), cy + Px(21.0f)));
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      const ItemState del = Item("##delete", bin, enabled && !running);
      ImGui::PopItemFlag();
      FillRect(bin, Hex(0xFFFFFF, del.hovered ? 24 : 10), kPill);
      StrokeRect(bin, Hex(0xFFFFFF, 40), kPill);
      DrawIcon(Icon::kTrash, ImVec2(bin.GetCenter().x - Px(9.0f), bin.GetCenter().y - Px(9.0f)), 18.0f,
               del.hovered ? ink::kRed : ink::kWarm, 1.9f);
      if ((del.pressed || (state.focused && !popup && ButtonPressed(PadButton::kX))) && enabled && !running) removed = i;
      const float tgx = bin.Min.x - Px(18.0f) - Px(52.0f);
      DrawToggle(ImVec2(tgx, cy - Px(15.0f)), pack.on || this_preparing, enabled && can_switch, this_preparing, state.hovered);
      // Its name, version and author; its line.
      const float tx = r.Min.x + Px(22.0f);
      const float tw = tgx - Px(20.0f) - tx;
      const std::string& name = Localized(pack.names, pack.name, language_);
      constexpr Type kName{Font::kUiBold, 20};
      constexpr Type kVersion{Font::kMono, 13};
      constexpr Type kAuthor{Font::kUiRegular, 15};
      const float ny = r.Min.y + Px(30.0f);
      const std::string name_shown = Ellipsize(kName, name, tw * 0.6f);
      LabelMid(kName, tx, ny, pack.on ? col::kText : kRowText, name_shown);
      float mx = tx + MeasureText(kName, name_shown).x + Px(10.0f);
      if (!pack.version.empty()) {
        const std::string v = "v" + pack.version;
        LabelMid(kVersion, mx, ny + Px(1.0f), ink::kWarmNote, v);
        mx += MeasureText(kVersion, v).x + Px(10.0f);
      }
      if (!pack.author.empty() && mx < tx + tw) {
        LabelMid(kAuthor, mx, ny, ink::kWarmOff, Ellipsize(kAuthor, Formatted(t_.mod_packs_by, pack.author), tx + tw - mx));
      }
      const float ly = r.Min.y + Px(57.0f);
      constexpr Type kLine{Font::kUiRegular, 16};
      if (this_preparing) {
        const int percent = preparing.total ? int(preparing.done * 100 / preparing.total) : 0;
        char text[128];
        std::snprintf(text, sizeof(text), t_.gx_pack_preparing, percent);
        LabelMid(kLine, tx, ly, ink::kWarm, text);
        const ImRect bar(ImVec2(tx, ly + Px(20.0f)), ImVec2(tx + tw - Px(90.0f), ly + Px(24.0f)));
        FillRect(bar, Hex(0xFFFFFF, 30), 2.0f);
        const float fraction = preparing.total ? float(double(preparing.done) / double(preparing.total)) : 0.0f;
        FillRect(ImRect(bar.Min, ImVec2(bar.Min.x + bar.GetWidth() * fraction, bar.Max.y)), col::kAccent, 2.0f);
        constexpr Type kCancel{Font::kUiSemiBold, 15};
        const ImRect cancel_r(ImVec2(bar.Max.x + Px(12.0f), bar.GetCenter().y - Px(14.0f)),
                              ImVec2(bar.Max.x + Px(12.0f) + MeasureText(kCancel, t_.cancel).x + Px(8.0f), bar.GetCenter().y + Px(14.0f)));
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        const ItemState c = Item("##cancel", cancel_r);
        ImGui::PopItemFlag();
        LabelMid(kCancel, cancel_r.Min.x + Px(4.0f), cancel_r.GetCenter().y, c.hovered ? col::kText : ink::kWarm, t_.cancel);
        if (c.pressed) cancel = true;
      } else {
        const Line line = line_of(i);
        float lx = tx;
        if (line.icon != Icon::kNone) {
          DrawIcon(line.icon, ImVec2(lx, ly - Px(8.0f)), 16.0f, line.color, 1.9f);
          lx += Px(24.0f);
        }
        LabelMid(kLine, lx, ly, line.color, Ellipsize(kLine, line.text, tx + tw - lx));
      }
      ImGui::PopID();
      ry = r.Max.y + Px(12.0f);
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(row_right - origin.x, ry - origin.y + Px(20.0f)));
    FadeScrollEnd(window, area);
    EndScroll();
  }
  FillRect(ImRect(ImVec2(left + Px(6.0f), foot_top), ImVec2(right, foot_top + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20));
  DrawParagraph(kFoot, ImVec2(left + Px(6.0f), foot_top + Px(14.0f)), right - left - Px(12.0f), 1.45f, ink::kWarmNote,
                t_.gx_packs_foot);
  ColumnNav(nav);
  if (chosen_id) {
    page_focus_ = chosen_id;
  } else if (!nav.empty()) {
    page_focus_ = nav.size() > 1 ? nav[1][0] : nav.front()[0];
  }

  // --- The panel: the chosen pack, or how a pack is added ---
  DrawPanel(panel, 24.0f);
  const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)), ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(30.0f)));
  constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
  constexpr Type kPanelTitle{Font::kTitle, 32, -0.01f};
  constexpr Type kDesc{Font::kUiRegular, 20};
  constexpr Type kKey{Font::kUiSemiBold, 18};
  float py = inner.Min.y;
  const ModPack* pack = nullptr;
  size_t pack_index = 0;
  for (size_t i = 0; i < count; ++i) {
    if (chosen == "pack:" + mod_packs_->packs[i].folder) {
      pack = &mod_packs_->packs[i];
      pack_index = i;
    }
  }
  if (pack) {
    const bool this_preparing = running && preparing.folder == pack->folder;
    const float keys_cy = inner.Max.y - Px(18.0f);
    const float keys_top = keys_cy - Px(22.0f) - Px(18.0f);
    FillRect(ImRect(ImVec2(inner.Min.x, keys_top), ImVec2(inner.Max.x, keys_top + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20));
    float kx = inner.Min.x;
    for (const auto& [key, label] : {std::pair{PadButton::kA, this_preparing ? t_.cancel : t_.hint_change},
                                     std::pair{PadButton::kX, t_.gx_delete_pack}}) {
      DrawKey(key, kx, keys_cy, KeyStyle::kHint, 30.0f);
      kx += KeyWidth(key, KeyStyle::kHint, 30.0f) + Px(10.0f);
      LabelMid(kKey, kx, keys_cy, col::kText, label);
      kx += MeasureText(kKey, label).x + Px(26.0f);
    }
    DrawLabel(kKicker, ImVec2(inner.Min.x, py), col::kAccent, Upper(pack->on ? t_.gx_mod_on : t_.gx_mod_off));
    py += LineHeight(kKicker) + Px(12.0f);
    py += DrawParagraph(kPanelTitle, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.15f, col::kText,
                        Localized(pack->names, pack->name, language_));
    py += Px(6.0f);
    std::string meta;
    if (!pack->version.empty()) meta = "v" + pack->version;
    if (!pack->author.empty()) meta += (meta.empty() ? "" : " \xC2\xB7 ") + Formatted(t_.mod_packs_by, pack->author);
    if (!meta.empty()) {
      DrawLabel(Type{Font::kUiRegular, 17}, ImVec2(inner.Min.x, py), ink::kWarmQuiet, meta);
      py += LineHeight(Type{Font::kUiRegular, 17}) + Px(12.0f);
    }
    const std::string desc = Localized(pack->descriptions, pack->description, language_);
    if (!desc.empty()) py += DrawParagraph(kDesc, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.45f, kPanelText, desc) + Px(16.0f);
    std::string state = pack->on ? t_.gx_pack_state_on : t_.gx_pack_state_off;
    if (this_preparing) {
      state = t_.gx_pack_state_preparing;
    } else if (pack->state != ModPack::State::kReady) {
      state = line_of(pack_index).text;
    }
    py += PanelFact(inner, py, t_.gx_pack_state, state);
    py += PanelFact(inner, py, t_.gx_pack_files, std::to_string(pack->files.size()));
    py += PanelFact(inner, py, t_.gx_dlc_size, SizeText(pack->bytes, t_.decimal_separator));
    py += Px(22.0f);
    auto note = [&](const std::string& text, bool warning) {
      if (text.empty()) return;
      const ImU32 icon = warning ? ink::kYellow : col::kAccent;
      const ImU32 fill = warning ? Fade(ink::kYellow, 0.1f) : Hex(0xFFFFFF, 12);
      const float h = PanelNote(inner, py, warning ? Icon::kWarning : Icon::kInfo, icon, fill, kRowText, text, false);
      if (py + h > keys_top - Px(10.0f)) return;
      PanelNote(inner, py, warning ? Icon::kWarning : Icon::kInfo, icon, fill, kRowText, text);
      py += h + Px(12.0f);
    };
    if (clash[pack_index] != SIZE_MAX) {
      const ModPack& other = mod_packs_->packs[clash[pack_index]];
      note(Formatted(t_.gx_pack_clash_note, Localized(other.names, other.name, language_)), true);
    }
    if (pack->state == ModPack::State::kNeedsPreparing || this_preparing) note(t_.gx_pack_patches_note, false);
  } else {
    DrawLabel(kKicker, ImVec2(inner.Min.x, py), col::kAccent, Upper(t_.group_packs));
    py += LineHeight(kKicker) + Px(12.0f);
    py += DrawParagraph(kPanelTitle, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.15f, col::kText, t_.gx_add_mod);
    py += Px(14.0f);
    DrawParagraph(kDesc, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.45f, kPanelText, t_.mod_packs_help_add);
  }

  // --- What the frame asked for ---
  if (cancel) {
    Log("mod pack %s: cancelling its preparation", preparing.folder.c_str());
    mod_pack_preparation_.Cancel();
  } else if (removed != SIZE_MAX) {
    const ModPack& p = mod_packs_->packs[removed];
    const std::string folder = p.folder;
    AskConfirm(Formatted(t_.mod_packs_remove_title, Localized(p.names, p.name, language_)), t_.mod_packs_remove_text,
               t_.mod_packs_remove, [this, folder] {
                 if (!mod_packs_) return;
                 for (size_t i = 0; i < mod_packs_->packs.size(); ++i) {
                   if (mod_packs_->packs[i].folder == folder) {
                     RemoveModPackAt(i);
                     return;
                   }
                 }
               });
  } else if (switched != SIZE_MAX) {
    SwitchModPack(switched, switched_on);
  }
  if (!popup && ButtonPressed(PadButton::kY)) {
    OpenInfo(t_.more_info, t_.group_packs, t_.mod_packs_help,
             {t_.mod_packs_help_add, t_.mod_packs_help_patches, t_.mod_packs_help_order, t_.mod_packs_note});
  }
}

}  // namespace launcher
