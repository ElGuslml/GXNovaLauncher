// Custom > Songs (GXNova). At the left the way back to Custom, All with the
// songs that can't be used and the duplicates, the player's playlists (playlists.h: Clone Hero's, folded at first; Right
// unfolds and Left folds or goes up; a playlist's menu, its dots, the right button or X) and the note. In the middle the
// title with the page's buttons (read the folders again, the drummers' animation, the folders' menu), a line with what is
// there or being done, the search with the parts and the order, and the table, a row each, drawn only in view (a library
// has thousands); wide windows have more columns. At the right the panel: the chosen song's album picture, its facts, its
// drummer (and the button that animates him) and its singer, the player's to choose.
//
// The folders are read on a thread (page_custom_songs.cpp, clonehero_import.h); the audio stays where it is.

#include "platform.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <set>
#include <string>
#include <utility>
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

void OpenFolder(const std::filesystem::path& folder);  // app.cpp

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

// A choice over the table (a part): its name and how many songs have it. Without an `id` it is only measured.
ItemState PartChip(const char* id, ImVec2 pos, float height, const std::string& label, const std::string& count, bool on,
                   float* width) {
  constexpr Type kName{Font::kUiSemiBold, 16};
  constexpr Type kCount{Font::kUiRegular, 14};
  const float name_w = MeasureText(kName, label).x;
  *width = Px(32.0f) + name_w + (count.empty() ? 0.0f : Px(8.0f) + MeasureText(kCount, count).x);
  if (!id) return {};
  const ImRect r(pos, ImVec2(pos.x + *width, pos.y + height));
  const ItemState state = Item(id, r);
  FillRect(r, on ? Fade(col::kAccent, 0.2f) : Hex(0xFFFFFF, state.hovered ? 14 : 8), kPill);
  StrokeRect(r, on ? col::kAccent : Hex(0xFFFFFF, 26), kPill, on ? 1.6f : 1.0f);
  if (state.focused) FocusHalo(r, kPill, 3.0f, 2.0f);
  LabelMid(kName, r.Min.x + Px(16.0f), r.GetCenter().y, on ? col::kText : ink::kWarm, label);
  if (!count.empty()) LabelMid(kCount, r.Min.x + Px(24.0f) + name_w, r.GetCenter().y, on ? ink::kWarm : ink::kWarmNote, count);
  return state;
}

// "Anti Hero 2 > [AH2] 01...", from the `from`th name on.
std::string PlaylistPath(const std::vector<std::string>& names, size_t from = 0) {
  std::string path;
  for (size_t i = from; i < names.size(); ++i) path += (path.empty() ? "" : " \xE2\x80\xBA ") + names[i];
  return path;
}

}  // namespace

