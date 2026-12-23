// GXNova's DLC tab, the module's sections (Gustavo's 2026-12-11 design, WoR-DLC-Importar*): Import, a source game's
// page and Custom. Import lists every source game (GH Metallica, GH5, Band Hero, GH Van Halen, GH Smash Hits and GH III,
// whose characters only) as a card: its square and name, what it brought or why it waits, its buttons (Choose…,
// Import, Cancel while it imports), and once imported a switch for all of it and the way into its page. The panel at
// the right is the chosen card's: what it brings (counts of what is on), Import again and Delete, or the kinds to
// tick before an import. A game's page has at its left the way back, the game's card and what it brought (LT and RT
// change it), and in the middle that part's rows, each with its switch: the songs (a search, their title, artist,
// year and length), the characters (the band in its songs, its guests, each character's looks), the instruments
// (guitars and basses), the venues (active, and their encore stage where they have one) and the highways (their
// pictures). The import itself is page_characters.cpp's; the switches are gh_options.h's, read by the game at its
// start.

#include "platform.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

#include <imgui_internal.h>

#include "guitar_hero.h"
#include "dlc.h"
#include "game.h"
#include "highway.h"
#include "highway_import.h"
#include "launcher_log.h"
#include "pages.h"
#include "song_import.h"
#include "ui/backdrop.h"
#include "ui/board.h"
#include "venue_import.h"
#include "board_widgets.h"

