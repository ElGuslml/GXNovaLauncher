// GXNova's Custom > Songs page (GHWoRRecomp 2026-12-12, Gustavo: "ahora vamos por la pantalla de Custom -> Custom Songs";
// his answers: the page is ours, in the style of Custom > Characters; at the left the views, the parts' filters and the
// player's folders; the songs as a table with sortable columns). Page::kDlcCustomSongs draws its own column: the way
// back to Custom, the views (All, Guitar, Bass, Drums, the songs left out, then the library as its lists and Add a
// folder…) and the note. The lists (GHWoRRecomp's local_docs/143): each chosen folder and the folders below it, folded
// at first, each with its songs; Right unfolds and Left folds or goes up; a main list's menu (its "…", the right button
// or X) stops reading its folder. In the middle the folders' card (Add / Choose…, Scan again, Take out, the scan's progress), the
// search with the sort's menu, and the table, a row each, drawn only in view (a library has thousands); at the right the
// panel: the chosen song's album picture and facts, and its singer's gender, the player's to choose (saved as picked,
// SetCloneHeroSinger). The folders are read and the charts converted by clonehero_import.h
// on a thread, and the audio stays where it is (the same as the older page, page_custom_songs.cpp, shown with
// --launcher_old_pages, whose state and reading this page shares).

