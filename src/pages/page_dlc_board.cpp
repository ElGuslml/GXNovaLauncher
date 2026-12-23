// GXNova's DLC tab (Gustavo's 2026-12-11 design, WoR-DLC-Oficiales): its sections at the left (the official DLC, and
// the module's Import, Custom and Setlist Manager; LT and RT change them), and the official DLC's page: the DLC folder's card (its
// path, what it holds, Choose folder… or a folder dropped on the window), the packages grouped by the game each was
// made for (a group folds with A, X switches all of it; a package's row switches it), the copies an earlier launcher
// extracted (Remove copies) and at the right the chosen row's panel: what being on means, its size, format, game and
// file. The packages are dlc.h's, read as page_dlc.cpp reads them; every change is written at once.

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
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

// The design's columns (dp), as Settings': the sections at 72, 290 wide; the page from 402 to the panel's left less
// 40; the panel 550 wide 72 from the right; all from 150 to 90 above the bottom.
constexpr float kTop = 150.0f;
constexpr float kBottom = 90.0f;
constexpr float kSideLeft = 72.0f;
constexpr float kSideWidth = 290.0f;
constexpr float kListLeft = 402.0f;
constexpr float kPanelWidth = 550.0f;
constexpr float kMargin = 72.0f;
constexpr float kPanelGap = 40.0f;

constexpr ImU32 kPanelText = Hex(0xD8CEC8);
constexpr ImU32 kRowText = Hex(0xE9E1DC);

std::string Utf8Path(const std::filesystem::path& p) {
  const std::u8string s = p.u8string();
  return std::string(reinterpret_cast<const char*>(s.data()), s.size());
}

// "1,4 GB", or "350 MB" below a gigabyte (the DLC page's).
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

// A package's row: of the DLC folder, or extracted by an earlier launcher.
struct Package {
  bool library = false;
  size_t index = 0;
  const std::string* name = nullptr;
  uint64_t bytes = 0;
  bool on = false;
  bool fits = true;
  bool copy = false;     // an extracted copy of a package of the folder
  bool covered = false;  // its songs are all imported from the player's discs
};
// A game's packages (by the header's title ID), or the extracted copies.
constexpr uint64_t kInstalledGroup = uint64_t(1) << 32;
struct Group {
  uint64_t key = 0;
  bool installed = false;
  std::string name;
  std::map<std::string, int> names;
  std::vector<Package> rows;
  size_t on = 0;
  bool fits = false;
};

}  // namespace

void App::DlcSections(const ImRect& window) {
  struct Section {
    Page page;
    const char* label;
    Icon icon;
  };
  std::vector<Section> sections = {{Page::kDlc, t_.gx_dlc_official, Icon::kPackage}};
  if (module_->HasPage(Page::kDlcImport)) sections.push_back({Page::kDlcImport, t_.gx_dlc_import, Icon::kDownload});
  if (module_->HasPage(Page::kDlcCustom)) sections.push_back({Page::kDlcCustom, t_.gx_dlc_custom, Icon::kSparkles});
  if (module_->HasPage(Page::kDlcSetlistManager)) {
    sections.push_back({Page::kDlcSetlistManager, t_.gx_dlc_setlists, Icon::kFolder});
  }
  const float top = window.Min.y + Px(kTop);
  // "LT SECTIONS RT", as Settings'.
  {
    const float cy = top + Px(13.0f);
    float x = window.Min.x + Px(kSideLeft + 8.0f);
    DrawKey(PadButton::kLT, x, cy, KeyStyle::kHint);
    x += KeyWidth(PadButton::kLT, KeyStyle::kHint) + Px(10.0f);
    constexpr Type kLabel{Font::kMono, 13, 0.14f};
    const std::string label = Upper(t_.hint_sections);
    LabelMid(kLabel, x, cy, ink::kWarmNote, label);
    x += MeasureText(kLabel, label).x + Px(10.0f);
    DrawKey(PadButton::kRT, x, cy, KeyStyle::kHint);
  }
  float y = top + Px(46.0f);
  side_ids_.clear();
  side_active_id_ = 0;
  // The sections are reachable with the D-pad too (left from the content, A to open one); LT / RT still step through them.
  for (const Section& section : sections) {
    const ImRect r(ImVec2(window.Min.x + Px(kSideLeft), y), ImVec2(window.Min.x + Px(kSideLeft + kSideWidth), y + Px(60.0f)));
    ImGui::PushID(int(section.page));
    const ItemState state = Item("##dlc_section", r);
    ImGui::PopID();
    const bool on = page_ == section.page;
    side_ids_.push_back(ImGui::GetItemID());
    if (on) side_active_id_ = ImGui::GetItemID();
    if (on) {
      FillRect(r, Fade(col::kAccent, 0.16f), 14.0f);
    } else if (state.hovered) {
      FillRect(r, Hex(0xFFFFFF, 10), 14.0f);
    }
    DrawIcon(section.icon, ImVec2(r.Min.x + Px(20.0f), r.GetCenter().y - Px(11.0f)), 22.0f,
             on ? col::kAccent : state.hovered ? col::kText : ink::kWarmQuiet, 1.8f);
    LabelMid(on ? Type{Font::kUiBold, 19} : Type{Font::kUiSemiBold, 19}, r.Min.x + Px(56.0f), r.GetCenter().y,
             on ? col::kText : state.hovered ? col::kText : ink::kWarmQuiet, section.label);
    if (const int badge = module_->PageBadge(section.page); badge > 0) {
      constexpr Type kBadge{Font::kUiBold, 14};
      const std::string text = std::to_string(badge);
      const float bw = std::max(Px(22.0f), MeasureText(kBadge, text).x + Px(14.0f));
      const ImRect b(ImVec2(r.Max.x - Px(16.0f) - bw, r.GetCenter().y - Px(11.0f)),
                     ImVec2(r.Max.x - Px(16.0f), r.GetCenter().y + Px(11.0f)));
      FillRect(b, col::kAccent, 11.0f);
      LabelMid(kBadge, b.GetCenter().x - MeasureText(kBadge, text).x * 0.5f, b.GetCenter().y, ink::kOnWhite, text);
    }
    if (state.focused) FocusRow(r, 14.0f);
    if (state.pressed && !on) Navigate(section.page, GImGui->NavCursorVisible);
    y += Px(66.0f);
  }
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || confirm_.open || info_.open ||
                     text_sheet_.open || game_running_;
  if (!popup && !AnyRowEditing()) {
    const int count = int(sections.size());
    int at = 0;
    while (at < count && sections[size_t(at)].page != page_) ++at;
    const int step = ButtonPressed(PadButton::kLT) ? -1 : ButtonPressed(PadButton::kRT) ? 1 : 0;
    if (step && at < count) Navigate(sections[size_t((at + step + count) % count)].page, true);
  }
}

