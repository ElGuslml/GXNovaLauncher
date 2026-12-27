// The Guitar Hero module (guitar_hero.h): what the common launcher asks of it.

#include "guitar_hero.h"

#include <algorithm>
#include <cstdio>
#include <iterator>

#include <imgui_internal.h>

#include "game.h"
#include "gh_formats.h"
#include "highway_import.h"
#include "install.h"
#include "launcher_log.h"
#include "ui/gfx.h"

namespace launcher {

using namespace ui;

namespace {

// Play pressed again within this of the last content index: not made again (Play's own retry once it is done).
constexpr auto kDlcIndexRepeat = std::chrono::seconds(10);

const char* SourceGameName(SourceGame game) {
  for (const SourceGameInfo& info : SourceGames()) {
    if (info.game == game) return info.name;
  }
  return "";
}
const char* SourceGameId(SourceGame game) {
  for (const SourceGameInfo& info : SourceGames()) {
    if (info.game == game) return info.id;
  }
  return "";
}

}  // namespace

std::unique_ptr<Module> MakeModule(App& app) { return std::make_unique<GuitarHero>(app); }

GuitarHero::GuitarHero(App& app)
    : app_(app),
      settings_(app.settings_),
      t_(app.t_),
      language_(app.language_),
      exe_dir_(app.exe_dir_),
      window_(app.window_),
      page_(app.page_),
      page_focus_(app.page_focus_),
      back_focus_(app.back_focus_),
      header_focus_(app.header_focus_),
      category_focus_(app.category_focus_),
      settings_row_focus_(app.settings_row_focus_),
      gamepad_used_(app.gamepad_used_),
      settings_row_id_(app.settings_row_id_),
      row_group_open_(app.row_group_open_),
      store_(app.store_),
      mod_packs_scan_(app.mod_packs_scan_),
      mod_packs_(app.mod_packs_),
      mod_packs_read_(app.mod_packs_read_),
      mod_pack_adding_(app.mod_pack_adding_) {
  if (std::vector<uint8_t> nxe = gh::LoadNxeBackgroundJpeg(exe_dir_ / "assets"); !nxe.empty()) {
    ui::SetBackdropPicture(nxe.data(), nxe.size());
  } else if (gh::Image bg = gh::LoadDiscBackgroundImage(exe_dir_ / "assets" / "data"); !bg.rgba.empty()) {
    ui::SetBackgroundImage(bg.rgba.data(), bg.width, bg.height);
    if (std::vector<uint8_t> png = gh::EncodePng(bg, true); !png.empty()) {
      ui::SetBackdropPicture(png.data(), png.size());
    }
  }
}

GuitarHero::~GuitarHero() = default;

void GuitarHero::Poll() {
  PollCharacters();
  PollCloneHero();
  PollRescan();
  PollSongGeneration();
  PollDlcIndex();
  PollDlcCharts();
  PollSetlists();
}

void GuitarHero::PollDlcIndex() {
  if (!dlc_index_job_.valid() || dlc_index_job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
    return;
  }
  const DlcIndexResult r = dlc_index_job_.get();
  dlc_index_at_ = std::chrono::steady_clock::now();
  Log("DLC index of every package: %s (%.2f s)", r.summary.c_str(), r.seconds);
  for (const std::string& note : r.notes) Log("DLC index of every package: %s", note.c_str());
}

std::vector<const char*> GuitarHero::BusyWith() const {
  std::vector<const char*> busy;
  if (dlc_index_job_.valid()) busy.push_back("the DLC index of every package");
  if (charts_looking_.valid() || charts_job_) busy.push_back("the downloaded songs' charts");
  if (setlists_looking_.valid()) busy.push_back("the Setlist Manager's songs");
  if (character_scan_.valid() || character_import_) busy.push_back("the imported characters");
  if (songs_art_loading_.valid()) busy.push_back("an album picture");
  if (game::kHighwayPreview && page_ == Page::kModsHighway) busy.push_back("the highway's preview");
  if (preview_shown_ && (page_ == Page::kCustomCharacters || page_ == Page::kDlcCustomCharacters)) busy.push_back("a character's preview");
  return busy;
}

bool GuitarHero::Progressing() const {
  return songs_analysis_ || drum_speed_ || generation_job_ || songs_job_ || songs_rescan_ || songs_changes_job_ ||
         songs_rescan_job_ || charts_job_;
}

bool GuitarHero::HoldsPlay() const {
  return character_import_ || songs_job_ || generation_job_ || songs_analysis_ || drum_speed_ || dlc_index_job_.valid() ||
         songs_rescan_job_ || charts_looking_.valid() || charts_job_;
}

void GuitarHero::PreparePlay() {
  if (generation_job_) generation_job_->cancel = true;
  if (songs_analysis_) songs_analysis_->cancel = true;
  if (songs_rescan_job_) songs_rescan_job_->cancel = true;
  if (drum_speed_) drum_speed_->cancel = true;
  if (songs_changes_job_) songs_changes_job_->cancel = true;
  // The content index of every package, before the game reads its downloadable content. Play is pressed again once
  // it is done (a launcher with mod packs waits for HoldsPlay; without them it is made here, at once).
  if (game::kDlcIndex && !dlc_index_job_.valid() &&
      (dlc_index_at_ == std::chrono::steady_clock::time_point{} ||
       std::chrono::steady_clock::now() - dlc_index_at_ > kDlcIndexRepeat)) {
    dlc_index_job_ = std::async(std::launch::async, BuildDlcIndex, exe_dir_, GameDataRoot(exe_dir_));
    if (!game::kHasModPacks) {
      dlc_index_job_.wait();
      PollDlcIndex();
    }
  }
}

void GuitarHero::DrawOverlay() {
  DrawSongAnalysis();
  DrawRescan();
  DrawDlcCharts();
  if (page_ == Page::kPlay && generation_job_ && !app_.GameRunning()) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 at = viewport->Pos + ImVec2(viewport->Size.x - Px(315), viewport->Size.y - Px(79));
    DrawIcon(Icon::kSparkles, at, 17.0f, col::kAccent);
    DrawLabel({Font::kUiRegular, 15}, at + ImVec2(Px(25), 0), col::kTextMuted, gt().gen_title);
  }
}