namespace launcher {

using namespace ui;

namespace {

// The design's columns (dp), as Settings' and the official DLC's.
constexpr float kTop = 150.0f;
constexpr float kBottom = 90.0f;
constexpr float kSideLeft = 72.0f;
constexpr float kSideWidth = 290.0f;
constexpr float kListLeft = 402.0f;
constexpr float kPanelWidth = 550.0f;
constexpr float kMargin = 72.0f;
constexpr float kPanelGap = 40.0f;

constexpr ImU32 kChildMark = Hex(0x7F736D);

enum Part { kSongs, kCharacters, kInstruments, kVenues, kHighways, kParts };

std::string Fmt(const char* format, int a, int b = 0) {
  char text[256];
  std::snprintf(text, sizeof(text), format, a, b);
  return text;
}
std::string Fmt(const char* format, const std::string& a) {
  char text[1024];
  std::snprintf(text, sizeof(text), format, a.c_str());
  return text;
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

std::string Lower(std::string s) {
  for (char& c : s) c = char(std::tolower(uint8_t(c)));
  return s;
}

bool Contains(const std::vector<std::string>& list, const std::string& item) {
  return std::find(list.begin(), list.end(), item) != list.end();
}
// `item` on (out of the list) or off (in it).
void SetOn(std::vector<std::string>& off, const std::string& item, bool on) {
  auto it = std::find(off.begin(), off.end(), item);
  if (on && it != off.end()) off.erase(it);
  if (!on && it == off.end()) off.push_back(item);
}

const SourceGameInfo* InfoOf(SourceGame game) {
  for (const SourceGameInfo& info : SourceGames()) {
    if (info.game == game) return &info;
  }
  return nullptr;
}

// The band's name in its songs' texts: the game's without "Guitar Hero: " (Metallica, Van Halen).
std::string BandName(const SourceGameInfo& info) {
  std::string name = info.name;
  const std::string prefix = "Guitar Hero: ";
  if (name.rfind(prefix, 0) == 0) name = name.substr(prefix.size());
  return name;
}

// What a game's import offers (page_import.cpp's KindsOf): GH III its characters only.
bool OffersInstruments(SourceGame game) {
  return game == SourceGame::kGhvh || game == SourceGame::kGhm || game == SourceGame::kGhsh || game == SourceGame::kGh5 ||
         game == SourceGame::kBh;
}
// GH Metallica's and GH Van Halen's songs carry their motion capture.
bool HasMocap(SourceGame game) { return game == SourceGame::kGhm || game == SourceGame::kGhvh; }
bool OffersHighways(SourceGame game) {
  return HighwayCount(game) && game::kHighwayPreview && game::kHighwayGallery.folder_cvar;
}

// The chosen row: the controller's focus on it, or the mouse moving over it, or a press.
struct Chooser {
  std::string& chosen;
  bool mouse_moved;
  ImGuiID chosen_id = 0;
  void operator()(const std::string& key, const ItemState& state, ImGuiID id) {
    const ImGuiContext& g = *GImGui;
    if (g.NavId == id && g.NavCursorVisible) chosen = key;
    if (state.hovered && mouse_moved && chosen != key) {
      chosen = key;
      RequestFocus(id, false);
    }
    if (state.pressed) chosen = key;
    if (chosen == key) chosen_id = id;
  }
};

// A group's small capitals, its note after it, and at the right a count and a switch (or none).
constexpr Type kGroupType{Font::kMonoBold, 13, 0.16f};
constexpr Type kGroupNote{Font::kMonoMedium, 13, 0.06f};

// A music note, a person, a guitar, a hall and a highway (the design's icons).
void DrawPartIcon(int part, ImVec2 pos, float size, ImU32 color) {
  switch (part) {
    case kSongs:
      DrawIconSvg("gx_note", "<path d='M9 18V5l11-2v13'/><circle cx='6' cy='18' r='3'/><circle cx='17' cy='16' r='3'/>", pos,
                  size, color, 1.8f);
      break;
    case kCharacters:
      DrawIconSvg("gx_person", "<circle cx='12' cy='8' r='4'/><path d='M4 21c0-4 4-7 8-7s8 3 8 7'/>", pos, size, color, 1.8f);
      break;
    case kInstruments:
      DrawIcon(Icon::kGuitar, pos, size, color, 1.8f);
      break;
    case kVenues:
      DrawIconSvg("gx_hall", "<path d='M3 10l9-6 9 6'/><path d='M5 10v10h14V10'/><path d='M10 20v-5h4v5'/>", pos, size,
                  color, 1.8f);
      break;
    default:
      DrawIconSvg("gx_highway", "<path d='M8 3L4 21'/><path d='M16 3l4 18'/><path d='M12 4v3M12 11v3M12 18v2'/>", pos,
                  size, color, 1.8f);
      break;
  }
}

std::string Duration(int seconds) {
  if (seconds <= 0) return "-";
  char text[16];
  std::snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
  return text;
}

}  // namespace


GuitarHero::GameCounts GuitarHero::CountsOf(const CharacterSource& s) const {
  const GuitarHeroOptions& own = own_;
  const std::optional<ModPacks>& packs = mod_packs_;
  GameCounts c;
  if (packs) {
    for (const ModPack& p : packs->packs) {
      if (p.folder == PackFolderName(s.game)) c.pack_off = !p.on;
    }
  }
  for (const ImportedSong& song : s.song_list) {
    ++c.songs;
    c.songs_on += Contains(own.songs_off, song.dlc) ? 0 : 1;
  }
  for (const ImportedLook& look : s.looks) {
    if (look.id.empty()) continue;
    ++c.looks;
    c.looks_on += c.pack_off || Contains(own.imported_off, look.id) ? 0 : 1;
  }
  for (const ImportedInstrument& i : s.instruments) {
    ++c.instruments;
    (i.bass ? c.basses : c.guitars) += 1;
    c.instruments_on += c.pack_off || Contains(own.instruments_off, i.id) ? 0 : 1;
  }
  for (const ImportedVenue& v : s.venues) {
    ++c.venues;
    c.venues_on += Contains(own.venues_off, v.id) ? 0 : 1;
  }
  for (const std::string& h : s.highway_names) {
    ++c.highways;
    c.highways_on += IsHighwayHidden(own, h) ? 0 : 1;
  }
  return c;
}

void GuitarHero::SetGameAllOn(SourceGame game, bool on) {
  if (!character_sources_) return;
  for (const CharacterSource& s : *character_sources_) {
    if (s.game != game) continue;
    for (const ImportedSong& song : s.song_list) SetOn(own_.songs_off, song.dlc, on);
    for (const ImportedLook& look : s.looks) {
      if (!look.id.empty()) SetOn(own_.imported_off, look.id, on);
    }
    for (const ImportedInstrument& i : s.instruments) SetOn(own_.instruments_off, i.id, on);
    for (const ImportedVenue& v : s.venues) SetOn(own_.venues_off, v.id, on);
    for (const std::string& h : s.highway_names) {
      auto it = std::find_if(own_.highways_hidden.begin(), own_.highways_hidden.end(),
                             [&](const std::string& x) { return Lower(x) == Lower(h); });
      if (on && it != own_.highways_hidden.end()) own_.highways_hidden.erase(it);
      if (!on && it == own_.highways_hidden.end()) own_.highways_hidden.push_back(h);
    }
    // Its pack, off in the Mods folder's list: on again.
    if (on && mod_packs_) {
      for (size_t i = 0; i < mod_packs_->packs.size(); ++i) {
        if (mod_packs_->packs[i].folder == PackFolderName(game) && !mod_packs_->packs[i].on) SwitchModPack(i, true);
      }
    }
  }
  Log("import: %s all %s", InfoOf(game) ? InfoOf(game)->name : "?", on ? "on" : "off");
  Changed();
}

bool GuitarHero::DrawBoard(Page page, const ImRect& window) {
  if (page == Page::kDlcSetlistManager) {
    if (!HasPage(page)) return false;
    SetlistsBoard(window);
    return true;
  }
  if (!game::kCharacterImport) return false;
  if (!character_sources_ && !character_scan_.valid()) ReadCharacterSources();
  if (!mod_packs_read_) ReadModPacks();
  switch (page) {
    case Page::kDlcImport:
      ImportListBoard(window);
      return true;
    case Page::kDlcImportGame:
      ImportGameBoard(window);
      return true;
    case Page::kDlcCustom:
      CustomBoard(window);
      return true;
    case Page::kDlcCustomCharacters:
      CustomCharactersBoard(window);
      return true;
    case Page::kDlcCustomSongs:
      CustomSongsBoard(window);
      return true;
    default:
      return false;
  }
}

void GuitarHero::ImportListBoard(const ImRect& window) {
  ImGuiContext& g = *GImGui;
  import_board_hints_ = 0;
  if (!own_.import_offer_seen) {
    own_.import_offer_seen = true;
    Changed();
  }
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || app_.confirm_.open || app_.info_.open ||
                     app_.text_sheet_.open || app_.game_running_;
  const float top = window.Min.y + Px(kTop);
  const float bottom = window.Max.y - Px(kBottom);
  const float left = window.Min.x + Px(kListLeft);
  const ImRect panel(ImVec2(window.Max.x - Px(kMargin + kPanelWidth), top), ImVec2(window.Max.x - Px(kMargin), bottom));
  const float right = panel.Min.x - Px(kPanelGap);
  const bool importing = character_import_ != nullptr;
  const bool idle = !importing && import_queue_.empty();
  const bool mouse_moved = app_.mouse_moved_frame_ >= ImGui::GetFrameCount() - 1 &&
                           (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f);
  Chooser choose{import_list_chosen_, mouse_moved};
  auto source_of = [&](SourceGame game) -> const CharacterSource* {
    if (!character_sources_) return nullptr;
    for (const CharacterSource& s : *character_sources_) {
      if (s.game == game) return &s;
    }
    return nullptr;
  };
  auto kinds_of = [](SourceGame game) {
    std::vector<const char*> kinds = {"characters"};
    if (game == SourceGame::kGh3) return kinds;
    if (OffersInstruments(game)) kinds.push_back("instruments");
    if (VenueCount(game)) kinds.push_back("venues");
    if (OffersHighways(game)) kinds.push_back("highways");
    if (SongCount(game)) kinds.push_back("songs");
    return kinds;
  };
  // An older importer's kinds (import_versions.h), named and joined.
  auto kinds_label = [&](const std::vector<std::string>& kinds) {
    std::string out;
    for (const std::string& k : kinds) {
      const char* name = k == "songs" ? gt().import_kind_songs : k == "characters" ? gt().import_kind_characters
                         : k == "instruments" ? gt().import_kind_instruments : k == "venues" ? gt().import_kind_venues
                         : gt().import_kind_highways;
      out += (out.empty() ? "" : ", ") + std::string(name);
    }
    return out;
  };
  auto anything_ticked = [&](SourceGame game) {
    for (const char* k : kinds_of(game)) {
      if (ImportTicked(game, k)) return true;
    }
    return false;
  };
  std::vector<const SourceGameInfo*> games;
  for (const SourceGameInfo& info : SourceGames()) {
    if (info.game != SourceGame::kGhwtde) games.push_back(&info);
  }
  // What the frame asks for, done after it.
  std::optional<SourceGame> import_found, browse, remove, open_game, switch_game;
  bool switch_on = false, cancel = false, import_all = false;
  std::optional<std::string> tick_flipped;

  // --- The title, Import all ticked, the line ---
  constexpr Type kTitleType{Font::kTitle, 44, -0.02f};
  constexpr Type kIntro{Font::kUiRegular, 20};
  DrawLabel(kTitleType, ImVec2(left, top), col::kText, t_.gx_dlc_import, Px(44.0f * 1.1f));
  std::vector<std::array<ImGuiID, 2>> nav;
  ImGuiID all_id = 0;
  bool any_to_import = false;
  for (const SourceGameInfo* info : games) {
    const CharacterSource* s = source_of(info->game);
    if (s && !s->found.empty() && anything_ticked(info->game)) any_to_import = true;
  }
  {
    PillSpec spec = MainPill(PadButton::kA, 50.0f, 17.0f);
    spec.has_key = false;
    spec.icon = Icon::kDownload;
    spec.pad = 22.0f;
    const float w = PillWidth(spec, gt().import_all);
    const ItemState state = PillButton("##import_all", ImVec2(right - w, top + Px(2.0f)), spec, gt().import_all,
                                       any_to_import && idle);
    all_id = ImGui::GetItemID();
    if (any_to_import && idle) nav.push_back({all_id, all_id});
    choose("all", state, all_id);
    if (state.pressed) import_all = true;
  }
  float y = top + Px(44.0f * 1.1f + 8.0f);
  y += DrawParagraph(kIntro, ImVec2(left, y), right - left, 1.4f, ink::kWarmQuiet, gt().gx_import_intro);

  // --- The cards ---
  constexpr Type kFoot{Font::kUiRegular, 16};
  const float foot_h = DrawParagraph(kFoot, ImVec2(0, 0), right - left - Px(12.0f), 1.45f, 0, gt().gx_import_foot, false);
  const float foot_top = bottom - foot_h - Px(22.0f);
  const ImRect area(ImVec2(left, y + Px(22.0f)), ImVec2(right + Px(16.0f), foot_top - Px(8.0f)));
  BeginScroll("##import_cards", area);
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const float row_left = origin.x + Px(2.0f);
  const float row_right = origin.x + (right - left) - Px(2.0f);
  float cy_top = origin.y + Px(2.0f);
  ImDrawList* draw = ImGui::GetWindowDrawList();
  for (const SourceGameInfo* info : games) {
    const CharacterSource* source = source_of(info->game);
    const bool this_importing = importing && character_import_->game == info->game;
    const bool queued = std::find(import_queue_.begin(), import_queue_.end(), info->game) != import_queue_.end();
    const bool imported = source && source->imported;
    const bool found = source && !source->found.empty();
    ImGui::PushID(info->id);
    const ImRect r(ImVec2(row_left, cy_top), ImVec2(row_right, cy_top + Px(110.0f)));
    ImGui::SetNextItemAllowOverlap();
    const ItemState state = Item("##card", r);
    const ImGuiID card_id = ImGui::GetItemID();
    nav.push_back({card_id, card_id});
    choose(info->id, state, card_id);
    const bool on = import_list_chosen_ == info->id;
    FillRect(r, Hex(0xFFFFFF, on ? 12 : 8), 18.0f);
    if (on && g.NavCursorVisible) {
      StrokeRect(r, Hex(0xFFFFFF, 220), 18.0f, 2.0f);
    } else if (on) {
      StrokeRect(r, Hex(0xFFFFFF, 40), 18.0f, 1.5f);
    } else {
      StrokeRect(r, Hex(0xFFFFFF, 18), 18.0f);
    }
    const float cy = r.GetCenter().y;
    const ImRect badge(ImVec2(r.Min.x + Px(24.0f), cy - Px(32.0f)), ImVec2(r.Min.x + Px(88.0f), cy + Px(32.0f)));
    DrawGameBadge(badge, GameBadgeOf(info->title_id, info->name), 12.0f);
    // At the right: Cancel while it imports; once imported its switch and the way in; else Import and Choose….
    float x = r.Max.x - Px(24.0f);
    GameCounts counts = source ? CountsOf(*source) : GameCounts{};
    if (this_importing) {
      PillSpec spec = SoftPill(PadButton::kB);
      spec.has_key = false;
      spec.height = 44.0f;
      spec.font = 17.0f;
      spec.pad = 20.0f;
      const float w = PillWidth(spec, t_.cancel);
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      if (PillButton("##cancel", ImVec2(x - w, cy - Px(22.0f)), spec, t_.cancel).pressed) cancel = true;
      ImGui::PopItemFlag();
      x -= w + Px(16.0f);
    } else if (imported) {
      DrawIcon(Icon::kChevronRight, ImVec2(x - Px(22.0f), cy - Px(11.0f)), 22.0f, ink::kWarm, 2.0f);
      x -= Px(22.0f) + Px(18.0f);
      bool value = counts.On() == counts.Total() && counts.Total() > 0;
      const bool mixed = counts.On() > 0 && counts.On() < counts.Total();
      if (Toggle("##all", ImVec2(x - Px(52.0f), cy - Px(15.0f)), &value, idle, mixed, false)) {
        switch_game = info->game;
        switch_on = counts.On() < counts.Total();
      }
      x -= Px(52.0f) + Px(16.0f);
    } else {
      PillSpec choose_spec = found ? SoftPill(PadButton::kA) : MainPill(PadButton::kA, 44.0f, 17.0f);
      choose_spec.has_key = false;
      choose_spec.icon = Icon::kFolder;
      choose_spec.height = 44.0f;
      choose_spec.font = 17.0f;
      choose_spec.pad = 20.0f;
      const float w = PillWidth(choose_spec, gt().characters_choose);
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      if (PillButton("##choose", ImVec2(x - w, cy - Px(22.0f)), choose_spec, gt().characters_choose,
                     idle && anything_ticked(info->game))
              .pressed) {
        browse = info->game;
      }
      x -= w + Px(12.0f);
      if (found) {
        PillSpec import_spec = MainPill(PadButton::kA, 44.0f, 17.0f);
        import_spec.has_key = false;
        import_spec.pad = 20.0f;
        const float iw = PillWidth(import_spec, gt().characters_import);
        if (PillButton("##import", ImVec2(x - iw, cy - Px(22.0f)), import_spec, gt().characters_import,
                       idle && anything_ticked(info->game))
                .pressed) {
          import_found = info->game;
        }
        x -= iw + Px(12.0f);
      }
      ImGui::PopItemFlag();
    }
    // Its name, and what it brought or why it waits.
    constexpr Type kName{Font::kUiBold, 22};
    constexpr Type kSub{Font::kUiRegular, 16};
    const float tx = badge.Max.x + Px(22.0f);
    const float tw = std::max(Px(80.0f), x - Px(8.0f) - tx);
    std::string sub;
    ImU32 sub_color = ink::kWarmQuiet;
    if (this_importing) {
      sub = Fmt(gt().characters_importing, int(character_import_->done), int(character_import_->total));
    } else if (queued) {
      sub = Fmt(gt().gx_import_waiting, source ? source->found_name : std::string(info->name));
    } else if (!characters_notice_.empty() && characters_notice_game_ == info->game) {
      sub = characters_notice_;
      sub_color = characters_notice_error_ ? ink::kRed : ink::kGreen;
    } else if (!source) {
      sub = "\xE2\x80\xA6";
    } else if (imported && !source->outdated.empty()) {
      sub = Fmt(gt().gx_import_update, kinds_label(source->outdated));
      sub_color = col::kAccent;
    } else if (imported) {
      auto count = [&](const char* format, size_t n) {
        if (!n) return;
        char text[96];
        std::snprintf(text, sizeof(text), format, int(n));
        sub += (sub.empty() ? "" : " \xC2\xB7 ") + std::string(text);
      };
      count(gt().import_count_songs, source->songs);
      count(gt().import_count_characters, source->looks.size());
      count(gt().import_count_instruments, source->instruments.size());
      count(gt().import_count_venues, source->own_venues);
      count(gt().import_count_highways, source->own_highways);
      sub += (sub.empty() ? "" : " \xC2\xB7 ") + SizeText(source->bytes, t_.decimal_separator);
    } else if (found) {
      sub = Fmt(gt().characters_found, source->found_name);
    } else {
      sub = gt().characters_not_found;
    }
    LabelMid(kName, tx, cy - Px(12.0f), found || imported ? col::kText : ink::kWarm, Ellipsize(kName, info->name, tw));
    LabelMid(kSub, tx, cy + Px(15.0f), sub_color, Ellipsize(kSub, sub, tw));
    if (this_importing) {
      const int total = character_import_->total;
      const ImRect bar(ImVec2(tx, cy + Px(34.0f)), ImVec2(tx + std::min(tw, Px(320.0f)), cy + Px(38.0f)));
      FillRect(bar, Hex(0xFFFFFF, 30), 2.0f);
      const float fraction = total ? float(character_import_->done) / float(total) : 0.0f;
      FillRect(ImRect(bar.Min, ImVec2(bar.Min.x + bar.GetWidth() * fraction, bar.Max.y)), col::kAccent, 2.0f);
    } else if (!source) {
      const ImVec2 c(tx - Px(8.0f), cy + Px(15.0f));
      (void)c;
    }
    // A on the card: its page once imported, else its first action; X its switch.
    if (state.pressed && !state.held) {
    }
    if (state.pressed) {
      if (this_importing) {
        cancel = true;
      } else if (imported) {
        open_game = info->game;
      } else if (found && idle && anything_ticked(info->game)) {
        import_found = info->game;
      } else if (idle && anything_ticked(info->game)) {
        browse = info->game;
      }
    }
    if (state.focused && imported && idle && !popup && ButtonPressed(PadButton::kX)) {
      switch_game = info->game;
      switch_on = counts.On() < counts.Total();
    }
    if (state.focused) import_board_hints_ = 1;
    ImGui::PopID();
    cy_top = r.Max.y + Px(14.0f);
  }
  (void)draw;
  ImGui::SetCursorScreenPos(origin);
  ImGui::Dummy(ImVec2(row_right - origin.x, cy_top - origin.y + Px(30.0f)));
  FadeScrollEnd(window, area);
  EndScroll();
  // The foot.
  FillRect(ImRect(ImVec2(left + Px(6.0f), foot_top), ImVec2(right, foot_top + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20));
  DrawParagraph(kFoot, ImVec2(left + Px(6.0f), foot_top + Px(14.0f)), right - left - Px(12.0f), 1.45f, ink::kWarmNote,
                gt().gx_import_foot);

  // --- The panel: the chosen card ---
  ui::DrawPanel(panel, 24.0f);
  const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)),
                     ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(30.0f)));
  PanelWriter w{inner, inner.Min.y};
  const SourceGameInfo* chosen_info = nullptr;
  for (const SourceGameInfo* info : games) {
    if (import_list_chosen_ == info->id) chosen_info = info;
  }
  std::vector<ImGuiID> panel_ids;
  if (chosen_info) {
    const SourceGameInfo& info = *chosen_info;
    const CharacterSource* source = source_of(info.game);
    const bool imported = source && source->imported;
    const bool found = source && !source->found.empty();
    const GameCounts c = source ? CountsOf(*source) : GameCounts{};
    w.Kicker(imported ? Fmt(gt().gx_imported_kicker, SizeText(source->bytes, t_.decimal_separator))
                      : std::string(gt().gx_not_imported));
    // Its square beside its name.
    {
      const ImRect badge(ImVec2(inner.Min.x, w.y), ImVec2(inner.Min.x + Px(56.0f), w.y + Px(56.0f)));
      DrawGameBadge(badge, GameBadgeOf(info.title_id, info.name), 11.0f);
      constexpr Type kName{Font::kTitle, 30, -0.01f};
      const float tx = badge.Max.x + Px(16.0f);
      const float th = DrawParagraph(kName, ImVec2(0, 0), inner.Max.x - tx, 1.1f, 0, info.name, false);
      DrawParagraph(kName, ImVec2(tx, badge.GetCenter().y - th * 0.5f), inner.Max.x - tx, 1.1f, col::kText, info.name);
      w.y = badge.Max.y + Px(18.0f);
    }
    const bool importing_this = importing && character_import_->game == info.game;
    if (imported) {
      if (!source->outdated.empty()) {
        w.Text(Fmt(gt().gx_import_update_text, kinds_label(source->outdated)), col::kAccent, 18.0f);
      }
      w.Text(c.On() == c.Total() ? gt().gx_import_all_on : c.On() == 0 ? gt().gx_import_all_off : gt().gx_import_some_off,
             kPanelText, 18.0f);
      w.SmallCaps(gt().gx_what_it_brings);
      // A row a kind: its icon, its name, how much of it is on.
      auto kind_row = [&](int part, const char* kind, const char* name, std::string value, bool none) {
        constexpr Type kName{Font::kUiSemiBold, 18};
        constexpr Type kValue{Font::kUiBold, 17};
        const float h = Px(50.0f);
        const float cy = w.y + h * 0.5f;
        DrawPartIcon(part, ImVec2(inner.Min.x, cy - Px(10.0f)), 20.0f, none ? ink::kWarmOff : ink::kWarm);
        LabelMid(kName, inner.Min.x + Px(34.0f), cy, none ? ink::kWarmOff : col::kText, name);
        const Type& vt = none ? Type{Font::kUiRegular, 16} : kValue;
        const float value_x = inner.Max.x - MeasureText(vt, value).x;
        LabelMid(vt, value_x, cy, none ? ink::kWarmOff : col::kText, value);
        // Imported by an older importer (import_versions.h): a tag, where there is room for it.
        if (std::find(source->outdated.begin(), source->outdated.end(), kind) != source->outdated.end()) {
          constexpr Type kTag{Font::kUiBold, 13};
          const float tx = inner.Min.x + Px(34.0f) + MeasureText(kName, name).x + Px(10.0f);
          const ImRect tag(ImVec2(tx, cy - Px(11.0f)),
                           ImVec2(tx + MeasureText(kTag, gt().gx_import_update_tag).x + Px(16.0f), cy + Px(11.0f)));
          if (tag.Max.x + Px(10.0f) < value_x) {
            FillRect(tag, Fade(col::kAccent, 0.22f), 11.0f);
            LabelMid(kTag, tag.Min.x + Px(8.0f), cy, col::kAccent, gt().gx_import_update_tag);
          }
        }
        FillRect(ImRect(ImVec2(inner.Min.x, w.y + h - Snap(Px(1.0f))), ImVec2(inner.Max.x, w.y + h)), Hex(0xFFFFFF, 18));
        w.y += h;
      };
      if (SongCount(info.game)) {
        std::string v = Fmt(gt().gx_count_of, c.songs_on, c.songs);
        if (HasMocap(info.game) &&
            std::any_of(source->song_list.begin(), source->song_list.end(), [](const ImportedSong& s) { return s.mocap; })) {
          v += std::string(" \xC2\xB7 ") + gt().gx_with_mocap;
        }
        kind_row(kSongs, "songs", gt().import_kind_songs, c.songs ? v : gt().gx_brings_none, !c.songs);
      }
      kind_row(kCharacters, "characters", gt().import_kind_characters, c.looks ? Fmt(gt().gx_count_looks, c.looks_on) : gt().gx_brings_none,
               !c.looks);
      if (OffersInstruments(info.game)) {
        kind_row(kInstruments, "instruments", gt().import_kind_instruments,
                 !c.instruments ? std::string(gt().gx_brings_none)
                 : c.guitars && c.basses ? Fmt(gt().gx_count_guitars_basses, c.guitars, c.basses)
                                         : Fmt(gt().import_count_instruments, c.instruments),
                 !c.instruments);
      }
      if (VenueCount(info.game)) {
        kind_row(kVenues, "venues", gt().import_kind_venues, c.venues ? std::to_string(c.venues_on) : gt().gx_brings_none, !c.venues);
      }
      if (OffersHighways(info.game)) {
        kind_row(kHighways, "highways", gt().import_kind_highways, c.highways ? std::to_string(c.highways_on) : gt().gx_brings_none,
                 !c.highways);
      }
    } else if (!importing_this) {
      w.Text(found ? Fmt(gt().characters_found, source->found_name) + " " + gt().gx_import_choose_text
                   : std::string(gt().characters_not_found) + " " + gt().gx_import_choose_text,
             kPanelText, 18.0f);
      w.SmallCaps(gt().gx_what_to_bring);
      // The kinds to tick (the import's ImportWhat), each a row with its switch.
      for (const char* kind : kinds_of(info.game)) {
        const std::string_view k = kind;
        const int part = k == "songs" ? kSongs : k == "characters" ? kCharacters : k == "instruments" ? kInstruments
                         : k == "venues" ? kVenues : kHighways;
        const char* name = k == "songs" ? gt().import_kind_songs : k == "characters" ? gt().import_kind_characters
                           : k == "instruments" ? gt().import_kind_instruments : k == "venues" ? gt().import_kind_venues
                           : gt().import_kind_highways;
        const ImRect r(ImVec2(inner.Min.x - Px(10.0f), w.y), ImVec2(inner.Max.x + Px(10.0f), w.y + Px(52.0f)));
        ImGui::PushID(kind);
        const ItemState state = Item("##tick", r, idle);
        ImGui::PopID();
        if (idle) panel_ids.push_back(ImGui::GetItemID());
        RowLook(r, state.focused, state.hovered);
        const bool ticked = ImportTicked(info.game, kind);
        DrawPartIcon(part, ImVec2(r.Min.x + Px(10.0f), r.GetCenter().y - Px(10.0f)), 20.0f, ink::kWarm);
        LabelMid(Type{Font::kUiSemiBold, 18}, r.Min.x + Px(44.0f), r.GetCenter().y, ticked ? col::kText : ink::kWarmQuiet,
                 name);
        DrawToggle(ImVec2(r.Max.x - Px(10.0f) - Px(52.0f), r.GetCenter().y - Px(15.0f)), ticked, idle, false,
                   state.hovered);
        if (state.pressed) tick_flipped = std::string(info.id) + "/" + kind;
        w.y = r.Max.y + Px(2.0f);
      }
    }
    // At the foot: Import again and Delete once imported; Import (or Choose…) before; the card's keys.
    const float keys_top = imported ? PanelKeys(inner, {{PadButton::kA, gt().gx_open}, {PadButton::kX, gt().gx_all}})
                                    : inner.Max.y + Px(8.0f);
    const float buttons_y = keys_top - Px(20.0f) - Px(46.0f);
    float bx = inner.Min.x;
    std::vector<ImGuiID> pill_ids;
    auto pill = [&](const char* id, const char* label, PillLook look, Icon icon, bool enabled) {
      PillSpec spec = SoftPill(PadButton::kA);
      spec.look = look;
      spec.has_key = false;
      spec.icon = icon;
      spec.height = 46.0f;
      spec.font = 17.0f;
      spec.pad = 20.0f;
      const ItemState state = PillButton(id, ImVec2(bx, buttons_y), spec, label, enabled);
      if (enabled) {
        panel_ids.push_back(ImGui::GetItemID());
        pill_ids.push_back(ImGui::GetItemID());
      }
      bx += PillWidth(spec, label) + Px(12.0f);
      return state.pressed;
    };
    if (imported) {
      // Imported from a disc image or a folder chosen by hand (no installed recomp found, as World Tour's ISO): Import
      // again asks for it once more.
      if (pill("##again", gt().characters_import_again, PillLook::kSoft, found ? Icon::kNone : Icon::kFolder,
               idle && anything_ticked(info.game))) {
        if (found) {
          import_found = info.game;
        } else {
          browse = info.game;
        }
      }
      if (pill("##delete", gt().gx_delete, PillLook::kDanger, Icon::kTrash, idle)) remove = info.game;
    } else if (!importing_this) {
      if (found && pill("##import_panel", gt().characters_import, PillLook::kPrimary, Icon::kDownload,
                        idle && anything_ticked(info.game))) {
        import_found = info.game;
      }
      if (pill("##choose_panel", gt().characters_choose, found ? PillLook::kSoft : PillLook::kPrimary, Icon::kFolder,
               idle && anything_ticked(info.game))) {
        browse = info.game;
      }
    }
    // Right from the card enters the panel's controls; left from them back to the card.
    if (!panel_ids.empty() && choose.chosen_id && g.NavId == choose.chosen_id && g.NavMoveSubmitted &&
        g.NavMoveDir == ImGuiDir_Right) {
      RequestFocus(panel_ids.front());
      ImGui::NavMoveRequestCancel();
    }
    // Left from the panel's ticks and its first button back to the card (the buttons beside each other step by
    // themselves).
    if (choose.chosen_id && g.NavMoveSubmitted && g.NavMoveDir == ImGuiDir_Left &&
        std::find(panel_ids.begin(), panel_ids.end(), g.NavId) != panel_ids.end() &&
        (pill_ids.empty() || g.NavId == pill_ids.front() ||
         std::find(pill_ids.begin(), pill_ids.end(), g.NavId) == pill_ids.end())) {
      RequestFocus(choose.chosen_id);
      ImGui::NavMoveRequestCancel();
    }
    if (std::find(panel_ids.begin(), panel_ids.end(), g.NavId) != panel_ids.end()) {
      import_board_hints_ = 0;
      back_focus_ = choose.chosen_id;
    }
  } else {
    w.Kicker(gt().gx_what_it_brings_short);
    w.Title(gt().import_all, 30.0f);
    w.Text(gt().import_help, kPanelText, 18.0f);
  }
  ColumnNav(nav);
  // Up and down among the panel's ticks.
  if (!panel_ids.empty()) {
    std::vector<std::array<ImGuiID, 2>> ticks;
    for (ImGuiID id : panel_ids) ticks.push_back({id, id});
    ColumnNav(ticks);
  }
  page_focus_ = choose.chosen_id ? choose.chosen_id : nav.empty() ? 0 : nav.front()[0];
  if (!choose.chosen_id && !games.empty()) import_list_chosen_ = games.front()->id;

  // Y: what an import is.
  if (!popup && ButtonPressed(PadButton::kY)) {
    OpenInfo(t_.more_info, t_.gx_dlc_import, gt().import_help,
             {gt().import_help_kinds, gt().characters_help_sources, gt().characters_note});
  }

  // --- What the frame asked for ---
  if (cancel && character_import_) {
    Log("import: cancelling the import (and the ones waiting)");
    import_queue_.clear();
    character_import_->cancel = true;
  } else if (remove) {
    RemoveImportedCharacters(*remove);
  } else if (import_found) {
    if (const CharacterSource* s = source_of(*import_found); s && !s->found.empty()) StartImport(s->game, s->found);
  } else if (browse) {
    BrowseCharacterSource(*browse);
  } else if (open_game) {
    import_game_ = *open_game;
    // Its first part with something in it.
    import_part_ = kCharacters;
    if (const CharacterSource* s = source_of(*open_game); s && !s->song_list.empty()) import_part_ = kSongs;
    Navigate(Page::kDlcImportGame, PressedByNav());
  } else if (switch_game) {
    SetGameAllOn(*switch_game, switch_on);
  } else if (import_all && character_sources_) {
    for (const SourceGameInfo* info : games) {
      const CharacterSource* s = source_of(info->game);
      if (s && !s->found.empty() && anything_ticked(info->game)) import_queue_.push_back(info->game);
    }
    Log("import: all ticked, %d games", int(import_queue_.size()));
    if (!import_queue_.empty()) {
      const SourceGame next = import_queue_.front();
      import_queue_.erase(import_queue_.begin());
      if (const CharacterSource* s = source_of(next)) StartImport(next, s->found);
    }
  } else if (tick_flipped) {
    import_unticked_[*tick_flipped] = !import_unticked_[*tick_flipped];
  }
}