#include <windows.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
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
// Past this many songs the page says that the game takes longer to start and to open its song list (Gustavo,
// 2026-12-12).
constexpr size_t kManySongs = 25000;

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

  // The lists are made again when the chosen folders change (FilterCloneHero makes them).
  {
    std::string key;
    for (const std::string& f : folders) key += f + "|";
    if (key != songs_lists_key_) songs_lists_key_ = key, songs_lists_stale_ = true, songs_dirty_ = true;
  }
  const std::vector<CloneHeroSong>& songs = songs_library_.songs;
  const std::vector<CloneHeroLeftOut>& left_out = songs_library_.left_out;
  if (left_out.empty() && songs_filter_ == 4) songs_filter_ = 0, songs_dirty_ = true;
  if (songs_dirty_) FilterCloneHero();

  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || app_.confirm_.open || app_.info_.open ||
                     app_.text_sheet_.open || app_.game_running_;
  const bool scanning = songs_job_ != nullptr || songs_rescan_;
  const bool chosen = !folders.empty();
  const bool any = !songs.empty() || !left_out.empty();
  // Read again after the side list's views (below): a view chosen in this frame changes the filter, and songs_shown_ then
  // holds the other list's indices.
  bool left_list = songs_filter_ == 4;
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
  bool browse = false, scan = false, remove = false, cancel = false, generate = false, x_used = false, list_focused = false;
  int remove_folder = -1;
  ImGuiID first_card_button = 0;
  std::vector<ImGuiID> card_buttons;  // the folders' card buttons, from the left
  ImGuiID field_id = 0, sort_id = 0, current_row = 0, first_row = 0;
  const ImGuiID singer_id = ImGui::GetID("##songs_singer");  // the panel's singer choice: Right from a row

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
    const bool stacked = !scanning && chosen && !songs.empty() && right - left < Px(1020);
    constexpr Type kLabel{Font::kMono, 12, 0.14f};
    constexpr Type kPath{Font::kMonoMedium, 17};
    constexpr Type kState{Font::kUiRegular, 16};
    // Stacked, the buttons' row goes under the three lines of text (their own heights: a fixed card was too short for
    // them at some sizes, and the buttons covered the last line).
    const float text_h = Px(22.0f) + LineHeight(kLabel) + Px(4.0f) + LineHeight(kPath) + Px(4.0f) + LineHeight(kState);
    const float stacked_h = std::max(Px(139.0f), text_h + Px(12.0f + 44.0f + 11.0f));
    const ImRect card(ImVec2(left, y), ImVec2(right, y + (stacked ? stacked_h : Px(scanning ? 128.0f : 104.0f))));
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
      if (!songs.empty()) controls.push_back({4, gt().gen_generate, PillLook::kSoft, Icon::kSparkles});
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
      spec.font = stacked ? 15.0f : 17.0f;
      spec.pad = stacked ? 14.0f : 20.0f;
      const float w = PillWidth(spec, c.label);
      const char* id = c.kind == 0 ? "##songs_add" : c.kind == 1 ? "##songs_scan" : c.kind == 2 ? "##songs_remove" : c.kind == 3 ? "##songs_cancel" : "##songs_generate";
      const float button_y = stacked ? card.Max.y - Px(55.0f) : cy - Px(22.0f);
      const ItemState state = PillButton(id, ImVec2(x - w, button_y), spec, c.label);
      if (state.pressed) {
        browse = browse || c.kind == 0;
        scan = scan || c.kind == 1;
        remove = remove || c.kind == 2;
        cancel = cancel || c.kind == 3;
        generate = generate || c.kind == 4;
      }
      placed.push_back({c.kind, ImGui::GetItemID()});
      x -= w + Px(12.0f);
    }
    // The buttons as one row for the controller, the first drawn at the right being the last of `placed`.
    for (auto it = placed.rbegin(); it != placed.rend(); ++it) card_buttons.push_back(it->second);
    if (!card_buttons.empty()) first_card_button = card_buttons.front();

    const float text_x = square.Max.x + Px(22.0f);
    const float text_right = stacked ? card.Max.x - Px(22.0f) : x - Px(8.0f);
    const float text_width = std::max(Px(60.0f), text_right - text_x);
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
      const int total = songs_job_ ? songs_job_->total.load() : 0, done = songs_job_ ? songs_job_->done.load() : 0;
      state = total ? Text(gt().songs_converting, done, total) : std::string(gt().songs_searching);
    } else if (!songs_notice_.empty()) {
      state = songs_notice_;
      state_color = songs_notice_error_ ? ink::kRed : ink::kGreen;
    } else if (any) {
      state = Text(gt().songs_counts, CountText(gt().n_songs, int(songs.size())).c_str(),
                   CountText(gt().n_charters, songs_charters_).c_str());
    } else {
      state = chosen ? gt().songs_none : gt().songs_choose_text;
    }
    // A notice too long for the card's narrow column (a folder refused, naming the one that covers it) goes whole
    // under the card.
    const bool below = !scanning && !songs_notice_.empty() && MeasureText(kState, state).x > text_width;
    if (!below) DrawLabel(kState, ImVec2(text_x, ty), state_color, Ellipsize(kState, state, text_width));
    if (scanning) {
      const int total = songs_job_ ? songs_job_->total.load() : 0, done = songs_job_ ? songs_job_->done.load() : 0;
      const ImRect bar(ImVec2(text_x, card.Max.y - Px(26.0f)), ImVec2(card.Max.x - Px(22.0f), card.Max.y - Px(22.0f)));
      FillRect(bar, Hex(0xFFFFFF, 30), 2.0f);
      const float fraction = total ? float(done) / float(total) : 0.0f;
      FillRect(ImRect(bar.Min, ImVec2(bar.Min.x + bar.GetWidth() * fraction, bar.Max.y)), col::kAccent, 2.0f);
    }
    y = card.Max.y + Px(22.0f);
    if (below) {
      y = card.Max.y + Px(12.0f);
      y += DrawParagraph(kState, ImVec2(card.Min.x + Px(22.0f), y), card.GetWidth() - Px(44.0f), 1.35f, state_color,
                         state, true) +
           Px(14.0f);
    }
    // A library this large starts more slowly in the game (GHWoRRecomp's local_docs/149: ~20-25 s at 100,000 songs).
    if (!scanning && songs.size() > kManySongs) {
      if (!below) y = card.Max.y + Px(12.0f);
      y += DrawParagraph(kState, ImVec2(card.Min.x + Px(22.0f), y), card.GetWidth() - Px(44.0f), 1.35f, ink::kWarm,
                         Text(gt().songs_many, Grouped(int(songs.size())).c_str()), true) +
           Px(14.0f);
    }
  }

  if (generation_queue_.choice != CloneHeroDrums::kNone || !generation_error_.empty()) {
    DrawSongGeneration(ImRect(ImVec2(left, y), ImVec2(right, y + Px(57))), card_buttons);
    y += Px(65);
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
    constexpr Type kSubName{Font::kUiSemiBold, 16};
    constexpr Type kSection{Font::kMonoBold, 13, 0.16f};
    struct View {
      int kind;  // 0 a parts' filter, 1 a list, 2 add a folder
      int index;  // the filter's, or the list's in songs_lists_
      std::string title, count;
      Icon icon;
    };
    int parts_count[3] = {0, 0, 0};
    for (size_t i = 0; i < songs.size(); ++i) {
      for (int p = 0; p < 3; ++p) parts_count[p] += (songs[i].parts >> p) & 1u;
    }
    auto songs_word = [&](int n) { return CountText(gt().n_songs, n); };
    std::vector<View> views;
    views.push_back({0, 0, gt().songs_filter_all, songs_word(int(songs.size())), Icon::kPackage});
    views.push_back({0, 1, gt().songs_filter_guitar, songs_word(parts_count[0]), Icon::kGuitar});
    views.push_back({0, 2, gt().songs_filter_bass, songs_word(parts_count[1]), Icon::kGuitar});
    views.push_back({0, 3, gt().songs_filter_drums, songs_word(parts_count[2]), Icon::kDrum});
    if (!left_out.empty()) views.push_back({0, 4, Text(gt().songs_filter_left_out, int(left_out.size())), std::string(), Icon::kAlert});
    const size_t first_list = views.size();
    // The lists in view: none below a folded one.
    int folded = INT_MAX;  // the depth of the folded list the next ones are below
    for (size_t l = 0; l < songs_lists_.size(); ++l) {
      const SongList& list = songs_lists_[l];
      if (list.depth > folded) continue;
      folded = list.parent && !songs_open_.count(list.key) ? list.depth : INT_MAX;
      std::string count = list.depth ? Grouped(list.count) : list.count ? songs_word(list.count) : gt().songs_list_empty;
      views.push_back({1, int(l), list.name, std::move(count), Icon::kFolder});
    }
    views.push_back({2, 0, chosen ? gt().songs_folder_add : gt().custom_choose, std::string(), Icon::kPlus});

    app_.side_ids_.clear();
    app_.side_active_id_ = 0;
    std::vector<ImGuiID> above;  // the list rows above the one being drawn, by depth
    ImGuiID focused_above = 0;    // the list above the one with the focus
    for (size_t v = 0; v < views.size(); ++v) {
      const View& view = views[v];
      if (v == first_list && !folders.empty()) {
        // The folders' title.
        const std::string title = Upper(gt().gx_cs_folders);
        vy += Px(14.0f);
        DrawLabel(kSection, ImVec2(o.x + Px(6.0f), vy), ink::kWarmNote, title);
        vy += LineHeight(kSection) + Px(10.0f);
      }
      if (view.kind == 1) {
        // A list: a main one (a chosen folder) or one below it, set in by its depth.
        const SongList& list = songs_lists_[size_t(view.index)];
        const bool main = list.depth == 0;
        const float indent = Px(16.0f) * float(std::min(list.depth, 4));
        const ImRect entry(ImVec2(o.x + indent, vy), ImVec2(o.x + w, vy + Px(main ? 62.0f : 48.0f)));
        const bool open = songs_open_.count(list.key) > 0;
        ImGui::PushID("list");
        ImGui::PushID(list.folder);  // the same folder twice (chosen before it was refused): one key, two rows
        ImGui::PushID(list.key.c_str());
        const ItemState state = Item("##list", entry);
        list_focused = list_focused || state.focused;
        const ImGuiID id = ImGui::GetItemID();
        view_ids.push_back({id, id});
        app_.side_ids_.push_back(id);
        above.resize(size_t(list.depth) + 1);
        above[size_t(list.depth)] = id;
        if (state.focused && list.depth > 0) focused_above = above[size_t(list.depth - 1)];
        const bool current = songs_list_ == list.key;
        // The list shown, or the folded one it is below: marked, and where Left from the songs goes.
        const bool marked = current || (!open && songs_list_.size() > list.key.size() && songs_list_.starts_with(list.key) &&
                                        songs_list_[list.key.size()] == '|');
        if (marked) app_.side_active_id_ = id;
        FillRect(entry, current ? Hex(0xFFFFFF, 18) : Hex(0xFFFFFF, main ? 8 : 5), 14.0f);
        if (marked) FillRect(ImRect(ImVec2(entry.Min.x + Px(2.0f), entry.Min.y + Px(14.0f)), ImVec2(entry.Min.x + Px(5.0f), entry.Max.y - Px(14.0f))), col::kAccent, 2.0f);
        RowLook(entry, state.focused, state.hovered);
        const float cy = entry.GetCenter().y;
        if (list.parent) {
          DrawIcon(open ? Icon::kChevronDown : Icon::kChevronRight, ImVec2(entry.Min.x + Px(14.0f), cy - Px(9.0f)), 18.0f,
                   marked ? col::kAccent : ink::kWarmNote, 2.2f);
        } else if (main) {
          DrawIcon(Icon::kFolder, ImVec2(entry.Min.x + Px(14.0f), cy - Px(9.0f)), 18.0f, ink::kWarmOff, 1.9f);
        }
        const float title_x = entry.Min.x + Px(40.0f);
        const ImU32 title_color = current ? col::kText : list.count ? ink::kWarm : ink::kWarmQuiet;
        // Its menu's three dots: always on a main list, on the others while on them.
        const bool has_dots = main || state.focused || state.hovered;
        if (main) {
          const float room = entry.Max.x - Px(44.0f) - title_x;
          LabelMid(kViewName, title_x, cy - Px(11.0f), title_color, MiddleEllipsize(kViewName, view.title, room));
          if (list.inside.empty()) {
            LabelMid(kViewCount, title_x, cy + Px(13.0f), ink::kWarmQuiet, view.count);
          } else {
            LabelMid(kViewCount, title_x, cy + Px(13.0f), ink::kRed,
                     Ellipsize(kViewCount, Text(gt().songs_folder_covered, list.inside.c_str()), room));
          }
        } else {
          const float count_x = entry.Max.x - Px(has_dots ? 44.0f : 14.0f) - MeasureText(kViewCount, view.count).x;
          LabelMid(kViewCount, count_x, cy, ink::kWarmQuiet, view.count);
          LabelMid(kSubName, title_x, cy, title_color, MiddleEllipsize(kSubName, view.title, count_x - Px(10.0f) - title_x));
        }
        if (has_dots) {
          const ImU32 dots = state.focused || state.hovered ? col::kText : ink::kWarmNote;
          for (int d = 0; d < 3; ++d) {
            ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(entry.Max.x - Px(30.0f) + Px(7.0f) * float(d), cy), Px(2.2f), dots);
          }
        }
        const bool mouse = state.pressed && !PressedByNav();
        const bool on_fold = list.parent && ImGui::IsMouseHoveringRect(entry.Min, ImVec2(entry.Min.x + Px(38.0f), entry.Max.y));
        const bool on_menu = has_dots && ImGui::IsMouseHoveringRect(ImVec2(entry.Max.x - Px(44.0f), entry.Min.y), entry.Max);
        // Right unfolds and Left folds, or goes to the list above; Right from one without lists goes to the songs
        // (SideColumnNav).
        if (g.NavId == id && g.NavMoveSubmitted && !popup) {
          if (g.NavMoveDir == ImGuiDir_Right && list.parent && !open) {
            songs_open_.insert(list.key);
            ImGui::NavMoveRequestCancel();
          } else if (g.NavMoveDir == ImGuiDir_Left && list.parent && open) {
            songs_open_.erase(list.key);
            ImGui::NavMoveRequestCancel();
          } else if (g.NavMoveDir == ImGuiDir_Left && list.depth > 0) {
            RequestFocus(above[size_t(list.depth - 1)]);
            ImGui::NavMoveRequestCancel();
          }
        }
        // A list's menu (rename it; a main one: stop reading its folder): its dots, the right button, or X.
        const bool by_pad = state.focused && ButtonPressed(PadButton::kX);
        x_used = x_used || by_pad;
        const bool menu = (mouse && on_menu) || (state.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) || by_pad;
        if (menu && !scanning) {
          enum Action { kRename, kOwnName, kStop };
          std::vector<Action> actions{kRename};
          CustomMenu m;
          m.open = true;
          m.anchor = entry;
          m.labels.push_back(gt().custom_list_rename);
          m.icons.push_back(Icon::kPencil);
          if (list.renamed) {
            actions.push_back(kOwnName);
            m.labels.push_back(gt().songs_list_own_name);
            m.icons.push_back(Icon::kRefresh);
          }
          if (main) {
            actions.push_back(kStop);
            m.labels.push_back(Text(gt().songs_folder_remove,
                                    MiddleEllipsize(Type{Font::kUiSemiBold, 14}, list.name, Px(120.0f)).c_str()));
            m.icons.push_back(Icon::kClose);
          }
          m.pick = [this, actions, key = list.key, which = list.folder](int i) {
            if (actions[size_t(i)] == kRename) {
              AskSongListName(key);
            } else if (actions[size_t(i)] == kOwnName) {
              const std::string error = RenameSongList(key, "");
              if (!error.empty()) songs_notice_ = error, songs_notice_error_ = true;
            } else {
              songs_folder_remove_ = which;
            }
          };
          custom_menu_ = std::move(m);
        } else if (state.pressed) {
          // The arrow folds and unfolds only; the row shows the list's songs, and A on the list shown folds it too.
          const bool arrow = mouse && on_fold;
          if (list.parent && (arrow || current)) {
            if (open) songs_open_.erase(list.key);
            else songs_open_.insert(list.key);
          }
          if (!arrow) {
            songs_filter_ = 0;
            songs_list_ = list.key;
            songs_dirty_ = true;
            songs_index_ = 0;
            songs_scroll_top_ = true;
          }
        }
        ImGui::PopID();
        ImGui::PopID();
        ImGui::PopID();
        vy = entry.Max.y + Px(main ? 8.0f : 4.0f);
        continue;
      }
      ImGui::PushID(view.kind == 2 ? 3100 : 3000 + view.index);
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
        const bool current = songs_list_.empty() && songs_filter_ == view.index;
        if (current) app_.side_active_id_ = id;
        FillRect(entry, current ? Hex(0xFFFFFF, 18) : Hex(0xFFFFFF, 8), 14.0f);
        if (current) FillRect(ImRect(ImVec2(entry.Min.x + Px(2.0f), entry.Min.y + Px(14.0f)), ImVec2(entry.Min.x + Px(5.0f), entry.Max.y - Px(14.0f))), col::kAccent, 2.0f);
        RowLook(entry, state.focused, state.hovered);
        const float title_x = entry.Min.x + Px(46.0f);
        const float room = entry.Max.x - Px(16.0f) - title_x;
        const bool alert = view.index == 4;
        DrawIcon(view.icon, ImVec2(entry.Min.x + Px(16.0f), cy - Px(9.0f)), 18.0f,
                 alert ? ink::kRed : current ? col::kAccent : ink::kWarmNote, 1.9f);
        LabelMid(kViewName, title_x, has_count ? cy - Px(11.0f) : cy, current ? col::kText : ink::kWarm,
                 Ellipsize(kViewName, view.title, room));
        if (has_count) LabelMid(kViewCount, title_x, cy + Px(13.0f), ink::kWarmQuiet, view.count);
        if (state.pressed) {
          songs_filter_ = view.index;
          songs_list_.clear();
          songs_dirty_ = true;
          songs_index_ = 0;
          songs_scroll_top_ = true;
        }
      }
      ImGui::PopID();
      vy = entry.Max.y + Px(8.0f);
    }
    // B on a list below another goes to that one (not to Custom). Kept from the frame before: ImGui's own cancel moves
    // the focus first.
    if (!ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)) {
      songs_back_to_ = focused_above;
    }
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(w, std::max(0.0f, vy - o.y + Px(8.0f))));
    FadeScrollEnd(window, varea);
    ColumnNav(view_ids);
    EndScroll();
  }
  if (songs_dirty_) FilterCloneHero();
  // songs_shown_ indexes left_out with the filter 4, the songs otherwise: the table and the panel follow the filter as
  // FilterCloneHero saw it (leaving Can't be used for All read left_out at a song's index: the launcher's 0xE06D7363).
  left_list = songs_filter_ == 4;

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
    constexpr Type kWhere{Font::kUiRegular, 13};
    const bool searching = songs_search_.find_first_not_of(' ') != std::string::npos;
    int move = -1;
    for (int i = from; i < to; ++i) {
      const ImRect row(ImVec2(origin.x, origin.y + pitch * float(i)), ImVec2(origin.x + width, origin.y + pitch * float(i) + row_h));
      const ImGuiID id = row_id(i);
      if (i == 0) first_row = id;
      const ItemState state = Item(id, row);
      if (state.focused || state.pressed) songs_index_ = i;
      // Not while the mouse heads right, to the panel (the singer's choice there is the chosen song's): the rows crossed
      // on the way keep the song chosen.
      const ImVec2 delta = ImGui::GetIO().MouseDelta;
      const bool to_panel = delta.x > 0.0f && delta.x >= std::fabs(delta.y);
      if (state.hovered && mouse_moved && !to_panel && songs_index_ != i) {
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
        if (g.NavMoveDir == ImGuiDir_Right) {
          if (!left_list) RequestFocus(singer_id);
          ImGui::NavMoveRequestCancel();
        }
      }
      const float cy = row.GetCenter().y;
      if (left_list) {
        const CloneHeroLeftOut& o = left_out[size_t(songs_shown_[size_t(i)])];
        LabelMid(kTitleCell, columns[0].x + pad, cy, col::kText, Ellipsize(kTitleCell, o.title, columns[0].width - pad * 2.0f));
        LabelMid(kCell, columns[1].x, cy, ink::kWarm, Ellipsize(kCell, o.artist, columns[1].width - pad));
        LabelMid(kCell, columns[2].x, cy, ink::kRed, Ellipsize(kCell, reason(o), columns[2].width - pad));
        continue;
      }
      const size_t song_at = size_t(songs_shown_[size_t(i)]);
      const CloneHeroSong& s = songs[song_at];
      const std::string* list_names = searching && song_at < songs_place_names_.size() ? &songs_place_names_[song_at] : nullptr;
      const float room = columns[0].width - pad * 2.0f;
      if (list_names && !list_names->empty()) {
        LabelMid(kTitleCell, columns[0].x + pad, cy - Px(10.0f), col::kText, Ellipsize(kTitleCell, s.title, room));
        LabelMid(kWhere, columns[0].x + pad, cy + Px(12.0f), ink::kWarmNote, MiddleEllipsize(kWhere, *list_names, room));
      } else {
        LabelMid(kTitleCell, columns[0].x + pad, cy, col::kText, Ellipsize(kTitleCell, s.title, room));
      }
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
  // B: the list above a list below another; else back to Custom. From the singer's choice, back to its song.
  back_focus_ = g.NavId == singer_id && current_row ? current_row : songs_back_to_;
  if (g.NavId == singer_id && g.NavMoveSubmitted && !popup) {
    if (g.NavMoveDir == ImGuiDir_Left && current_row) RequestFocus(current_row);
    ImGui::NavMoveRequestCancel();
  }
  app_.SideColumnNav();  // left from the table or the card: the view shown; right from a view: the page

  // --- The panel: the chosen song ---
  ui::DrawPanel(panel, 24.0f);
  const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)), ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(30.0f)));
  songs_list_focused_ = list_focused;
  const float keys_top = PanelKeys(
      inner, {{PadButton::kX, list_focused ? gt().custom_list_options : gt().songs_folder_add}, {PadButton::kY, t_.more_info}});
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
  float side = std::min(inner.GetWidth(), Px(340.0f));
  const float singer_h = Px(48.0f);  // the singer's row, as a fact's
  if (song) {
    // The picture gives way where the facts (six at most) and the singer's row would not fit under it.
    constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
    constexpr Type kSongTitle{Font::kTitle, 26, -0.01f};
    const float heading = LineHeight(kKicker) + Px(12.0f) +
                          DrawParagraph(kSongTitle, ImVec2(0, 0), inner.GetWidth(), 1.15f, 0, song->title, false) + Px(12.0f);
    const float room = keys_top - (inner.Min.y - Px(22.0f)) - Px(16.0f) - heading - Px(48.0f) * 6.0f - singer_h - Px(8.0f);
    side = std::clamp(room, std::min(side, Px(160.0f)), side);
  }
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
    const float limit = keys_top - Px(56.0f) - (song ? singer_h : 0.0f);
    if (song) {
      std::string parts;
      const char* letters[3] = {gt().songs_filter_guitar, gt().songs_filter_bass, gt().songs_filter_drums};
      for (int p = 0; p < 3; ++p) {
        if (song->parts & (1u << p)) parts += (parts.empty() ? "" : " \xC2\xB7 ") + std::string(letters[p]);
      }
      w.Kicker(parts);
      w.Title(song->title, 26.0f);
      if (!song->drum_note.empty()) {
        const char* message = song->drum_note.starts_with("AI ") ? gt().gen_ai_unavailable :
                              song->drum_note == "record unreadable" ? gt().gen_failed_record : gt().gen_failed_audio;
        w.Text(message, ink::kRed, 17.0f);
        w.Text(song->drum_note, ink::kWarmQuiet, 14.0f);
      }
      if (w.y < limit && !song->artist.empty()) w.Fact(gt().songs_col_artist, song->artist);
      const size_t song_at = size_t(song - songs.data());
      if (w.y < limit && song_at < songs_place_names_.size() && !songs_place_names_[song_at].empty()) {
        w.y += PanelFact(inner, w.y, gt().songs_list, songs_place_names_[song_at], true);
      }
      std::string album = song->album;
      if (!song->year.empty()) album += album.empty() ? song->year : " (" + song->year + ")";
      if (w.y < limit && !album.empty()) w.Fact("Album", album);
      if (w.y < limit && !song->charter.empty()) w.Fact(song->package.empty() ? gt().songs_col_charter : "Game", song->charter);
      if (w.y < limit) w.Fact(gt().songs_col_length, Length(song->duration) + (song->genre.empty() ? "" : " \xC2\xB7 " + song->genre));
      if (w.y < limit && song->level >= 0) w.Fact(gt().songs_col_level, std::to_string(song->level) + " / 6");

      // The singer's gender: the game picks who sings the song by it. Chosen from a list, saved as picked.
      constexpr Type kName{Font::kUiRegular, 18};
      constexpr Type kValue{Font::kUiBold, 18};
      const char* sexes[2] = {gt().songs_singer_male, gt().songs_singer_female};
      const float cy = w.y + singer_h * 0.5f;
      const float chip_w = Px(14.0f + 10.0f + 16.0f + 12.0f) +
                           std::max(MeasureText(kValue, sexes[0]).x, MeasureText(kValue, sexes[1]).x);
      const ImRect chip(ImVec2(inner.Max.x - chip_w, cy - Px(19.0f)), ImVec2(inner.Max.x, cy + Px(19.0f)));
      LabelMid(kName, inner.Min.x, cy, ink::kWarmQuiet,
               Ellipsize(kName, gt().songs_singer_gender, chip.Min.x - Px(12.0f) - inner.Min.x));
      const ItemState state = Item(singer_id, chip);
      FillRect(chip, Hex(0xFFFFFF, state.hovered || state.focused ? 24 : 12), 10.0f);
      StrokeRect(chip, Hex(0xFFFFFF, state.focused ? 220 : 40), 10.0f, state.focused ? 2.0f : 1.0f);
      LabelMid(kValue, chip.Min.x + Px(14.0f), cy, ink::kWhite, sexes[song->female ? 1 : 0]);
      DrawIcon(Icon::kChevronDown, ImVec2(chip.Max.x - Px(12.0f + 16.0f), cy - Px(8.0f)), 16.0f, ink::kWarmNote, 2.0f);
      if (state.pressed) {
        CustomMenu m;
        m.open = true;
        m.anchor = chip;
        m.labels = {sexes[0], sexes[1]};
        m.icons = {Icon::kMicrophone, Icon::kMicrophone};
        m.checked = song->female ? 1 : 0;
        m.pick = [this, id = song->id](int i) {
          const bool female = i == 1;
          if (!SetCloneHeroSinger(CloneHeroFolder(exe_dir_), id, female)) return;
          for (CloneHeroSong& s : songs_library_.songs) {
            if (s.id == id) s.female = female;
          }
        };
        custom_menu_ = std::move(m);
      }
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
  if (cancel) {
    if (songs_job_) songs_job_->cancel = true;
    else songs_rescan_ = false;
  } else if (remove) {
    AskConfirm(gt().songs_remove_title, gt().songs_remove_text, gt().songs_remove, [this] {
      ForgetSongGeneration();
      RemoveCloneHero(CloneHeroFolder(exe_dir_));
      own_.clonehero_folders.clear();
      songs_notice_.clear();
      songs_filter_ = 0;
      songs_list_.clear();
      songs_open_.clear();
      Changed();
      ReadCloneHero();
      Log("clone hero: the songs taken out of the game");
    });
  } else if (remove_folder >= 0) {
    std::vector<std::string>& all = own_.clonehero_folders;
    Log("clone hero: %s no longer read", all[size_t(remove_folder)].c_str());
    ForgetSongGeneration(PathOf(all[size_t(remove_folder)]));
    all.erase(all.begin() + remove_folder);
    songs_list_.clear();
    songs_dirty_ = true;
    Changed();
    if (all.empty()) {
      RemoveCloneHero(CloneHeroFolder(exe_dir_));
      songs_notice_.clear();
      ReadCloneHero();
    } else {
      StartCloneHero();
    }
  } else if (generate) {
    const auto list = std::find_if(songs_lists_.begin(), songs_lists_.end(),
                                 [this](const SongList& entry) { return entry.key == songs_list_; });
    BeginSongAnalysis(list == songs_lists_.end() ? std::filesystem::path{} : list->dir, false);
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