void GuitarHero::WaitForTasks() {
  if (songs_analysis_) {
    songs_analysis_->cancel = true;
    WaitLogged(songs_analysis_->result, "the custom songs' analysis");
  }
  if (drum_speed_) {
    drum_speed_->cancel = true;
    WaitLogged(drum_speed_->result, "the drums' speed on this PC");
  }
  if (songs_changes_job_) {
    songs_changes_job_->cancel = true;
    WaitLogged(songs_changes_job_->result, "the song folders' check");
  }
  if (songs_rescan_job_ && songs_rescan_job_->result.valid()) {
    songs_rescan_job_->cancel = true;
    WaitLogged(songs_rescan_job_->result, "the song folders' comparison");
  }
  FinishSongGeneration();
  WaitLogged(character_scan_, "the imported characters' reading");
  WaitLogged(dlc_index_job_, "the DLC index of every package");
  WaitLogged(charts_looking_, "the look for the downloaded songs' charts");
  WaitLogged(setlists_looking_, "the Setlist Manager's look at the packages");
  // The songs converted until then are kept.
  if (charts_job_) {
    charts_job_->cancel = true;
    WaitLogged(charts_job_->result, "the downloaded songs' charts");
  }
  // An import stops between two looks, nothing of it left in the Mods folder.
  if (character_import_) {
    Log("closing: the characters' import cancelled");
    character_import_->cancel = true;
    WaitLogged(character_import_->result, "the characters' import");
  }
  // So does a scan of Clone Hero's songs: the songs converted until then kept, the others as they were.
  if (songs_job_) {
    Log("closing: the scan of Clone Hero's songs cancelled");
    songs_job_->cancel = true;
    WaitLogged(songs_job_->result, "the scan of Clone Hero's songs");
  }
  WaitLogged(songs_art_loading_, "an album picture's reading");
}

void GuitarHero::ReleaseTextures() {
  if (songs_art_ != ImTextureID_Invalid) ui::gfx::DestroyTexture(songs_art_);
  songs_art_ = ImTextureID_Invalid;
  songs_art_shown_ = "-";
  if (highway_scene_) highway_scene_->Release();
}

