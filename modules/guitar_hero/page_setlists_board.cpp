// GXNova's DLC tab, Setlist Manager (game::kSetlistManager; setlists.h), by Jazzverso: the player's downloaded songs told
// apart in the game's song list by the game they come from. At the left the DLC folder's card, its folders and packages
// with songs to move (a folder folds with A or its arrow), and the sources made so far; at the right the chosen row's
// panel: for a folder or a package the games to choose from and the button that moves its songs, for a source its
// songs and Remove. Every change is written at once and is in the game the next time it is played (the content index,
// made again before each play). The packages are read on a thread (SurveySetlists), when the page is opened and when the
// DLC folder is read again.

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <imgui_internal.h>

#include "board_widgets.h"
#include "dlc.h"
#include "game.h"
#include "guitar_hero.h"
#include "launcher_log.h"
#include "setlists.h"
#include "ui/backdrop.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

namespace {

// The design's columns (dp), as the official DLC's.
constexpr float kTop = 150.0f;
constexpr float kBottom = 90.0f;
constexpr float kListLeft = 402.0f;
constexpr float kPanelWidth = 550.0f;
constexpr float kMargin = 72.0f;
constexpr float kPanelGap = 40.0f;

constexpr Type kSection{Font::kMonoBold, 13, 0.16f};

std::string U8(const std::filesystem::path& p) {
  const std::u8string s = p.u8string();
  return std::string(s.begin(), s.end());
}

std::string Fmt(const char* format, const std::string& a) {
  char text[1024];
  std::snprintf(text, sizeof(text), format, a.c_str());
  return text;
}
std::string Fmt(const char* format, int a, int b) {
  char text[256];
  std::snprintf(text, sizeof(text), format, a, b);
  return text;
}

// A folder or a package of the player's with songs to move.
struct Node {
  std::string key;    // the row's (setlists_chosen_): "f:<path>", "i:<path>"
  std::string label;
  int depth = 0;
  bool folder = false;
  std::set<uint32_t> songs;
  std::vector<Node> children;
};

// A folder with nothing but another folder in it is one row with it ("GHWOR DLC\41560883\00000002").
void Join(Node& node, bool root) {
  while (!root && node.folder && node.children.size() == 1 && node.children[0].folder) {
    Node child = std::move(node.children[0]);
    child.label = node.label + " \\ " + child.label;
    node = std::move(child);
  }
  std::stable_sort(node.children.begin(), node.children.end(), [](const Node& a, const Node& b) {
    return a.folder != b.folder ? a.folder : a.label < b.label;
  });
  for (Node& child : node.children) Join(child, false);
}
void SetDepth(Node& node, int depth) {
  node.depth = depth;
  for (Node& child : node.children) SetDepth(child, depth + 1);
}

// The survey's packages as the player's folder has them; those extracted into the game's content under one of their own.
std::vector<Node> MakeTree(const SetlistSurvey& survey, const std::string& library, const char* installed) {
  Node roots[2];
  for (const SetlistPackage& p : survey.packages) {
    Node* at = &roots[p.installed ? 1 : 0];
    const std::string prefix = p.installed ? "i:" : "f:";
    at->songs.insert(p.songs.begin(), p.songs.end());
    size_t from = 0;
    for (size_t cut; (cut = p.path.find_first_of("/\\", from)) != std::string::npos; from = cut + 1) {
      const std::string key = prefix + p.path.substr(0, cut);
      auto it = std::find_if(at->children.begin(), at->children.end(), [&](const Node& n) { return n.key == key; });
      if (it == at->children.end()) {
        Node folder;
        folder.key = key;
        folder.label = p.path.substr(from, cut - from);
        folder.folder = true;
        at->children.push_back(std::move(folder));
        it = at->children.end() - 1;
      }
      at = &*it;
      at->songs.insert(p.songs.begin(), p.songs.end());
    }
    Node leaf;
    leaf.key = prefix + p.path;
    leaf.label = p.name.empty() ? p.path.substr(from) : p.name;
    leaf.songs.insert(p.songs.begin(), p.songs.end());
    at->children.push_back(std::move(leaf));
  }
  std::vector<Node> out;
  for (int i = 0; i < 2; ++i) {
    if (roots[i].children.empty()) continue;
    roots[i].key = i ? "i:" : "f:";
    roots[i].label = i ? installed : library;
    roots[i].folder = true;
    Join(roots[i], true);
    SetDepth(roots[i], 0);
    out.push_back(std::move(roots[i]));
  }
  return out;
}

}  // namespace