void GuitarHero::ImportGameBoard(const ImRect& window) {
  ImGuiContext& g = *GImGui;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  import_board_hints_ = 0;
  const CharacterSource* source = nullptr;
  if (character_sources_) {
    for (const CharacterSource& s : *character_sources_) {
      if (s.game == import_game_) source = &s;
    }
  }
  const SourceGameInfo* info = InfoOf(import_game_);
  if (!info) {
    Navigate(Page::kDlcImport, false);
    return;
  }
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || app_.confirm_.open || app_.info_.open ||
                     app_.text_sheet_.open || app_.game_running_;
  const float top = window.Min.y + Px(kTop);
  const float bottom = window.Max.y - Px(kBottom);
  const float left = window.Min.x + Px(kListLeft);
  const ImRect panel(ImVec2(window.Max.x - Px(kMargin + kPanelWidth), top), ImVec2(window.Max.x - Px(kMargin), bottom));
  const float right = panel.Min.x - Px(kPanelGap);
  const bool mouse_moved = app_.mouse_moved_frame_ >= ImGui::GetFrameCount() - 1 &&
                           (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f);
  const GameCounts counts = source ? CountsOf(*source) : GameCounts{};
  bool changed = false;

  // --- The column: the way back, the game's card, what it brought ---
  struct PartRow {
    int part;
    const char* name;
    int on, total;
    bool offered;
  };
  std::vector<PartRow> parts = {
      {kSongs, gt().import_kind_songs, counts.songs_on, counts.songs, SongCount(import_game_) > 0},
      {kCharacters, gt().import_kind_characters, counts.looks_on, counts.looks, true},
      {kInstruments, gt().import_kind_instruments, counts.instruments_on, counts.instruments, OffersInstruments(import_game_)},
      {kVenues, gt().import_kind_venues, counts.venues_on, counts.venues, VenueCount(import_game_) > 0},
      {kHighways, gt().import_kind_highways, counts.highways_on, counts.highways, OffersHighways(import_game_)},
  };
  auto usable = [](const PartRow& p) { return p.offered && p.total > 0; };
  if (!usable(parts[size_t(import_part_)])) {
    for (const PartRow& p : parts) {
      if (usable(p)) {
        import_part_ = p.part;
        break;
      }
    }
  }
  {
    const float x = window.Min.x + Px(kSideLeft);
    const float w = Px(kSideWidth);
    // "< Import".
    {
      constexpr Type kBack{Font::kUiSemiBold, 18};
      const ImRect r(ImVec2(x, top + Px(4.0f)), ImVec2(x + Px(20.0f) + MeasureText(kBack, t_.gx_dlc_import).x + Px(28.0f),
                                                       top + Px(40.0f)));
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      const ItemState state = Item("##back", r);
      ImGui::PopItemFlag();
      if (state.hovered) FillRect(r, Hex(0xFFFFFF, 10), 10.0f);
      DrawIcon(Icon::kChevronLeft, ImVec2(r.Min.x + Px(6.0f), r.GetCenter().y - Px(9.0f)), 18.0f, ink::kWarm, 2.0f);
      LabelMid(kBack, r.Min.x + Px(32.0f), r.GetCenter().y, col::kText, t_.gx_dlc_import);
      if (state.pressed) Navigate(Page::kDlcImport, false);
    }
    // The game's card: its square, name and size, its switch for all of it.
    const ImRect card(ImVec2(x, top + Px(60.0f)), ImVec2(x + w, top + Px(60.0f + 128.0f)));
    FillRect(card, Hex(0xFFFFFF, 9), 18.0f);
    StrokeRect(card, Hex(0xFFFFFF, 22), 18.0f);
    const ImRect badge(ImVec2(card.Min.x + Px(18.0f), card.Min.y + Px(20.0f)),
                       ImVec2(card.Min.x + Px(66.0f), card.Min.y + Px(68.0f)));
    DrawGameBadge(badge, GameBadgeOf(info->title_id, info->name), 10.0f);
    constexpr Type kName{Font::kUiBold, 19};
    const float tx = badge.Max.x + Px(14.0f);
    const float th = DrawParagraph(kName, ImVec2(0, 0), card.Max.x - Px(14.0f) - tx, 1.15f, 0, info->name, false);
    DrawParagraph(kName, ImVec2(tx, badge.GetCenter().y - th * 0.5f), card.Max.x - Px(14.0f) - tx, 1.15f, col::kText,
                  info->name);
    constexpr Type kSize{Font::kUiRegular, 15};
    const float bottom_cy = card.Max.y - Px(30.0f);
    if (source) {
      LabelMid(kSize, card.Min.x + Px(18.0f), bottom_cy, ink::kWarmQuiet,
               Fmt(gt().gx_imported_kicker, SizeText(source->bytes, t_.decimal_separator)));
    }
    bool value = counts.On() == counts.Total() && counts.Total() > 0;
    const bool mixed = counts.On() > 0 && counts.On() < counts.Total();
    if (Toggle("##game_all", ImVec2(card.Max.x - Px(18.0f) - Px(52.0f), bottom_cy - Px(15.0f)), &value,
               character_import_ == nullptr, mixed, false)) {
      SetGameAllOn(import_game_, counts.On() < counts.Total());
    }
    // "WHAT IT BRINGS" and its parts.
    constexpr Type kLabel{Font::kMono, 13, 0.14f};
    float y = card.Max.y + Px(30.0f);
    LabelMid(kLabel, x + Px(8.0f), y + Px(8.0f), ink::kWarmNote, Upper(gt().gx_what_it_brings_short));
    y += Px(28.0f);
    // The parts are reachable with the D-pad (left from the rows, A shows one); LT / RT step through them.
    app_.side_ids_.clear();
    app_.side_active_id_ = 0;
    for (const PartRow& p : parts) {
      const ImRect r(ImVec2(x, y), ImVec2(x + w, y + Px(60.0f)));
      const bool can = usable(p);
      ImGui::PushID(p.part);
      const ItemState state = Item("##part", r, can);
      const ImGuiID part_id = ImGui::GetItemID();
      ImGui::PopID();
      if (can) app_.side_ids_.push_back(part_id);
      const bool on = import_part_ == p.part;
      if (on && can) app_.side_active_id_ = part_id;
      if (state.focused) FocusRow(r, 14.0f);
      if (on) {
        FillRect(r, Fade(col::kAccent, 0.16f), 14.0f);
      } else if (state.hovered) {
        FillRect(r, Hex(0xFFFFFF, 10), 14.0f);
      }
      const ImU32 color = !can ? ink::kWarmOff : on ? col::kAccent : state.hovered ? col::kText : ink::kWarmQuiet;
      DrawPartIcon(p.part, ImVec2(r.Min.x + Px(20.0f), r.GetCenter().y - Px(11.0f)), 22.0f, color);
      LabelMid(on ? Type{Font::kUiBold, 19} : Type{Font::kUiSemiBold, 19}, r.Min.x + Px(56.0f), r.GetCenter().y,
               !can ? ink::kWarmOff : on || state.hovered ? col::kText : ink::kWarmQuiet, p.name);
      const std::string count = !p.offered || p.total == 0 ? std::string(gt().gx_brings_none)
                                : p.part == kHighways && p.on == p.total ? std::string(gt().gx_on_word)
                                                                         : Fmt(gt().gx_count_of, p.on, p.total);
      const Type ct = can ? Type{Font::kUiSemiBold, 15} : Type{Font::kUiRegular, 14};
      LabelMid(ct, r.Max.x - Px(18.0f) - MeasureText(ct, count).x, r.GetCenter().y, can ? col::kText : ink::kWarmOff, count);
      if (state.pressed && can && !on) {
        import_part_ = p.part;
      }
      y += Px(66.0f);
    }
    constexpr Type kFoot{Font::kUiRegular, 15};
    DrawParagraph(kFoot, ImVec2(x + Px(8.0f), bottom - Px(24.0f)), w, 1.4f, ink::kWarmNote, gt().gx_changes_on_start);
    // LT and RT: the part before or after.
    if (!popup && !AnyRowEditing()) {
      const int step = ButtonPressed(PadButton::kLT) ? -1 : ButtonPressed(PadButton::kRT) ? 1 : 0;
      if (step) {
        int at = import_part_;
        for (int k = 0; k < kParts; ++k) {
          at = (at + step + kParts) % kParts;
          if (usable(parts[size_t(at)])) break;
        }
        if (at != import_part_) {
          import_part_ = at;
          RequestFocus(0);
        }
      }
    }
  }

  // --- The part's header: the game, its title, how much is on and a switch for all of it ---
  std::string& chosen = import_row_[import_part_];
  Chooser choose{chosen, mouse_moved};
  const PartRow& part = parts[size_t(import_part_)];
  constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
  constexpr Type kTitleType{Font::kTitle, 44, -0.02f};
  constexpr Type kIntro{Font::kUiRegular, 20};
  DrawLabel(kKicker, ImVec2(left, top), col::kAccent, Upper(info->name));
  float y = top + LineHeight(kKicker) + Px(10.0f);
  DrawLabel(kTitleType, ImVec2(left, y), col::kText, part.name, Px(44.0f * 1.1f));
  // "40 of 47 on" and the part's switch, on the title's line.
  bool part_all = false, part_all_on = false;
  {
    const char* format = import_part_ == kSongs ? gt().gx_on_songs : import_part_ == kCharacters ? gt().gx_on_looks
                         : import_part_ == kVenues ? gt().gx_on_venues : gt().gx_on_items;
    const std::string count = Fmt(format, part.on, part.total);
    const float cy = y + Px(44.0f * 1.1f) * 0.5f + Px(4.0f);
    bool value = part.on == part.total && part.total > 0;
    const bool mixed = part.on > 0 && part.on < part.total;
    const float tx = right - Px(52.0f);
    if (Toggle("##part_all", ImVec2(tx, cy - Px(15.0f)), &value, true, mixed, false)) {
      part_all = true;
      part_all_on = part.on < part.total;
    }
    constexpr Type kCount{Font::kUiRegular, 17};
    LabelMid(kCount, tx - Px(14.0f) - MeasureText(kCount, count).x, cy, ink::kWarm, count);
  }
  y += Px(44.0f * 1.1f + 6.0f);
  const char* intro = import_part_ == kCharacters ? gt().gx_characters_intro : import_part_ == kInstruments
                      ? gt().gx_instruments_intro : import_part_ == kVenues ? gt().gx_venues_intro
                      : import_part_ == kHighways ? gt().gx_highways_intro : nullptr;
  if (intro) y += DrawParagraph(kIntro, ImVec2(left, y), right - left, 1.4f, ink::kWarmQuiet, intro);
  y += Px(16.0f);

  // --- The rows ---
  std::vector<std::array<ImGuiID, 2>> nav;
  // The panel's subject, set by the part's rows.
  struct Subject {
    int kind = 0;  // 0 none, 1 a song, 2 the band, 3 the guests, 4 the kit, 5 a character, 6 a look, 7 an instrument,
                   // 8 a venue, 9 a highway, 10 the brightness
    const ImportedSong* song = nullptr;
    std::string character;  // a character's group, or a look's id
    std::vector<const ImportedLook*> looks;
    const ImportedLook* look = nullptr;
    const ImportedInstrument* instrument = nullptr;
    const ImportedVenue* venue = nullptr;
    std::string highway;
    size_t toggle = 0;  // 11: the game's switch for every imported venue
  } subject;
  const bool editing_any = AnyRowEditing();
  // A row with values (the band, the guests, the kit, the brightness): A starts its change, left and right step it.
  auto value_row = [&](const char* key, const ImRect& r, const std::string& title, const std::string& sub,
                       const std::vector<std::string>& values, int index, const std::function<void(int)>& apply) {
    ImGui::SetNextItemAllowOverlap();
    const ItemState state = Item(key, r);
    const ImGuiID id = ImGui::GetItemID();
    nav.push_back({id, id});
    choose(key, state, id);
    const bool on = chosen == key;
    const bool editing = RowEditing(id);
    if (state.pressed && PressedByNav()) SetRowEditing(editing ? 0 : id);
    int step = 0;
    if (g.NavId == id && g.NavMoveSubmitted) {
      if (g.NavMoveDir == ImGuiDir_Left || g.NavMoveDir == ImGuiDir_Right) {
        // Left, not changing the row: the side column's (SideColumnNav).
        if (editing) step = g.NavMoveDir == ImGuiDir_Left ? -1 : 1;
        if (editing || g.NavMoveDir == ImGuiDir_Right) ImGui::NavMoveRequestCancel();
      } else if (editing) {
        ImGui::NavMoveRequestCancel();
      }
    }
    if (state.focused) import_board_hints_ = 3;
    RowLook(r, on, state.hovered, editing, state.focused);
    const float cy = r.GetCenter().y;
    constexpr Type kValue{Font::kUiBold, 19};
    constexpr Type kArrow{Font::kUiBold, 22};
    float x = r.Max.x - Px(20.0f);
    const bool arrows = on && (editing || !g.NavCursorVisible);
    const ImU32 arrow_color = editing ? col::kAccent : Hex(0xFFFFFF, 150);
    if (arrows) {
      const float aw = MeasureText(kArrow, "\xE2\x80\xBA").x;
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      if (Item("##next", ImRect(ImVec2(x - aw - Px(6.0f), cy - Px(18.0f)), ImVec2(x + Px(6.0f), cy + Px(18.0f)))).pressed) {
        step = 1;
      }
      ImGui::PopItemFlag();
      LabelMid(kArrow, x - aw, cy - Px(1.0f), arrow_color, "\xE2\x80\xBA");
      x -= aw + Px(14.0f);
    }
    const std::string value = values.empty() ? std::string() : values[size_t(std::clamp(index, 0, int(values.size()) - 1))];
    x -= MeasureText(kValue, value).x;
    LabelMid(kValue, x, cy, col::kText, value);
    if (arrows) {
      const float aw = MeasureText(kArrow, "\xE2\x80\xB9").x;
      x -= Px(14.0f) + aw;
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      if (Item("##prev", ImRect(ImVec2(x - Px(6.0f), cy - Px(18.0f)), ImVec2(x + aw + Px(6.0f), cy + Px(18.0f)))).pressed) {
        step = -1;
      }
      ImGui::PopItemFlag();
      LabelMid(kArrow, x, cy - Px(1.0f), arrow_color, "\xE2\x80\xB9");
    }
    if (index != 0) {
      x -= Px(14.0f) + Px(8.0f);
      ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(x + Px(4.0f), cy), Px(4.0f), col::kAccent, 16);
    }
    constexpr Type kRowTitle{Font::kUiBold, 19};
    constexpr Type kSub{Font::kUiRegular, 15};
    const float tw = x - Px(20.0f) - (r.Min.x + Px(20.0f));
    LabelMid(kRowTitle, r.Min.x + Px(20.0f), cy - (sub.empty() ? 0.0f : Px(11.0f)), col::kText,
             Ellipsize(kRowTitle, title, tw));
    if (!sub.empty()) LabelMid(kSub, r.Min.x + Px(20.0f), cy + Px(13.0f), ink::kWarmQuiet, Ellipsize(kSub, sub, tw));
    if (step && !values.empty()) {
      const int count = int(values.size());
      apply((index + step + count) % count);
      changed = true;
    }
    return on;
  };
  // A row with a switch: A (or a click) switches it.
  auto switch_row = [&](const std::string& key, const ImRect& r, bool value, bool enabled = true) {
    const ItemState state = Item(key.c_str(), r, enabled);
    const ImGuiID id = ImGui::GetItemID();
    if (enabled) nav.push_back({id, id});
    choose(key, state, id);
    const bool on = chosen == key;
    RowLook(r, on, state.hovered, false, state.focused);
    DrawToggle(ImVec2(r.Max.x - Px(20.0f) - Px(52.0f), r.GetCenter().y - Px(15.0f)), value, enabled, false, state.hovered);
    if (state.focused) import_board_hints_ = 2;
    return std::pair<bool, bool>{on, state.pressed && enabled};
  };
  auto group_title = [&](float& gy, const std::string& name, const std::string& note, const std::string& count) {
    const float cy = gy + Px(16.0f);
    LabelMid(kGroupType, left + Px(20.0f), cy, ink::kWarmNote, Upper(name));
    if (!note.empty()) {
      LabelMid(kGroupNote, left + Px(20.0f) + MeasureText(kGroupType, Upper(name)).x + Px(12.0f), cy, ink::kWarmOff, note);
    }
    if (!count.empty()) {
      LabelMid(kGroupNote, right - Px(20.0f) - MeasureText(kGroupNote, count).x, cy, ink::kWarmNote, count);
    }
    gy += Px(40.0f);
  };

  float area_top = y;
  // The songs' search, above their table.
  std::vector<const ImportedSong*> songs;
  if (import_part_ == kSongs && source) {
    const ImRect field(ImVec2(left, y), ImVec2(right, y + Px(56.0f)));
    BoardField("##song_search", field, &import_search_, 64, gt().gx_search_songs);
    const ImGuiID field_id = ImGui::GetItemID();
    nav.push_back({field_id, field_id});
    if (g.NavId == field_id) import_board_hints_ = 4;
    const std::string search = Lower(import_search_);
    for (const ImportedSong& s : source->song_list) {
      if (search.empty() || Lower(s.title).find(search) != std::string::npos ||
          Lower(s.artist).find(search) != std::string::npos) {
        songs.push_back(&s);
      }
    }
    y = field.Max.y + Px(18.0f);
    // The table's heads.
    constexpr Type kHead{Font::kMono, 13, 0.14f};
    const float width = right - left;
    LabelMid(kHead, left + Px(20.0f), y + Px(8.0f), ink::kWarmNote, Upper(gt().gx_col_title));
    LabelMid(kHead, left + width * 0.41f, y + Px(8.0f), ink::kWarmNote, Upper(gt().gx_col_artist));
    LabelMid(kHead, left + width * 0.68f, y + Px(8.0f), ink::kWarmNote, Upper(gt().gx_col_year));
    LabelMid(kHead, left + width * 0.79f, y + Px(8.0f), ink::kWarmNote, Upper(gt().gx_col_length));
    y += Px(26.0f);
    area_top = y;
  } else if (import_part_ == kVenues) {
    area_top = y;
  }
  const ImRect area(ImVec2(left, area_top), ImVec2(right + Px(16.0f), bottom));
  BeginScroll("##import_game_rows", area);
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const float row_left = origin.x + Px(2.0f);
  const float row_right = origin.x + (right - left) - Px(2.0f);
  float ry = origin.y + Px(2.0f);
  std::vector<std::string> on_items;  // the part's switch for all: the ids it sets
  if (source && import_part_ == kSongs) {
    if (songs.empty()) {
      constexpr Type kEmpty{Font::kUiRegular, 18};
      const char* text = source->song_list.empty() ? gt().gx_no_songs : gt().gx_no_match;
      LabelMid(kEmpty, row_left + Px(20.0f), ry + Px(30.0f), ink::kWarmQuiet, text);
      ry += Px(60.0f);
    }
    const float width = row_right - row_left;
    for (const ImportedSong* s : songs) {
      const bool on_value = !Contains(own_.songs_off, s->dlc);
      const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(56.0f)));
      ImGui::PushID(s->dlc.c_str());
      const auto [on, pressed] = switch_row("song:" + s->dlc, r, on_value);
      ImGui::PopID();
      if (pressed) {
        SetOn(own_.songs_off, s->dlc, !on_value);
        changed = true;
      }
      if (on) {
        subject.kind = 1;
        subject.song = s;
      }
      const float cy = r.GetCenter().y;
      const ImU32 text = on_value ? (on ? col::kText : kRowText) : ink::kWarmOff;
      const Type title_type{on ? Font::kUiBold : Font::kUiSemiBold, 18};
      constexpr Type kArtist{Font::kUiRegular, 17};
      constexpr Type kMono{Font::kMono, 15};
      LabelMid(title_type, r.Min.x + Px(18.0f), cy, text, Ellipsize(title_type, s->title, width * 0.41f - Px(30.0f)));
      LabelMid(kArtist, row_left + width * 0.41f - Px(2.0f), cy, on_value ? ink::kWarm : ink::kWarmOff,
               Ellipsize(kArtist, s->artist, width * 0.27f - Px(16.0f)));
      LabelMid(kMono, row_left + width * 0.68f - Px(2.0f), cy, on_value ? ink::kWarm : ink::kWarmOff,
               s->year ? std::to_string(s->year) : std::string("-"));
      LabelMid(kMono, row_left + width * 0.79f - Px(2.0f), cy, on_value ? ink::kWarm : ink::kWarmOff, Duration(s->seconds));
      on_items.push_back(s->dlc);
      ry = r.Max.y + Px(2.0f);
    }
  } else if (source && import_part_ == kCharacters) {
    // In its songs: the band, its guests, its drummer's kit.
    const bool band = info->band_cvar && !info->band_looks.empty();
    const bool guests = info->guests_cvar && !info->guests_values.empty();
    const bool kit = info->kit_cvar && !info->kit_values.empty();
    if (band || guests || kit) {
      group_title(ry, gt().gx_in_its_songs, gt().gx_in_quickplay, "");
      // Who plays a song's band and guests, for every game (the game's own menu sets the same cvar).
      if (game::kAutoAssignCharactersCvar && (band || guests)) {
        static constexpr const char* kWho[] = {"all", "bots", "off"};
        const std::vector<std::string> values = {gt().gx_who_all, gt().gx_who_bots, gt().gx_who_off};
        const std::string cvar = game::kAutoAssignCharactersCvar;
        const std::string current = own_.band_looks.count(cvar) ? own_.band_looks[cvar] : "all";
        int index = 0;
        for (int i = 0; i < 3; ++i) {
          if (current == kWho[i]) index = i;
        }
        const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(62.0f)));
        value_row("who", r, gt().gx_who_plays_row, gt().gx_who_plays_desc, values, index,
                  [&](int i) { own_.band_looks[cvar] = kWho[i]; });
        ry = r.Max.y + Px(4.0f);
      }
      if (band) {
        std::vector<std::string> values;
        for (const char* look : info->band_looks) {
          const std::string_view v = look;
          values.push_back(v == "off" ? gt().characters_band_off : v == "normal" ? gt().characters_band_normal
                           : v == "alternate" ? gt().characters_band_young : gt().characters_zombie);
        }
        const std::string current = own_.band_looks[info->band_cvar];
        int index = 0;
        for (size_t i = 0; i < info->band_looks.size(); ++i) {
          if (current == info->band_looks[i]) index = int(i);
        }
        const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(62.0f)));
        const std::string cvar = info->band_cvar;
        if (value_row("band", r, gt().characters_band, Fmt(gt().gx_band_row_desc, BandName(*info)), values, index,
                      [&](int i) { own_.band_looks[cvar] = info->band_looks[size_t(i)]; })) {
          subject.kind = 2;
        }
        ry = r.Max.y + Px(4.0f);
      }
      if (guests) {
        const std::string cvar = info->guests_cvar;
        const bool on_value = own_.band_looks[cvar] == "on";
        const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(62.0f)));
        const auto [on, pressed] = switch_row("guests", r, on_value);
        if (pressed) {
          own_.band_looks[cvar] = on_value ? "off" : "on";
          changed = true;
        }
        if (on) subject.kind = 3;
        LabelMid(Type{Font::kUiBold, 19}, r.Min.x + Px(20.0f), r.GetCenter().y - Px(11.0f), col::kText, gt().gx_guests_row);
        LabelMid(Type{Font::kUiRegular, 15}, r.Min.x + Px(20.0f), r.GetCenter().y + Px(13.0f), ink::kWarmQuiet,
                 Ellipsize(Type{Font::kUiRegular, 15}, gt().characters_guests_hint, r.GetWidth() - Px(120.0f)));
        ry = r.Max.y + Px(4.0f);
      }
      if (kit) {
        std::vector<std::string> values;
        for (const char* v : info->kit_values) values.push_back(Fmt(gt().characters_kit_value, std::string(v)));
        const std::string current = own_.band_looks[info->kit_cvar];
        int index = 0;
        for (size_t i = 0; i < info->kit_values.size(); ++i) {
          if (current == info->kit_values[i]) index = int(i);
        }
        const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(62.0f)));
        const std::string cvar = info->kit_cvar;
        if (value_row("kit", r, gt().characters_kit, gt().characters_kit_hint, values, index,
                      [&](int i) { own_.band_looks[cvar] = info->kit_values[size_t(i)]; })) {
          subject.kind = 4;
        }
        ry = r.Max.y + Px(4.0f);
      }
      ry += Px(14.0f);
    }
    // Its characters, each folding open on its looks.
    std::vector<std::pair<std::string, std::vector<const ImportedLook*>>> characters;
    for (const ImportedLook& look : source->looks) {
      if (look.id.empty()) continue;
      auto it = std::find_if(characters.begin(), characters.end(), [&](const auto& c) { return c.first == look.group; });
      if (it == characters.end()) {
        characters.push_back({look.group, {}});
        it = std::prev(characters.end());
      }
      it->second.push_back(&look);
      on_items.push_back(look.id);
    }
    group_title(ry, gt().gx_characters_looks, "", Fmt(gt().gx_count_of, counts.looks_on, counts.looks));
    for (const auto& [group, looks] : characters) {
      const std::string fold_key = "character:" + group;
      const bool open = row_group_open_.count(fold_key) && row_group_open_[fold_key];
      int on_count = 0;
      for (const ImportedLook* l : looks) on_count += Contains(own_.imported_off, l->id) ? 0 : 1;
      const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(58.0f)));
      ImGui::PushID(fold_key.c_str());
      ImGui::SetNextItemAllowOverlap();
      const ItemState state = Item("##character", r);
      const ImGuiID id = ImGui::GetItemID();
      nav.push_back({id, id});
      choose(fold_key, state, id);
      const bool on = chosen == fold_key;
      RowLook(r, on, state.hovered, false, state.focused);
      if (state.focused) import_board_hints_ = 5;
      if (state.pressed) row_group_open_[fold_key] = !open;
      bool all = on_count == int(looks.size());
      const bool mixed = on_count > 0 && !all;
      const float tgx = r.Max.x - Px(20.0f) - Px(52.0f);
      const bool flip = Toggle("##all", ImVec2(tgx, r.GetCenter().y - Px(15.0f)), &all, true, mixed, false) ||
                        (state.focused && !popup && ButtonPressed(PadButton::kX));
      if (flip) {
        const bool to = on_count < int(looks.size());
        for (const ImportedLook* l : looks) SetOn(own_.imported_off, l->id, to);
        changed = true;
      }
      ImGui::PopID();
      if (on) {
        subject.kind = 5;
        subject.character = looks.front()->group_name.empty() ? group : looks.front()->group_name;
        subject.looks = looks;
      }
      DrawIcon(open ? Icon::kChevronDown : Icon::kChevronRight, ImVec2(r.Min.x + Px(16.0f), r.GetCenter().y - Px(10.0f)),
               20.0f, ink::kWarm, 2.0f);
      const std::string looks_text = Fmt(gt().gx_count_looks, int(looks.size()));
      constexpr Type kCount{Font::kUiRegular, 15};
      LabelMid(kCount, tgx - Px(16.0f) - MeasureText(kCount, looks_text).x, r.GetCenter().y, ink::kWarmQuiet, looks_text);
      const Type name_type{on ? Font::kUiBold : Font::kUiSemiBold, 19};
      LabelMid(name_type, r.Min.x + Px(50.0f), r.GetCenter().y, on_count ? col::kText : ink::kWarmOff,
               Ellipsize(name_type, looks.front()->group_name.empty() ? group : looks.front()->group_name,
                         tgx - Px(120.0f) - r.Min.x));
      ry = r.Max.y + Px(2.0f);
      if (open) {
        for (const ImportedLook* l : looks) {
          const bool on_value = !Contains(own_.imported_off, l->id);
          const ImRect lr(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(52.0f)));
          ImGui::PushID(l->id.c_str());
          const auto [lon, pressed] = switch_row("look:" + l->id, lr, on_value);
          ImGui::PopID();
          if (pressed) {
            SetOn(own_.imported_off, l->id, !on_value);
            changed = true;
          }
          if (lon) {
            subject.kind = 6;
            subject.look = l;
          }
          constexpr Type kMark{Font::kMono, 18};
          LabelMid(kMark, lr.Min.x + Px(50.0f), lr.GetCenter().y, kChildMark, "\xE2\x94\x94");
          const Type type{lon ? Font::kUiBold : Font::kUiSemiBold, 18};
          LabelMid(type, lr.Min.x + Px(76.0f), lr.GetCenter().y, on_value ? col::kText : ink::kWarmOff,
                   Ellipsize(type, l->variant.empty() ? l->id : l->variant, lr.GetWidth() - Px(180.0f)));
          ry = lr.Max.y + Px(2.0f);
        }
      }
    }
  } else if (source && import_part_ == kInstruments) {
    for (int bass = 0; bass < 2; ++bass) {
      std::vector<const ImportedInstrument*> list;
      for (const ImportedInstrument& i : source->instruments) {
        if (i.bass == bool(bass)) list.push_back(&i);
      }
      if (list.empty()) continue;
      int on_count = 0;
      for (const ImportedInstrument* i : list) on_count += Contains(own_.instruments_off, i->id) ? 0 : 1;
      // The group's heads and its switch.
      {
        const float cy = ry + Px(20.0f);
        const std::string name = Upper(bass ? gt().gx_basses : gt().gx_guitars);
        LabelMid(kGroupType, row_left + Px(18.0f), cy, ink::kWarmNote, name);
        const float tgx = row_right - Px(20.0f) - Px(52.0f);
        bool all = on_count == int(list.size());
        if (Toggle(bass ? "##basses" : "##guitars", ImVec2(tgx, cy - Px(15.0f)), &all, true,
                   on_count > 0 && on_count < int(list.size()), false)) {
          const bool to = on_count < int(list.size());
          for (const ImportedInstrument* i : list) SetOn(own_.instruments_off, i->id, to);
          changed = true;
        }
        const std::string count = Fmt(gt().gx_count_of, on_count, int(list.size()));
        LabelMid(kGroupNote, tgx - Px(14.0f) - MeasureText(kGroupNote, count).x, cy, ink::kWarmNote, count);
        ry += Px(48.0f);
      }
      for (const ImportedInstrument* i : list) {
        const bool on_value = !Contains(own_.instruments_off, i->id);
        const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(52.0f)));
        ImGui::PushID(i->id.c_str());
        const auto [on, pressed] = switch_row("instrument:" + i->id, r, on_value);
        ImGui::PopID();
        if (pressed) {
          SetOn(own_.instruments_off, i->id, !on_value);
          changed = true;
        }
        if (on) {
          subject.kind = 7;
          subject.instrument = i;
        }
        const Type type{on ? Font::kUiBold : Font::kUiSemiBold, 18};
        LabelMid(type, r.Min.x + Px(18.0f), r.GetCenter().y, on_value ? col::kText : ink::kWarmOff,
                 Ellipsize(type, i->name, r.GetWidth() - Px(120.0f)));
        on_items.push_back(i->id);
        ry = r.Max.y + Px(2.0f);
      }
      ry += Px(16.0f);
    }
  } else if (source && import_part_ == kVenues) {
    // What applies to every imported venue (game::ToggleGroup::kImportedVenues: the encore's animation), where this
    // game has a venue with an encore stage.
    const bool any_encore = std::any_of(source->venues.begin(), source->venues.end(), [](const ImportedVenue& v) { return v.encore; });
    for (size_t t = 0; any_encore && t < game::kToggles.size(); ++t) {
      if (game::kToggles[t].group != game::ToggleGroup::kImportedVenues) continue;
      const game::GameTexts& texts = game::GameTextsFor(language_);
      const bool on_value = settings_.o.toggles[t];
      const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(62.0f)));
      const auto [on, pressed] = switch_row(std::string("venues_all:") + game::kToggles[t].cvar, r, on_value);
      if (pressed) {
        settings_.o.toggles[t] = !on_value;
        changed = true;
      }
      if (on) {
        subject.kind = 11;
        subject.toggle = t;
      }
      LabelMid(Type{Font::kUiBold, 19}, r.Min.x + Px(20.0f), r.GetCenter().y - Px(11.0f), col::kText, texts.toggles[t * 2]);
      LabelMid(Type{Font::kUiRegular, 15}, r.Min.x + Px(20.0f), r.GetCenter().y + Px(13.0f), ink::kWarmQuiet,
               Ellipsize(Type{Font::kUiRegular, 15}, texts.toggles[t * 2 + 1], r.GetWidth() - Px(120.0f)));
      ry = r.Max.y + Px(4.0f);
    }
    // Its venues' brightness (the game's imported_venue_brightness_<game>), above them.
    if (info->venue_brightness_cvar) {
      const std::string cvar = info->venue_brightness_cvar;
      const auto it = own_.venue_brightness.find(cvar);
      const int current = it != own_.venue_brightness.end() ? it->second : 100;
      std::vector<std::string> values;
      int index = 0;
      for (size_t i = 0; i < std::size(kVenueBrightness); ++i) {
        values.push_back(std::to_string(kVenueBrightness[i]) + " %");
        if (kVenueBrightness[i] == current) index = int(i);
      }
      // Its default (100 %) first in the dot's sense: the dot marks another value.
      const int default_index = int(std::find(std::begin(kVenueBrightness), std::end(kVenueBrightness), 100) -
                                    std::begin(kVenueBrightness));
      const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(62.0f)));
      std::vector<std::string> shifted;
      // value_row's dot marks index != 0: rotate so that 100 % is index 0.
      for (size_t i = 0; i < values.size(); ++i) shifted.push_back(values[(i + size_t(default_index)) % values.size()]);
      const int shifted_index = (index - default_index + int(values.size())) % int(values.size());
      if (value_row("brightness", r, gt().venues_brightness, gt().venues_brightness_sub, shifted, shifted_index,
                    [&](int i) {
                      own_.venue_brightness[cvar] = kVenueBrightness[(size_t(i) + size_t(default_index)) % values.size()];
                    })) {
        subject.kind = 10;
      }
      ry = r.Max.y + Px(16.0f);
    }
    // The table's heads.
    const float encore_x = row_right - Px(20.0f) - Px(52.0f) - Px(150.0f);
    {
      constexpr Type kHead{Font::kMono, 13, 0.14f};
      const float cy = ry + Px(10.0f);
      LabelMid(kHead, row_left + Px(20.0f), cy, ink::kWarmNote, Upper(gt().gx_col_venue));
      LabelMid(kHead, encore_x + Px(26.0f) - MeasureText(kHead, Upper(gt().gx_col_encore)).x * 0.5f, cy, ink::kWarmNote,
               Upper(gt().gx_col_encore));
      const float active_x = row_right - Px(20.0f) - Px(26.0f);
      LabelMid(kHead, active_x - MeasureText(kHead, Upper(gt().gx_col_active)).x * 0.5f, cy, ink::kWarmNote,
               Upper(gt().gx_col_active));
      ry += Px(30.0f);
    }
    for (const ImportedVenue& v : source->venues) {
      const bool active = !Contains(own_.venues_off, v.id);
      const bool encore = !Contains(own_.encores_off, v.id);
      const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(56.0f)));
      ImGui::PushID(v.id.c_str());
      ImGui::SetNextItemAllowOverlap();
      const ItemState state = Item("##venue", r);
      const ImGuiID id = ImGui::GetItemID();
      nav.push_back({id, id});
      const std::string key = "venue:" + v.id;
      choose(key, state, id);
      const bool on = chosen == key;
      RowLook(r, on, state.hovered, false, state.focused);
      if (state.focused) import_board_hints_ = 6;
      // Left and right: the encore's switch or the venue's.
      if (g.NavId == id && g.NavMoveSubmitted && (g.NavMoveDir == ImGuiDir_Left || g.NavMoveDir == ImGuiDir_Right)) {
        // Left from the encore's switch (or a venue without one) leaves for the side column (SideColumnNav).
        const bool leave = g.NavMoveDir == ImGuiDir_Left && (!v.encore || import_venue_column_ == 1);
        if (v.encore) import_venue_column_ = g.NavMoveDir == ImGuiDir_Left ? 1 : 0;
        if (!leave) ImGui::NavMoveRequestCancel();
      }
      const int column = v.encore ? import_venue_column_ : 0;
      const ImVec2 active_pos(r.Max.x - Px(20.0f) - Px(52.0f), r.GetCenter().y - Px(15.0f));
      const ImVec2 encore_pos(encore_x, r.GetCenter().y - Px(15.0f));
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      const bool click_active = Item("##active", ImRect(active_pos, ImVec2(active_pos.x + Px(52.0f), active_pos.y + Px(30.0f)))).pressed;
      bool click_encore = false;
      if (v.encore) {
        click_encore = Item("##encore", ImRect(encore_pos, ImVec2(encore_pos.x + Px(52.0f), encore_pos.y + Px(30.0f)))).pressed;
      }
      ImGui::PopItemFlag();
      DrawToggle(active_pos, active);
      if (v.encore) {
        DrawToggle(encore_pos, encore && active, active);
      } else {
        constexpr Type kNone{Font::kUiRegular, 15};
        LabelMid(kNone, encore_pos.x + Px(26.0f) - MeasureText(kNone, gt().gx_no_encore).x * 0.5f, r.GetCenter().y,
                 ink::kWarmOff, gt().gx_no_encore);
      }
      // The controller's switch: a ring around it.
      if (on && g.NavCursorVisible && g.NavId == id) {
        const ImVec2 p = column == 1 ? encore_pos : active_pos;
        StrokeRect(ImRect(ImVec2(p.x - Px(4.0f), p.y - Px(4.0f)), ImVec2(p.x + Px(56.0f), p.y + Px(34.0f))),
                   Hex(0xFFFFFF, 220), 19.0f, 2.0f);
      }
      bool flip_active = click_active, flip_encore = click_encore && active;
      if (state.pressed && PressedByNav()) {
        if (column == 1 && active) flip_encore = true;
        else if (column == 0) flip_active = true;
      } else if (state.pressed && !click_active && !click_encore) {
        // A click on the row: its venue's switch.
        flip_active = true;
      }
      if (flip_active) {
        SetOn(own_.venues_off, v.id, !active);
        changed = true;
      }
      if (flip_encore) {
        SetOn(own_.encores_off, v.id, !encore);
        changed = true;
      }
      ImGui::PopID();
      if (on) {
        subject.kind = 8;
        subject.venue = &v;
      }
      const Type type{on ? Font::kUiBold : Font::kUiSemiBold, 18};
      LabelMid(type, r.Min.x + Px(20.0f), r.GetCenter().y, active ? col::kText : ink::kWarmOff,
               Ellipsize(type, v.name, encore_x - Px(20.0f) - (r.Min.x + Px(20.0f))));
      on_items.push_back(v.id);
      ry = r.Max.y + Px(2.0f);
    }
  } else if (source && import_part_ == kHighways) {
    if (!highway_pictures_) highway_pictures_ = std::make_unique<highway::Pictures>();
    highway_pictures_->Refresh(own_.highway_folder);
    highway_pictures_->Update();
    constexpr Type kHead{Font::kMono, 13, 0.14f};
    LabelMid(kHead, row_left + Px(6.0f), ry + Px(8.0f), ink::kWarmNote, Upper(gt().gx_pictures));
    ry += Px(30.0f);
    if (source->highway_names.empty()) {
      LabelMid(Type{Font::kUiRegular, 18}, row_left + Px(6.0f), ry + Px(20.0f), ink::kWarmQuiet, gt().gx_no_highways);
      ry += Px(50.0f);
    }
    constexpr int kColumns = 7;
    const float gap = Px(14.0f);
    const float tile_w = (row_right - row_left - gap * float(kColumns - 1)) / float(kColumns);
    const float tile_h = Px(262.0f);
    int i = 0;
    for (const std::string& name : source->highway_names) {
      const int column = i % kColumns, row = i / kColumns;
      const ImRect r(ImVec2(row_left + float(column) * (tile_w + gap), ry + float(row) * (tile_h + gap)),
                     ImVec2(row_left + float(column) * (tile_w + gap) + tile_w, ry + float(row) * (tile_h + gap) + tile_h));
      const bool on_value = !IsHighwayHidden(own_, name);
      ImGui::PushID(name.c_str());
      const ItemState state = Item("##tile", r);
      const ImGuiID id = ImGui::GetItemID();
      ImGui::PopID();
      nav.push_back({id, id});  // the page's first control (not a column: ImGui's own moves on the grid)
      const std::string key = "highway:" + name;
      choose(key, state, id);
      const bool on = chosen == key;
      if (state.focused) import_board_hints_ = 2;
      FillRect(r, Hex(0xFFFFFF, on ? 14 : 8), 16.0f);
      if (on && g.NavCursorVisible) {
        StrokeRect(r, Hex(0xFFFFFF, 220), 16.0f, 2.0f);
      } else if (on) {
        StrokeRect(r, Hex(0xFFFFFF, 50), 16.0f, 1.5f);
      }
      // Its picture, a strip as the highway's.
      const ImRect pic(ImVec2(r.GetCenter().x - Px(28.0f), r.Min.y + Px(14.0f)),
                       ImVec2(r.GetCenter().x + Px(28.0f), r.Min.y + Px(14.0f + 168.0f)));
      const int at = highway_pictures_->Find(name);
      const highway::Picture* picture = at >= 0 ? &highway_pictures_->List()[size_t(at)] : nullptr;
      if (picture && picture->thumbnail.id) {
        DrawRoundedTexture(picture->thumbnail.id, pic, 8.0f);
      } else {
        FillRect(pic, Hex(0xFFFFFF, 20), 8.0f);
      }
      if (!on_value) FillRect(pic, Hex(0x000000, 140), 8.0f);
      std::string label = name;
      if (const size_t dot = label.rfind('.'); dot != std::string::npos) label = label.substr(0, dot);
      if (const size_t dash = label.find(" - "); dash != std::string::npos) label = label.substr(dash + 3);
      constexpr Type kLabel{Font::kUiSemiBold, 15};
      const std::string shown = Ellipsize(kLabel, label, r.GetWidth() - Px(12.0f));
      LabelMid(kLabel, r.GetCenter().x - MeasureText(kLabel, shown).x * 0.5f, pic.Max.y + Px(20.0f),
               on_value ? col::kText : ink::kWarmOff, shown);
      DrawToggle(ImVec2(r.GetCenter().x - Px(26.0f), r.Max.y - Px(44.0f)), on_value, true, false, state.hovered);
      if (state.pressed) {
        SetOn(own_.highways_hidden, name, !on_value);
        changed = true;
      }
      if (on) {
        subject.kind = 9;
        subject.highway = name;
      }
      on_items.push_back(name);
      ++i;
    }
    ry += float((i + kColumns - 1) / kColumns) * (tile_h + gap);
  }
  ImGui::SetCursorScreenPos(origin);
  ImGui::Dummy(ImVec2(row_right - origin.x, ry - origin.y + Px(40.0f)));
  FadeScrollEnd(window, area);
  // The highways' tiles: the controller moves among them as on a grid (ImGui's own), the rows as a column.
  if (import_part_ != kHighways) ColumnNav(nav);
  EndScroll();
  // The part's switch: all of it on or off (X too, on a row of the part that has no group).
  const bool x_all = !popup && !editing_any && (import_board_hints_ == 2 || import_board_hints_ == 6) &&
                     ButtonPressed(PadButton::kX);
  if (part_all || x_all) {
    const bool to = part_all ? part_all_on : part.on < part.total;
    for (const std::string& item : on_items) {
      switch (import_part_) {
        case kSongs: SetOn(own_.songs_off, item, to); break;
        case kCharacters: SetOn(own_.imported_off, item, to); break;
        case kInstruments: SetOn(own_.instruments_off, item, to); break;
        case kVenues: SetOn(own_.venues_off, item, to); break;
        default: SetOn(own_.highways_hidden, item, to); break;
      }
    }
    changed = true;
  }
  if (choose.chosen_id) {
    page_focus_ = choose.chosen_id;
  } else if (!nav.empty()) {
    page_focus_ = nav.front()[0];
  }
  back_focus_ = 0;  // B: back to Import
  app_.SideColumnNav();

  // --- The panel: the chosen row ---
  ui::DrawPanel(panel, 24.0f);
  const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)),
                     ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(30.0f)));
  PanelWriter w{inner, inner.Min.y};
  const char* all_word = import_part_ == kSongs || import_part_ == kVenues ? gt().gx_all_songs : gt().gx_all_items;
  float keys_top = inner.Max.y;
  switch (subject.kind) {
    case 1: {
      const ImportedSong& s = *subject.song;
      const bool on = !Contains(own_.songs_off, s.dlc);
      keys_top = PanelKeys(inner, {{PadButton::kA, t_.hint_change}, {PadButton::kX, all_word}});
      w.Kicker(on ? gt().gx_song_on : gt().gx_song_off);
      w.Title(s.title, 34.0f);
      w.y -= Px(4.0f);
      w.Text(s.artist, ink::kWarm, 22.0f);
      // Its chips.
      {
        constexpr Type kChip{Font::kMonoBold, 12, 0.1f};
        float x = inner.Min.x;
        const float cy = w.y + Px(10.0f);
        if (s.mocap && HasMocap(import_game_)) {
          x += OutlineChip(kChip, x, cy, Upper(gt().gx_mocap_chip), 0, Hex(0x0A1A12), ink::kGreen) + Px(8.0f);
        }
        OutlineChip(kChip, x, cy, Upper(Fmt(gt().gx_from, std::string(info->name))), Hex(0xFFFFFF, 70), ink::kWarm);
        w.y += Px(42.0f);
      }
      w.Fact(gt().gx_col_year, s.year ? std::to_string(s.year) : std::string("-"));
      w.Fact(gt().gx_col_length, Duration(s.seconds));
      w.Fact(gt().gx_in_quickplay, on ? gt().gx_shown : gt().gx_hidden);
      w.y += Px(22.0f);
      w.Note(gt().gx_song_off_note, true, keys_top - Px(10.0f));
      if (info->band_cvar) w.Note(Fmt(gt().gx_band_from, BandName(*info)), false, keys_top - Px(10.0f));
      break;
    }
    case 2:
    case 4: {
      // The band (or the kit): its values with their lines, the chosen one marked.
      const bool band = subject.kind == 2;
      keys_top = PanelKeys(inner, {{PadButton::kA, t_.hint_change}});
      w.Kicker(gt().gx_in_its_songs);
      w.Title(band ? gt().characters_band : gt().characters_kit, 34.0f);
      w.Text(band ? Fmt(gt().gx_band_panel, BandName(*info)) : std::string(gt().characters_kit_hint), kPanelText, 19.0f);
      w.SmallCaps(std::string(t_.panel_options) + "  \xC2\xB7  " + t_.panel_to_change);
      const auto& keys = band ? info->band_looks : info->kit_values;
      const std::string current = own_.band_looks[band ? info->band_cvar : info->kit_cvar];
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      for (size_t i = 0; i < keys.size(); ++i) {
        const std::string_view v = keys[i];
        std::string name, line;
        if (band) {
          name = v == "off" ? gt().characters_band_off : v == "normal" ? gt().characters_band_normal
                 : v == "alternate" ? gt().characters_band_young : gt().characters_zombie;
          line = v == "off" ? gt().gx_band_off_desc : v == "normal" ? Fmt(gt().gx_band_normal_desc, BandName(*info))
                 : v == "alternate" ? Fmt(gt().gx_band_young_desc, BandName(*info)) : std::string(gt().gx_band_zombie_desc);
        } else {
          name = Fmt(gt().characters_kit_value, std::string(v));
        }
        const float h = line.empty() ? Px(50.0f) : Px(64.0f);
        if (w.y + h > keys_top - Px(10.0f)) break;
        const ImRect r(ImVec2(inner.Min.x, w.y), ImVec2(inner.Max.x, w.y + h));
        ImGui::PushID(int(i));
        const ItemState state = Item("##option", r);
        ImGui::PopID();
        const bool picked = current == v;
        if (picked) {
          FillRect(r, Hex(0xFFFFFF, 18), 12.0f);
        } else if (state.hovered) {
          FillRect(r, Hex(0xFFFFFF, 9), 12.0f);
        }
        const ImVec2 dot(r.Min.x + Px(26.0f), r.GetCenter().y);
        if (picked) {
          draw->AddCircle(dot, Px(7.0f), col::kAccent, 32, Px(6.0f));
        } else {
          draw->AddCircle(dot, Px(9.0f), Hex(0xF2EEE6, 89), 32, Px(2.0f));
        }
        const float tx = r.Min.x + Px(50.0f);
        LabelMid(Type{picked ? Font::kUiBold : Font::kUiSemiBold, 19}, tx,
                 r.GetCenter().y - (line.empty() ? 0.0f : Px(10.0f)), picked ? col::kText : ink::kWarm, name);
        if (!line.empty()) {
          LabelMid(Type{Font::kUiRegular, 15}, tx, r.GetCenter().y + Px(13.0f), ink::kWarmQuiet,
                   Ellipsize(Type{Font::kUiRegular, 15}, line, r.Max.x - Px(140.0f) - tx));
        }
        if (std::string_view(keys[i]) == (band ? DefaultBandLook(*info) : keys.front())) {
          constexpr Type kDefault{Font::kMono, 11, 0.1f};
          const std::string chip = Upper(t_.default_chip);
          const float cw = MeasureText(kDefault, chip).x + Px(18.0f);
          OutlineChip(kDefault, r.Max.x - Px(14.0f) - cw, r.GetCenter().y, chip, Hex(0xFFFFFF, 51), ink::kWarmQuiet, 0, 9.0f);
        }
        if (state.pressed && !picked) {
          own_.band_looks[band ? info->band_cvar : info->kit_cvar] = keys[i];
          changed = true;
        }
        w.y = r.Max.y + Px(6.0f);
      }
      ImGui::PopItemFlag();
      if (band && info->guests_cvar) {
        w.y += Px(10.0f);
        w.Note(gt().gx_guests_note, false, keys_top - Px(10.0f));
      }
      break;
    }
    case 3:
      keys_top = PanelKeys(inner, {{PadButton::kA, t_.hint_change}});
      w.Kicker(gt().gx_in_its_songs);
      w.Title(gt().gx_guests_row, 34.0f);
      w.Text(gt().characters_guests_hint, kPanelText, 19.0f);
      w.Note(gt().gx_guests_note, false, keys_top - Px(10.0f));
      break;
    case 5: {
      int on_count = 0;
      for (const ImportedLook* l : subject.looks) on_count += Contains(own_.imported_off, l->id) ? 0 : 1;
      keys_top = PanelKeys(inner, {{PadButton::kA, gt().gx_open}, {PadButton::kX, gt().gx_all_items}});
      w.Kicker(gt().gx_character_kicker);
      w.Title(subject.character, 34.0f);
      w.Text(Fmt(gt().gx_on_looks, on_count, int(subject.looks.size())), kPanelText, 19.0f);
      w.Note(gt().gx_look_off_note, true, keys_top - Px(10.0f));
      break;
    }
    case 6: {
      const ImportedLook& l = *subject.look;
      const bool on = !Contains(own_.imported_off, l.id);
      keys_top = PanelKeys(inner, {{PadButton::kA, t_.hint_change}, {PadButton::kX, all_word}});
      w.Kicker(std::string(gt().gx_look_kicker) + " \xC2\xB7 " + (l.group_name.empty() ? l.group : l.group_name));
      w.Title(l.variant.empty() ? l.id : l.variant, 34.0f);
      w.Text(on ? gt().gx_look_on_text : gt().gx_look_off_text, kPanelText, 19.0f);
      w.Note(gt().gx_look_off_note, true, keys_top - Px(10.0f));
      break;
    }
    case 7: {
      const ImportedInstrument& i = *subject.instrument;
      const bool on = !Contains(own_.instruments_off, i.id);
      keys_top = PanelKeys(inner, {{PadButton::kA, t_.hint_change}, {PadButton::kX, all_word}});
      w.Kicker(on ? gt().gx_instrument_on : gt().gx_instrument_off);
      w.Title(i.name, 34.0f);
      w.Text(on ? gt().gx_instrument_on_text : gt().gx_instrument_off_text, kPanelText, 19.0f);
      w.Fact(gt().gx_type, i.bass ? gt().instruments_bass : gt().instruments_guitar);
      w.Fact(gt().gx_comes_from, info->name);
      w.Fact(gt().gx_in_creator, on ? gt().gx_shown : gt().gx_hidden);
      w.y += Px(22.0f);
      w.Note(gt().gx_instrument_note, true, keys_top - Px(10.0f));
      break;
    }
    case 8: {
      const ImportedVenue& v = *subject.venue;
      const bool active = !Contains(own_.venues_off, v.id);
      const bool encore = !Contains(own_.encores_off, v.id);
      keys_top = PanelKeys(inner, {{PadButton::kA, t_.hint_change}, {PadButton::kX, all_word}});
      w.Kicker(v.encore ? std::string(gt().gx_venue_kicker) + " \xC2\xB7 " + gt().gx_venue_with_encore
                        : std::string(gt().gx_venue_kicker));
      w.Title(v.name, 34.0f);
      w.Text(active ? Fmt(gt().gx_venue_on_text, std::string(info->name)) : std::string(gt().gx_venue_off_text),
             kPanelText, 19.0f);
      if (v.encore) {
        w.SmallCaps(gt().gx_col_encore);
        // The encore's card: its title, what it does and its switch (the accent around it while the controller is on
        // the encore's switch).
        constexpr Type kCardTitle{Font::kUiBold, 19};
        constexpr Type kCardText{Font::kUiRegular, 15};
        const float text_w = inner.GetWidth() - Px(36.0f) - Px(70.0f);
        const std::string text = Fmt(gt().gx_encore_text, v.name);
        const float th = DrawParagraph(kCardText, ImVec2(0, 0), text_w, 1.4f, 0, text, false);
        const ImRect card(ImVec2(inner.Min.x, w.y), ImVec2(inner.Max.x, w.y + Px(18.0f) + LineHeight(kCardTitle) +
                                                                            Px(6.0f) + th + Px(18.0f)));
        const bool lit = import_venue_column_ == 1 && g.NavCursorVisible;
        FillRect(card, lit ? Fade(col::kAccent, 0.1f) : Hex(0xFFFFFF, 10), 14.0f);
        StrokeRect(card, lit ? col::kAccent : Hex(0xFFFFFF, 28), 14.0f, lit ? 2.0f : 1.0f);
        DrawLabel(kCardTitle, ImVec2(card.Min.x + Px(18.0f), card.Min.y + Px(16.0f)), col::kText, gt().gx_encore_title);
        DrawParagraph(kCardText, ImVec2(card.Min.x + Px(18.0f), card.Min.y + Px(18.0f) + LineHeight(kCardTitle) + Px(6.0f)),
                      text_w, 1.4f, ink::kWarm, text);
        const ImVec2 tp(card.Max.x - Px(18.0f) - Px(52.0f), card.GetCenter().y - Px(15.0f));
        bool value = encore && active;
        if (Toggle("##encore_panel", tp, &value, active, false, false)) {
          SetOn(own_.encores_off, v.id, !encore);
          changed = true;
        }
        w.y = card.Max.y + Px(16.0f);
      }
      w.Note(Fmt(gt().gx_encore_note, std::string(gt().gx_no_encore)), false, keys_top - Px(10.0f));
      break;
    }
    case 9: {
      const bool on = !IsHighwayHidden(own_, subject.highway);
      keys_top = PanelKeys(inner, {{PadButton::kA, t_.hint_change}, {PadButton::kX, all_word}});
      w.Kicker(on ? gt().gx_highway_on : gt().gx_highway_off);
      // Its picture beside its name.
      const ImRect pic(ImVec2(inner.Min.x, w.y), ImVec2(inner.Min.x + Px(64.0f), w.y + Px(200.0f)));
      const int at = highway_pictures_ ? highway_pictures_->Find(subject.highway) : -1;
      const highway::Picture* picture = at >= 0 ? &highway_pictures_->List()[size_t(at)] : nullptr;
      if (picture && picture->thumbnail.id) {
        DrawRoundedTexture(picture->thumbnail.id, pic, 8.0f);
      } else {
        FillRect(pic, Hex(0xFFFFFF, 20), 8.0f);
      }
      std::string label = subject.highway;
      if (const size_t dot = label.rfind('.'); dot != std::string::npos) label = label.substr(0, dot);
      if (const size_t dash = label.find(" - "); dash != std::string::npos) label = label.substr(dash + 3);
      constexpr Type kName{Font::kTitle, 30, -0.01f};
      const float tx = pic.Max.x + Px(20.0f);
      const float th = DrawParagraph(kName, ImVec2(0, 0), inner.Max.x - tx, 1.1f, 0, label, false);
      DrawParagraph(kName, ImVec2(tx, pic.GetCenter().y - th * 0.5f - Px(12.0f)), inner.Max.x - tx, 1.1f, col::kText, label);
      LabelMid(Type{Font::kUiRegular, 17}, tx, pic.GetCenter().y + th * 0.5f, ink::kWarm,
               Fmt(gt().gx_from, std::string(info->name)));
      w.y = pic.Max.y + Px(20.0f);
      w.Text(on ? gt().gx_highway_on_text : gt().gx_highway_off_text, kPanelText, 19.0f);
      w.SmallCaps(gt().gx_where_used);
      for (int step = 1; step <= 2; ++step) {
        const char* text = step == 1 ? gt().gx_highway_step1 : gt().gx_highway_step2;
        const float cy = w.y + Px(14.0f);
        draw->AddCircleFilled(ImVec2(inner.Min.x + Px(13.0f), cy), Px(13.0f), Fade(col::kAccent, 0.2f), 32);
        const std::string n = std::to_string(step);
        LabelMid(Type{Font::kUiBold, 14}, inner.Min.x + Px(13.0f) - MeasureText(Type{Font::kUiBold, 14}, n).x * 0.5f, cy,
                 col::kAccent, n);
        const float h = DrawParagraph(Type{Font::kUiRegular, 17}, ImVec2(inner.Min.x + Px(40.0f), w.y + Px(2.0f)),
                                      inner.GetWidth() - Px(40.0f), 1.35f, kRowText, text);
        w.y += std::max(Px(30.0f), h) + Px(10.0f);
      }
      w.y += Px(8.0f);
      w.Note(gt().gx_highway_note, true, keys_top - Px(10.0f));
      break;
    }
    case 11: {
      const game::GameTexts& texts = game::GameTextsFor(language_);
      keys_top = PanelKeys(inner, {{PadButton::kA, t_.hint_change}});
      w.Kicker(gt().import_kind_venues);
      w.Title(texts.toggles[subject.toggle * 2], 34.0f);
      w.Text(texts.toggle_help[subject.toggle] ? texts.toggle_help[subject.toggle] : texts.toggles[subject.toggle * 2 + 1],
             kPanelText, 19.0f);
      break;
    }
    case 10:
      keys_top = PanelKeys(inner, {{PadButton::kA, t_.hint_change}});
      w.Kicker(gt().import_kind_venues);
      w.Title(gt().venues_brightness, 34.0f);
      w.Text(gt().venues_brightness_help, kPanelText, 19.0f);
      break;
    default:
      w.Kicker(info->name);
      w.Title(part.name, 34.0f);
      if (intro) w.Text(intro, kPanelText, 19.0f);
      break;
  }
  (void)keys_top;

  // Y: the import's help.
  if (!popup && ButtonPressed(PadButton::kY)) {
    OpenInfo(t_.more_info, t_.gx_dlc_import, gt().import_help,
             {gt().import_help_kinds, gt().characters_help_sources, gt().characters_note});
  }
  if (changed) Changed();
}