bool GuitarHero::HasPage(Page page) const {
  constexpr bool kImports = game::kHasModPacks && game::kCharacterImport;
  const auto any = [this](auto what) {
    return character_sources_ && std::any_of(character_sources_->begin(), character_sources_->end(), what);
  };
  switch (page) {
    case Page::kModsHighway:
      return game::kHighwayPreview;
    case Page::kModsStage:
      return any([](const CharacterSource& s) { return !s.venues.empty(); });
    case Page::kModsInstruments:
      return kImports && any([](const CharacterSource& s) { return !s.instruments.empty(); });
    case Page::kModsImport:
    case Page::kModsCharacters:
    case Page::kCustomCharacters:
    case Page::kDlcImport:
    case Page::kDlcImportGame:
    case Page::kDlcCustom:
    case Page::kDlcCustomCharacters:
    case Page::kDlcCustomSongs:
      return kImports;
    case Page::kDlcSetlistManager:
      return game::kDlcIndex && game::kSetlistManager;
    default:
      return false;
  }
}

// DLC > Import: how many games an older importer brought (import_versions.h). The first question starts the sources'
// reading, so the DLC tab says so from any page.
int GuitarHero::PageBadge(Page page) {
  // The official DLC: the World Tour songs without their charts.
  if (page == Page::kDlc) return charts_ && !charts_job_ ? int(charts_->missing.size()) : 0;
  if (!game::kHasModPacks || !game::kCharacterImport || page != Page::kDlcImport) return 0;
  if (!character_sources_) {
    if (!character_scan_.valid()) ReadCharacterSources();
    return 0;
  }
  return int(std::count_if(character_sources_->begin(), character_sources_->end(), [](const CharacterSource& s) {
    return s.game != SourceGame::kGhwtde && s.imported && !s.outdated.empty();
  }));
}

void GuitarHero::Prepare(Page page) {
  // The imported instruments and venues (Mods > Instruments, Mods > Stage), from the sources' reading.
  if (game::kCharacterImport && game::kHasModPacks && IsModsPage(page) && !character_sources_ &&
      !character_scan_.valid()) {
    ReadCharacterSources();
  }
}

void GuitarHero::Foot(const SectionLayout& at, const char* note, bool error) {
  ImRect foot(ImVec2(at.rows_left, at.foot_top), ImVec2(at.rows_right, at.foot_top + Px(52.0f)));
  FillRect(ImRect(foot.Min, ImVec2(foot.Max.x, foot.Min.y + Snap(Px(1.0f)))), col::kHairline);
  constexpr Type kNote{Font::kRegular, 14};
  const float note_x = foot.Min.x + Px(28.0f);
  const float note_width = foot.Max.x - note_x;
  const float note_y =
      foot.GetCenter().y - DrawParagraph(kNote, ImVec2(0, 0), note_width, 1.4f, 0, note, false) * 0.5f;
  DrawIcon(error ? Icon::kAlert : Icon::kInfo, ImVec2(foot.Min.x, note_y + (Px(14.0f) * 1.4f - Px(18.0f)) * 0.5f),
           18.0f, error ? col::kError : col::kTextDim, 1.9f);
  DrawParagraph(kNote, ImVec2(note_x, note_y), note_width, 1.4f, error ? col::kError : col::kTextMuted, note);
}