void GuitarHero::ReadSetlists() {
  if (setlists_looking_.valid() || !app_.dlc_library_) return;
  setlists_stale_ = false;
  setlists_looking_ = std::async(std::launch::async, SurveySetlists, exe_dir_, *app_.dlc_library_);
}

void GuitarHero::PollSetlists() {
  if (!setlists_looking_.valid() ||
      setlists_looking_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
    return;
  }
  try {
    setlist_survey_ = setlists_looking_.get();
    Log("Setlist Manager: %d songs in %d of %d packages (%.2f s)", setlist_survey_->songs,
        int(setlist_survey_->packages.size()), setlist_survey_->read, setlist_survey_->seconds);
  } catch (const std::exception& e) {
    Log("Setlist Manager: the packages were not read: %s", e.what());
    setlist_survey_ = SetlistSurvey{};
  }
}

// What the player chose, written; `done` is the notice when it could be.
void GuitarHero::SaveSetlistsNow(Setlists lists, const std::string& done) {
  std::string error;
  setlists_failed_ = !SaveSetlists(exe_dir_, lists, &error);
  if (setlists_failed_) {
    Log("Setlist Manager: %s", error.c_str());
    setlists_notice_ = Fmt(gt().sl_save_failed, error);
    return;
  }
  Log("Setlist Manager: %s (%d songs in %d sources)", done.c_str(), int(lists.songs.size()), int(lists.sources.size()));
  setlists_notice_ = done;
  setlists_ = std::move(lists);
  dlc_index_at_ = {};  // the index is made again before the next play
}