void GuitarHero::CustomBoard(const ImRect& window) {
  import_board_hints_ = 0;
  const float top = window.Min.y + Px(kTop);
  const float bottom = window.Max.y - Px(kBottom);
  const float left = window.Min.x + Px(kListLeft);
  const float right = window.Max.x - Px(kMargin);
  constexpr Type kTitleType{Font::kTitle, 44, -0.02f};
  constexpr Type kIntro{Font::kUiRegular, 20};
  DrawLabel(kTitleType, ImVec2(left, top), col::kText, t_.gx_dlc_custom, Px(44.0f * 1.1f));
  float y = top + Px(44.0f * 1.1f + 8.0f);
  y += DrawParagraph(kIntro, ImVec2(left, y), right - left, 1.4f, ink::kWarmQuiet, gt().gx_custom_intro);
  y += Px(26.0f);
  // Two cards, coming soon.
  const float gap = Px(24.0f);
  const float w = (right - left - gap) * 0.5f;
  for (int i = 0; i < 2; ++i) {
    const ImRect card(ImVec2(left + float(i) * (w + gap), y), ImVec2(left + float(i) * (w + gap) + w, y + Px(220.0f)));
    // Both are pages: Characters (GHWT:DE's mods, the preview and the lists) and Songs (Clone Hero's and Rock Band's).
    {
      ImGui::PushID(i);
      const ItemState state = Item("##custom_card", card);
      ImGui::PopID();
      const ImGuiID id = ImGui::GetItemID();
      if (i == 0) page_focus_ = id;
      FillRect(card, Hex(0xFFFFFF, state.hovered || state.focused ? 13 : 8), 20.0f);
      if (state.focused) {
        StrokeRect(card, Hex(0xFFFFFF, 220), 20.0f, 2.0f);
      } else {
        StrokeRect(card, Hex(0xFFFFFF, state.hovered ? 60 : 30), 20.0f);
      }
      if (state.pressed) Navigate(i == 0 ? Page::kDlcCustomCharacters : Page::kDlcCustomSongs, PressedByNav());
    }
    DrawPartIcon(i == 0 ? kCharacters : kSongs, ImVec2(card.Min.x + Px(30.0f), card.Min.y + Px(30.0f)), 32.0f, ink::kWarm);
    constexpr Type kName{Font::kUiBold, 24};
    constexpr Type kText{Font::kUiRegular, 18};
    DrawLabel(kName, ImVec2(card.Min.x + Px(30.0f), card.Min.y + Px(82.0f)), col::kText,
              i == 0 ? gt().gx_custom_characters : gt().gx_custom_songs);
    DrawParagraph(kText, ImVec2(card.Min.x + Px(30.0f), card.Min.y + Px(82.0f) + LineHeight(kName) + Px(8.0f)),
                  w - Px(60.0f), 1.4f, ink::kWarmQuiet, i == 0 ? gt().gx_custom_characters_text : gt().gx_custom_songs_text);
    DrawIcon(Icon::kChevronRight, ImVec2(card.Max.x - Px(24.0f) - Px(24.0f), card.Min.y + Px(36.0f)), 24.0f, ink::kWarm, 2.0f);
  }
  (void)bottom;
}

}  // namespace launcher