bool GuitarHero::DrawPage(Page page, const SectionLayout& at) {
  const ImRect rows(ImVec2(at.rows_left, at.top), ImVec2(at.rows_right, at.foot_top - Px(8.0f)));
  // The Custom tab's sections: to the page's right edge, the foot their own.
  const ImRect whole(ImVec2(at.rows_left, at.top), ImVec2(at.page.Max.x - Px(56.0f), at.foot_top + Px(52.0f)));
  switch (page) {
    case Page::kModsImport:
      // The source games and what to bring from each (page_import.cpp); at the foot what an import reads and writes.
      ImportCategory(rows);
      Foot(at, gt().characters_note);
      return true;
    case Page::kModsCharacters: {
      // The other games' characters (page_characters.cpp). The looks on against the game's cap
      // (game::kCharacterImportMaxLooks), at the intro line's right; past it the foot says how many the game leaves out
      // instead of its note.
      CharactersCategory(rows);
      const int max_looks = game::kCharacterImportMaxLooks;
      const bool over = max_looks > 0 && characters_looks_on_ > max_looks;
      if (max_looks > 0 && characters_looks_on_ > 0) {
        constexpr Type kCount{Font::kSemiBold, 15};
        char count[128];
        std::snprintf(count, sizeof(count), gt().characters_looks_count, characters_looks_on_, max_looks);
        DrawLabel(kCount, ImVec2(at.rows_right - MeasureText(kCount, count).x, at.intro_y + Px(1.0f)),
                  over ? col::kError : col::kTextDim, count);
      }
      char over_text[512] = {};
      if (over) {
        std::snprintf(over_text, sizeof(over_text), gt().characters_looks_over, max_looks,
                      characters_looks_on_ - max_looks);
      }
      Foot(at, over ? over_text : gt().characters_note, over);
      return true;
    }
    case Page::kCustomCharacters:
      CustomCharactersCategory(whole);
      return true;
    default:
      return false;
  }
}

bool GuitarHero::PageRows(Page page, SettingsRows& rows) {
  switch (page) {
    case Page::kModsHighway:
      HighwayRows(rows);
      return true;
    case Page::kModsStage:
      StageRows(rows);
      return true;
    case Page::kModsInstruments:
      InstrumentRows(rows);
      return true;
    default:
      return false;
  }
}

void GuitarHero::HighwayRows(SettingsRows& rows) {
  // The Mods tab (launcher 3.30): the note highway's picture (the gallery, game::kHighwayGallery), its shape and its
  // look (launcher 3.39: the pictures only where the game reads them, kHighwayPictures).
  if (kHighwayPictures) {
    if (!highway_pictures_) highway_pictures_ = std::make_unique<highway::Pictures>();
    highway_pictures_->Refresh(own_.highway_folder);
    rows.Group(gt().group_highway_background);
    // The folder: A chooses another (its last name shown).
    {
      OptionRow row;
      row.id = "highway_folder";
      row.title = gt().highway_folder;
      row.sub = gt().highway_folder_sub;
      row.help = gt().highway_folder_help;
      std::string shown = own_.highway_folder;
      while (!shown.empty() && (shown.back() == '\\' || shown.back() == '/')) shown.pop_back();
      const size_t last = shown.find_last_of("\\/");
      if (last != std::string::npos && last > 0) shown = "\xE2\x80\xA6" + shown.substr(last);
      row.values = {shown};
      row.icon = Icon::kFolder;
      // A list under it (launcher 3.30.1): open it in Explorer, or change it. Called right after the row's item.
      row.activate = [this] {
        folder_menu_ = HighwayFolderMenu{};
        folder_menu_.open = true;
        folder_menu_.anchor = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
      };
      rows.Push(std::move(row));
    }
    // The picture: A opens the gallery; its line counts the folder's pictures and favorites.
    {
      OptionRow row;
      row.id = "highway_image";
      row.title = gt().highway_image;
      const auto& list = highway_pictures_->List();
      int favorites = 0;
      for (const highway::Picture& picture : list) favorites += IsHighwayFavorite(own_, picture.name) ? 1 : 0;
      char sub[192];
      std::snprintf(sub, sizeof(sub), gt().highway_image_sub, int(list.size()), favorites);
      row.sub = list.empty() ? std::string(gt().highway_image_sub_empty) : std::string(sub);
      row.help = gt().highway_image_help;
      if (game::kHighwayGallery.dark_entry) row.help += std::string(" ") + gt().highway_dark_help;
      row.values = {HighwayImageLabel()};
      row.icon = Icon::kChevronRight;
      row.activate = [this] { OpenHighwayGallery(); };
      rows.Push(std::move(row));
    }
    // Where Random's picture comes from.
    {
      OptionRow row;
      row.id = "highway_random_from";
      row.title = gt().highway_random_from;
      row.sub = gt().highway_random_from_sub;
      row.help = gt().highway_random_from_help;
      row.values = {gt().highway_all, gt().highway_favorites};
      row.index = own_.highway_random_favorites ? 1 : 0;
      row.default_index = 0;
      // GXNova: under Image, only with Random (its value kept).
      if (!app_.old_pages_) {
        row.child = true;
        if (own_.highway_image != kHighwayRandom) {
          row.locked = true;
          row.lock_note = gt().gx_only_with_random;
          row.locked_value = row.values[size_t(row.index)];
        }
      }
      row.apply = [this](int index) { own_.highway_random_favorites = index == 1; };
      rows.Push(std::move(row));
    }
  }
  // The notes' colours: A opens the profiles (page_gem_colors.cpp).
  if (game::kHighwayScene.colors_cvar && !app_.old_pages_) {
    rows.Group(gt().gc_group);
    OptionRow row;
    row.id = "gem_colors";
    row.title = gt().gc_title;
    row.sub = gt().gc_sub;
    row.help = gt().gc_help;
    row.values = {GemColorsName(own_.gem_colors)};
    row.icon = Icon::kChevronRight;
    row.activate = [this] { OpenGemColors(); };
    rows.Push(std::move(row));
  }
  rows.Group(t_.group_highway_shape);
  rows.Toggles(game::ToggleGroup::kModsHighway);
  rows.Group(t_.group_highway_look);
  rows.Toggles(game::ToggleGroup::kModsHighwayLook);
  // Every picture darkened (each one's own in the gallery, Y).
  if (kHighwayPictures) {
    OptionRow row;
    row.id = "highway_dim";
    row.title = gt().highway_dim;
    row.sub = gt().highway_dim_sub;
    row.help = gt().highway_dim_help;
    for (const char* value : kHighwayDims) {
      const std::string_view v(value);
      row.values.push_back(v == "off" ? std::string(t_.off) : v == "auto" ? std::string(gt().highway_dim_auto)
                                                                          : std::string(v) + " %");
    }
    row.index = 0;
    for (size_t i = 0; i < std::size(kHighwayDims); ++i) {
      if (own_.highway_dim == kHighwayDims[i]) row.index = int(i);
    }
    row.apply = [this](int index) { own_.highway_dim = kHighwayDims[size_t(index)]; };
    rows.Push(std::move(row));
  }
  // Launcher 3.37: the flames and sparks on the strike line, where the game has switches for them.
  if (rows.HasToggles(game::ToggleGroup::kModsNoteEffects)) {
    rows.Group(t_.group_note_effects);
    rows.Toggles(game::ToggleGroup::kModsNoteEffects);
  }
}