void App::DlcBoard(const ImRect& window) {
  // A source game's page draws its own column (its way back to Import, what it brought).
  if (page_ == Page::kDlcImportGame) {
    if (!module_->DrawBoard(page_, window)) Navigate(Page::kDlcImport, false);
    return;
  }
  // The Custom section's Characters page draws its own column too.
  if (page_ == Page::kDlcCustomCharacters || page_ == Page::kDlcCustomSongs) {
    if (!module_->DrawBoard(page_, window)) Navigate(Page::kDlcCustom, false);
    return;
  }
  DlcSections(window);
  if (page_ == Page::kDlc) {
    OfficialDlcBoard(window);
  } else if (!module_->DrawBoard(page_, window)) {
    Navigate(Page::kDlc, false);
  }
  SideColumnNav();
}

void App::OfficialDlcBoard(const ImRect& window) {
  if (!dlc_listed_) {
    ListDlc();
    ReadDlcLibrary();
  }
  ImGuiContext& g = *GImGui;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  dlc_focus_kind_ = 0;
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || confirm_.open || info_.open ||
                     text_sheet_.open || game_running_;
  const float top = window.Min.y + Px(kTop);
  const float bottom = window.Max.y - Px(kBottom);
  const float left = window.Min.x + Px(kListLeft);
  const ImRect panel(ImVec2(window.Max.x - Px(kMargin + kPanelWidth), top), ImVec2(window.Max.x - Px(kMargin), bottom));
  const float right = panel.Min.x - Px(kPanelGap);
  const bool scanning = dlc_scan_.valid();
  const bool has_folder = dlc_library_ && !dlc_library_->folder.empty();
  const bool mouse_moved = mouse_moved_frame_ >= ImGui::GetFrameCount() - 1 &&
                           (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f);
  std::string& chosen = dlc_chosen_;
  ImGuiID chosen_id = 0;
  // The chosen row: the controller's focus there, or the mouse moving over it.
  auto choose = [&](const std::string& key, const ItemState& state, ImGuiID id) {
    if (g.NavId == id && g.NavCursorVisible) chosen = key;
    if (state.hovered && mouse_moved && chosen != key) {
      chosen = key;
      RequestFocus(id, false);
    }
    if (state.pressed) chosen = key;
    if (chosen == key) chosen_id = id;
  };

  // --- The title and its line ---
  constexpr Type kTitleType{Font::kTitle, 44, -0.02f};
  constexpr Type kIntro{Font::kUiRegular, 20};
  DrawLabel(kTitleType, ImVec2(left, top), col::kText, t_.gx_dlc_official, Px(44.0f * 1.1f));
  float y = top + Px(44.0f * 1.1f + 8.0f);
  y += DrawParagraph(kIntro, ImVec2(left, y), right - left, 1.4f, ink::kWarmQuiet, t_.gx_dlc_official_intro);

  // --- The folder's card ---
  std::vector<std::array<ImGuiID, 2>> nav;
  const ImRect card(ImVec2(left, y + Px(22.0f)), ImVec2(right, y + Px(22.0f + 114.0f)));
  {
    FillRect(card, Hex(0xFFFFFF, 9), 18.0f);
    StrokeRect(card, Hex(0xFFFFFF, 22), 18.0f);
    const float cy = card.GetCenter().y;
    const ImRect tile(ImVec2(card.Min.x + Px(24.0f), cy - Px(26.0f)), ImVec2(card.Min.x + Px(76.0f), cy + Px(26.0f)));
    FillRect(tile, Fade(col::kAccent, 0.16f), 12.0f);
    if (scanning) {
      const ImVec2 c = tile.GetCenter();
      const float start = float(ImGui::GetTime()) * 5.0f;
      draw->PathArcTo(c, Px(11.0f), start, start + 4.7f, 32);
      draw->PathStroke(col::kAccent, ImDrawFlags_None, Px(2.4f));
    } else {
      DrawIcon(Icon::kFolder, ImVec2(tile.GetCenter().x - Px(13.0f), tile.GetCenter().y - Px(13.0f)), 26.0f,
               col::kAccent, 1.9f);
    }
    // Choose folder… at the right, "or drop it on the window" under it.
    const char* choose_label = has_folder ? t_.dlc_change_folder : t_.dlc_choose_folder;
    PillSpec spec = SoftPill(PadButton::kA);
    spec.has_key = false;
    spec.icon = Icon::kFolder;
    spec.height = 48.0f;
    spec.font = 18.0f;
    spec.pad = 22.0f;
    const float pill_w = PillWidth(spec, choose_label);
    const ImVec2 pill_pos(card.Max.x - Px(22.0f) - pill_w, card.Min.y + Px(20.0f));
    const ItemState pill = PillButton("##dlc_choose", pill_pos, spec, choose_label, !scanning);
    const ImGuiID pill_id = ImGui::GetItemID();
    if (!scanning) nav.push_back({pill_id, pill_id});
    if (pill.pressed) BrowseDlc();
    choose("f", pill, pill_id);
    page_focus_ = pill_id;
    constexpr Type kDrop{Font::kUiRegular, 15};
    LabelMid(kDrop, card.Max.x - Px(22.0f) - MeasureText(kDrop, t_.gx_dlc_drop_short).x, card.Min.y + Px(90.0f),
             ink::kWarmOff, t_.gx_dlc_drop_short);
    // The folder and what it holds.
    const float tx = tile.Max.x + Px(20.0f);
    const float tw = pill_pos.x - Px(24.0f) - tx;
    constexpr Type kSmallCaps{Font::kMono, 13, 0.16f};
    constexpr Type kPath{Font::kMonoBold, 19};
    constexpr Type kSub{Font::kUiRegular, 16};
    LabelMid(kSmallCaps, tx, card.Min.y + Px(30.0f), ink::kWarmNote, Upper(t_.dlc_library_title));
    std::string folder = has_folder ? Utf8Path(dlc_library_->folder) : std::string(t_.gx_dlc_no_folder);
    if (scanning && !has_folder) folder = Utf8Path(DlcLibraryFolder(exe_dir_));
    LabelMid(kPath, tx, card.Min.y + Px(56.0f), has_folder ? col::kText : ink::kWarmQuiet, Ellipsize(kPath, folder, tw));
    std::string sub;
    ImU32 dot = ink::kWarmOff;
    if (scanning) {
      sub = t_.dlc_searching_short;
    } else if (!has_folder) {
      sub = t_.dlc_drop_or;
    } else if (!dlc_library_->available) {
      sub = t_.dlc_library_unavailable;
      dot = ink::kRed;
    } else if (dlc_library_->packages.empty()) {
      sub = t_.dlc_none_found_short;
    } else {
      char found[128];
      std::snprintf(found, sizeof(found), t_.dlc_library_found, int(dlc_library_->packages.size()),
                    int(dlc_library_->Fitting()));
      sub = found;
      dot = ink::kGreen;
    }
    const float sub_cy = card.Min.y + Px(84.0f);
    draw->AddCircleFilled(ImVec2(tx + Px(4.0f), sub_cy), Px(4.0f), dot, 16);
    LabelMid(kSub, tx + Px(16.0f), sub_cy, ink::kWarmQuiet, Ellipsize(kSub, sub, tw - Px(16.0f)));
  }

  // --- The module's notice (downloaded songs that lack something) ---
  const std::optional<DlcNotice> notice = module_->DlcPageNotice();
  float list_top = card.Max.y;
  if (notice) {
    const ImRect nc(ImVec2(left, card.Max.y + Px(14.0f)), ImVec2(right, card.Max.y + Px(14.0f + 78.0f)));
    const ImU32 tint = notice->warning ? ink::kYellow : ink::kGreen;
    FillRect(nc, Fade(tint, 0.06f), 16.0f);
    StrokeRect(nc, Fade(tint, 0.4f), 16.0f);
    const float cy = nc.GetCenter().y;
    DrawIcon(notice->warning ? Icon::kAlert : Icon::kCheckCircle, ImVec2(nc.Min.x + Px(24.0f), cy - Px(12.0f)), 24.0f, tint, 1.9f);
    float text_right = nc.Max.x - Px(22.0f);
    if (!notice->action.empty()) {
      PillSpec spec = SoftPill(PadButton::kA);
      spec.has_key = false;
      spec.height = 46.0f;
      spec.font = 17.0f;
      spec.pad = 22.0f;
      const float w = PillWidth(spec, notice->action);
      const ItemState state =
          PillButton("##dlc_notice", ImVec2(nc.Max.x - Px(22.0f) - w, cy - Px(23.0f)), spec, notice->action);
      const ImGuiID id = ImGui::GetItemID();
      nav.push_back({id, id});
      choose("n", state, id);
      if (state.pressed) module_->DlcPageNoticePressed();
      text_right -= w + Px(20.0f);
    }
    constexpr Type kNoticeTitle{Font::kUiBold, 18};
    constexpr Type kNoticeText{Font::kUiRegular, 15};
    const float tx = nc.Min.x + Px(64.0f);
    LabelMid(kNoticeTitle, tx, cy - Px(12.0f), col::kText, Ellipsize(kNoticeTitle, notice->title, text_right - tx));
    LabelMid(kNoticeText, tx, cy + Px(13.0f), ink::kWarmQuiet, Ellipsize(kNoticeText, notice->text, text_right - tx));
    list_top = nc.Max.y;
  }

  // --- The packages, by game ---
  std::set<std::string> copies;
  if (dlc_library_) {
    for (const LibraryDlc& p : dlc_library_->packages) {
      if (!p.copy_folder.empty()) copies.insert(p.copy_folder);
    }
  }
  std::vector<Group> groups;
  auto group_for = [&groups](uint64_t key) -> Group& {
    for (Group& group : groups) {
      if (group.key == key) return group;
    }
    groups.emplace_back();
    groups.back().key = key;
    return groups.back();
  };
  if (dlc_library_) {
    for (size_t i = 0; i < dlc_library_->packages.size(); ++i) {
      const LibraryDlc& p = dlc_library_->packages[i];
      if (!p.copy_folder.empty()) continue;
      Group& group = group_for(game::kDlcRule.song_origin && p.fits ? game::kTitleId : p.title_id);
      group.rows.push_back({true, i, &p.display_name, p.bytes, p.on, p.fits, false, p.covered});
      if (!p.title_name.empty()) ++group.names[p.title_name];
    }
  }
  if (dlc_installed_) {
    for (size_t i = 0; i < dlc_installed_->size(); ++i) {
      const InstalledDlc& d = (*dlc_installed_)[i];
      Group& group = group_for(kInstalledGroup);
      group.installed = true;
      group.rows.push_back({false, i, &d.display_name, d.bytes, d.on, d.fits, copies.count(d.folder) != 0, d.covered});
    }
  }
  size_t total = 0;
  for (Group& group : groups) {
    std::stable_sort(group.rows.begin(), group.rows.end(),
                     [](const Package& a, const Package& b) { return *a.name < *b.name; });
    for (const Package& r : group.rows) {
      group.on += r.on;
      group.fits = group.fits || r.fits;
    }
    total += group.rows.size();
    if (group.installed) {
      group.name = t_.dlc_group_installed;
    } else if (uint32_t(group.key) == game::kTitleId) {
      group.name = game::kName;
    } else if (!group.names.empty()) {
      group.name = std::max_element(group.names.begin(), group.names.end(),
                                    [](const auto& a, const auto& b) { return a.second < b.second; })->first;
    } else {
      char id[16];
      std::snprintf(id, sizeof(id), "%08X", uint32_t(group.key));
      group.name = id;
    }
  }
  auto rank = [](const Group& group) {
    if (!group.installed && uint32_t(group.key) == game::kTitleId) return 0;
    if (group.installed) return 1;
    return group.fits ? 2 : 3;
  };
  std::stable_sort(groups.begin(), groups.end(), [&rank](const Group& a, const Group& b) {
    return rank(a) != rank(b) ? rank(a) < rank(b) : a.name < b.name;
  });

  // "YOUR DLC", and how they are grouped.
  y = list_top + Px(30.0f);
  {
    constexpr Type kLabel{Font::kMonoBold, 13, 0.16f};
    constexpr Type kNote{Font::kUiRegular, 16};
    const float cy = y + LineHeight(kLabel) * 0.5f;
    LabelMid(kLabel, left + Px(6.0f), cy, ink::kWarmNote, Upper(t_.dlc_list_title));
    LabelMid(kNote, right - Px(6.0f) - MeasureText(kNote, t_.gx_dlc_grouped).x, cy, ink::kWarmQuiet, t_.gx_dlc_grouped);
    y += LineHeight(kLabel) + Px(14.0f);
  }
  // The extracted copies' card at the foot, while there are copies (or one being deleted, or what was freed).
  const size_t copy_count = dlc_library_ ? dlc_library_->Copies() : 0;
  const bool freeing = dlc_freeing_.valid();
  const bool copies_card = (copy_count > 0 && !scanning) || freeing || !dlc_freed_text_.empty();
  const float copies_h = Px(84.0f);
  const ImRect area(ImVec2(left, y), ImVec2(right + Px(16.0f), copies_card ? bottom - copies_h - Px(18.0f) : bottom));
  const Package* switched = nullptr;
  bool switched_on = false;
  const Group* group_switched = nullptr;
  bool group_switched_on = false;
  if (groups.empty()) {
    constexpr Type kEmptyTitle{Font::kUiBold, 20};
    constexpr Type kEmpty{Font::kUiRegular, 16};
    const bool reading = scanning || dlc_listing_.valid();
    const char* title = reading ? "\xE2\x80\xA6" : t_.dlc_empty_title;
    const float cy = area.GetCenter().y - Px(20.0f);
    LabelMid(kEmptyTitle, (left + right) * 0.5f - MeasureText(kEmptyTitle, title).x * 0.5f, cy, ink::kWarm, title);
    if (!reading) {
      LabelMid(kEmpty, (left + right) * 0.5f - MeasureText(kEmpty, t_.dlc_empty_text).x * 0.5f, cy + Px(32.0f),
               ink::kWarmOff, t_.dlc_empty_text);
    }
  } else {
    BeginScroll("##dlc_board_list", area);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float row_left = origin.x + Px(2.0f);
    const float row_right = origin.x + (right - left) - Px(2.0f);
    float ry = origin.y + Px(2.0f);
    const bool open_by_default = total <= 12;
    for (size_t gi = 0; gi < groups.size(); ++gi) {
      const Group& group = groups[gi];
      ImGui::PushID(int(gi));
      auto known = dlc_group_open_.find(group.key);
      const bool open = known != dlc_group_open_.end() ? known->second : open_by_default;
      // The game's row: its chevron, square, name and count, and a switch for all of it.
      const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(64.0f)));
      const bool all_on = group.on == group.rows.size();
      const bool mixed = group.on > 0 && !all_on;
      const bool switch_enabled = !(scanning && !group.installed);
      ImGui::SetNextItemAllowOverlap();
      const ItemState fold = Item("##group", r);
      const ImGuiID fold_id = ImGui::GetItemID();
      nav.push_back({fold_id, fold_id});
      char key[32];
      std::snprintf(key, sizeof(key), "g%llu", (unsigned long long)group.key);
      choose(key, fold, fold_id);
      const bool on = chosen == key;
      FillRect(r, Hex(0xFFFFFF, on ? 16 : fold.hovered ? 12 : 8), 14.0f);
      if (on && g.NavCursorVisible && g.NavId == fold_id) {
        StrokeRect(r, Hex(0xFFFFFF, 220), 14.0f, 2.0f);
      }
      if (fold.focused) {
        dlc_focus_kind_ = 1;
        dlc_focus_all_on_ = all_on;
      }
      if (fold.pressed) dlc_group_open_[group.key] = !open;
      const ImVec2 toggle(r.Max.x - Px(20.0f) - Px(52.0f), r.GetCenter().y - Px(15.0f));
      bool group_value = all_on;
      if (Toggle("##group_on", toggle, &group_value, switch_enabled, mixed, false) ||
          (fold.focused && switch_enabled && !popup && ButtonPressed(PadButton::kX))) {
        group_switched = &group;
        group_switched_on = !all_on;
      }
      DrawIcon(open ? Icon::kChevronDown : Icon::kChevronRight, ImVec2(r.Min.x + Px(16.0f), r.GetCenter().y - Px(10.0f)),
               20.0f, ink::kWarmQuiet, 2.0f);
      const ImRect badge(ImVec2(r.Min.x + Px(48.0f), r.GetCenter().y - Px(18.0f)),
                         ImVec2(r.Min.x + Px(84.0f), r.GetCenter().y + Px(18.0f)));
      if (group.installed) {
        FillRect(badge, Hex(0xFFFFFF, 20), 10.0f);
        DrawIcon(Icon::kPackage, ImVec2(badge.GetCenter().x - Px(10.0f), badge.GetCenter().y - Px(10.0f)), 20.0f,
                 ink::kWarm, 1.8f);
      } else {
        DrawGameBadge(badge, GameBadgeOf(uint32_t(group.key), group.name), 9.0f);
      }
      constexpr Type kName{Font::kUiBold, 19};
      constexpr Type kSub{Font::kUiRegular, 15};
      char count[96];
      std::snprintf(count, sizeof(count), t_.dlc_group_on, int(group.on), int(group.rows.size()));
      std::string sub = count;
      if (!group.fits && !group.installed) sub += std::string(" \xC2\xB7 ") + t_.gx_dlc_not_this_game;
      const float tx = badge.Max.x + Px(16.0f);
      const float tw = toggle.x - Px(16.0f) - tx;
      LabelMid(kName, tx, r.GetCenter().y - Px(11.0f), group.fits || group.installed ? col::kText : ink::kWarm,
               Ellipsize(kName, group.name, tw));
      LabelMid(kSub, tx, r.GetCenter().y + Px(13.0f), ink::kWarmQuiet, Ellipsize(kSub, sub, tw));
      ry = r.Max.y + Px(6.0f);
      if (open) {
        for (size_t i = 0; i < group.rows.size(); ++i) {
          const Package& p = group.rows[i];
          const ImRect pr(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(58.0f)));
          ImGui::PushID(int(i));
          const bool enabled = !(p.library && scanning);
          const ItemState state = Item("##package", pr, enabled);
          const ImGuiID id = ImGui::GetItemID();
          if (enabled) nav.push_back({id, id});
          std::snprintf(key, sizeof(key), "%c%zu", p.library ? 'p' : 'i', p.index);
          choose(key, state, id);
          const bool row_on = chosen == key;
          if (row_on && g.NavCursorVisible) {
            DrawShadow(pr, 14.0f, 8.0f, 24.0f, Fade(col::kAccent, 0.12f));
            FillRect(pr, Fade(col::kAccent, 0.12f), 14.0f);
            StrokeRect(pr, col::kAccent, 14.0f, 2.0f);
          } else if (row_on || state.hovered) {
            FillRect(pr, Hex(0xFFFFFF, row_on ? 12 : 8), 14.0f);
          }
          if (state.focused) dlc_focus_kind_ = p.library ? 2 : 3;
          const float pcy = pr.GetCenter().y;
          const float tgx = pr.Max.x - Px(20.0f) - Px(52.0f);
          DrawToggle(ImVec2(tgx, pcy - Px(15.0f)), p.on, enabled, false, state.hovered);
          if (state.pressed && enabled) {
            switched = &p;
            switched_on = !p.on;
          }
          constexpr Type kSize{Font::kMono, 14};
          const std::string size = SizeText(p.bytes, t_.decimal_separator);
          float text_right = tgx - Px(16.0f) - MeasureText(kSize, size).x;
          LabelMid(kSize, text_right, pcy, ink::kWarmNote, size);
          text_right -= Px(16.0f);
          // Not for this game, imported from the player's discs, or an extracted copy: a quiet note.
          const char* note = !p.fits ? t_.dlc_not_for_game : p.covered ? t_.dlc_covered_by_import : nullptr;
          constexpr Type kNote{Font::kUiRegular, 14};
          if (note) {
            text_right -= MeasureText(kNote, note).x;
            LabelMid(kNote, text_right, pcy, ink::kWarmOff, note);
            text_right -= Px(14.0f);
          }
          const Type name_type{row_on ? Font::kUiBold : Font::kUiSemiBold, 18};
          LabelMid(name_type, pr.Min.x + Px(58.0f), pcy, p.on ? (row_on ? col::kText : kRowText) : ink::kWarmQuiet,
                   Ellipsize(name_type, *p.name, text_right - pr.Min.x - Px(58.0f)));
          ImGui::PopID();
          ry = pr.Max.y + Px(2.0f);
        }
        ry += Px(6.0f);
      }
      ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(row_right - origin.x, ry - origin.y + Px(40.0f)));
    FadeScrollEnd(window, area);
    EndScroll();
  }

  // --- The extracted copies ---
  if (copies_card) {
    const ImRect cc(ImVec2(left, bottom - copies_h), ImVec2(right, bottom));
    DashedRect(cc, Fade(ink::kYellow, 0.55f), 16.0f, 6.0f, 4.0f);
    FillRect(cc, Fade(ink::kYellow, 0.04f), 16.0f);
    constexpr Type kTitle{Font::kUiBold, 19};
    constexpr Type kText{Font::kUiRegular, 15};
    std::string text;
    if (freeing) {
      text = t_.dlc_freeing;
    } else if (copy_count > 0) {
      char buffer[256];
      std::snprintf(buffer, sizeof(buffer), t_.gx_dlc_copies_text, int(copy_count),
                    SizeText(dlc_library_->CopyBytes(), t_.decimal_separator).c_str());
      text = buffer;
    } else {
      text = dlc_freed_text_;
    }
    float button_left = cc.Max.x;
    if (copy_count > 0 && !freeing && !scanning) {
      PillSpec spec = SoftPill(PadButton::kX);
      spec.has_key = false;
      spec.icon = Icon::kTrash;
      spec.height = 46.0f;
      spec.font = 17.0f;
      spec.pad = 22.0f;
      const float w = PillWidth(spec, t_.dlc_remove_copies);
      button_left = cc.Max.x - Px(20.0f) - w;
      const ItemState state =
          PillButton("##dlc_copies", ImVec2(button_left, cc.GetCenter().y - Px(23.0f)), spec, t_.dlc_remove_copies);
      const ImGuiID id = ImGui::GetItemID();
      nav.push_back({id, id});
      choose("c", state, id);
      if (state.pressed) dlc_free_confirm_ = true;
    }
    const float tw = button_left - Px(20.0f) - (cc.Min.x + Px(22.0f));
    LabelMid(kTitle, cc.Min.x + Px(22.0f), cc.GetCenter().y - Px(12.0f), col::kText,
             Ellipsize(kTitle, t_.dlc_group_installed, tw));
    LabelMid(kText, cc.Min.x + Px(22.0f), cc.GetCenter().y + Px(13.0f), ink::kWarmQuiet, Ellipsize(kText, text, tw));
  }
  ColumnNav(nav);
  if (chosen_id) page_focus_ = chosen_id;
  // Nothing chosen yet (or what was is gone): the first package of this game, else the folder.
  if (!chosen_id) chosen = "f";

  // --- The panel: the chosen row ---
  DrawPanel(panel, 24.0f);
  const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)),
                     ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(30.0f)));
  constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
  constexpr Type kPanelTitle{Font::kTitle, 32, -0.01f};
  constexpr Type kDesc{Font::kUiRegular, 20};
  float py = inner.Min.y;
  auto heading = [&](const std::string& kicker, const std::string& title, const std::string& desc) {
    DrawLabel(kKicker, ImVec2(inner.Min.x, py), col::kAccent, Ellipsize(kKicker, Upper(kicker), inner.GetWidth()));
    py += LineHeight(kKicker) + Px(12.0f);
    py += DrawParagraph(kPanelTitle, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.15f, col::kText, title);
    py += Px(14.0f);
    if (!desc.empty()) py += DrawParagraph(kDesc, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.45f, kPanelText, desc);
    py += Px(22.0f);
  };
  // The foot: what the folder takes, and Y for more.
  constexpr Type kFoot{Font::kUiRegular, 16};
  const float foot_text_h = DrawParagraph(kFoot, ImVec2(0, 0), inner.GetWidth(), 1.4f, 0, t_.gx_dlc_folder_foot, false);
  const float more_cy = inner.Max.y - Px(18.0f);
  const float foot_top = more_cy - Px(22.0f) - Px(14.0f) - foot_text_h - Px(18.0f);
  auto note_fits = [&](float h) { return py + h < foot_top - Px(8.0f); };
  const Group* chosen_group = nullptr;
  const Package* chosen_package = nullptr;
  for (const Group& group : groups) {
    char key[32];
    std::snprintf(key, sizeof(key), "g%llu", (unsigned long long)group.key);
    if (chosen == key) chosen_group = &group;
    for (const Package& p : group.rows) {
      std::snprintf(key, sizeof(key), "%c%zu", p.library ? 'p' : 'i', p.index);
      if (chosen == key) {
        chosen_package = &p;
        chosen_group = &group;
      }
    }
  }
  if (chosen_package) {
    const Package& p = *chosen_package;
    heading(chosen_group->name + " \xC2\xB7 " + t_.gx_dlc_package, *p.name, p.on ? t_.gx_dlc_on_text : t_.gx_dlc_off_text);
    py += PanelFact(inner, py, t_.gx_dlc_size, SizeText(p.bytes, t_.decimal_separator));
    if (p.library && dlc_library_ && p.index < dlc_library_->packages.size()) {
      const LibraryDlc& d = dlc_library_->packages[p.index];
      if (!d.format.empty()) py += PanelFact(inner, py, t_.gx_dlc_format, d.format);
      py += PanelFact(inner, py, t_.gx_dlc_package_game, d.title_name.empty() ? chosen_group->name : d.title_name);
      std::string file = d.relative;
      std::replace(file.begin(), file.end(), '/', char(std::filesystem::path::preferred_separator));
      py += PanelFact(inner, py, t_.gx_dlc_file, file, true);
    } else if (!p.library && dlc_installed_ && p.index < dlc_installed_->size()) {
      py += PanelFact(inner, py, t_.gx_dlc_file, (*dlc_installed_)[p.index].folder, true);
    }
    py += Px(22.0f);
    std::string note;
    if (!p.fits) {
      char buffer[512];
      std::snprintf(buffer, sizeof(buffer), t_.gx_dlc_other_note, t_.dlc_not_for_game);
      note = buffer;
    } else if (p.copy) {
      note = t_.dlc_copy_note;
    } else if (p.covered) {
      note = t_.dlc_covered_by_import;
    }
    if (!note.empty()) {
      const float h = PanelNote(inner, py, Icon::kInfo, col::kAccent, Fade(col::kAccent, 0.1f), kRowText, note, false);
      if (note_fits(h)) PanelNote(inner, py, Icon::kInfo, col::kAccent, Fade(col::kAccent, 0.1f), kRowText, note);
    }
  } else if (chosen_group) {
    const Group& group = *chosen_group;
    char text[256];
    std::snprintf(text, sizeof(text), t_.gx_dlc_group_text, int(group.on), int(group.rows.size()));
    heading(group.installed ? t_.dlc_group_installed : t_.gx_dlc_group_kicker, group.name, text);
    if (!group.fits && !group.installed) {
      char buffer[512];
      std::snprintf(buffer, sizeof(buffer), t_.gx_dlc_other_note, t_.dlc_not_for_game);
      const float h = PanelNote(inner, py, Icon::kInfo, col::kAccent, Fade(col::kAccent, 0.1f), kRowText, buffer, false);
      if (note_fits(h)) PanelNote(inner, py, Icon::kInfo, col::kAccent, Fade(col::kAccent, 0.1f), kRowText, buffer);
    }
  } else if (chosen == "n" && notice) {
    heading(t_.gx_dlc_official, notice->title, notice->more.empty() ? notice->text : notice->more);
  } else if (chosen == "c") {
    heading(t_.dlc_group_installed, t_.dlc_remove_copies, t_.dlc_copy_note);
  } else {
    // The folder's card.
    heading(t_.dlc_library_title, has_folder ? std::string(t_.dlc_library_title) : std::string(t_.gx_dlc_no_folder),
            t_.dlc_folder_short);
    if (has_folder) {
      py += PanelFact(inner, py, t_.gx_dlc_file, Utf8Path(dlc_library_->folder), true);
      if (dlc_library_->available) {
        char found[128];
        std::snprintf(found, sizeof(found), t_.dlc_library_found, int(dlc_library_->packages.size()),
                      int(dlc_library_->Fitting()));
        py += PanelFact(inner, py, t_.dlc_list_title, found);
      }
    }
  }
  // The foot.
  FillRect(ImRect(ImVec2(inner.Min.x, foot_top), ImVec2(inner.Max.x, foot_top + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20));
  DrawParagraph(kFoot, ImVec2(inner.Min.x, foot_top + Px(18.0f)), inner.GetWidth(), 1.4f, ink::kWarmNote,
                t_.gx_dlc_folder_foot);
  {
    constexpr Type kMore{Font::kUiSemiBold, 18};
    const float key = KeyWidth(PadButton::kY, KeyStyle::kHint, 30.0f);
    const float w = key + Px(12.0f) + MeasureText(kMore, t_.gx_dlc_more_folder).x;
    const ImRect hit(ImVec2(inner.Min.x - Px(4.0f), more_cy - Px(19.0f)), ImVec2(inner.Min.x + w + Px(6.0f), more_cy + Px(19.0f)));
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    const ItemState state = Item("##dlc_more", hit);
    ImGui::PopItemFlag();
    if (state.hovered) FillRect(hit, Hex(0xFFFFFF, 10), 10.0f);
    DrawKey(PadButton::kY, inner.Min.x, more_cy, KeyStyle::kHint, 30.0f);
    LabelMid(kMore, inner.Min.x + key + Px(12.0f), more_cy, col::kText, t_.gx_dlc_more_folder);
    if (state.pressed || (!popup && ButtonPressed(PadButton::kY))) {
      const char* foreign = game::kDlcRule.foreign == game::DlcForeign::kDamaged       ? t_.dlc_foreign_damaged
                            : game::kDlcRule.foreign == game::DlcForeign::kDisablesAll ? t_.dlc_foreign_all
                            : game::kDlcRule.foreign == game::DlcForeign::kSongsFail   ? t_.dlc_foreign_songs
                                                                                      : t_.dlc_foreign_unused;
      std::vector<std::string> bullets;
      if (const char* where = game::GameTextsFor(language_).dlc_where) bullets.push_back(where);
      bullets.push_back(foreign);
      bullets.push_back(t_.dlc_drop_hint);
      OpenInfo(t_.more_info, t_.dlc_library_title, t_.dlc_library_text, std::move(bullets));
    }
  }

  // --- What the frame asked for ---
  std::vector<std::pair<const Package*, bool>> changes;
  if (switched) changes.push_back({switched, switched_on});
  if (group_switched) {
    for (const Package& r : group_switched->rows) {
      if (r.on != group_switched_on) changes.push_back({&r, group_switched_on});
    }
  }
  bool relist = false;
  for (const auto& [row, value] : changes) {
    if (row->library) {
      SetLibraryDlcOn(exe_dir_, *dlc_library_, row->index, value);
      dlc_changed_ = true;
    } else {
      InstalledDlc& d = (*dlc_installed_)[row->index];
      if (SetDlcOn(exe_dir_, d.folder, value)) d.on = value;
      relist = true;
    }
  }
  if (relist) ListDlc();
  if (dlc_free_confirm_) DlcFreeDialog();
}

}  // namespace launcher