void GuitarHero::CustomSongsBoard(const ImRect& window) {
  ImGuiContext& g = *GImGui;
  import_board_hints_ = 0;
  preview_shown_ = false;
  // The page opened: what its last visit said is over, and the folders are compared with the library.
  if (songs_page_frame_ < ImGui::GetFrameCount() - 1) {
    if (generation_finished_seen_) generation_finished_ = false;
    LookForSongChanges();
  }
  songs_page_frame_ = ImGui::GetFrameCount();
  if (!songs_read_) ReadCloneHero();
  const std::vector<std::string>& folders = own_.clonehero_folders;

  // The playlists are made again when the chosen folders change (FilterCloneHero makes them).
  {
    std::string key;
    for (const std::string& f : folders) key += f + "|";
    if (key != songs_lists_key_) songs_lists_key_ = key, songs_lists_stale_ = true, songs_dirty_ = true;
  }
  const std::vector<CloneHeroSong>& songs = songs_library_.songs;
  const std::vector<CloneHeroLeftOut>& left_out = songs_library_.left_out;
  const int duplicates = int(std::count_if(left_out.begin(), left_out.end(),
                                           [](const CloneHeroLeftOut& o) { return o.kind == "duplicate"; }));
  const int unusable = int(left_out.size()) - duplicates;
  if ((songs_view_ == SongsView::kDuplicates && !duplicates) || (songs_view_ == SongsView::kLeftOut && !unusable)) {
    ShowSongs(SongsView::kSongs, songs_list_);
  }
  if (songs_dirty_) FilterCloneHero();

  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || app_.confirm_.open || app_.info_.open ||
                     app_.text_sheet_.open || app_.game_running_;
  const bool scanning = songs_job_ != nullptr || songs_rescan_;
  const bool chosen = !folders.empty();
  const bool any = !songs.empty() || !left_out.empty();
  const float top = window.Min.y + Px(kTop);
  const float bottom = window.Max.y - Px(kBottom);
  const float left = window.Min.x + Px(kListLeft);
  const ImRect panel(ImVec2(window.Max.x - Px(kMargin + kPanelWidth), top), ImVec2(window.Max.x - Px(kMargin), bottom));
  const float right = panel.Min.x - Px(kPanelGap);
  const float width = right - left;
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
  auto drummer_text = [&](const CloneHeroSong& s) -> const char* {
    if (!s.drum_note.empty()) return gt().drummer_failed;
    switch (s.drummer) {
      case CloneHeroDrummer::kChart: return gt().drummer_chart;
      case CloneHeroDrummer::kStem: return gt().drummer_stem;
      case CloneHeroDrummer::kAi: return gt().drummer_ai;
      case CloneHeroDrummer::kAiOlder: return gt().drummer_older;
      case CloneHeroDrummer::kPlain: return gt().drummer_plain;
      default: return gt().drummer_none;
    }
  };

  // What the frame asks for, done after it.
  bool browse = false, scan = false, cancel = false, animate = false, folders_menu = false, x_used = false;
  bool list_focused = false;
  std::set<std::string> animate_ids;
  std::string animate_subject;
  ImGuiID first_button = 0;
  std::vector<ImGuiID> buttons;     // the title's, from the left
  std::vector<ImGuiID> generation;  // the generation's line's
  std::vector<ImGuiID> tools;       // the search, the parts and the order
  ImGuiID current_row = 0;
  const ImGuiID singer_id = ImGui::GetID("##songs_singer");  // the panel's, with the two below
  const ImGuiID drummer_id = ImGui::GetID("##songs_drummer");
  const ImGuiID folder_id = ImGui::GetID("##songs_open_folder");
  const ImGuiID again_id = ImGui::GetID("##songs_again");
  // A song converted again (or one left out tried again): the folder it is in read alone, it converted.
  auto convert_again = [this](const std::filesystem::path& song_folder, const std::string& id, bool whole) {
    auto choice = std::make_shared<CloneHeroChoice>();
    if (id.empty()) choice->folders.insert(CloneHeroFolderKey(song_folder));
    else choice->again[id] = whole;
    std::filesystem::path dir = song_folder;  // a .sng file's or a package's song: the folder that holds it
    std::error_code ec;
    while (!std::filesystem::is_directory(dir, ec) && dir.has_relative_path()) dir = dir.parent_path();
    Log("clone hero: %s converted again%s", Utf8Of(song_folder).c_str(), whole ? ", its audio too" : "");
    StartCloneHero(std::move(choice), dir);
  };
  std::vector<ImGuiID> panel_ids;  // from the top
  ImRect folders_anchor;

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

  // --- The title, the page's buttons and what is there ---
  constexpr Type kTitleType{Font::kTitle, 36, -0.02f};
  constexpr Type kState{Font::kUiRegular, 18};
  const int added = songs_changes_ ? songs_changes_->added : 0, gone = songs_changes_ ? songs_changes_->gone : 0;
  float y = top;
  {
    const float title_h = Px(48.0f);
    LabelMid(kTitleType, left, y + title_h * 0.5f, col::kText, gt().gx_custom_songs);
    struct Control {
      int kind;  // 0 the folders, 1 the drummers, 2 read again, 3 cancel
      std::string label;
      PillLook look;
      Icon icon;
    };
    std::vector<Control> controls;  // from the right
    if (scanning) {
      controls.push_back({3, t_.cancel, PillLook::kSoft, Icon::kNone});
    } else if (chosen) {
      controls.push_back({0, CountText(gt().n_folders, int(folders.size())), PillLook::kSoft, Icon::kFolder});
      if (!songs.empty()) controls.push_back({1, gt().gen_generate, PillLook::kSoft, Icon::kDrum});
      controls.push_back({2, added || gone ? gt().songs_update : gt().songs_scan,
                          added || gone ? PillLook::kPrimary : PillLook::kSoft, Icon::kRefresh});
    }
    auto spec_of = [](const Control& c, float font) {
      PillSpec spec = SoftPill(PadButton::kA);
      spec.look = c.look;
      spec.has_key = false;
      spec.icon = c.icon;
      spec.height = 44.0f;
      spec.font = font;
      spec.pad = font < 16.5f ? 15.0f : 20.0f;
      return spec;
    };
    auto row_width = [&](float font) {
      float w = 0.0f;
      for (const Control& c : controls) w += PillWidth(spec_of(c, font), c.label) + Px(10.0f);
      return w;
    };
    // Beside the title; smaller, then under it, where they do not fit.
    const float room = width - MeasureText(kTitleType, gt().gx_custom_songs).x - Px(24.0f);
    const bool under = row_width(15.0f) > room;
    const float font = row_width(17.0f) > (under ? width : room) ? 15.0f : 17.0f;
    if (under) y += title_h;
    float x = under ? left + std::min(width, row_width(font) - Px(10.0f)) : right;
    for (const Control& c : controls) {
      const PillSpec spec = spec_of(c, font);
      const float w = PillWidth(spec, c.label);
      x -= w;
      const ImVec2 at(x, y + Px(2.0f));
      static constexpr const char* kIds[] = {"##songs_folders", "##songs_drummers", "##songs_scan", "##songs_cancel"};
      const ItemState state = PillButton(kIds[c.kind], at, spec, c.label);
      buttons.push_back(ImGui::GetItemID());
      if (c.kind == 0) folders_anchor = ImRect(at, ImVec2(at.x + w, at.y + Px(44.0f)));
      if (state.pressed) {
        folders_menu = folders_menu || c.kind == 0;
        animate = animate || c.kind == 1;
        scan = scan || c.kind == 2;
        cancel = cancel || c.kind == 3;
      }
      x -= Px(10.0f);
    }
    std::reverse(buttons.begin(), buttons.end());
    if (!buttons.empty()) first_button = buttons.front();
    y += title_h + Px(6.0f);

    std::string state;
    ImU32 color = ink::kWarmQuiet;
    const int total = songs_job_ ? songs_job_->total.load() : 0, done = songs_job_ ? songs_job_->done.load() : 0;
    if (scanning) {
      const int phase = songs_job_ ? songs_job_->phase.load() : 0;
      const double left_s = songs_job_ ? songs_job_->seconds_left.load() : -1.0;
      state = phase == 1 && total ? Text(gt().rs_comparing, done, total)
              : phase == 2 && total ? Text(gt().songs_converting, done, total)
                                    : std::string(gt().songs_searching);
      if (phase == 2 && total && done < total && left_s >= 0) {
        // As the drummers' sheet says a time, without its "about" when under a minute.
        const std::string eta = left_s < 60 ? std::string(gt().gen_under_min)
                                : left_s >= 3600 ? Text(gt().gen_hours, left_s / 3600)
                                                 : Text(gt().gen_minutes, std::max(1, int(std::lround(left_s / 60))));
        state += "  \xC2\xB7  " + Text(gt().rs_left, eta.c_str());
      }
    } else if (!songs_notice_.empty()) {
      state = songs_notice_;
      color = songs_notice_error_ ? ink::kRed : ink::kGreen;
    } else if (added || gone) {
      if (added) state = CountText(gt().n_new, added);
      if (gone) state += (added ? " " : "") + CountText(gt().n_gone, gone);
      color = col::kAccent;
    } else if (any) {
      state = Text(gt().songs_counts, CountText(gt().n_songs, int(songs.size())).c_str(),
                   CountText(gt().n_charters, songs_charters_).c_str());
    } else if (chosen) {
      state = gt().songs_none;
    }
    if (!state.empty()) y += DrawParagraph(kState, ImVec2(left, y), width, 1.35f, color, state);
    if (scanning) {
      y += Px(8.0f);
      const ImRect bar(ImVec2(left, y), ImVec2(right, y + Px(4.0f)));
      FillRect(bar, Hex(0xFFFFFF, 30), 2.0f);
      const bool converting = songs_job_ && songs_job_->phase.load() == 2;
      const float fraction = total && converting ? float(done) / float(total) : 0.0f;
      FillRect(ImRect(bar.Min, ImVec2(bar.Min.x + width * fraction, bar.Max.y)), col::kAccent, 2.0f);
      y = bar.Max.y;
    }
    // A library this large starts more slowly in the game (~20-25 s at 100,000 songs).
    if (!scanning && songs.size() > kManySongs) {
      y += Px(4.0f);
      y += DrawParagraph(kState, ImVec2(left, y), width, 1.35f, ink::kWarm,
                         Text(gt().songs_many, Grouped(int(songs.size())).c_str()));
    }
    y += Px(8.0f);
    y += DrawSongGeneration(left, right, y, generation);
    if (songs_dirty_) FilterCloneHero();  // Pause reads the library again: its playlists and rows with it
    y += Px(10.0f);
  }

  // --- The search, the parts and the order ---
  const char* orders[kSortCount] = {gt().songs_col_title,    gt().songs_col_artist, gt().songs_col_year,
                                    gt().songs_col_charter,  gt().songs_col_length, gt().songs_col_level,
                                    gt().songs_col_playlist, gt().songs_col_album};
  auto sort_by = [this](int column) {
    songs_descending_ = songs_sort_ == column && !songs_descending_;  // the same again: the order turned round
    songs_sort_ = column;
    songs_sort_picked_ = true;
    songs_dirty_ = true;
    songs_scroll_top_ = true;
  };
  if (any) {
    const bool parts_shown = !songs_list_.empty() || songs_view_ == SongsView::kSongs;
    const float h = Px(50.0f), chip_h = Px(42.0f), gap = Px(8.0f);
    PillSpec spec = SoftPill(PadButton::kA);
    spec.has_key = false;
    spec.icon = songs_descending_ ? Icon::kArrowDown : Icon::kArrowUp;
    spec.height = 50.0f;
    spec.font = 16.0f;
    spec.pad = 18.0f;
    const std::string order = orders[std::clamp(songs_sort_, 0, int(kSortCount) - 1)];
    const float order_w = parts_shown ? PillWidth(spec, order) + Px(12.0f) : 0.0f;
    const char* names[4] = {gt().songs_filter_guitar, gt().songs_filter_bass, gt().songs_filter_drums, gt().songs_filter_vocals};
    // How many of the playlist's songs (or of all) have each part.
    std::string counts[4];
    if (parts_shown) {
      int have[4] = {};
      auto add = [&](const CloneHeroSong& s) {
        for (int p = 0; p < 4; ++p) have[p] += int((s.parts >> p) & 1u);
      };
      const auto list = std::find_if(songs_lists_.begin(), songs_lists_.end(),
                                     [&](const SongList& l) { return l.key == songs_list_; });
      if (list != songs_lists_.end()) {
        for (const int i : list->songs) add(songs[size_t(i)]);
      } else {
        for (const CloneHeroSong& s : songs) add(s);
      }
      for (int p = 0; p < 4; ++p) counts[p] = Grouped(have[p]);
    }
    float chips_w = 0.0f;
    auto measure = [&](bool with_counts) {
      chips_w = 0.0f;
      for (int p = 0; parts_shown && p < 4; ++p) {
        float w = 0.0f;
        PartChip(nullptr, ImVec2(), 0.0f, names[p], with_counts ? counts[p] : std::string(), false, &w);
        chips_w += w + gap;
      }
    };
    // Without their counts, then under the search, where they do not fit beside it.
    measure(true);
    const bool counted = width - order_w - chips_w >= Px(320.0f);
    if (!counted) measure(false);
    const bool own_row = parts_shown && width - order_w - chips_w < Px(220.0f);
    const float beside = parts_shown && !own_row ? chips_w + Px(4.0f) : 0.0f;
    const ImRect field(ImVec2(left, y), ImVec2(right - order_w - beside, y + h));
    if (BoardField("##songs_search", field, &songs_search_, 60, gt().songs_search_hint)) {
      songs_dirty_ = true;
      songs_index_ = 0;
      songs_scroll_top_ = true;
    }
    tools.push_back(ImGui::GetItemID());
    if (parts_shown) {
      float x = own_row ? left : field.Max.x + Px(12.0f);
      const float chip_y = own_row ? y + h + Px(8.0f) : y + (h - chip_h) * 0.5f;
      for (int p = 0; p < 4; ++p) {
        static constexpr const char* kIds[] = {"##part_guitar", "##part_bass", "##part_drums", "##part_vocals"};
        float w = 0.0f;
        const uint32_t part = 1u << p;
        if (PartChip(kIds[p], ImVec2(x, chip_y), chip_h, names[p], counted ? counts[p] : std::string(),
                     songs_part_ == part, &w).pressed) {
          songs_part_ = songs_part_ == part ? 0 : part;  // again: any part
          songs_dirty_ = true;
          songs_index_ = 0;
          songs_scroll_top_ = true;
        }
        tools.push_back(ImGui::GetItemID());
        x += w + gap;
      }
      const ImVec2 at(right - order_w + Px(12.0f), y);
      const bool pressed = PillButton("##songs_sort", at, spec, order).pressed;
      tools.push_back(ImGui::GetItemID());
      if (pressed) {
        CustomMenu m;
        m.open = true;
        m.anchor = ImRect(at, ImVec2(right, y + h));
        static constexpr int kOrder[] = {kSortPlaylist, kSortTitle, kSortArtist, kSortAlbum,
                                         kSortCharter,  kSortYear,  kSortLength, kSortLevel};
        for (size_t i = 0; i < std::size(kOrder); ++i) {
          m.labels.push_back(orders[kOrder[i]]);
          m.icons.push_back(Icon::kList);
          if (kOrder[i] == songs_sort_) m.checked = int(i);
        }
        m.pick = [sort_by](int i) {
          if (i >= 0 && i < int(std::size(kOrder))) sort_by(kOrder[i]);
        };
        custom_menu_ = std::move(m);
      }
    }
    y += h + (own_row ? Px(8.0f) + chip_h : 0.0f) + Px(12.0f);
  }
  if (songs_dirty_) FilterCloneHero();

  // --- The views, then the playlists ---
  {
    const float x = window.Min.x + Px(kSideLeft);
    const float w = Px(kSideWidth);
    const ImRect varea(ImVec2(x, top + Px(60.0f)),
                       ImVec2(x + w + Px(8.0f), std::max(top + Px(120.0f), bottom - note_h - Px(24.0f))));
    BeginScroll("##custom_songs_views", varea);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    float vy = o.y + Px(2.0f);
    std::vector<std::array<ImGuiID, 2>> view_ids;
    constexpr Type kViewName{Font::kUiSemiBold, 17};
    constexpr Type kSubName{Font::kUiSemiBold, 15};
    constexpr Type kViewCount{Font::kUiRegular, 14};
    constexpr Type kSection{Font::kMonoBold, 13, 0.16f};
    app_.side_ids_.clear();
    app_.side_active_id_ = 0;
    // The accent at the left of the one shown.
    auto mark = [](const ImRect& entry) {
      FillRect(ImRect(ImVec2(entry.Min.x + Px(2.0f), entry.Min.y + Px(12.0f)),
                      ImVec2(entry.Min.x + Px(5.0f), entry.Max.y - Px(12.0f))), col::kAccent, 2.0f);
    };

    struct View {
      SongsView view;
      std::string title;
      std::string count;
      Icon icon;
    };
    std::vector<View> views;
    if (any) views.push_back({SongsView::kSongs, gt().songs_filter_all, Grouped(int(songs.size())), Icon::kPackage});
    if (unusable) views.push_back({SongsView::kLeftOut, Text(gt().songs_filter_left_out, unusable), "", Icon::kAlert});
    if (duplicates) views.push_back({SongsView::kDuplicates, Text(gt().songs_duplicates, duplicates), "", Icon::kDisc});
    for (const View& view : views) {
      const bool main = view.view == SongsView::kSongs;
      const ImRect entry(ImVec2(o.x, vy), ImVec2(o.x + w, vy + Px(main ? 50.0f : 40.0f)));
      ImGui::PushID(3000 + int(view.view));
      const ItemState state = Item("##view", entry);
      const ImGuiID id = ImGui::GetItemID();
      ImGui::PopID();
      view_ids.push_back({id, id});
      app_.side_ids_.push_back(id);
      const bool current = songs_list_.empty() && songs_view_ == view.view;
      if (current) app_.side_active_id_ = id;
      if (current || main) FillRect(entry, Hex(0xFFFFFF, current ? 18 : 8), 13.0f);
      if (current) mark(entry);
      RowLook(entry, state.focused, state.hovered);
      const float cy = entry.GetCenter().y;
      const Type& type = main ? kViewName : kSubName;
      DrawIcon(view.icon, ImVec2(entry.Min.x + Px(16.0f), cy - Px(9.0f)), 18.0f, current ? col::kAccent : ink::kWarmNote, 1.9f);
      const float title_x = entry.Min.x + Px(46.0f);
      const float count_x = entry.Max.x - Px(14.0f) - MeasureText(kViewCount, view.count).x;
      LabelMid(kViewCount, count_x, cy, ink::kWarmQuiet, view.count);
      LabelMid(type, title_x, cy, current ? col::kText : main ? ink::kWarm : ink::kWarmQuiet,
               Ellipsize(type, view.title, count_x - Px(8.0f) - title_x));
      if (state.pressed) ShowSongs(view.view);
      vy = entry.Max.y + Px(4.0f);
    }

    if (!songs_lists_.empty()) {
      vy += Px(14.0f);
      DrawLabel(kSection, ImVec2(o.x + Px(6.0f), vy), ink::kWarmNote, Upper(gt().songs_playlists));
      vy += LineHeight(kSection) + Px(10.0f);
    }
    std::vector<ImGuiID> above;  // the rows above the one being drawn, by depth
    ImGuiID focused_above = 0;   // the playlist that holds the one with the focus
    int folded = INT_MAX;        // the depth of the folded playlist the next ones are inside
    std::string show;            // pressed in this frame: the playlist to show
    for (const SongList& list : songs_lists_) {
      if (list.depth > folded) continue;
      const bool open = songs_open_.count(list.key) > 0;
      folded = list.parent && !open ? list.depth : INT_MAX;
      const bool main = list.depth == 0;
      const float indent = Px(16.0f) * float(std::min(list.depth, 4));
      const ImRect entry(ImVec2(o.x + indent, vy), ImVec2(o.x + w, vy + Px(main ? 46.0f : 42.0f)));
      ImGui::PushID("list");
      ImGui::PushID(list.key.c_str());
      const ItemState state = Item("##list", entry);
      const ImGuiID id = ImGui::GetItemID();
      ImGui::PopID();
      ImGui::PopID();
      list_focused = list_focused || state.focused;
      view_ids.push_back({id, id});
      app_.side_ids_.push_back(id);
      above.resize(size_t(list.depth) + 1);
      above[size_t(list.depth)] = id;
      if (state.focused && list.depth > 0) focused_above = above[size_t(list.depth - 1)];
      const bool current = songs_list_ == list.key;
      // The playlist shown, or the folded one it is inside: marked, and where Left from the songs goes.
      const bool marked = current || (!open && songs_list_.size() > list.key.size() && songs_list_.starts_with(list.key) &&
                                      songs_list_[list.key.size()] == '|');
      if (marked) app_.side_active_id_ = id;
      FillRect(entry, Hex(0xFFFFFF, current ? 18 : main ? 8 : 5), 13.0f);
      if (marked) mark(entry);
      RowLook(entry, state.focused, state.hovered);
      const float cy = entry.GetCenter().y;
      if (list.parent) {
        DrawIcon(open ? Icon::kChevronDown : Icon::kChevronRight, ImVec2(entry.Min.x + Px(14.0f), cy - Px(9.0f)), 18.0f,
                 marked ? col::kAccent : ink::kWarmNote, 2.2f);
      }
      const float title_x = entry.Min.x + Px(40.0f);
      const std::string count = Grouped(int(list.songs.size()));
      const float count_w = MeasureText(kViewCount, count).x;
      // Its menu's three dots, while on it, in the count's place.
      const bool dots = state.focused || state.hovered;
      if (dots) {
        for (int d = 0; d < 3; ++d) {
          ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(entry.Max.x - Px(30.0f) + Px(7.0f) * float(d), cy), Px(2.2f), col::kText);
        }
      } else {
        LabelMid(kViewCount, entry.Max.x - Px(14.0f) - count_w, cy, ink::kWarmQuiet, count);
      }
      const Type& type = main ? kViewName : kSubName;
      LabelMid(type, title_x, cy, current ? col::kText : ink::kWarm,
               MiddleEllipsize(type, list.name, entry.Max.x - Px(24.0f) - std::max(Px(22.0f), count_w) - title_x));
      const bool mouse = state.pressed && !PressedByNav();
      const bool on_fold = list.parent && ImGui::IsMouseHoveringRect(entry.Min, ImVec2(entry.Min.x + Px(38.0f), entry.Max.y));
      const bool on_menu = dots && ImGui::IsMouseHoveringRect(ImVec2(entry.Max.x - Px(44.0f), entry.Min.y), entry.Max);
      // Right unfolds and Left folds, or goes to the playlist above; Right from one without others inside goes to the
      // songs (SideColumnNav).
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
      // Its menu (its dots, the right button, or X): its name, its folder.
      const bool by_pad = state.focused && ButtonPressed(PadButton::kX);
      x_used = x_used || by_pad;
      const bool menu = (mouse && on_menu) || (state.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) || by_pad;
      if (menu && !scanning) {
        enum Action { kRename, kOwnName, kOpenFolder, kScanAgain };
        std::vector<Action> actions;
        CustomMenu m;
        m.open = true;
        m.anchor = entry;
        auto item = [&](Action action, const char* label, Icon icon) {
          actions.push_back(action);
          m.labels.push_back(label);
          m.icons.push_back(icon);
        };
        item(kRename, gt().custom_list_rename, Icon::kPencil);
        if (list.renamed) item(kOwnName, gt().songs_list_own_name, Icon::kRefresh);
        if (!list.folders.empty()) item(kOpenFolder, gt().songs_open_folder, Icon::kFolder);
        item(kScanAgain, gt().rs_list_again, Icon::kRefresh);
        std::set<std::string> list_ids;
        if (list.folders.empty()) {
          for (const int i : list.songs) list_ids.insert(songs[size_t(i)].id);
        }
        m.pick = [this, actions, key = list.key, dirs = list.folders, list_ids = std::move(list_ids), name = list.name](int i) {
          switch (actions[size_t(i)]) {
            case kRename:
              AskSongListName(key);
              break;
            case kOwnName:
              if (const std::string error = RenameSongList(key, ""); !error.empty()) {
                songs_notice_ = error, songs_notice_error_ = true;
              }
              break;
            case kOpenFolder:
              for (const std::filesystem::path& dir : dirs) OpenFolder(dir);
              break;
            case kScanAgain:
              OpenRescan({}, dirs, list_ids, name);
              break;
          }
        };
        custom_menu_ = std::move(m);
      } else if (state.pressed && !(mouse && on_menu)) {
        // The arrow folds and unfolds only; the row shows the songs, and A on the one shown folds it too.
        const bool arrow = mouse && on_fold;
        if (list.parent && (arrow || current)) {
          if (open) songs_open_.erase(list.key);
          else songs_open_.insert(list.key);
        }
        if (!arrow && !current) show = list.key;
      }
      vy = entry.Max.y + Px(4.0f);
    }
    if (!show.empty()) ShowSongs(SongsView::kSongs, show);
    // B on a playlist inside another goes to that one (not to Custom). Kept from the frame before: ImGui's own cancel
    // moves the focus first.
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
  // Read after the filter: songs_shown_ indexes the songs left out in their two views, the library's otherwise (a view
  // chosen above changes which in this same frame).
  const bool left_list = songs_list_.empty() && songs_view_ != SongsView::kSongs;

  // --- The table ---
  const int rows = int(songs_shown_.size());
  songs_index_ = std::clamp(songs_index_, 0, std::max(0, rows - 1));
  const ImRect area(ImVec2(left, y), ImVec2(right + Px(16.0f), bottom));
  if (!any) {
    // Nothing yet: what the page is for, and its one button.
    if (!scanning) {
      constexpr Type kLine{Font::kUiRegular, 19};
      const float w = std::min(width - Px(80.0f), Px(600.0f));
      const ImVec2 center((left + right) * 0.5f, area.Min.y + area.GetHeight() * 0.28f);
      DrawIcon(Icon::kGuitar, ImVec2(center.x - Px(24.0f), center.y - Px(60.0f)), 48.0f, ink::kWarmOff, 1.5f);
      const float text_h = DrawParagraph(kLine, ImVec2(center.x - w * 0.5f, center.y + Px(8.0f)), w, 1.5f, ink::kWarmQuiet,
                                         gt().songs_empty, true, 0.5f);
      if (!chosen) {
        PillSpec spec = MainPill(PadButton::kA, 56.0f, 18.0f);
        spec.has_key = false;
        spec.icon = Icon::kFolder;
        const float pill_w = PillWidth(spec, gt().custom_choose);
        browse = PillButton("##songs_choose", ImVec2(center.x - pill_w * 0.5f, center.y + text_h + Px(32.0f)), spec,
                            gt().custom_choose).pressed;
        first_button = ImGui::GetItemID();
        buttons.push_back(first_button);
      }
    }
  } else {
    // What each column shows; a wide window has them all.
    enum Cell { kTitle, kArtist, kAlbum, kCharter, kYear, kLength, kParts, kDrummer, kReason };
    struct Column {
      Cell cell;
      const char* name;
      float width;
      int sort;  // -1: not sorted by
      float x = 0.0f;
    };
    const float pad = Px(16.0f);
    const float number_w = !left_list && songs_sort_ == kSortPlaylist ? Px(38.0f) : 0.0f;  // the song's place in its playlist
    std::vector<Column> columns;
    if (left_list) {
      columns = {{kTitle, gt().songs_col_title, width * 0.32f, -1},
                 {kArtist, gt().songs_col_artist, width * 0.24f, -1},
                 {kReason, gt().songs_col_reason, width * 0.44f, -1}};
    } else {
      const bool album = width >= Px(1080.0f), charter = width >= Px(1260.0f), drummer = width >= Px(940.0f);
      const float year = Px(66.0f), length = Px(92.0f), parts = Px(116.0f), drum_w = drummer ? Px(136.0f) : 0.0f;
      const float free = std::max(Px(240.0f), width - year - length - parts - drum_w - pad);
      columns.push_back({kTitle, gt().songs_col_title, free * (charter ? 0.36f : album ? 0.42f : 0.58f), kSortTitle});
      columns.push_back({kArtist, gt().songs_col_artist, free * (charter ? 0.22f : album ? 0.29f : 0.42f), kSortArtist});
      if (album) columns.push_back({kAlbum, gt().songs_col_album, free * (charter ? 0.25f : 0.29f), kSortAlbum});
      if (charter) columns.push_back({kCharter, gt().songs_col_charter, free * 0.17f, kSortCharter});
      columns.push_back({kYear, gt().songs_col_year, year, kSortYear});
      columns.push_back({kLength, gt().songs_col_length, length, kSortLength});
      columns.push_back({kParts, gt().songs_col_parts, parts, -1});
      if (drummer) columns.push_back({kDrummer, gt().drummer_name, drum_w, -1});
    }
    float at = left;
    for (Column& c : columns) c.x = at, at += c.width;
    constexpr Type kHead{Font::kMono, 12, 0.1f};
    const ImRect head(ImVec2(left, area.Min.y), ImVec2(right, area.Min.y + Px(28.0f)));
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
        if (item.pressed) sort_by(c.sort);
      }
      const bool on = c.sort >= 0 && songs_sort_ == c.sort;
      const float text_x = c.x + (i == 0 ? pad + number_w : 0.0f);
      const std::string name = Ellipsize(kHead, Upper(c.name), c.x + c.width - text_x - Px(on ? 22.0f : 6.0f));
      LabelMid(kHead, text_x, head.GetCenter().y, on || hovered ? col::kText : ink::kWarmNote, name);
      if (on) {
        DrawIcon(songs_descending_ ? Icon::kChevronDown : Icon::kChevronUp,
                 ImVec2(text_x + MeasureText(kHead, name).x + Px(4.0f), head.GetCenter().y - Px(6.0f)), 12.0f, col::kAccent, 2.4f);
      }
    }
    ImGui::PopItemFlag();
    FillRect(ImRect(ImVec2(head.Min.x, head.Max.y), ImVec2(head.Max.x, head.Max.y + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20));

    // The rows in view, and one past each end (the controller's next).
    const float pitch = Snap(Px(52.0f)), line_h = Snap(Px(48.0f));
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
    constexpr Type kTitleCell{Font::kUiBold, 17};
    constexpr Type kCell{Font::kUiRegular, 15};
    constexpr Type kLetter{Font::kUiBold, 12};
    constexpr Type kWhere{Font::kUiRegular, 13};
    constexpr Type kNumber{Font::kMono, 13};
    // Under the title, the playlist a song is in: whole for what a search finds, the part inside the one shown for its
    // others.
    const bool searching = songs_search_.find_first_not_of(' ') != std::string::npos;
    size_t known = SIZE_MAX;
    if (searching) known = 0;
    else if (!songs_list_.empty()) known = size_t(std::count(songs_list_.begin(), songs_list_.end(), '|')) + 1;
    int move = -1;
    for (int i = from; i < to; ++i) {
      const ImRect row(ImVec2(origin.x, origin.y + pitch * float(i)), ImVec2(origin.x + width, origin.y + pitch * float(i) + line_h));
      const ImGuiID id = row_id(i);
      const ItemState state = Item(id, row);
      if (state.focused || state.pressed) songs_index_ = i;
      // Not while the mouse heads right, to the panel (its buttons are the chosen song's): the rows crossed on the way
      // keep the song chosen.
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
          RequestFocus(tools.empty() ? first_button : tools.front());
          ImGui::NavMoveRequestCancel();
        }
        if (g.NavMoveDir == ImGuiDir_Down && i + 1 >= rows) ImGui::NavMoveRequestCancel();
        if (g.NavMoveDir == ImGuiDir_Right) {
          if (songs_panel_first_) RequestFocus(songs_panel_first_);
          ImGui::NavMoveRequestCancel();
        }
      }
      const float cy = row.GetCenter().y;
      if (left_list) {
        const CloneHeroLeftOut& o = left_out[size_t(songs_shown_[size_t(i)])];
        LabelMid(kTitleCell, columns[0].x + pad, cy, col::kText, Ellipsize(kTitleCell, o.title, columns[0].width - pad * 2.0f));
        LabelMid(kCell, columns[1].x, cy, ink::kWarm, Ellipsize(kCell, o.artist, columns[1].width - pad));
        LabelMid(kCell, columns[2].x, cy, o.kind == "duplicate" ? ink::kWarmQuiet : ink::kRed,
                 Ellipsize(kCell, reason(o), columns[2].width - pad));
        continue;
      }
      const size_t song_at = size_t(songs_shown_[size_t(i)]);
      const CloneHeroSong& s = songs[song_at];
      for (const Column& c : columns) {
        const float room = c.width - pad;
        switch (c.cell) {
          case kTitle: {
            const float x = c.x + pad + number_w;
            if (number_w > 0.0f && s.track > 0) LabelMid(kNumber, c.x + pad, cy, ink::kWarmNote, std::to_string(s.track));
            std::string where;
            if (song_at < songs_places_.size() && known < songs_places_[song_at].size()) {
              where = PlaylistPath(songs_places_[song_at], known);
            }
            const float title_room = room - pad - number_w;
            LabelMid(kTitleCell, x, where.empty() ? cy : cy - Px(9.0f), col::kText, Ellipsize(kTitleCell, s.title, title_room));
            if (!where.empty()) LabelMid(kWhere, x, cy + Px(12.0f), ink::kWarmNote, MiddleEllipsize(kWhere, where, title_room));
            break;
          }
          case kArtist:
            LabelMid(kCell, c.x, cy, ink::kWarm, Ellipsize(kCell, s.artist, room));
            break;
          case kAlbum:
            LabelMid(kCell, c.x, cy, ink::kWarmQuiet, Ellipsize(kCell, s.album, room));
            break;
          case kCharter:
            LabelMid(kCell, c.x, cy, ink::kWarmQuiet, Ellipsize(kCell, s.charter, room));
            break;
          case kYear:
            LabelMid(kCell, c.x, cy, ink::kWarmQuiet, s.year);
            break;
          case kLength:
            LabelMid(kCell, c.x, cy, ink::kWarmQuiet, Length(s.duration));
            break;
          case kParts: {
            // The parts the chart has, lit.
            const char* letters[4] = {gt().songs_letter_guitar, gt().songs_letter_bass, gt().songs_letter_drums,
                                      gt().songs_letter_vocals};
            for (int p = 0; p < 4; ++p) {
              const ImVec2 corner(c.x + Px(26.0f) * float(p), cy - Px(11.0f));
              const ImRect box(corner, ImVec2(corner.x + Px(23.0f), corner.y + Px(22.0f)));
              const bool on = (s.parts & (1u << p)) != 0;
              FillRect(box, on ? Fade(col::kAccent, 0.22f) : Hex(0xFFFFFF, 8), 5.0f);
              LabelMid(kLetter, box.GetCenter().x - MeasureText(kLetter, letters[p]).x * 0.5f, cy,
                       on ? col::kAccent : ink::kWarmOff, letters[p]);
            }
            break;
          }
          case kDrummer:
            LabelMid(kCell, c.x, cy,
                     !s.drum_note.empty() ? ink::kRed : s.drummer == CloneHeroDrummer::kNone ? ink::kWarmOff : ink::kWarmQuiet,
                     Ellipsize(kCell, drummer_text(s), room));
            break;
          case kReason:
            break;
        }
      }
    }
    if (move >= 0) {
      RequestFocus(row_id(move));
      ImGui::NavMoveRequestCancel();
    }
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
      constexpr Type kNone{Font::kUiRegular, 18};
      DrawParagraph(kNone, ImVec2(left + Px(8.0f), head.Max.y + Px(24.0f)), width - Px(16.0f), 1.4f, ink::kWarmQuiet,
                    gt().songs_no_match);
    }
  }

  // --- The panel: the chosen song ---
  ui::DrawPanel(panel, 24.0f);
  const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)), ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(28.0f)));
  songs_list_focused_ = list_focused;
  std::filesystem::path folder, package;
  std::string key;
  const CloneHeroSong* song = nullptr;
  const CloneHeroLeftOut* out = nullptr;
  std::vector<std::string> place;  // the song's playlist and those inside it
  if (rows && any) {
    const size_t at_index = size_t(songs_shown_[size_t(songs_index_)]);
    if (left_list) {
      out = &left_out[at_index];
      folder = out->folder;
      key = "out:" + Utf8Of(out->folder);
    } else {
      song = &songs[at_index];
      folder = song->folder;
      if (!song->package.empty()) package = song->folder.parent_path();  // the package, or the songs.dta
      key = song->id;
      if (at_index < songs_places_.size()) place = songs_places_[at_index];
    }
  }
  const float row_h = Px(48.0f), foot_h = Px(58.0f);  // a fact's row; Open folder's
  float side = std::min(inner.GetWidth(), Px(340.0f));
  if (song) {
    // The picture gives way where the facts would not fit under it.
    constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
    constexpr Type kSongTitle{Font::kTitle, 26, -0.01f};
    const float heading = LineHeight(kKicker) + Px(12.0f) +
                          DrawParagraph(kSongTitle, ImVec2(0, 0), inner.GetWidth(), 1.15f, 0, song->title, false) + Px(12.0f);
    const int facts = int(!song->artist.empty()) + int(!song->album.empty() || !song->year.empty()) +
                      int(!song->charter.empty()) + int(!song->genre.empty()) + int(song->wtde) + int(place.size() > 1) +
                      4;  // and the length, the difficulty, the drummer, the singer
    side = std::clamp(inner.Max.y - foot_h - (inner.Min.y - Px(22.0f)) - Px(16.0f) - heading - row_h * float(facts),
                      std::min(side, Px(130.0f)), side);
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
    constexpr Type kName{Font::kUiRegular, 18};
    constexpr Type kValue{Font::kUiBold, 18};
    const float limit = inner.Max.y - foot_h - (song ? row_h * 3.0f : 0.0f);  // the last rows have their place
    if (song) {
      w.Kicker(place.empty() ? gt().songs_no_playlist : place.front());
      w.Title(song->title, 26.0f);
      auto fact = [&](const char* name, const std::string& value) {
        if (!value.empty() && w.y + row_h <= limit + Px(1.0f)) w.y += PanelFact(inner, w.y, name, value);
      };
      fact(gt().songs_col_artist, song->artist);
      if (place.size() > 1) {
        fact(gt().songs_col_playlist, PlaylistPath(place, 1) + (song->track > 0 ? " \xC2\xB7 " + std::to_string(song->track) : ""));
      }
      fact(gt().songs_col_album, song->album.empty() ? song->year : song->album + (song->year.empty() ? "" : " (" + song->year + ")"));
      if (song->wtde) fact("Game", "GHWT: Definitive Edition");
      fact(song->package.empty() ? gt().songs_col_charter : "Game", song->charter);
      fact(gt().songs_col_length, Length(song->duration));
      fact(gt().songs_col_genre, song->genre);

      // Each part's difficulty, as the game's bars (1 to 10).
      {
        const float cy = w.y + row_h * 0.5f;
        LabelMid(kName, inner.Min.x, cy, ink::kWarmQuiet, gt().songs_difficulty);
        const char* letters[4] = {gt().songs_letter_guitar, gt().songs_letter_bass, gt().songs_letter_drums,
                                  gt().songs_letter_vocals};
        float x = inner.Max.x;
        for (int p = 3; p >= 0; --p) {
          const bool on = song->levels[p] > 0;
          const std::string level = on ? std::to_string(song->levels[p]) : "\xE2\x80\x93";
          x -= std::max(Px(20.0f), MeasureText(kValue, level).x);
          LabelMid(kValue, x, cy, on ? col::kText : ink::kWarmOff, level);
          x -= MeasureText(kName, letters[p]).x + Px(7.0f);
          LabelMid(kName, x, cy, on ? col::kAccent : ink::kWarmOff, letters[p]);
          x -= Px(18.0f);
        }
        FillRect(ImRect(ImVec2(inner.Min.x, w.y + row_h - Snap(Px(1.0f))), ImVec2(inner.Max.x, w.y + row_h)), Hex(0xFFFFFF, 18));
        w.y += row_h;
      }

      // A row with a button at its right: its name, what it is now, the button. Whether it was pressed.
      ImRect chip;
      auto choice = [&](ImGuiID id, const char* name, const std::string& now, ImU32 now_color, const std::string& label, Icon icon) {
        const float cy = w.y + row_h * 0.5f;
        const float chip_w = Px(14.0f + 10.0f + 16.0f + 12.0f) + MeasureText(kValue, label).x;
        chip = ImRect(ImVec2(inner.Max.x - chip_w, cy - Px(19.0f)), ImVec2(inner.Max.x, cy + Px(19.0f)));
        const float now_w = now.empty() ? 0.0f : MeasureText(kName, now).x + Px(12.0f);
        const float room = chip.Min.x - Px(12.0f) - inner.Min.x;
        LabelMid(kName, inner.Min.x, cy, ink::kWarmQuiet, Ellipsize(kName, name, std::max(Px(60.0f), room - now_w)));
        if (!now.empty()) LabelMid(kName, chip.Min.x - now_w, cy, now_color, now);
        const ItemState state = Item(id, chip);
        FillRect(chip, Hex(0xFFFFFF, state.hovered || state.focused ? 24 : 12), 10.0f);
        StrokeRect(chip, Hex(0xFFFFFF, state.focused ? 220 : 40), 10.0f, state.focused ? 2.0f : 1.0f);
        LabelMid(kValue, chip.Min.x + Px(14.0f), cy, ink::kWhite, label);
        DrawIcon(icon, ImVec2(chip.Max.x - Px(12.0f + 16.0f), cy - Px(8.0f)), 16.0f, ink::kWarmNote, 2.0f);
        panel_ids.push_back(id);
        w.y += row_h;
        return state.pressed;
      };
      // The drummer: where his hits come from, and the button that hears them (or hears them better).
      const bool best = song->drummer == CloneHeroDrummer::kChart || song->drummer == CloneHeroDrummer::kStem ||
                        (song->drummer == CloneHeroDrummer::kAi && song->drum_note.empty());
      const bool queued = !best && std::any_of(generation_queue_.pending.begin(), generation_queue_.pending.end(),
                                               [&](const DrumCandidate& c) { return c.id == song->id; });
      if (best || queued) {
        w.y += PanelFact(inner, w.y, gt().drummer_name, queued ? gt().drummer_queued : drummer_text(*song));
      } else if (choice(drummer_id, gt().drummer_name, drummer_text(*song), song->drum_note.empty() ? ink::kWarm : ink::kRed,
                        song->drummer == CloneHeroDrummer::kNone ? gt().drummer_make : gt().drummer_update, Icon::kSparkles) &&
                 !scanning) {
        animate = true;
        animate_ids = {song->id};
        animate_subject = song->title;
      }
      // The singer's gender: the game picks who sings the song by it. Chosen from a list, saved as picked.
      const char* sexes[2] = {gt().songs_singer_male, gt().songs_singer_female};
      if (choice(singer_id, gt().songs_singer_gender, "", 0, sexes[song->female ? 1 : 0], Icon::kChevronDown)) {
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
      // Converted again: its notes alone (its audio's numbers kept), or everything.
      if (choice(again_id, gt().rs_conversion, "", 0, gt().rs_again, Icon::kRefresh) && !scanning) {
        CustomMenu m;
        m.open = true;
        m.anchor = chip;
        m.labels = {gt().rs_again_chart, gt().rs_again_all};
        m.icons = {Icon::kRefresh, Icon::kRefresh};
        m.pick = [convert_again, folder = song->folder, id = song->id](int i) { convert_again(folder, id, i == 1); };
        custom_menu_ = std::move(m);
      }
      if (!song->drum_note.empty() && w.y + Px(20.0f) < inner.Max.y - Px(40.0f)) {
        constexpr Type kNote{Font::kUiRegular, 14};
        const char* message = song->drum_note.starts_with("AI ") ? gt().gen_ai_unavailable :
                              song->drum_note == "record unreadable" ? gt().gen_failed_record : gt().gen_failed_audio;
        DrawLabel(kNote, ImVec2(inner.Min.x, w.y), ink::kRed, Ellipsize(kNote, message, inner.GetWidth()));
      }
    } else {
      w.Kicker(out->kind == "duplicate" ? Text(gt().songs_duplicates, duplicates) : Text(gt().songs_filter_left_out, unusable));
      w.Title(out->title, 26.0f);
      if (w.y < limit && !out->artist.empty()) w.Fact(gt().songs_col_artist, out->artist);
      w.y += Px(8.0f);
      w.Text(reason(*out), out->kind == "duplicate" ? kPanelText : ink::kRed, 18.0f);
      if (w.y < limit) {
        w.y += PanelFact(inner, w.y, gt().custom_folder,
                         Utf8Of(out->kind == "duplicate" && !out->detail.empty() ? PathOf(out->detail) : out->folder), true);
      }
      // Tried again (its files fixed, or a newer converter that can read it).
      if (out->kind != "duplicate" && w.y + Px(44.0f) < inner.Max.y - Px(48.0f)) {
        constexpr Type kAgain{Font::kUiSemiBold, 17};
        const float cy = w.y + Px(26.0f);
        const ImRect r(ImVec2(inner.Min.x - Px(10.0f), cy - Px(20.0f)),
                       ImVec2(inner.Min.x + Px(40.0f) + MeasureText(kAgain, gt().rs_try_again).x, cy + Px(20.0f)));
        const ItemState state = Item(again_id, r, !scanning);
        if (state.hovered || state.focused) FillRect(r, Hex(0xFFFFFF, 14), 10.0f);
        if (state.focused) StrokeRect(r, Hex(0xFFFFFF, 220), 10.0f, 2.0f);
        DrawIcon(Icon::kRefresh, ImVec2(inner.Min.x, cy - Px(9.0f)), 18.0f, col::kAccent, 1.9f);
        LabelMid(kAgain, inner.Min.x + Px(28.0f), cy, scanning ? col::kTextDim : col::kText, gt().rs_try_again);
        panel_ids.push_back(again_id);
        if (state.pressed && !scanning) convert_again(out->folder, {}, true);
        w.y = r.Max.y + Px(8.0f);
      }
    }
    // The song's folder, in Explorer (a package's or a .sng file's: the folder that holds it).
    {
      constexpr Type kOpen{Font::kUiSemiBold, 17};
      const float cy = inner.Max.y - Px(20.0f);
      const ImRect r(ImVec2(inner.Min.x - Px(10.0f), cy - Px(20.0f)),
                     ImVec2(inner.Min.x + Px(40.0f) + MeasureText(kOpen, gt().songs_open_folder).x, cy + Px(20.0f)));
      const ItemState state = Item(folder_id, r);
      if (state.hovered || state.focused) FillRect(r, Hex(0xFFFFFF, 14), 10.0f);
      if (state.focused) StrokeRect(r, Hex(0xFFFFFF, 220), 10.0f, 2.0f);
      DrawIcon(Icon::kFolder, ImVec2(inner.Min.x, cy - Px(9.0f)), 18.0f, col::kAccent, 1.9f);
      LabelMid(kOpen, inner.Min.x + Px(28.0f), cy, col::kText, gt().songs_open_folder);
      panel_ids.push_back(folder_id);
      if (state.pressed) {
        std::filesystem::path shown = folder;
        std::error_code ec;
        while (!std::filesystem::is_directory(shown, ec) && shown.has_relative_path()) shown = shown.parent_path();
        OpenFolder(shown);
      }
    }
  }
  songs_panel_first_ = panel_ids.empty() ? 0 : panel_ids.front();

  // The controller: the title's buttons, the generation's and the search's row are a line each; the panel's a column.
  if (g.NavMoveSubmitted && g.ActiveId == 0 && !popup) {
    std::vector<const std::vector<ImGuiID>*> lines;
    for (const std::vector<ImGuiID>* line : {&buttons, &generation, &tools}) {
      if (!line->empty()) lines.push_back(line);
    }
    ImGuiID to = 0;
    bool ours = false;
    for (size_t l = 0; l < lines.size() && !ours; ++l) {
      const std::vector<ImGuiID>& line = *lines[l];
      const auto it = std::find(line.begin(), line.end(), g.NavId);
      if (it == line.end()) continue;
      const size_t n = size_t(it - line.begin());
      ours = g.NavMoveDir != ImGuiDir_Left || n > 0;  // left of the first: the side column (SideColumnNav)
      if (g.NavMoveDir == ImGuiDir_Left && n > 0) to = line[n - 1];
      if (g.NavMoveDir == ImGuiDir_Right && n + 1 < line.size()) to = line[n + 1];
      if (g.NavMoveDir == ImGuiDir_Down) to = l + 1 < lines.size() ? lines[l + 1]->front() : current_row;
      if (g.NavMoveDir == ImGuiDir_Up) to = l ? lines[l - 1]->front() : app_.header_focus_;
    }
    if (const auto it = std::find(panel_ids.begin(), panel_ids.end(), g.NavId); !ours && it != panel_ids.end()) {
      const size_t n = size_t(it - panel_ids.begin());
      ours = true;
      if (g.NavMoveDir == ImGuiDir_Left) to = current_row;
      if (g.NavMoveDir == ImGuiDir_Up && n > 0) to = panel_ids[n - 1];
      if (g.NavMoveDir == ImGuiDir_Down && n + 1 < panel_ids.size()) to = panel_ids[n + 1];
    }
    if (to) RequestFocus(to);
    if (ours) ImGui::NavMoveRequestCancel();
  }
  // Opening the page: its first button. Right from a view: the row chosen.
  const bool from_views = std::find(app_.side_ids_.begin(), app_.side_ids_.end(), g.NavId) != app_.side_ids_.end();
  page_focus_ = from_views && current_row ? current_row : first_button;
  settings_row_focus_ = first_button;
  // B: the playlist that holds the one with the focus; else back to Custom. From the panel, back to its song.
  const bool in_panel = std::find(panel_ids.begin(), panel_ids.end(), g.NavId) != panel_ids.end();
  back_focus_ = in_panel && current_row ? current_row : songs_back_to_;
  app_.SideColumnNav();  // left from the table or the buttons: the view shown; right from a view: the page

  // The folders' menu: the chosen ones (each its own menu: open it, stop reading it), another one, all out.
  const bool x_pressed = !popup && !scanning && !x_used && ButtonPressed(PadButton::kX);
  if (!scanning && chosen && (folders_menu || x_pressed)) {
    CustomMenu m;
    m.open = true;
    m.anchor = folders_anchor;
    m.width = 460.0f;
    for (const std::string& f : folders) {
      m.labels.push_back(MiddleEllipsize(Type{Font::kSemiBold, 15}, f, Px(380.0f)));
      m.icons.push_back(Icon::kFolder);
    }
    m.labels.push_back(gt().songs_folder_add);
    m.icons.push_back(Icon::kPlus);
    m.labels.push_back(gt().songs_remove_all);
    m.icons.push_back(Icon::kTrash);
    m.pick = [this, count = int(folders.size())](int i) {
      if (i < count) {
        songs_folder_menu_ = i;
      } else if (i == count) {
        BrowseCloneHero();
      } else {
        AskConfirm(gt().songs_remove_title, gt().songs_remove_text, gt().songs_remove, [this] {
          ForgetSongGeneration();
          RemoveCloneHero(CloneHeroFolder(exe_dir_));
          own_.clonehero_folders.clear();
          songs_notice_.clear();
          songs_changes_.reset();
          songs_open_.clear();
          ShowSongs(SongsView::kSongs);
          Changed();
          ReadCloneHero();
          Log("clone hero: the songs taken out of the game");
        });
      }
    };
    custom_menu_ = std::move(m);
  } else if (x_pressed && !chosen) {
    browse = true;
  }
  if (songs_folder_menu_ >= 0 && !custom_menu_.open) {
    const int which = songs_folder_menu_;
    songs_folder_menu_ = -1;
    if (which < int(folders.size())) {
      CustomMenu m;
      m.open = true;
      m.anchor = folders_anchor;
      m.labels = {gt().songs_open_folder, gt().rs_folder_again, gt().songs_stop_reading};
      m.icons = {Icon::kFolder, Icon::kRefresh, Icon::kClose};
      m.pick = [this, which, dir = PathOf(folders[size_t(which)])](int i) {
        if (i == 0) OpenFolder(dir);
        else if (i == 1) OpenRescan(dir, {}, {}, Utf8Of(dir));
        else songs_folder_remove_ = which;
      };
      custom_menu_ = std::move(m);
    }
  }
  CustomMenuWindow();

  int remove_folder = -1;
  if (songs_folder_remove_ >= 0) {
    if (songs_folder_remove_ < int(folders.size())) remove_folder = songs_folder_remove_;
    songs_folder_remove_ = -1;
  }
  if (cancel) {
    if (songs_job_) songs_job_->cancel = true;
    else songs_rescan_ = false, songs_rescan_choice_.reset(), songs_rescan_only_.clear();
  } else if (remove_folder >= 0) {
    std::vector<std::string>& all = own_.clonehero_folders;
    Log("clone hero: %s no longer read", all[size_t(remove_folder)].c_str());
    ForgetSongGeneration(PathOf(all[size_t(remove_folder)]));
    all.erase(all.begin() + remove_folder);
    ShowSongs(SongsView::kSongs);
    Changed();
    if (all.empty()) {
      RemoveCloneHero(CloneHeroFolder(exe_dir_));
      songs_notice_.clear();
      songs_changes_.reset();
      ReadCloneHero();
    } else {
      StartCloneHero();
    }
  } else if (animate) {
    // The panel's song; else the playlist shown, or every song.
    const auto list = std::find_if(songs_lists_.begin(), songs_lists_.end(),
                                   [this](const SongList& l) { return l.key == songs_list_; });
    if (animate_ids.empty() && list != songs_lists_.end()) {
      for (const int i : list->songs) animate_ids.insert(songs[size_t(i)].id);
      animate_subject = list->name;
    }
    AnimateDrummers(std::move(animate_ids), std::move(animate_subject));
  } else if (scan) {
    OpenRescan();
  } else if (browse) {
    BrowseCloneHero();
  }

  // Y: what the page does.
  if (!popup && ButtonPressed(PadButton::kY)) {
    OpenInfo(t_.more_info, t_.group_custom_songs, gt().songs_help,
             {gt().songs_help_folder, gt().songs_help_game, gt().songs_help_scores, gt().songs_help_soon});
  }
}

}  // namespace launcher
