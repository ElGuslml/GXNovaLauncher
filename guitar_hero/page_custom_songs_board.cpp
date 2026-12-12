// GXNova's Custom > Songs page (GHWoRRecomp 2026-12-12, Gustavo: "ahora vamos por la pantalla de Custom -> Custom Songs";
// his answers: the page is ours, in the style of Custom > Characters; at the left the views, the parts' filters and the
// player's folders; the songs as a table with sortable columns). Page::kDlcCustomSongs draws its own column: the way
// back to Custom, the views (All, Guitar, Bass, Drums, the songs left out, then each folder with its count and Add a
// folder…) and the note; in the middle the folders' card (Add / Choose…, Scan again, Take out, the scan's progress), the
// search with the sort's menu, and the table, a row each, drawn only in view (a library has thousands); at the right the
// panel: the chosen song's album picture and facts. The folders are read and the charts converted by clonehero_import.h
// on a thread, and the audio stays where it is (the same as the older page, page_custom_songs.cpp, shown with
// --launcher_old_pages, whose state and reading this page shares).

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

#include <SDL3/SDL_gamepad.h>
#include <imgui_internal.h>

#include "board_widgets.h"
#include "game.h"
#include "guitar_hero.h"
#include "launcher_log.h"
#include "rockband_import.h"
#include "sng_file.h"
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

std::filesystem::path PathOf(const std::string& utf8) {
  return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string Utf8Of(const std::filesystem::path& path) {
  const std::u8string s = path.u8string();
  return std::string(s.begin(), s.end());
}

// printf of a text of the launcher's (its translations have the same arguments).
template <typename... Args>
std::string Text(const char* format, Args... args) {
  const int n = std::snprintf(nullptr, 0, format, args...);
  std::string s(size_t(std::max(n, 0)), '\0');
  std::snprintf(s.data(), s.size() + 1, format, args...);
  return s;
}

std::string Length(int seconds) { return Text("%d:%02d", seconds / 60, seconds % 60); }

// 12431 as "12 431".
std::string Grouped(int n) {
  std::string s = std::to_string(n);
  for (int at = int(s.size()) - 3; at > 0; at -= 3) s.insert(size_t(at), "\xC2\xA0");
  return s;
}

// Whether `path` is `root` or something inside it.
bool Under(const std::filesystem::path& path, const std::filesystem::path& root) {
  const auto ends = std::mismatch(root.begin(), root.end(), path.begin(), path.end());
  return ends.first == root.end();
}

// A folder's name for its view: its last part, else the whole path.
std::string FolderName(const std::string& folder) {
  std::filesystem::path p = PathOf(folder);
  if (p.has_filename()) return Utf8Of(p.filename());
  return folder;
}

// `text` cut in its middle to fit `room`, so that the ends that tell folders apart ("... Pack #1", "... Pack #3") stay.
std::string MiddleEllipsize(const ui::Type& type, const std::string& text, float room) {
  if (MeasureText(type, text).x <= room) return text;
  // Whole UTF-8 characters: count the lead bytes.
  std::vector<size_t> starts;
  for (size_t i = 0; i < text.size(); ++i) {
    if ((uint8_t(text[i]) & 0xC0) != 0x80) starts.push_back(i);
  }
  starts.push_back(text.size());
  const size_t n = starts.size() - 1;
  for (size_t keep = n; keep > 2; --keep) {
    const size_t tail = keep / 3, head = keep - tail;
    const std::string cut = text.substr(0, starts[head]) + "\xE2\x80\xA6" + text.substr(starts[n - tail]);
    if (MeasureText(type, cut).x <= room) return cut;
  }
  return "\xE2\x80\xA6";
}

}  // namespace

