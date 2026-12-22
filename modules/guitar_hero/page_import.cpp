// The Mods tab's Import section (GHWoRRecomp 2026-12-02, Gustavo's plan; game::kCharacterImport), in the category's
// place: Import all ticked at the top, then a row for each source game but GH III (left out for now, his word): its
// files found through the profile store or not, what it has imported, is importing or is waiting for, and its
// buttons (Choose… a disc image or a game folder's default.xex, Import or Import again, Delete, Cancel while it
// imports); under it a tick for each kind it offers, all ticked at first: Characters, its Instruments (GH Van
// Halen's guitars and basses), its Venues (GH5's and Band Hero's, venue_import.h) and its Highways (GH Metallica's and
// GH Van Halen's, pictures of Mods > Highway's gallery, highway_import.h). What an import brought is switched on
// and off in Characters, Instruments and Stage. The import itself is page_characters.cpp's (one at a time; Import all
// queues the others). The note at the foot is page_settings.cpp's.

#include <algorithm>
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
#include "venue_import.h"

namespace launcher {

using namespace ui;

namespace {

// The kinds a source game offers, in the ticks' order: what each is called in the ticks' keys, whether it can be
// imported now.
struct Kind {
  const char* key;
  bool ready;
};
// GH Van Halen's, GH Metallica's, GH Smash Hits' (its licensed guitars), GH5's and Band Hero's (their guests' guitars
// and basses).
bool HasInstruments(SourceGame game) {
  return game == SourceGame::kGhvh || game == SourceGame::kGhm || game == SourceGame::kGhsh || game == SourceGame::kGh5 ||
         game == SourceGame::kBh;
}
std::vector<Kind> KindsOf(SourceGame game) {
  std::vector<Kind> kinds;
  kinds.push_back({"characters", true});
  if (HasInstruments(game)) kinds.push_back({"instruments", true});
  // GH5's, Band Hero's, GH Metallica's, GH Van Halen's, GH Smash Hits'
  if (VenueCount(game)) kinds.push_back({"venues", true});
  // GH Metallica's, GH Van Halen's and GH Smash Hits' highways, as pictures for Mods > Highway's gallery (highway_import.h); GH5's
  // and Band Hero's only highway is Warriors of Rock's own.
  if (HighwayCount(game) && game::kHighwayPreview && game::kHighwayGallery.folder_cvar) {
    kinds.push_back({"highways", true});
  }
  if (SongCount(game)) kinds.push_back({"songs", true});  // the games with songs (song_import.h's sources)
  return kinds;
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

}  // namespace

bool GuitarHero::ImportTicked(SourceGame game, const char* kind) {
  for (const SourceGameInfo& info : SourceGames()) {
    if (info.game == game) return !import_unticked_[std::string(info.id) + "/" + kind];
  }
  return false;
}

void GuitarHero::StartImport(SourceGame game, const std::filesystem::path& source) {
  ImportWhat what;
  what.characters = ImportTicked(game, "characters");
  what.instruments = HasInstruments(game) && ImportTicked(game, "instruments");
  what.venues = VenueCount(game) && ImportTicked(game, "venues");
  what.highways = HighwayCount(game) && game::kHighwayPreview && game::kHighwayGallery.folder_cvar &&
                  ImportTicked(game, "highways") && !own_.highway_folder.empty();
  if (what.highways) what.highway_folder = highway::PathFromUtf8(own_.highway_folder);
  what.songs = SongCount(game) && ImportTicked(game, "songs");
  if (what.songs) what.songs_folder = DlcFolder(exe_dir_);
  if (!what.characters && !what.instruments && !what.venues && !what.highways && !what.songs) return;
  StartCharacterImport(game, source, what);
}

void GuitarHero::ImportCategory(const ImRect& rect) {
  ImGuiContext& g = *GImGui;
  import_focus_kind_ = 0;
  // Play's offer to import is done with once this section has been seen.
  if (!own_.import_offer_seen) {
    own_.import_offer_seen = true;
    Changed();
  }
  if (!character_sources_ && !character_scan_.valid()) ReadCharacterSources();
  if (!mod_packs_read_) ReadModPacks();
  const float x = rect.Min.x;
  const float right = rect.Max.x;
  const float width = rect.GetWidth();
  constexpr Type kTitle{Font::kSemiBold, 18};
  constexpr Type kSmall{Font::kRegular, 14};
  constexpr Type kKind{Font::kMedium, 15};
  const float indent = Px(48.0f);
  std::vector<std::array<ImGuiID, 2>> ids;
  ImGuiID first_id = 0;
  const bool importing = character_import_ != nullptr;
  const ButtonSpec primary{ButtonKind::kPrimary, Type{Font::kSemiBold, 15}, 40, 16, 10};
  const ButtonSpec ghost{ButtonKind::kGhost, Type{Font::kSemiBold, 15}, 40, 16, 10};
  const ButtonSpec danger{ButtonKind::kDanger, Type{Font::kSemiBold, 15}, 40, 14, 10, Icon::kTrash, 16, 2.0f};

  auto source_of = [&](SourceGame game) -> const CharacterSource* {
    if (!character_sources_) return nullptr;
    for (const CharacterSource& s : *character_sources_) {
      if (s.game == game) return &s;
    }
    return nullptr;
  };
  auto queued = [&](SourceGame game) {
    return std::find(import_queue_.begin(), import_queue_.end(), game) != import_queue_.end();
  };
  auto anything_ticked = [&](SourceGame game) {
    for (const Kind& k : KindsOf(game)) {
      if (k.ready && ImportTicked(game, k.key)) return true;
    }
    return false;
  };

  // What the frame asks for, done after it.
  std::optional<SourceGame> import_found, browse, remove;
  bool cancel = false, import_all = false;
  std::optional<std::string> tick_flipped;

  // Import all ticked, at the top right: every found game with a kind ticked, one after another.
  bool any_to_import = false;
  for (const SourceGameInfo& info : SourceGames()) {
    if (info.game == SourceGame::kGh3 || info.game == SourceGame::kGhwtde) continue;
    const CharacterSource* s = source_of(info.game);
    if (s && !s->found.empty() && anything_ticked(info.game)) any_to_import = true;
  }
  ImRect area(ImVec2(x, rect.Min.y + Px(12.0f)), ImVec2(right + Px(16.0f), rect.Max.y));
  BeginScroll("##import", area);
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  float row_y = origin.y;
  // Inside the list, its first row (the controller's up and down go through the list's rows).
  {
    const float all_width = ButtonWidth(primary, gt().import_all);
    const bool all_enabled = any_to_import && !importing && import_queue_.empty();
    if (Button("##import_all", ImVec2(origin.x + width - Px(16.0f) - all_width, row_y), primary, gt().import_all,
               all_enabled)) {
      import_all = true;
    }
    if (all_enabled) {
      ids.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
      first_id = ImGui::GetItemID();
    }
    row_y += Px(40.0f) + Px(8.0f);
  }
  for (const SourceGameInfo& info : SourceGames()) {
    if (info.game == SourceGame::kGh3) continue;  // not for now (Gustavo, 2026-12-02)
    if (info.game == SourceGame::kGhwtde) continue;  // Custom > Characters (GHWoRRecomp 2026-12-10)
    const CharacterSource* source = source_of(info.game);
    const bool this_importing = importing && character_import_->game == info.game;
    const bool this_queued = queued(info.game);
    const bool imported = source && source->imported;
    const bool found = source && !source->found.empty();
    const bool ticked = anything_ticked(info.game);
    ImGui::PushID(info.id);

    // The game's row: its icon, name and state, its buttons at the right.
    const float text_height = LineHeight(kTitle) + Px(2.0f) + LineHeight(kSmall);
    const float row_height = Px(16.0f) * 2.0f + text_height + (this_importing ? Px(12.0f) : 0.0f);
    ImRect header(ImVec2(origin.x, row_y), ImVec2(origin.x + width, row_y + row_height));
    const float center_y = header.Min.y + Px(16.0f) + text_height * 0.5f;
    struct Control {
      enum Kind { kCancel, kDelete, kImport, kChoose } kind;
      const ButtonSpec* spec;
      const char* label;
      float x;
      bool enabled;
    };
    std::vector<Control> controls;
    float control_x = header.Max.x - Px(16.0f);
    auto place = [&](Control::Kind kind, const ButtonSpec* spec, const char* label, bool enabled) {
      control_x -= ButtonWidth(*spec, label);
      controls.push_back({kind, spec, label, control_x, enabled});
      control_x -= Px(12.0f);
    };
    const bool idle = !importing && import_queue_.empty();
    if (this_importing) {
      place(Control::kCancel, &ghost, t_.cancel, true);
    } else if (source) {
      if (imported) place(Control::kDelete, &danger, t_.mod_packs_remove, idle);
      if (found) {
        place(Control::kImport, imported ? &ghost : &primary,
              imported ? gt().characters_import_again : gt().characters_import, idle && ticked);
      }
      place(Control::kChoose, found || imported ? &ghost : &primary, gt().characters_choose, idle && ticked);
    }
    ImGuiID row_first = 0, row_last = 0;
    for (auto it = controls.rbegin(); it != controls.rend(); ++it) {
      const Control& c = *it;
      const char* button_id = c.kind == Control::kCancel   ? "##cancel"
                              : c.kind == Control::kDelete ? "##delete"
                              : c.kind == Control::kImport ? "##import"
                                                           : "##choose";
      if (Button(button_id, ImVec2(c.x, center_y - Px(20.0f)), *c.spec, c.label, c.enabled)) {
        if (c.kind == Control::kCancel) cancel = true;
        if (c.kind == Control::kDelete) remove = info.game;
        if (c.kind == Control::kImport) import_found = info.game;
        if (c.kind == Control::kChoose) browse = info.game;
      }
      if (c.enabled) {
        if (!row_first) row_first = ImGui::GetItemID();
        row_last = ImGui::GetItemID();
      }
    }
    if (row_first) {
      ids.push_back({row_first, row_last});
      if (!first_id) first_id = row_first;
    }
    // Its icon (a spinner while it is read or imports), name and state.
    const float name_x = header.Min.x + Px(16.0f) + Px(20.0f) + Px(12.0f);
    const float text_width = std::max(Px(60.0f), control_x - Px(8.0f) - name_x);
    const float ty = header.Min.y + Px(16.0f);
    if (!source || this_importing) {
      ImDrawList* draw = ImGui::GetWindowDrawList();
      ImVec2 c(header.Min.x + Px(16.0f) + Px(10.0f), center_y);
      const float start = float(ImGui::GetTime()) * 5.0f;
      draw->PathArcTo(c, Px(8.0f), start, start + 4.7f, 32);
      draw->PathStroke(col::kAccent, ImDrawFlags_None, Px(2.2f));
    } else {
      DrawIcon(Icon::kGuitar, ImVec2(header.Min.x + Px(16.0f), center_y - Px(10.0f)), 20.0f,
               found || imported ? col::kTextMuted : col::kTextDim, 1.9f);
    }
    DrawLabel(kTitle, ImVec2(name_x, ty), found || imported ? col::kText : col::kTextSoft,
              Ellipsize(kTitle, info.name, text_width));
    std::string sub;
    ImU32 sub_color = col::kTextDim;
    char text[512];
    if (this_importing) {
      std::snprintf(text, sizeof(text), gt().characters_importing, int(character_import_->done),
                    int(character_import_->total));
      sub = text;
      sub_color = col::kTextMuted;
    } else if (this_queued) {
      sub = gt().import_queued;
      sub_color = col::kTextMuted;
    } else if (!characters_notice_.empty() && characters_notice_game_ == info.game) {
      sub = characters_notice_;
      sub_color = characters_notice_error_ ? col::kError : col::kSuccess;
    } else if (!source) {
      sub = "\xE2\x80\xA6";
    } else if (imported) {
      // What its pack holds: "21 characters · 12 instruments · 13 venues · 77 MB".
      sub.clear();
      auto count = [&](const char* format, size_t n) {
        if (!n) return;
        std::snprintf(text, sizeof(text), format, int(n));
        sub += (sub.empty() ? "" : " \xC2\xB7 ") + std::string(text);
      };
      count(gt().import_count_characters, source->looks.size());
      count(gt().import_count_instruments, source->instruments.size());
      count(gt().import_count_venues, source->own_venues);
      count(gt().import_count_highways, source->own_highways);
      count(gt().import_count_songs, source->songs);
      sub += (sub.empty() ? "" : " \xC2\xB7 ") + SizeText(source->bytes, t_.decimal_separator);
      sub_color = col::kTextMuted;
    } else if (!ticked) {
      sub = gt().import_nothing_ticked;
    } else if (found) {
      std::snprintf(text, sizeof(text), gt().characters_found, source->found_name.c_str());
      sub = text;
    } else {
      sub = info.game == SourceGame::kGhwtde ? gt().characters_ghwtde_choose : gt().characters_not_found;
    }
    DrawLabel(kSmall, ImVec2(name_x, ty + LineHeight(kTitle) + Px(2.0f)), sub_color, Ellipsize(kSmall, sub, text_width));
    if (this_importing) {
      const float bar_y = ty + text_height + Px(8.0f);
      const int total = character_import_->total;
      Progress(ImRect(ImVec2(name_x, bar_y), ImVec2(header.Max.x - Px(16.0f), bar_y + Px(4.0f))),
               total ? float(character_import_->done) / float(total) : 0.0f, col::kChip, col::kAccent);
    }
    row_y = header.Max.y;

    // Its kinds: a switch and a name each, side by side; a kind not ready yet is off and says so.
    ImRect kinds_row(ImVec2(origin.x + indent, row_y), ImVec2(origin.x + width, row_y + Px(52.0f)));
    float kx = kinds_row.Min.x;
    ImGuiID kinds_first = 0, kinds_last = 0;
    for (const Kind& kind : KindsOf(info.game)) {
      const char* name = std::string_view(kind.key) == "characters"    ? gt().import_kind_characters
                         : std::string_view(kind.key) == "instruments" ? gt().import_kind_instruments
                         : std::string_view(kind.key) == "venues"      ? gt().import_kind_venues
                         : std::string_view(kind.key) == "songs"       ? gt().import_kind_songs
                                                                       : gt().import_kind_highways;
      const std::string label = kind.ready ? std::string(name) : std::string(name) + " \xC2\xB7 " + gt().import_soon;
      const float label_width = MeasureText(kKind, label).x;
      ImRect chip(ImVec2(kx, kinds_row.Min.y + Px(6.0f)),
                  ImVec2(kx + Px(16.0f) + Px(52.0f) + Px(10.0f) + label_width + Px(16.0f), kinds_row.Max.y - Px(6.0f)));
      const bool enabled = kind.ready && !importing && !this_queued;
      ImGui::PushID(kind.key);
      ItemState state = Item("##kind", chip, enabled);
      ImGui::PopID();
      if (enabled) {
        if (!kinds_first) kinds_first = ImGui::GetItemID();
        kinds_last = ImGui::GetItemID();
      }
      if (state.focused) {
        FocusRow(chip, 12.0f);
        import_focus_kind_ = 1;
      } else if (state.hovered) {
        FillRect(chip, Fade(col::kFocus, 0.03f), 12.0f);
      }
      const bool on = kind.ready && ImportTicked(info.game, kind.key);
      DrawToggle(ImVec2(chip.Min.x + Px(16.0f), chip.GetCenter().y - Px(15.0f)), on, enabled, false, state.hovered);
      DrawLabel(kKind, ImVec2(chip.Min.x + Px(16.0f) + Px(52.0f) + Px(10.0f), chip.Min.y),
                kind.ready ? (on ? col::kText : col::kTextSoft) : col::kTextDim, label, chip.GetHeight());
      if (state.pressed) tick_flipped = std::string(info.id) + "/" + kind.key;
      kx = chip.Max.x + Px(8.0f);
    }
    if (kinds_first) ids.push_back({kinds_first, kinds_last});
    FillRect(ImRect(ImVec2(origin.x, kinds_row.Max.y - Snap(Px(1.0f))), ImVec2(origin.x + width, kinds_row.Max.y)),
             col::kHairline);
    row_y = kinds_row.Max.y;
    ImGui::PopID();
  }
  ImGui::SetCursorScreenPos(origin);
  ImGui::Dummy(ImVec2(width, row_y - origin.y));
  EndScroll();

  // The controller: up and down through the rows, left and right along one, left from its first back to the
  // categories (and B).
  ColumnNav(ids);
  for (size_t r = 0; r < ids.size(); ++r) {
    if (g.NavId == ids[r][0] && g.NavMoveSubmitted && g.NavMoveDir == ImGuiDir_Left) {
      RequestFocus(category_focus_);
      ImGui::NavMoveRequestCancel();
    }
  }
  page_focus_ = first_id;
  settings_row_focus_ = first_id;
  if (std::any_of(ids.begin(), ids.end(), [&](const auto& id) { return id[0] == g.NavId || id[1] == g.NavId; })) {
    back_focus_ = category_focus_;
  }

  if (cancel && character_import_) {
    Log("import: cancelling the import (and the ones waiting)");
    import_queue_.clear();
    character_import_->cancel = true;
  } else if (remove) {
    RemoveImportedCharacters(*remove);
  } else if (import_found && character_sources_) {
    if (const CharacterSource* s = source_of(*import_found); s && !s->found.empty()) StartImport(s->game, s->found);
  } else if (browse) {
    BrowseCharacterSource(*browse);
  } else if (import_all && character_sources_) {
    // One now, the others queued (PollCharacters starts each after the one before).
    for (const SourceGameInfo& info : SourceGames()) {
      if (info.game == SourceGame::kGh3 || info.game == SourceGame::kGhwtde) continue;
      const CharacterSource* s = source_of(info.game);
      if (s && !s->found.empty() && anything_ticked(info.game)) import_queue_.push_back(info.game);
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

  // Y: what an import is, where it reads from, what each kind is.
  if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) && ButtonPressed(PadButton::kY)) {
    OpenInfo(t_.more_info, t_.group_import, gt().import_help,
             {gt().import_help_kinds, gt().characters_help_sources, gt().characters_note});
  }
}

}  // namespace launcher