void GuitarHero::StageRows(SettingsRows& rows) {
  // GXNova's Customize > Stage (WoR-Personalizar-Escenario): around the band; the imported venues are DLC > Import's.
  if (!app_.old_pages_) {
    rows.Group(gt().gx_group_around_band);
    rows.Toggles(game::ToggleGroup::kModsStage);
    GameVenueRows(rows);
    return;
  }
  rows.Toggles(game::ToggleGroup::kModsStage);
  // Launcher 3.37: the venues the game may pick at random, a switch each.
  if (rows.HasToggles(game::ToggleGroup::kModsVenues)) {
    rows.Group(t_.group_venues);
    rows.Toggles(game::ToggleGroup::kModsVenues);
  }
  // The imported venues (GHWoRRecomp 2026-12-02): a game's row that folds, its venues under it, a switch each
  // (imported_venues_off).
  if (character_sources_) {
    bool titled = false;
    for (const CharacterSource& source : *character_sources_) {
      if (source.venues.empty()) continue;
      if (!titled) rows.Group(gt().venues_imported_title);
      titled = true;
      std::vector<FoldItem> items;
      for (const ImportedVenue& venue : source.venues) items.push_back({venue.id, venue.name, gt().venues_imported_hint});
      // The game's venues' brightness (the game's imported_venue_brightness_<game>), above its venues.
      const char* brightness_cvar = nullptr;
      for (const SourceGameInfo& info : SourceGames()) {
        if (info.game == source.game) brightness_cvar = info.venue_brightness_cvar;
      }
      auto brightness_row = [this, &rows, brightness_cvar, game = source.game] {
        if (!brightness_cvar) return;
        OptionRow row;
        row.id = std::string("venues_brightness:") + SourceGameId(game);
        row.title = gt().venues_brightness;
        row.sub = gt().venues_brightness_sub;
        row.help = gt().venues_brightness_help;
        const auto it = own_.venue_brightness.find(brightness_cvar);
        const int current = it != own_.venue_brightness.end() ? it->second : 100;
        row.index = 0;
        for (size_t i = 0; i < std::size(kVenueBrightness); ++i) {
          row.values.push_back(std::to_string(kVenueBrightness[i]) + " %");
          if (kVenueBrightness[i] == current) row.index = int(i);
        }
        row.child = true;
        const std::string cvar = brightness_cvar;
        row.apply = [this, cvar](int index) { own_.venue_brightness[cvar] = kVenueBrightness[size_t(index)]; };
        rows.Push(std::move(row));
      };
      rows.Fold(std::string("venues:") + SourceGameId(source.game), SourceGameName(source.game),
                 gt().venues_imported_help, own_.venues_off, items, brightness_row);
    }
  }
}