void GuitarHero::SetlistsBoard(const ImRect& window) {
  ImGuiContext& g = *GImGui;
  setlists_hint_ = 0;
  // Opened now: what the player has may have changed on another page (a package switched on or off).
  const bool opened = ImGui::GetFrameCount() > setlists_frame_ + 1;
  setlists_frame_ = ImGui::GetFrameCount();
  if (opened) {
    setlists_ = LoadSetlists(exe_dir_);
    setlists_notice_.clear();
    setlists_failed_ = false;
    setlists_stale_ = true;
  }
  if (!app_.dlc_listed_) {
    app_.ListDlc();
    app_.ReadDlcLibrary();
  }
  const bool scanning = app_.dlc_scan_.valid();
  if (setlists_stale_ && !scanning) ReadSetlists();
  const bool reading = scanning || setlists_looking_.valid() || !setlist_survey_;
  const bool has_folder = app_.dlc_library_ && !app_.dlc_library_->folder.empty();
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || app_.confirm_.open || app_.info_.open ||
                     app_.text_sheet_.open || app_.game_running_;
  // Not while the index is being made: it would be with what was before.
  const bool can_save = !reading && !dlc_index_job_.valid();
  const float top = window.Min.y + Px(kTop);
  const float bottom = window.Max.y - Px(kBottom);
  const float left = window.Min.x + Px(kListLeft);
  const ImRect panel(ImVec2(window.Max.x - Px(kMargin + kPanelWidth), top), ImVec2(window.Max.x - Px(kMargin), bottom));
  const float right = panel.Min.x - Px(kPanelGap);

  const std::string folder_name =
      !has_folder ? std::string(t_.gx_dlc_no_folder)
      : app_.dlc_library_->folder.has_filename() ? U8(app_.dlc_library_->folder.filename()) : U8(app_.dlc_library_->folder);
  const std::vector<Node> tree =
      setlist_survey_ ? MakeTree(*setlist_survey_, folder_name, t_.dlc_group_installed) : std::vector<Node>{};
  std::set<uint32_t> present;
  for (const Node& root : tree) present.insert(root.songs.begin(), root.songs.end());

  // The chosen row: the controller's focus on it, or a press. Not the mouse passing over, which crosses other rows on
  // its way to the panel.
  std::string& chosen = setlists_chosen_;
  ImGuiID chosen_id = 0;
  auto choose = [&](const std::string& key, const ItemState& state, ImGuiID id) {
    if ((g.NavId == id && g.NavCursorVisible) || state.pressed) chosen = key;
    if (chosen == key) chosen_id = id;
  };
  std::vector<std::array<ImGuiID, 2>> nav;
  bool to_panel = false;  // A on a package: into its panel
  std::optional<uint32_t> remove;

  // --- The title and its line ---
  constexpr Type kTitleType{Font::kTitle, 44, -0.02f};
  constexpr Type kIntro{Font::kUiRegular, 20};
  DrawLabel(kTitleType, ImVec2(left, top), col::kText, t_.gx_dlc_setlists, Px(44.0f * 1.1f));
  float y = top + Px(44.0f * 1.1f + 8.0f);
  y += DrawParagraph(kIntro, ImVec2(left, y), right - left, 1.4f, ink::kWarmQuiet, gt().sl_intro);

  // --- The folder's card ---
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImRect card(ImVec2(left, y + Px(18.0f)), ImVec2(right, y + Px(18.0f + 96.0f)));
  {
    FillRect(card, Hex(0xFFFFFF, 9), 18.0f);
    StrokeRect(card, Hex(0xFFFFFF, 22), 18.0f);
    const float cy = card.GetCenter().y;
    const ImRect tile(ImVec2(card.Min.x + Px(22.0f), cy - Px(24.0f)), ImVec2(card.Min.x + Px(70.0f), cy + Px(24.0f)));
    FillRect(tile, Fade(col::kAccent, 0.16f), 12.0f);
    if (reading) {
      const float start = float(ImGui::GetTime()) * 5.0f;
      draw->PathArcTo(tile.GetCenter(), Px(11.0f), start, start + 4.7f, 32);
      draw->PathStroke(col::kAccent, ImDrawFlags_None, Px(2.4f));
    } else {
      DrawIcon(Icon::kFolder, ImVec2(tile.GetCenter().x - Px(12.0f), tile.GetCenter().y - Px(12.0f)), 24.0f, col::kAccent,
               1.9f);
    }
    // Read again, or the folder to choose while there is none.
    const char* label = has_folder ? gt().sl_reload : t_.dlc_choose_folder;
    PillSpec spec = SoftPill(PadButton::kA);
    spec.has_key = false;
    spec.icon = has_folder ? Icon::kRefresh : Icon::kFolder;
    spec.height = 44.0f;
    spec.font = 17.0f;
    spec.pad = 20.0f;
    const float pill_w = PillWidth(spec, label);
    const ImVec2 pill_pos(card.Max.x - Px(20.0f) - pill_w, cy - Px(22.0f));
    const ItemState pill = PillButton("##setlists_reload", pill_pos, spec, label);
    const ImGuiID pill_id = ImGui::GetItemID();
    nav.push_back({pill_id, pill_id});
    choose("reload", pill, pill_id);
    if (pill.pressed) {
      setlists_notice_.clear();
      if (has_folder) {
        app_.ReadDlcLibrary();
        setlists_stale_ = true;
      } else {
        app_.BrowseDlc();
      }
    }
    const float tx = tile.Max.x + Px(18.0f);
    const float tw = pill_pos.x - Px(18.0f) - tx;
    constexpr Type kSmallCaps{Font::kMono, 12, 0.16f};
    constexpr Type kPath{Font::kMonoBold, 18};
    constexpr Type kSub{Font::kUiRegular, 15};
    LabelMid(kSmallCaps, tx, card.Min.y + Px(23.0f), ink::kWarmNote, Upper(t_.dlc_library_title));
    LabelMid(kPath, tx, card.Min.y + Px(48.0f), has_folder ? col::kText : ink::kWarmQuiet,
             Ellipsize(kPath, has_folder ? U8(app_.dlc_library_->folder) : folder_name, tw));
    std::string sub;
    ImU32 dot = ink::kGreen;
    if (!setlists_notice_.empty()) {
      sub = setlists_notice_;
      if (setlists_failed_) dot = ink::kRed;
    } else if (reading) {
      sub = gt().sl_reading;
      dot = ink::kWarmOff;
    } else if (has_folder && !app_.dlc_library_->available) {
      sub = t_.dlc_library_unavailable;
      dot = ink::kRed;
    } else {
      sub = CountText(gt().sl_found, int(present.size()));
      if (present.empty()) dot = ink::kWarmOff;
    }
    const float sub_cy = card.Min.y + Px(72.0f);
    draw->AddCircleFilled(ImVec2(tx + Px(4.0f), sub_cy), Px(4.0f), dot, 16);
    LabelMid(kSub, tx + Px(16.0f), sub_cy, setlists_failed_ ? ink::kRed : ink::kWarmQuiet, Ellipsize(kSub, sub, tw - Px(16.0f)));
  }

  // --- The folders and packages, over the sources ---
  const float lists_top = card.Max.y + Px(22.0f);
  const float lists_h = std::max(Px(160.0f), bottom - lists_top);
  const float split = lists_top + lists_h * 0.56f;
  auto section = [&](float at, const char* label) {
    LabelMid(kSection, left + Px(6.0f), at + LineHeight(kSection) * 0.5f, ink::kWarmNote, Upper(label));
    return at + LineHeight(kSection) + Px(10.0f);
  };
  auto empty = [&](const ImRect& area, const std::string& text) {
    constexpr Type kEmpty{Font::kUiRegular, 16};
    DrawParagraph(kEmpty, ImVec2(left + Px(6.0f), area.Min.y + Px(6.0f)), right - left - Px(12.0f), 1.4f, ink::kWarmOff, text);
  };
  const Node* chosen_node = nullptr;
  y = section(lists_top, gt().sl_folders);
  {
    const ImRect area(ImVec2(left, y), ImVec2(right + Px(16.0f), split));
    if (tree.empty()) {
      empty(area, reading ? gt().sl_reading : gt().sl_none);
    } else {
      BeginScroll("##setlists_tree", area);
      const ImVec2 origin = ImGui::GetCursorScreenPos();
      const float row_left = origin.x + Px(2.0f);
      const float row_right = origin.x + (right - left) - Px(2.0f);
      float ry = origin.y + Px(2.0f);
      auto row = [&](const Node& node, const auto& self) -> void {
        // The folders open by themselves at first: the player folds what is in the way.
        const bool open = node.folder && !setlists_folded_.count(node.key);
        const ImRect r(ImVec2(row_left + Px(24.0f) * float(node.depth), ry), ImVec2(row_right, ry + Px(44.0f)));
        ImGui::PushID(node.key.c_str());
        ImGui::SetNextItemAllowOverlap();
        const bool was_chosen = chosen == node.key;
        const ItemState state = Item("##setlists_row", r);
        const ImGuiID id = ImGui::GetItemID();
        nav.push_back({id, id});
        choose(node.key, state, id);
        const bool on = chosen == node.key;
        if (on) chosen_node = &node;
        const bool focused = on && g.NavCursorVisible && g.NavId == id;
        FillRect(r, on ? Fade(col::kAccent, 0.16f) : Hex(0xFFFFFF, state.hovered ? 12 : 6), 12.0f);
        if (on) StrokeRect(r, focused ? Hex(0xFFFFFF, 220) : Fade(col::kAccent, 0.8f), 12.0f, focused ? 2.0f : 1.5f);
        const float cy = r.GetCenter().y;
        bool flip = state.pressed && node.folder && was_chosen;
        if (state.pressed && !node.folder && PressedByNav()) to_panel = true;
        if (node.folder) {
          const ImRect arrow(ImVec2(r.Min.x + Px(4.0f), r.Min.y + Px(4.0f)), ImVec2(r.Min.x + Px(40.0f), r.Max.y - Px(4.0f)));
          ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
          const ItemState fold = Item("##setlists_fold", arrow);
          ImGui::PopItemFlag();
          if (fold.hovered) FillRect(arrow, Hex(0xFFFFFF, 16), 8.0f);
          if (fold.pressed) flip = true;
          DrawIcon(open ? Icon::kChevronDown : Icon::kChevronRight, ImVec2(arrow.GetCenter().x - Px(9.0f), cy - Px(9.0f)),
                   18.0f, ink::kWarmQuiet, 2.0f);
        }
        if (flip) {
          if (open) {
            setlists_folded_.insert(node.key);
          } else {
            setlists_folded_.erase(node.key);
          }
        }
        if (state.focused) setlists_hint_ = node.folder ? 1 : 0;
        DrawIcon(node.folder ? Icon::kFolder : Icon::kPackage, ImVec2(r.Min.x + Px(46.0f), cy - Px(9.0f)), 18.0f,
                 on ? col::kAccent : ink::kWarmQuiet, 1.8f);
        // At the right its songs, and where they are when all of them are in one of the sources.
        constexpr Type kCount{Font::kMono, 14};
        constexpr Type kWhere{Font::kUiSemiBold, 14};
        const std::string count = CountText(gt().n_songs, int(node.songs.size()));
        float text_right = r.Max.x - Px(16.0f) - MeasureText(kCount, count).x;
        LabelMid(kCount, text_right, cy, ink::kWarmNote, count);
        std::set<uint32_t> where;
        for (uint32_t song : node.songs) {
          const auto it = setlists_.songs.find(song);
          where.insert(it == setlists_.songs.end() ? 0 : it->second);
        }
        std::string place;
        if (where.size() > 1) {
          place = gt().sl_several;
        } else if (const auto it = setlists_.sources.find(where.empty() ? 0 : *where.begin()); it != setlists_.sources.end()) {
          place = it->second.name;
        }
        const float tx = r.Min.x + Px(76.0f);
        if (!place.empty()) {
          place = Ellipsize(kWhere, place, (text_right - tx) * 0.45f);
          text_right -= Px(16.0f) + MeasureText(kWhere, place).x;
          LabelMid(kWhere, text_right, cy, where.size() > 1 ? ink::kWarmQuiet : col::kAccent, place);
        }
        const Type name_type{on ? Font::kUiBold : Font::kUiSemiBold, 17};
        LabelMid(name_type, tx, cy, on ? col::kText : kRowText,
                 Ellipsize(name_type, node.label, std::max(Px(40.0f), text_right - Px(16.0f) - tx)));
        ImGui::PopID();
        ry = r.Max.y + Px(4.0f);
        if (open) {
          for (const Node& child : node.children) self(child, self);
        }
      };
      for (const Node& root : tree) row(root, row);
      ImGui::SetCursorScreenPos(origin);
      ImGui::Dummy(ImVec2(row_right - origin.x, ry - origin.y + Px(20.0f)));
      FadeScrollEnd(window, area);
      EndScroll();
    }
  }

  // --- The sources ---
  std::map<uint32_t, std::pair<int, int>> counts;  // a source's songs, and those in the player's packages now
  for (const auto& [song, crc] : setlists_.songs) {
    ++counts[crc].first;
    counts[crc].second += present.count(song) ? 1 : 0;
  }
  auto songs_text = [&](uint32_t crc) {
    const auto [all, here] = counts[crc];
    return all == here || reading ? CountText(gt().n_songs, all) : Fmt(gt().sl_present, here, all);
  };
  const std::vector<uint32_t> used = setlists_.Used();
  std::optional<uint32_t> chosen_source;
  y = section(split + Px(18.0f), gt().sl_sources);
  {
    const ImRect area(ImVec2(left, y), ImVec2(right + Px(16.0f), bottom));
    if (used.empty()) {
      empty(area, gt().sl_no_sources);
    } else {
      BeginScroll("##setlists_sources", area);
      const ImVec2 origin = ImGui::GetCursorScreenPos();
      const float row_left = origin.x + Px(2.0f);
      const float row_right = origin.x + (right - left) - Px(2.0f);
      float ry = origin.y + Px(2.0f);
      for (uint32_t crc : used) {
        const std::string& name = setlists_.sources.at(crc).name;
        const std::string key = "s:" + std::to_string(crc);
        const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(56.0f)));
        ImGui::PushID(int(crc));
        ImGui::SetNextItemAllowOverlap();
        const ItemState state = Item("##setlists_source", r);
        const ImGuiID id = ImGui::GetItemID();
        nav.push_back({id, id});
        choose(key, state, id);
        const bool on = chosen == key;
        if (on) chosen_source = crc;
        const bool focused = on && g.NavCursorVisible && g.NavId == id;
        FillRect(r, on ? Fade(col::kAccent, 0.16f) : Hex(0xFFFFFF, state.hovered ? 12 : 8), 14.0f);
        if (on) StrokeRect(r, focused ? Hex(0xFFFFFF, 220) : Fade(col::kAccent, 0.8f), 14.0f, focused ? 2.0f : 1.5f);
        const float cy = r.GetCenter().y;
        const ImRect badge(ImVec2(r.Min.x + Px(14.0f), cy - Px(17.0f)), ImVec2(r.Min.x + Px(48.0f), cy + Px(17.0f)));
        DrawGameBadge(badge, GameBadgeOf(crc, name), 9.0f);
        PillSpec spec = SoftPill(PadButton::kX);
        spec.has_key = false;
        spec.height = 36.0f;
        spec.font = 15.0f;
        spec.pad = 16.0f;
        const float w = PillWidth(spec, gt().dc_remove);
        const ImVec2 at(r.Max.x - Px(12.0f) - w, cy - Px(18.0f));
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        if (PillButton("##setlists_remove", at, spec, gt().dc_remove, can_save).pressed) remove = crc;
        ImGui::PopItemFlag();
        if (state.focused) {
          setlists_hint_ = 2;
          if (can_save && !popup && ButtonPressed(PadButton::kX)) remove = crc;
        }
        if (state.pressed && PressedByNav()) to_panel = true;
        constexpr Type kName{Font::kUiBold, 18};
        constexpr Type kSub{Font::kUiRegular, 15};
        const float tx = badge.Max.x + Px(16.0f);
        const float tw = at.x - Px(16.0f) - tx;
        LabelMid(kName, tx, cy - Px(10.0f), col::kText, Ellipsize(kName, name, tw));
        LabelMid(kSub, tx, cy + Px(12.0f), ink::kWarmQuiet, Ellipsize(kSub, songs_text(crc), tw));
        ImGui::PopID();
        ry = r.Max.y + Px(6.0f);
      }
      ImGui::SetCursorScreenPos(origin);
      ImGui::Dummy(ImVec2(row_right - origin.x, ry - origin.y + Px(20.0f)));
      FadeScrollEnd(window, area);
      EndScroll();
    }
  }
  ColumnNav(nav);

  // --- The panel: the chosen row ---
  ui::DrawPanel(panel, 24.0f);
  const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)),
                     ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(30.0f)));
  PanelWriter w{inner, inner.Min.y};
  std::vector<std::array<ImGuiID, 2>> panel_nav;
  ImGuiID panel_first = 0;      // where the focus enters: the game chosen, else the first button
  ImGuiID panel_second = 0;     // the button at the right of another: left goes to that one
  bool to_button = false;
  constexpr float kButton = 50.0f;
  const float buttons_y = inner.Max.y - Px(kButton);
  auto button = [&](const char* id, float& x, const char* label, PillLook look, Icon icon, bool enabled) {
    PillSpec spec = SoftPill(PadButton::kA);
    spec.look = look;
    spec.has_key = false;
    spec.icon = icon;
    spec.height = kButton;
    spec.font = 17.0f;
    spec.pad = 22.0f;
    const ItemState state = PillButton(id, ImVec2(x, buttons_y), spec, label, enabled);
    x += PillWidth(spec, label) + Px(12.0f);
    return state.pressed;
  };
  if (chosen_node) {
    const Node& node = *chosen_node;
    const std::vector<uint32_t> songs(node.songs.begin(), node.songs.end());
    w.Kicker(gt().sl_assign_kicker);
    w.Title(Ellipsize(Type{Font::kTitle, 28, -0.01f}, node.label, inner.GetWidth()), 28.0f);
    w.Text(CountText(gt().sl_assign_text, int(songs.size())), kPanelText, 17.0f);
    // The games, one chosen.
    const ImRect area(ImVec2(inner.Min.x - Px(8.0f), w.y), ImVec2(inner.Max.x + Px(16.0f), buttons_y - Px(18.0f)));
    BeginScroll("##setlists_presets", area);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float row_left = origin.x + Px(2.0f);
    const float row_right = origin.x + inner.GetWidth() + Px(8.0f);
    float ry = origin.y + Px(2.0f);
    const SetlistPreset* preset = nullptr;
    for (const SetlistPreset& p : SetlistPresets()) {
      const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(44.0f)));
      ImGui::PushID(int(p.crc));
      const ItemState state = Item("##setlists_preset", r);
      const ImGuiID id = ImGui::GetItemID();
      ImGui::PopID();
      panel_nav.push_back({id, id});
      if (state.pressed) {
        setlists_preset_ = p.crc;
        // With the controller A on the game and A again on the button.
        if (PressedByNav()) to_button = true;
      }
      const bool on = setlists_preset_ == p.crc;
      if (on) {
        preset = &p;
        panel_first = id;
        FillRect(r, Fade(col::kAccent, 0.16f), 12.0f);
        StrokeRect(r, Fade(col::kAccent, 0.8f), 12.0f, 1.5f);
      } else if (state.hovered) {
        FillRect(r, Hex(0xFFFFFF, 10), 12.0f);
      }
      if (state.focused && g.NavCursorVisible) StrokeRect(r, Hex(0xFFFFFF, 220), 12.0f, 2.0f);
      const float cy = r.GetCenter().y;
      const ImRect badge(ImVec2(r.Min.x + Px(8.0f), cy - Px(14.0f)), ImVec2(r.Min.x + Px(36.0f), cy + Px(14.0f)));
      DrawGameBadge(badge, GameBadgeOf(p.crc, p.name), 7.0f);
      float text_right = r.Max.x - Px(14.0f);
      if (const auto it = counts.find(p.crc); it != counts.end()) {
        constexpr Type kCount{Font::kMono, 14};
        const std::string text = std::to_string(it->second.first);
        text_right -= MeasureText(kCount, text).x;
        LabelMid(kCount, text_right, cy, ink::kWarmNote, text);
        text_right -= Px(12.0f);
      }
      const Type name_type{on ? Font::kUiBold : Font::kUiSemiBold, 17};
      const float tx = badge.Max.x + Px(14.0f);
      LabelMid(name_type, tx, cy, on ? col::kText : ink::kWarm, Ellipsize(name_type, p.name, text_right - tx));
      ry = r.Max.y + Px(3.0f);
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(row_right - origin.x, ry - origin.y + Px(20.0f)));
    EndScroll();
    // Its button, and the songs with the downloaded ones again when some were moved.
    float x = inner.Min.x;
    const bool move = button("##setlists_move", x, gt().sl_move, PillLook::kPrimary, Icon::kNone, can_save && preset);
    const ImGuiID move_id = ImGui::GetItemID();
    std::array<ImGuiID, 2> buttons = {move_id, move_id};
    bool put_back = false;
    if (std::any_of(songs.begin(), songs.end(), [this](uint32_t s) { return setlists_.songs.count(s) != 0; })) {
      put_back = button("##setlists_back", x, gt().sl_put_back, PillLook::kSoft, Icon::kReset, can_save);
      buttons[1] = panel_second = ImGui::GetItemID();
    }
    if (can_save) {
      panel_nav.push_back(buttons);
      if (to_button) RequestFocus(move_id);
    }
    if (move && preset) {
      Setlists next = setlists_;
      next.Assign(songs, *preset);
      SaveSetlistsNow(std::move(next), node.label + " \xE2\x86\x92 " + preset->name);
    } else if (put_back) {
      Setlists next = setlists_;
      next.PutBack(songs);
      SaveSetlistsNow(std::move(next), Fmt(gt().sl_put_back_done, node.label));
      RequestFocus(move_id, g.NavCursorVisible);
    }
  } else if (chosen_source) {
    const std::string& name = setlists_.sources.at(*chosen_source).name;
    w.Kicker(gt().sl_source_kicker);
    w.Title(name);
    w.Text(songs_text(*chosen_source) + ". " + gt().sl_source_text);
    float x = inner.Min.x;
    if (button("##setlists_remove_panel", x, gt().dc_remove, PillLook::kDanger, Icon::kTrash, can_save)) {
      remove = *chosen_source;
    }
    if (can_save) {
      panel_first = ImGui::GetItemID();
      panel_nav.push_back({panel_first, panel_first});
    }
  } else {
    w.Kicker(t_.more_info);
    w.Title(t_.gx_dlc_setlists, 30.0f);
    w.Text(gt().sl_help, kPanelText, 18.0f);
  }
  // The focus between the list and the panel: right (or A on a package) into it, left and B back to the row.
  const bool in_panel = std::any_of(panel_nav.begin(), panel_nav.end(),
                                    [&g](const auto& row) { return row[0] == g.NavId || row[1] == g.NavId; });
  if (in_panel) {
    setlists_hint_ = 0;
    back_focus_ = chosen_id;
  }
  if (chosen_id && g.NavId == chosen_id && panel_first &&
      (to_panel || (g.NavMoveSubmitted && g.NavMoveDir == ImGuiDir_Right))) {
    RequestFocus(panel_first);
    ImGui::NavMoveRequestCancel();
  } else if (in_panel && chosen_id && g.NavMoveSubmitted && g.NavMoveDir == ImGuiDir_Left && g.NavId != panel_second) {
    RequestFocus(chosen_id);
    ImGui::NavMoveRequestCancel();
  }
  ColumnNav(panel_nav);
  // Nothing chosen yet, or it is gone (a source removed): the folder's card, with what this is in the panel.
  page_focus_ = chosen_id ? chosen_id : nav.front()[0];

  // Y: what this is.
  if (!popup && ButtonPressed(PadButton::kY)) {
    OpenInfo(t_.more_info, t_.gx_dlc_setlists, gt().sl_help, {gt().sl_help_songs, gt().sl_help_off, gt().sl_help_play});
  }
  if (remove && setlists_.sources.count(*remove)) {
    app_.AskConfirm(
        Fmt(gt().sl_remove_title, setlists_.sources.at(*remove).name), gt().sl_remove_text, gt().dc_remove,
        [this, crc = *remove] {
          const auto it = setlists_.sources.find(crc);
          if (it == setlists_.sources.end()) return;
          const std::string name = it->second.name;
          Setlists next = setlists_;
          next.Remove(crc);
          setlists_chosen_.clear();
          app_.focus_page_ = true;
          SaveSetlistsNow(std::move(next), Fmt(gt().sl_put_back_done, name));
        },
        Icon::kTrash);
  }
}

}  // namespace launcher