void GuitarHero::CustomSongsBoard(const ImRect& window) {
  ImGuiContext& g = *GImGui;
  import_board_hints_ = 0;
  preview_shown_ = false;
  if (!songs_read_) ReadCloneHero();
  const std::vector<std::string>& folders = own_.clonehero_folders;

  // Each song's folder (the one it is in), for the folders' views; made again when the library or the folders change.
  {
    std::string key = std::to_string(songs_library_.songs.size()) + "|";
    for (const std::string& f : folders) key += f + "|";
    if (key != songs_root_key_) {
      songs_root_key_ = key;
      songs_root_.assign(songs_library_.songs.size(), -1);
      std::vector<std::filesystem::path> roots;
      for (const std::string& f : folders) roots.push_back(PathOf(f));
      for (size_t i = 0; i < songs_library_.songs.size(); ++i) {
        size_t best = 0;
        for (size_t r = 0; r < roots.size(); ++r) {
          if (!Under(songs_library_.songs[i].folder, roots[r])) continue;
          const size_t length = std::distance(roots[r].begin(), roots[r].end());
          if (songs_root_[i] < 0 || length > best) songs_root_[i] = int(r), best = length;
        }
      }
      if (songs_folder_ >= int(folders.size())) songs_folder_ = -1;
      songs_dirty_ = true;
    }
  }
  if (songs_folder_ >= int(folders.size())) songs_folder_ = -1, songs_dirty_ = true;
  const std::vector<CloneHeroSong>& songs = songs_library_.songs;
  const std::vector<CloneHeroLeftOut>& left_out = songs_library_.left_out;
  if (left_out.empty() && songs_filter_ == 4) songs_filter_ = 0, songs_dirty_ = true;
  if (songs_dirty_) FilterCloneHero();

  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || app_.confirm_.open || app_.info_.open ||
                     app_.text_sheet_.open || app_.game_running_;
  const bool scanning = songs_job_ != nullptr;
  const bool chosen = !folders.empty();
  const bool any = !songs.empty() || !left_out.empty();
  const bool left_list = songs_filter_ == 4;
  const float top = window.Min.y + Px(kTop);
  const float bottom = window.Max.y - Px(kBottom);
  const float left = window.Min.x + Px(kListLeft);
  const ImRect panel(ImVec2(window.Max.x - Px(kMargin + kPanelWidth), top), ImVec2(window.Max.x - Px(kMargin), bottom));
  const float right = panel.Min.x - Px(kPanelGap);
  const bool mouse_moved = app_.mouse_moved_frame_ >= ImGui::GetFrameCount() - 1 &&
                           (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f);

  // Why a song is left out.
  auto reason = [&](const CloneHeroLeftOut& o) -> std::string {
    if (o.kind == "sng") return gt().songs_reason_sng;
    if (o.kind == "part") return gt().songs_reason_part;
    if (o.kind == "audio") return gt().songs_reason_audio;
    if (o.kind == "format") return o.detail.size() <= 5 ? Text(gt().songs_reason_format, o.detail.c_str()) : std::string(gt().songs_reason_audio_bad);
    if (o.kind == "encrypted") return gt().songs_reason_encrypted;
    if (o.kind == "duplicate") return gt().songs_reason_duplicate;
    return gt().songs_reason_chart;
  };

  // What the frame asks for, done after it.
  bool browse = false, scan = false, remove = false, cancel = false, x_used = false;
  int remove_folder = -1;
  ImGuiID first_card_button = 0;
  std::vector<ImGuiID> card_buttons;  // the folders' card buttons, from the left
  ImGuiID field_id = 0, sort_id = 0, current_row = 0, first_row = 0;

  // --- The column: the way back and the note (the views are drawn after the menus' makers) ---
  float note_h = 0.0f;
  {
    const float x = window.Min.x + Px(kSideLeft);
    const float w = Px(kSideWidth);
    constexpr Type kBack{Font::kUiSemiBold, 18};
    const ImRect r(ImVec2(x, top + Px(4.0f)), ImVec2(x + Px(20.0f) + MeasureText(kBack, t_.gx_dlc_custom).x + Px(28.0f), top + Px(40.0f)));
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    const ItemState state = Item("##back", r);
    ImGui::PopItemFlag();
    if (state.hovered) FillRect(r, Hex(0xFFFFFF, 10), 10.0f);
    DrawIcon(Icon::kChevronLeft, ImVec2(r.Min.x + Px(6.0f), r.GetCenter().y - Px(9.0f)), 18.0f, ink::kWarm, 2.0f);
    LabelMid(kBack, r.Min.x + Px(32.0f), r.GetCenter().y, col::kText, t_.gx_dlc_custom);
    if (state.pressed) Navigate(Page::kDlcCustom, false);
    constexpr Type kFoot{Font::kUiRegular, 15};
    note_h = DrawParagraph(kFoot, ImVec2(0, 0), w, 1.4f, 0, gt().songs_note, false);
    DrawParagraph(kFoot, ImVec2(x + Px(8.0f), bottom - note_h), w - Px(8.0f), 1.4f, ink::kWarmNote, gt().songs_note);
  }

  // --- The title and the folders' card ---
  constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
  constexpr Type kTitleType{Font::kTitle, 44, -0.02f};
  constexpr Type kIntro{Font::kUiRegular, 20};
  DrawLabel(kKicker, ImVec2(left, top), col::kAccent, "CLONE HERO \xC2\xB7 ROCK BAND");
  float y = top + LineHeight(kKicker) + Px(10.0f);
  DrawLabel(kTitleType, ImVec2(left, y), col::kText, gt().gx_custom_songs, Px(44.0f * 1.1f));
  y += Px(44.0f * 1.1f + 6.0f);
  y += DrawParagraph(kIntro, ImVec2(left, y), right - left, 1.4f, ink::kWarmQuiet, gt().gx_custom_songs_text);
  y += Px(18.0f);
  {
    const ImRect card(ImVec2(left, y), ImVec2(right, y + Px(scanning ? 128.0f : 104.0f)));
    FillRect(card, Hex(0xFFFFFF, 8), 18.0f);
    StrokeRect(card, Hex(0xFFFFFF, 18), 18.0f);
    const float cy = card.Min.y + Px(52.0f);
    const ImRect square(ImVec2(card.Min.x + Px(22.0f), cy - Px(28.0f)), ImVec2(card.Min.x + Px(78.0f), cy + Px(28.0f)));
    FillRect(square, Fade(col::kAccent, 0.14f), 14.0f);
    DrawIcon(Icon::kFolder, ImVec2(square.GetCenter().x - Px(13.0f), square.GetCenter().y - Px(13.0f)), 26.0f, col::kAccent, 1.8f);

    // Its buttons at the right: Cancel while it reads; else Take out, Scan again and Choose… / Add another folder….
    struct Control {
      int kind;  // 0 add, 1 scan, 2 take out, 3 cancel
      const char* label;
      PillLook look;
      Icon icon;
    };
    std::vector<Control> controls;
    if (scanning) {
      controls.push_back({3, t_.cancel, PillLook::kSoft, Icon::kNone});
    } else {
      controls.push_back({0, chosen ? gt().songs_folder_add : gt().custom_choose, chosen ? PillLook::kSoft : PillLook::kPrimary, Icon::kFolder});
      if (chosen) controls.push_back({1, gt().songs_scan, PillLook::kPrimary, Icon::kRefresh});
      if (any) controls.push_back({2, gt().songs_remove, PillLook::kDanger, Icon::kTrash});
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
      const char* id = c.kind == 0 ? "##songs_add" : c.kind == 1 ? "##songs_scan" : c.kind == 2 ? "##songs_remove" : "##songs_cancel";
      const ItemState state = PillButton(id, ImVec2(x - w, cy - Px(22.0f)), spec, c.label);
      if (state.pressed) {
        browse = browse || c.kind == 0;
        scan = scan || c.kind == 1;
        remove = remove || c.kind == 2;
        cancel = cancel || c.kind == 3;
      }
      placed.push_back({c.kind, ImGui::GetItemID()});
      x -= w + Px(12.0f);
    }
    // The buttons as one row for the controller, the first drawn at the right being the last of `placed`.
    for (auto it = placed.rbegin(); it != placed.rend(); ++it) card_buttons.push_back(it->second);
    if (!card_buttons.empty()) first_card_button = card_buttons.front();

    const float text_x = square.Max.x + Px(22.0f);
    const float text_width = std::max(Px(60.0f), x - Px(8.0f) - text_x);
    constexpr Type kLabel{Font::kMono, 12, 0.14f};
    constexpr Type kPath{Font::kMonoMedium, 17};
    constexpr Type kState{Font::kUiRegular, 16};
    float ty = card.Min.y + Px(22.0f);
    DrawLabel(kLabel, ImVec2(text_x, ty), ink::kWarmNote, Upper(gt().custom_folder));
    ty += LineHeight(kLabel) + Px(4.0f);
    const std::string more = folders.size() > 1 ? Text("  +%d", int(folders.size()) - 1) : std::string();
    const std::string path = Ellipsize(kPath, chosen ? folders.front() : std::string(gt().custom_no_folder),
                                       text_width - MeasureText(kPath, more).x);
    DrawLabel(kPath, ImVec2(text_x, ty), chosen ? col::kText : ink::kWarm, path);
    if (!more.empty()) DrawLabel(kPath, ImVec2(text_x + MeasureText(kPath, path).x, ty), col::kAccent, more);
    ty += LineHeight(kPath) + Px(4.0f);
    std::string state;
    ImU32 state_color = ink::kWarmQuiet;
    if (scanning) {
      const int total = songs_job_->total, done = songs_job_->done;
      state = total ? Text(gt().songs_converting, done, total) : std::string(gt().songs_searching);
    } else if (!songs_notice_.empty()) {
      state = songs_notice_;
      state_color = songs_notice_error_ ? ink::kRed : ink::kGreen;
    } else if (any) {
      state = Text(gt().songs_counts, Grouped(int(songs.size())).c_str(), Grouped(songs_charters_).c_str());
    } else {
      state = chosen ? gt().songs_none : gt().songs_choose_text;
    }
    DrawLabel(kState, ImVec2(text_x, ty), state_color, Ellipsize(kState, state, text_width));
    if (scanning) {
      const int total = songs_job_->total, done = songs_job_->done;
      const ImRect bar(ImVec2(text_x, card.Max.y - Px(26.0f)), ImVec2(card.Max.x - Px(22.0f), card.Max.y - Px(22.0f)));
      FillRect(bar, Hex(0xFFFFFF, 30), 2.0f);
      const float fraction = total ? float(done) / float(total) : 0.0f;
      FillRect(ImRect(bar.Min, ImVec2(bar.Min.x + bar.GetWidth() * fraction, bar.Max.y)), col::kAccent, 2.0f);
    }
    y = card.Max.y + Px(22.0f);
  }

  // The sort's menu: the columns; the same one again turns the order round.
  const char* column_names[6] = {gt().songs_col_title,  gt().songs_col_artist, gt().songs_col_year,
                                 gt().songs_col_charter, gt().songs_col_length, gt().songs_col_level};
  auto sort_menu = [&](const ImRect& anchor) {
    CustomMenu m;
    m.open = true;
    m.anchor = anchor;
    for (const char* name : column_names) {
      m.labels.push_back(name);
      m.icons.push_back(Icon::kList);
    }
    m.checked = songs_sort_;
    m.pick = [this](int i) {
      if (i < 0 || i > 5) return;
      songs_descending_ = songs_sort_ == i && !songs_descending_;
      songs_sort_ = i;
      songs_dirty_ = true;
      songs_scroll_top_ = true;
    };
    custom_menu_ = std::move(m);
  };

  // --- The search and the sort, under the card ---
  if (any) {
    const std::string sort_label = Text("%s: %s", gt().gx_cs_sort, column_names[std::clamp(songs_sort_, 0, 5)]);
    PillSpec spec = SoftPill(PadButton::kA);
    spec.look = PillLook::kSoft;
    spec.has_key = false;
    spec.icon = songs_descending_ ? Icon::kArrowDown : Icon::kArrowUp;
    spec.height = 56.0f;
    spec.font = 17.0f;
    spec.pad = 22.0f;
    const bool sortable = !left_list;
    const float pill_w = sortable ? PillWidth(spec, sort_label) : 0.0f;
    const ImRect field(ImVec2(left, y), ImVec2(right - (sortable ? pill_w + Px(12.0f) : 0.0f), y + Px(56.0f)));
    if (BoardField("##songs_search", field, &songs_search_, 60, gt().songs_search_hint)) {
      songs_dirty_ = true;
      songs_index_ = 0;
      songs_scroll_top_ = true;
    }
    field_id = ImGui::GetItemID();
    if (sortable) {
      const ImVec2 at(right - pill_w, y);
      const ItemState state = PillButton("##songs_sort", at, spec, sort_label);
      sort_id = ImGui::GetItemID();
      if (state.pressed) sort_menu(ImRect(at, ImVec2(at.x + pill_w, at.y + Px(56.0f))));
    }
    y += Px(56.0f + 14.0f);
  }
  if (songs_dirty_) FilterCloneHero();

  // --- The views: the filters, then the folders, then Add ---
  {
    const float x = window.Min.x + Px(kSideLeft);
    const float w = Px(kSideWidth);
    const ImRect varea(ImVec2(x, top + Px(60.0f)), ImVec2(x + w + Px(8.0f), std::max(top + Px(120.0f), bottom - note_h - Px(24.0f))));
    BeginScroll("##custom_songs_views", varea);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    float vy = o.y + Px(2.0f);
    std::vector<std::array<ImGuiID, 2>> view_ids;
    constexpr Type kViewName{Font::kUiSemiBold, 18};
    constexpr Type kViewCount{Font::kUiRegular, 14};
    constexpr Type kSection{Font::kMonoBold, 13, 0.16f};
    struct View {
      int kind;  // 0 a parts' filter, 1 a folder, 2 add a folder
      int index;
      std::string title, count;
      Icon icon;
    };
    int parts_count[3] = {0, 0, 0};
    std::vector<int> folder_count(folders.size(), 0);
    for (size_t i = 0; i < songs.size(); ++i) {
      for (int p = 0; p < 3; ++p) parts_count[p] += (songs[i].parts >> p) & 1u;
      if (i < songs_root_.size() && songs_root_[i] >= 0) ++folder_count[size_t(songs_root_[i])];
    }
    auto songs_word = [&](int n) { return Text(n == 1 ? "%s song" : "%s songs", Grouped(n).c_str()); };
    std::vector<View> views;
    views.push_back({0, 0, gt().songs_filter_all, songs_word(int(songs.size())), Icon::kPackage});
    views.push_back({0, 1, gt().songs_filter_guitar, songs_word(parts_count[0]), Icon::kGuitar});
    views.push_back({0, 2, gt().songs_filter_bass, songs_word(parts_count[1]), Icon::kGuitar});
    views.push_back({0, 3, gt().songs_filter_drums, songs_word(parts_count[2]), Icon::kDrum});
    if (!left_out.empty()) views.push_back({0, 4, Text(gt().songs_filter_left_out, int(left_out.size())), std::string(), Icon::kAlert});
    const size_t first_folder = views.size();
    for (size_t f = 0; f < folders.size(); ++f) {
      views.push_back({1, int(f), FolderName(folders[f]), songs_word(folder_count[f]), Icon::kFolder});
    }
    views.push_back({2, 0, chosen ? gt().songs_folder_add : gt().custom_choose, std::string(), Icon::kPlus});

    app_.side_ids_.clear();
    app_.side_active_id_ = 0;
    for (size_t v = 0; v < views.size(); ++v) {
      const View& view = views[v];
      if (v == first_folder && !folders.empty()) {
        // The folders' title.
        const std::string title = Upper(gt().gx_cs_folders);
        vy += Px(14.0f);
        DrawLabel(kSection, ImVec2(o.x + Px(6.0f), vy), ink::kWarmNote, title);
        vy += LineHeight(kSection) + Px(10.0f);
      }
      ImGui::PushID(3000 + int(v));
      const bool is_add = view.kind == 2;
      const bool has_count = !view.count.empty();
      const ImRect entry(ImVec2(o.x, vy), ImVec2(o.x + w, vy + Px(is_add ? 52.0f : has_count ? 62.0f : 52.0f)));
      const ItemState state = Item("##view", entry);
      const ImGuiID id = ImGui::GetItemID();
      view_ids.push_back({id, id});
      app_.side_ids_.push_back(id);
      const float cy = entry.GetCenter().y;
      if (is_add) {
        FillRect(entry, state.hovered || state.focused ? Hex(0xFFFFFF, 12) : Hex(0xFFFFFF, 5), 14.0f);
        StrokeRect(entry, state.focused ? Hex(0xFFFFFF, 90) : Hex(0xFFFFFF, 28), 14.0f);
        DrawIcon(Icon::kPlus, ImVec2(entry.Min.x + Px(16.0f), cy - Px(9.0f)), 18.0f, col::kAccent, 2.0f);
        LabelMid(kViewName, entry.Min.x + Px(46.0f), cy, ink::kWarm, Ellipsize(kViewName, view.title, w - Px(62.0f)));
        if (state.pressed && !scanning) browse = true;
      } else {
        const bool current = view.kind == 0 ? songs_folder_ < 0 && songs_filter_ == view.index : songs_folder_ == view.index;
        if (current) app_.side_active_id_ = id;
        FillRect(entry, current ? Hex(0xFFFFFF, 18) : Hex(0xFFFFFF, 8), 14.0f);
        if (current) FillRect(ImRect(ImVec2(entry.Min.x + Px(2.0f), entry.Min.y + Px(14.0f)), ImVec2(entry.Min.x + Px(5.0f), entry.Max.y - Px(14.0f))), col::kAccent, 2.0f);
        RowLook(entry, state.focused, state.hovered);
        const float title_x = entry.Min.x + Px(46.0f);
        const float room = entry.Max.x - Px(view.kind == 1 ? 52.0f : 16.0f) - title_x;
        const bool alert = view.kind == 0 && view.index == 4;
        DrawIcon(view.icon, ImVec2(entry.Min.x + Px(16.0f), cy - Px(9.0f)), 18.0f,
                 alert ? ink::kRed : current ? col::kAccent : ink::kWarmNote, 1.9f);
        LabelMid(kViewName, title_x, has_count ? cy - Px(11.0f) : cy, current ? col::kText : ink::kWarm,
                 view.kind == 1 ? MiddleEllipsize(kViewName, view.title, room) : Ellipsize(kViewName, view.title, room));
        if (has_count) LabelMid(kViewCount, title_x, cy + Px(13.0f), ink::kWarmQuiet, view.count);
        // A folder's menu (stop reading it): its chevron, the right button, or X on the controller.
        bool menu = false;
        if (view.kind == 1) {
          DrawIcon(Icon::kChevronDown, ImVec2(entry.Max.x - Px(14.0f) - Px(18.0f), cy - Px(9.0f)), 18.0f,
                   state.focused || state.hovered ? col::kText : ink::kWarmNote, 2.0f);
          const bool on_chevron = ImGui::IsMouseHoveringRect(ImVec2(entry.Max.x - Px(52.0f), entry.Min.y), entry.Max);
          const bool by_pad = state.focused && ButtonPressed(PadButton::kX);
          x_used = x_used || by_pad;
          menu = (state.pressed && on_chevron && !PressedByNav()) || (state.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) || by_pad;
        }
        if (menu && !scanning) {
          CustomMenu m;
          m.open = true;
          m.anchor = entry;
          m.labels.push_back(Text(gt().songs_folder_remove,
                                  MiddleEllipsize(Type{Font::kUiSemiBold, 14}, FolderName(folders[size_t(view.index)]), Px(120.0f)).c_str()));
          m.icons.push_back(Icon::kClose);
          const int which = view.index;
          m.pick = [this, which](int) { songs_folder_remove_ = which; };
          custom_menu_ = std::move(m);
        } else if (state.pressed) {
          if (view.kind == 0) {
            songs_filter_ = view.index;
            songs_folder_ = -1;
          } else {
            songs_filter_ = 0;
            songs_folder_ = view.index;
          }
          songs_dirty_ = true;
          songs_index_ = 0;
          songs_scroll_top_ = true;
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
  if (songs_dirty_) FilterCloneHero();

  // --- The table ---
  const int rows = int(songs_shown_.size());
  songs_index_ = std::clamp(songs_index_, 0, std::max(0, rows - 1));
  const ImRect area(ImVec2(left, y), ImVec2(right + Px(16.0f), bottom));
  const float width = right - left;
  if (!any) {
    // Nothing yet: what the page is for.
    if (!scanning) {
      constexpr Type kLine{Font::kUiRegular, 18};
      const float w = std::min(width - Px(80.0f), Px(560.0f));
      const ImVec2 center((left + right) * 0.5f, area.Min.y + area.GetHeight() * 0.28f);
      DrawIcon(Icon::kGuitar, ImVec2(center.x - Px(24.0f), center.y - Px(60.0f)), 48.0f, ink::kWarmOff, 1.5f);
      DrawParagraph(kLine, ImVec2(center.x - w * 0.5f, center.y + Px(8.0f)), w, 1.5f, ink::kWarmQuiet, gt().songs_empty, true, 0.5f);
    }
  } else {
    struct Column {
      const char* name;
      float x, width;
      int sort;
    };
    const float pad = Px(16.0f);
    std::vector<Column> columns;
    if (left_list) {
      columns = {{gt().songs_col_title, 0.0f, width * 0.32f, -1}, {gt().songs_col_artist, 0.0f, width * 0.24f, -1},
                 {gt().songs_col_reason, 0.0f, width * 0.44f, -1}};
    } else {
      const float year = Px(64.0f), length = Px(76.0f), parts = Px(84.0f);
      const float free = std::max(Px(240.0f), width - year - length - parts - pad);
      columns = {{gt().songs_col_title, 0.0f, free * 0.58f, 0}, {gt().songs_col_artist, 0.0f, free * 0.42f, 1},
                 {gt().songs_col_year, 0.0f, year, 2},          {gt().songs_col_length, 0.0f, length, 4},
                 {gt().songs_col_parts, 0.0f, parts, -1}};
    }
    float at = left;
    for (Column& c : columns) c.x = at, at += c.width;
    constexpr Type kHead{Font::kMono, 12, 0.14f};
    const ImRect head(ImVec2(left, area.Min.y), ImVec2(right, area.Min.y + Px(30.0f)));
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);  // the mouse's; the controller sorts from the pill
    for (size_t i = 0; i < columns.size(); ++i) {
      const Column& c = columns[i];
      const ImRect cell(ImVec2(c.x, head.Min.y), ImVec2(c.x + c.width, head.Max.y));
      bool hovered = false;
      if (c.sort >= 0) {
        ImGui::PushID(int(i));
        const ItemState item = Item("##songs_column", cell);
        ImGui::PopID();
        hovered = item.hovered;
        if (item.pressed) {
          songs_descending_ = songs_sort_ == c.sort && !songs_descending_;
          songs_sort_ = c.sort;
          songs_dirty_ = true;
        }
      }
      const bool on = c.sort >= 0 && songs_sort_ == c.sort && !left_list;
      const float text_x = c.x + (i == 0 ? pad : 0.0f);
      const std::string name = Ellipsize(kHead, Upper(c.name), c.width - (i == 0 ? pad : 0.0f) - (on ? Px(18.0f) : 0.0f));
      LabelMid(kHead, text_x, head.GetCenter().y, on || hovered ? col::kText : ink::kWarmNote, name);
      if (on) {
        DrawIcon(songs_descending_ ? Icon::kChevronDown : Icon::kChevronUp,
                 ImVec2(text_x + MeasureText(kHead, name).x + Px(4.0f), head.GetCenter().y - Px(6.0f)), 12.0f, col::kAccent, 2.4f);
      }
    }
    ImGui::PopItemFlag();
    FillRect(ImRect(ImVec2(head.Min.x, head.Max.y), ImVec2(head.Max.x, head.Max.y + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20));

    // The rows in view, and one past each end (the controller's next).
    const float pitch = Snap(Px(56.0f)), row_h = Snap(Px(50.0f));
    const ImRect list(ImVec2(left, head.Max.y + Px(6.0f)), area.Max);
    BeginScroll("##custom_songs_rows", list);
    if (songs_scroll_top_) {
      songs_scroll_top_ = false;
      ImGui::SetScrollY(0.0f);
    }
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float scroll = ImGui::GetScrollY();
    const int from = std::max(0, int(scroll / pitch) - 2);
    const int to = std::min(rows, int((scroll + list.GetHeight()) / pitch) + 3);
    auto row_id = [](int i) { return ImGui::GetID(reinterpret_cast<void*>(intptr_t(0x50000 + i))); };
    constexpr Type kTitleCell{Font::kUiBold, 18};
    constexpr Type kCell{Font::kUiRegular, 16};
    constexpr Type kLetter{Font::kUiBold, 11};
    int move = -1;
    for (int i = from; i < to; ++i) {
      const ImRect row(ImVec2(origin.x, origin.y + pitch * float(i)), ImVec2(origin.x + width, origin.y + pitch * float(i) + row_h));
      const ImGuiID id = row_id(i);
      if (i == 0) first_row = id;
      const ItemState state = Item(id, row);
      if (state.focused || state.pressed) songs_index_ = i;
      if (state.hovered && mouse_moved && songs_index_ != i) {
        songs_index_ = i;
        RequestFocus(id, false);
      }
      const bool selected = i == songs_index_;
      if (selected) current_row = id;
      FillRect(row, Hex(0xFFFFFF, 6), 12.0f);
      RowLook(row, selected, state.hovered, false, state.focused);
      // The controller, row by row: ImGui's own move does not see the rows that are not drawn.
      if (g.NavId == id && g.NavMoveSubmitted && !popup) {
        if (g.NavMoveDir == ImGuiDir_Down && i + 1 < rows) move = i + 1;
        if (g.NavMoveDir == ImGuiDir_Up && i > 0) move = i - 1;
        if (g.NavMoveDir == ImGuiDir_Up && i == 0) {
          RequestFocus(field_id ? field_id : first_card_button);
          ImGui::NavMoveRequestCancel();
        }
        if (g.NavMoveDir == ImGuiDir_Down && i + 1 >= rows) ImGui::NavMoveRequestCancel();
        if (g.NavMoveDir == ImGuiDir_Right) ImGui::NavMoveRequestCancel();
      }
      const float cy = row.GetCenter().y;
      if (left_list) {
        const CloneHeroLeftOut& o = left_out[size_t(songs_shown_[size_t(i)])];
        LabelMid(kTitleCell, columns[0].x + pad, cy, col::kText, Ellipsize(kTitleCell, o.title, columns[0].width - pad * 2.0f));
        LabelMid(kCell, columns[1].x, cy, ink::kWarm, Ellipsize(kCell, o.artist, columns[1].width - pad));
        LabelMid(kCell, columns[2].x, cy, ink::kRed, Ellipsize(kCell, reason(o), columns[2].width - pad));
        continue;
      }
      const CloneHeroSong& s = songs[size_t(songs_shown_[size_t(i)])];
      LabelMid(kTitleCell, columns[0].x + pad, cy, col::kText, Ellipsize(kTitleCell, s.title, columns[0].width - pad * 2.0f));
      LabelMid(kCell, columns[1].x, cy, ink::kWarm, Ellipsize(kCell, s.artist, columns[1].width - pad));
      LabelMid(kCell, columns[2].x, cy, ink::kWarmQuiet, s.year);
      LabelMid(kCell, columns[3].x, cy, ink::kWarmQuiet, Length(s.duration));
      // The parts the chart has, G B D, lit.
      const char* letters[3] = {gt().songs_letter_guitar, gt().songs_letter_bass, gt().songs_letter_drums};
      for (int p = 0; p < 3; ++p) {
        const ImVec2 corner(columns[4].x + Px(24.0f) * float(p), cy - Px(10.0f));
        const ImRect box(corner, ImVec2(corner.x + Px(21.0f), corner.y + Px(20.0f)));
        const bool on = s.parts & (1u << p);
        FillRect(box, on ? Fade(col::kAccent, 0.22f) : Hex(0xFFFFFF, 10), 5.0f);
        LabelMid(kLetter, box.GetCenter().x - MeasureText(kLetter, letters[p]).x * 0.5f, cy, on ? col::kAccent : ink::kWarmOff, letters[p]);
      }
    }
    if (move >= 0) {
      RequestFocus(row_id(move));
      ImGui::NavMoveRequestCancel();
    }
    if (!first_row && rows) first_row = row_id(0);
    if (!current_row && rows) current_row = row_id(songs_index_);
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(width, pitch * float(rows) + Px(24.0f)));
    // The chosen row out of view is brought back to it by the focus: make sure it is drawn then.
    if (g.NavId && PendingFocus() == current_row && (songs_index_ < from || songs_index_ >= to)) {
      ImGui::SetScrollY(std::max(0.0f, pitch * float(songs_index_) - list.GetHeight() * 0.4f));
    }
    FadeScrollEnd(window, list);
    EndScroll();
    if (!rows) {
      const std::string none = gt().songs_no_match;
      constexpr Type kNone{Font::kUiRegular, 18};
      DrawParagraph(kNone, ImVec2(left + Px(8.0f), head.Max.y + Px(24.0f)), width - Px(16.0f), 1.4f, ink::kWarmQuiet, none);
    }
  }

  // The controller: the card's buttons are a row of their own; down from them the search, from it the sort and the rows.
  if (g.NavMoveSubmitted && g.ActiveId == 0 && !popup) {
    const auto at = std::find(card_buttons.begin(), card_buttons.end(), g.NavId);
    const bool on_button = at != card_buttons.end();
    ImGuiID to = 0;
    bool cancel_move = false;
    if (on_button) {
      songs_last_button_ = g.NavId;
      if (g.NavMoveDir == ImGuiDir_Left && at != card_buttons.begin()) to = *(at - 1), cancel_move = true;
      if (g.NavMoveDir == ImGuiDir_Right) to = at + 1 != card_buttons.end() ? *(at + 1) : 0, cancel_move = true;
      if (g.NavMoveDir == ImGuiDir_Down) to = field_id ? field_id : current_row, cancel_move = true;
      if (g.NavMoveDir == ImGuiDir_Up) to = app_.header_focus_, cancel_move = true;
    } else if (field_id && (g.NavId == field_id || g.NavId == sort_id)) {
      const bool known = std::find(card_buttons.begin(), card_buttons.end(), songs_last_button_) != card_buttons.end();
      const ImGuiID button = known ? songs_last_button_ : first_card_button;
      if (g.NavMoveDir == ImGuiDir_Up) to = button, cancel_move = true;
      if (g.NavMoveDir == ImGuiDir_Down) to = current_row, cancel_move = true;
      if (g.NavId == field_id && g.NavMoveDir == ImGuiDir_Right && sort_id) to = sort_id, cancel_move = true;
      if (g.NavId == sort_id && g.NavMoveDir == ImGuiDir_Left) to = field_id, cancel_move = true;
      if (g.NavId == sort_id && g.NavMoveDir == ImGuiDir_Right) cancel_move = true;
    }
    if (to) RequestFocus(to);
    if (cancel_move) ImGui::NavMoveRequestCancel();
  }
  // Opening the page: the folder card's first button. Right from a view: the row chosen.
  const bool from_views = std::find(app_.side_ids_.begin(), app_.side_ids_.end(), g.NavId) != app_.side_ids_.end();
  page_focus_ = from_views && current_row ? current_row : first_card_button;
  settings_row_focus_ = first_card_button;
  back_focus_ = 0;  // B: back to Custom
  app_.SideColumnNav();  // left from the table or the card: the view shown; right from a view: the page

  // --- The panel: the chosen song ---
  ui::DrawPanel(panel, 24.0f);
  const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)), ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(30.0f)));
  const float keys_top = PanelKeys(inner, {{PadButton::kX, gt().songs_folder_add}, {PadButton::kY, t_.more_info}});
  std::filesystem::path folder, package;
  std::string key;
  const CloneHeroSong* song = nullptr;
  const CloneHeroLeftOut* out = nullptr;
  if (rows) {
    const int at_index = songs_shown_[size_t(songs_index_)];
    if (left_list) {
      out = &left_out[size_t(at_index)];
      folder = out->folder;
      key = "out:" + Utf8Of(out->folder);
    } else {
      song = &songs[size_t(at_index)];
      folder = song->folder;
      if (!song->package.empty()) package = song->folder.parent_path();  // the package, or the songs.dta
      key = song->id;
    }
  }
  const float side = std::min(inner.GetWidth(), Px(340.0f));
  const ImRect art(ImVec2(inner.Min.x, inner.Min.y - Px(22.0f)), ImVec2(inner.Min.x + side, inner.Min.y - Px(22.0f) + side));
  if (key != songs_art_shown_ && !songs_art_loading_.valid()) {
    songs_art_wanted_ = key;
    songs_art_loading_ = std::async(std::launch::async, [folder, package]() -> std::optional<Rgba> {
      if (!package.empty()) return LoadRockBandPicture(package, Utf8Of(folder.filename()));
      if (folder.extension() == L".sng") {
        const std::optional<SngFile> sng = ReadSng(folder);
        for (const char* name : {"album.png", "album.jpg", "album.jpeg"}) {
          if (!sng) break;
          const auto it = sng->files.find(name);
          if (it == sng->files.end()) continue;
          try {
            return DecodePicture(ReadSpan(it->second, size_t(32) << 20));
          } catch (const std::exception&) {
          }
        }
        return std::nullopt;
      }
      std::error_code ec;
      for (const wchar_t* name : {L"album.png", L"album.jpg", L"album.jpeg"}) {
        if (std::filesystem::is_regular_file(folder / name, ec)) return LoadSquarePicture(folder / name, 384);
      }
      return std::nullopt;
    });
  }
  if (rows && key == songs_art_shown_ && songs_art_ != ImTextureID_Invalid) {
    DrawRoundedTexture(songs_art_, art, 16.0f);
  } else {
    FillRect(art, Hex(0xFFFFFF, 10), 16.0f);
    DrawIcon(Icon::kDisc, ImVec2(art.GetCenter().x - Px(24.0f), art.GetCenter().y - Px(24.0f)), 48.0f, ink::kWarmOff, 1.4f);
  }
  if (song || out) {
    PanelWriter w{inner, art.Max.y + Px(16.0f)};
    const float limit = keys_top - Px(56.0f);
    if (song) {
      std::string parts;
      const char* letters[3] = {gt().songs_filter_guitar, gt().songs_filter_bass, gt().songs_filter_drums};
      for (int p = 0; p < 3; ++p) {
        if (song->parts & (1u << p)) parts += (parts.empty() ? "" : " \xC2\xB7 ") + std::string(letters[p]);
      }
      w.Kicker(parts);
      w.Title(song->title, 26.0f);
      if (w.y < limit && !song->artist.empty()) w.Fact(gt().songs_col_artist, song->artist);
      std::string album = song->album;
      if (!song->year.empty()) album += album.empty() ? song->year : " (" + song->year + ")";
      if (w.y < limit && !album.empty()) w.Fact("Album", album);
      if (w.y < limit && !song->charter.empty()) w.Fact(song->package.empty() ? gt().songs_col_charter : "Game", song->charter);
      if (w.y < limit) w.Fact(gt().songs_col_length, Length(song->duration) + (song->genre.empty() ? "" : " \xC2\xB7 " + song->genre));
      if (w.y < limit && song->level >= 0) w.Fact(gt().songs_col_level, std::to_string(song->level) + " / 6");
    } else {
      w.Kicker(gt().songs_col_reason);
      w.Title(out->title, 26.0f);
      if (w.y < limit && !out->artist.empty()) w.Fact(gt().songs_col_artist, out->artist);
      w.Text(reason(*out), ink::kRed, 18.0f);
      if (w.y < limit) {
        w.y += PanelFact(inner, w.y, gt().custom_folder,
                         Utf8Of(out->kind == "duplicate" && !out->detail.empty() ? PathOf(out->detail) : out->folder), true);
      }
    }
  }

  // The sort's menu and the folders'.
  CustomMenuWindow();

  const bool x_pressed = !popup && !scanning && !x_used && ButtonPressed(PadButton::kX);
  if (songs_folder_remove_ >= 0) {
    const int which = songs_folder_remove_;
    songs_folder_remove_ = -1;
    std::vector<std::string>& all = own_.clonehero_folders;
    if (which < int(all.size())) remove_folder = which;
  }
  if (cancel && songs_job_) {
    songs_job_->cancel = true;
  } else if (remove) {
    AskConfirm(gt().songs_remove_title, gt().songs_remove_text, gt().songs_remove, [this] {
      RemoveCloneHero(CloneHeroFolder(exe_dir_));
      own_.clonehero_folders.clear();
      songs_notice_.clear();
      songs_filter_ = 0;
      songs_folder_ = -1;
      Changed();
      ReadCloneHero();
      Log("clone hero: the songs taken out of the game");
    });
  } else if (remove_folder >= 0) {
    std::vector<std::string>& all = own_.clonehero_folders;
    Log("clone hero: %s no longer read", all[size_t(remove_folder)].c_str());
    all.erase(all.begin() + remove_folder);
    songs_folder_ = -1;
    songs_dirty_ = true;
    Changed();
    if (all.empty()) {
      RemoveCloneHero(CloneHeroFolder(exe_dir_));
      songs_notice_.clear();
      ReadCloneHero();
    } else {
      StartCloneHero();
    }
  } else if (scan) {
    StartCloneHero();
  } else if (browse || x_pressed) {
    BrowseCloneHero();
  }

  // Y: what the page does.
  if (!popup && ButtonPressed(PadButton::kY)) {
    OpenInfo(t_.more_info, t_.group_custom_songs, gt().songs_help,
             {gt().songs_help_folder, gt().songs_help_game, gt().songs_help_scores, gt().songs_help_soon});
  }
}

}  // namespace launcher