// The game's own venues (game::kGameVenues): a group that folds, a switch each.
void GuitarHero::GameVenueRows(SettingsRows& rows) {
  if (std::empty(game::kGameVenues)) return;
  std::vector<FoldItem> items;
  for (const game::GameVenue& venue : game::kGameVenues) items.push_back({venue.id, venue.name, gt().venues_game_hint});
  rows.Group(gt().venues_game_title);
  rows.Fold("venues:game", game::kGameVenuesName, gt().venues_game_help, own_.game_venues_off, items);
}

void GuitarHero::InstrumentRows(SettingsRows& rows) {
  // The imported guitars and basses (GHWoRRecomp 2026-12-02): a game's row that folds, its instruments under it, a
  // switch each (imported_instruments_off).
  if (character_sources_) {
    for (const CharacterSource& source : *character_sources_) {
      if (source.instruments.empty()) continue;
      std::vector<FoldItem> items;
      for (const ImportedInstrument& instrument : source.instruments) {
        items.push_back({instrument.id, instrument.name, instrument.bass ? gt().instruments_bass : gt().instruments_guitar});
      }
      rows.Fold(std::string("instruments:") + SourceGameId(source.game), SourceGameName(source.game),
                 gt().instruments_help, own_.instruments_off, items);
    }
  }
}

float GuitarHero::RowsWidth(Page page) const {
  return game::kHighwayPreview && page == Page::kModsHighway ? 430.0f : 0.0f;
}

void GuitarHero::DrawPanel(Page, const ImRect& rect) { HighwayPanel(rect); }

void GuitarHero::ResetPage(Page page) {
  switch (page) {
    case Page::kModsHighway:
      ResetHighwayOptions(own_);
      break;
    case Page::kModsStage:
      own_.venues_off.clear();
      own_.game_venues_off.clear();
      for (auto& [cvar, percent] : own_.venue_brightness) percent = 100;
      break;
    case Page::kModsInstruments:
      own_.instruments_off.clear();
      break;
    default:
      break;
  }
}

std::optional<Hints> GuitarHero::WindowHints() const {
  // Launcher 3.30.1: the Highway folder's list.
  if (folder_menu_.open) {
    return Hints{{HintKey::kA, t_.hint_select}, {HintKey::kB, t_.cancel}};
  }
  // Customize > Highway > Note colors: the profiles, or one being edited.
  if (gems_.open && app_.text_sheet_.open) return std::nullopt;  // the sheet's own, over them
  if (gems_.open && gems_.editing) {
    return Hints{{HintKey::kBumpers, gt().gc_hint_part}, {HintKey::kArrows, t_.hint_change}, {HintKey::kX, gt().gc_game_color},
                 {HintKey::kY, gt().gc_save}, {HintKey::kB, t_.hint_back}};
  }
  if (gems_.open) {
    return Hints{{HintKey::kUpDown, t_.hint_navigate}, {HintKey::kA, gt().hint_use}, {HintKey::kX, gt().gc_edit},
                 {HintKey::kB, t_.close}};
  }
  // Launcher 3.30: the Highway gallery's (Mods > Highway): five, its own list on LB / RB.
  if (gallery_.open) {
    return Hints{{HintKey::kA, gt().hint_use}, {HintKey::kX, gt().hint_favorite}, {HintKey::kY, gt().hint_dim},
            {HintKey::kBumpers, t_.hint_filter}, {HintKey::kB, t_.cancel}};
  }
  return {};
}

std::optional<Hints> GuitarHero::PageHints(Page page) const {
  // GXNova's DLC tab (page_import_board.cpp): Import's cards, a game's rows.
  if (page == Page::kDlcImport) {
    if (import_board_hints_ == 1) {
      return Hints{{HintKey::kUpDown, t_.hint_navigate}, {HintKey::kA, gt().gx_open}, {HintKey::kX, gt().gx_all},
                   {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
    }
    return Hints{{HintKey::kUpDown, t_.hint_navigate}, {HintKey::kA, t_.hint_select}, {HintKey::kY, t_.more_info},
                 {HintKey::kB, t_.hint_back}};
  }
  if (page == Page::kDlcImportGame) {
    if (AnyRowEditing()) return Hints{{HintKey::kArrows, t_.hint_change}, {HintKey::kA, t_.hint_done}};
    const char* all = import_part_ == 0 || import_part_ == 3 ? gt().gx_all_songs : gt().gx_all_items;
    switch (import_board_hints_) {
      case 2:
        return Hints{{HintKey::kUpDown, t_.hint_navigate}, {HintKey::kA, t_.hint_change}, {HintKey::kX, all},
                     {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
      case 3:
        return Hints{{HintKey::kUpDown, t_.hint_navigate}, {HintKey::kA, t_.hint_edit}, {HintKey::kY, t_.more_info},
                     {HintKey::kB, t_.hint_back}};
      case 4:
        return Hints{{HintKey::kUpDown, t_.hint_navigate}, {HintKey::kA, t_.hint_edit}, {HintKey::kB, t_.hint_back}};
      case 5:
        return Hints{{HintKey::kUpDown, t_.hint_navigate}, {HintKey::kA, gt().gx_open}, {HintKey::kX, gt().gx_all_items},
                     {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
      case 6:
        return Hints{{HintKey::kUpDown, t_.hint_navigate}, {HintKey::kArrows, gt().gx_hint_active_encore},
                     {HintKey::kA, t_.hint_change}, {HintKey::kX, all}, {HintKey::kB, t_.hint_back}};
      default:
        return Hints{{HintKey::kUpDown, t_.hint_navigate}, {HintKey::kA, t_.hint_select}, {HintKey::kY, t_.more_info},
                     {HintKey::kB, t_.hint_back}};
    }
  }
  if (page == Page::kDlcCustom) return Hints{{HintKey::kA, gt().gx_open}, {HintKey::kB, t_.hint_back}};
  if (page == Page::kDlcSetlistManager) {
    if (setlists_hint_ == 2) {
      return Hints{{HintKey::kUpDown, t_.hint_navigate}, {HintKey::kA, t_.hint_select}, {HintKey::kX, gt().dc_remove},
                   {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
    }
    return Hints{{HintKey::kUpDown, t_.hint_navigate}, {HintKey::kA, setlists_hint_ == 1 ? gt().gx_open : t_.hint_select},
                 {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
  }
  switch (page) {
    case Page::kModsHighway:
    case Page::kModsStage:
    case Page::kModsInstruments:
      if (AnyRowEditing()) return {};
      // GHWoRRecomp 2026-12-02: a game's row that folds (Mods > Stage's venues, Mods > Instruments): A shows its items,
      // X sets all of them.
      if (settings_row_id_.rfind("fold:", 0) == 0) {
        const bool venues = settings_row_id_.rfind("fold:venues:", 0) == 0;
        return Hints{{HintKey::kA, venues ? gt().venues_hint_open : gt().instruments_hint_open},
                {HintKey::kX, venues ? gt().venues_hint_all : gt().instruments_hint_all},
                {HintKey::kY, t_.more_info},
                {HintKey::kB, t_.hint_back}};
      }
      // Launcher 3.30: the Highway section's folder and image rows open something.
      return Hints{{HintKey::kA, settings_row_id_ == "highway_image"    ? gt().hint_choose_image
                            : settings_row_id_ == "highway_folder" ? gt().hint_choose_folder
                                                                   : t_.hint_edit},
              {HintKey::kX, t_.hint_reset},
              {HintKey::kY, t_.more_info},
              {HintKey::kB, t_.hint_back}};
    case Page::kCustomCharacters:
    case Page::kDlcCustomCharacters:
      // GHWoRRecomp 2026-12-10: a button, a character in the game (A switches it, X its list), one not imported, a
      // list (A its menu).
      if (custom_focus_kind_ == 1) {
        return Hints{{HintKey::kA, t_.dlc_hint_toggle}, {HintKey::kX, gt().custom_list_move}, {HintKey::kY, t_.more_info},
                {HintKey::kB, t_.hint_back}};
      }
      if (custom_focus_kind_ == 2) {
        return Hints{{HintKey::kX, gt().custom_list_move}, {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
      }
      if (custom_focus_kind_ == 5) return Hints{{HintKey::kA, t_.hint_edit}, {HintKey::kB, t_.hint_back}};  // the search
      if (custom_focus_kind_ == 6) return Hints{{HintKey::kA, t_.hint_select}, {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
      if (custom_focus_kind_ == 7) {
        return Hints{{HintKey::kA, t_.hint_select}, {HintKey::kX, gt().custom_list_options}, {HintKey::kY, t_.more_info},
                     {HintKey::kB, t_.hint_back}};
      }
      if (custom_focus_kind_ == 4) return Hints{{HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};  // not compatible
      if (custom_focus_kind_ == 3) {
        return Hints{{HintKey::kA, gt().custom_list_options}, {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
      }
      return Hints{{HintKey::kA, t_.hint_select}, {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
    case Page::kCustomSongs:
    case Page::kDlcCustomSongs:
      return Hints{{HintKey::kX, songs_list_focused_ ? gt().custom_list_options : gt().songs_hint_folder},
                   {HintKey::kY, t_.more_info},
                   {HintKey::kB, t_.hint_back}};
    case Page::kModsImport:
      // GHWoRRecomp 2026-12-02: a game's buttons, or a kind's tick (A ticks it).
      return Hints{{HintKey::kA, import_focus_kind_ == 1 ? t_.dlc_hint_toggle : t_.hint_select}, {HintKey::kY, t_.more_info},
              {HintKey::kB, t_.hint_back}};
    case Page::kModsCharacters:
      // A game's buttons, a game or a character (A opens it, X switches all of it), a look (A switches it), a game's
      // songs' band (A changes it; then left and right step it, A ends).
      if (AnyRowEditing()) return Hints{{HintKey::kArrows, t_.hint_change}, {HintKey::kA, t_.hint_done}};
      switch (characters_focus_kind_) {
        case 4:
          return Hints{{HintKey::kA, t_.hint_edit}, {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
        case 1:
          return Hints{{HintKey::kA, gt().characters_hint_open}, {HintKey::kX, gt().characters_hint_all},
                  {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
        case 2:
          return Hints{{HintKey::kA, t_.dlc_hint_toggle}, {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
        case 3:
          return Hints{{HintKey::kA, gt().characters_hint_open_game}, {HintKey::kX, gt().characters_hint_all},
                  {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
        default:
          return Hints{{HintKey::kA, t_.hint_select}, {HintKey::kY, t_.more_info}, {HintKey::kB, t_.hint_back}};
      }
    default:
      return {};
  }
}

std::function<void()> GuitarHero::PackGoes(const std::filesystem::path& folder) {
  // An imported game's highways (highway_import.h): its pictures out of the gallery once the pack is gone, but those
  // another pack lists.
  const std::vector<std::filesystem::path> pictures = ReadImportedHighways(folder);
  if (pictures.empty()) return {};
  return [this, folder, pictures] {
    Log("mod pack %s: %d of its %d highways' pictures deleted", LogText(folder.filename().wstring()).c_str(),
        RemoveHighwayPictures(pictures, ModsFolder(exe_dir_), folder), int(pictures.size()));
  };
}

}  // namespace launcher
