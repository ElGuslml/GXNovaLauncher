// The Guitar Hero module (module.h): what Guitar Hero games add to the launcher. The Mods tab's Highway section (the note
// highway's preview and its gallery of pictures), its Import, Characters and Instruments sections and the imported venues
// in Stage, and the Custom tab (GHWT:DE's characters, Clone Hero's and Rock Band's songs). Its options are
// gh_options.h's.
//
// Its pages are drawn with the launcher's own state and widgets: the references below have the App's names.

#pragma once

#include <SDL3/SDL_video.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app.h"
#include "character_import.h"
#include "character_preview.h"
#include "clonehero_import.h"
#include "dlc_charts.h"
#include "dlc_index.h"
#include "gem_profiles.h"
#include "gh_options.h"
#include "gh_texts.h"
#include "highway.h"
#include "highway_render.h"
#include "module.h"
#include "setlists.h"
#include "settings_rows.h"
#include "song_import.h"

namespace launcher {

class GuitarHero final : public Module {
 public:
  explicit GuitarHero(App& app);
  ~GuitarHero() override;

  void Poll() override;
  std::vector<const char*> BusyWith() const override;
  bool Progressing() const override;
  bool HoldsPlay() const override;
  void PreparePlay() override;
  void DrawOverlay() override;
  void WaitForTasks() override;
  void ReleaseTextures() override;
  bool HasPage(Page page) const override;
  int PageBadge(Page page) override;
  void Prepare(Page page) override;
  bool DrawPage(Page page, const SectionLayout& at) override;
  bool PageRows(Page page, SettingsRows& rows) override;
  float RowsWidth(Page page) const override;
  void DrawPanel(Page page, const ImRect& rect) override;
  void ResetPage(Page page) override;
  std::optional<Hints> WindowHints() const override;
  std::optional<Hints> PageHints(Page page) const override;
  bool DrawBoard(Page page, const ImRect& window) override;
  bool BoardOverlay(Page page, const ImRect& area) override;
  std::function<void()> PackGoes(const std::filesystem::path& folder) override;
  void DlcRead() override;
  std::optional<DlcNotice> DlcPageNotice() const override;
  void DlcPageNoticePressed() override;

 private:
  // --- The launcher's, by its names ---
  App& app_;
  Settings& settings_;
  const Texts& t_;
  const uint32_t& language_;
  const std::filesystem::path& exe_dir_;
  SDL_Window*& window_;
  Page& page_;
  ImGuiID& page_focus_;
  ImGuiID& back_focus_;
  ImGuiID& header_focus_;
  ImGuiID& category_focus_;
  ImGuiID& settings_row_focus_;
  bool& gamepad_used_;
  std::string& settings_row_id_;
  std::map<std::string, bool>& row_group_open_;
  profiles::Store& store_;
  std::future<ModPacks>& mod_packs_scan_;
  std::optional<ModPacks>& mod_packs_;
  bool& mod_packs_read_;
  std::future<ModPackAdd>& mod_pack_adding_;
  using DialogResult = App::DialogResult;
  void Changed() { app_.Changed(); }
  void Navigate(Page page, bool focus) { app_.Navigate(page, focus); }
  void OpenInfo(std::string kicker, std::string title, std::string text, std::vector<std::string> bullets = {}) {
    app_.OpenInfo(std::move(kicker), std::move(title), std::move(text), std::move(bullets));
  }
  void OpenTextSheet(std::string kicker, std::string title, std::string text, std::string value, std::string hint,
                     size_t max_chars, std::function<std::string(const std::string&)> accept) {
    app_.OpenTextSheet(std::move(kicker), std::move(title), std::move(text), std::move(value), std::move(hint),
                       max_chars, std::move(accept));
  }
  void AskConfirm(std::string title, std::string text, std::string action, std::function<void()> accept) {
    app_.AskConfirm(std::move(title), std::move(text), std::move(action), std::move(accept));
  }
  bool ColumnNav(std::span<const std::array<ImGuiID, 2>> rows) { return app_.ColumnNav(rows); }
  void ReadModPacks() { app_.ReadModPacks(); }
  void SwitchModPack(size_t index, bool on) { app_.SwitchModPack(index, on); }
  void RemoveModPackAt(size_t index) { app_.RemoveModPackAt(index); }

  // The module's texts (gh_texts.h), in the launcher's language, and its options (gh_options.h).
  const GuitarHeroTexts& gt() const { return GhTextsFor(language_); }
  GuitarHeroOptions& own_ = GhOptions();

  // The foot of a section it draws whole: a hairline, an icon and a note.
  void Foot(const SectionLayout& at, const char* note, bool error = false);
  void HighwayRows(SettingsRows& rows);
  void StageRows(SettingsRows& rows);
  void GameVenueRows(SettingsRows& rows);
  void InstrumentRows(SettingsRows& rows);

  // The Mods tab's Highway section (launcher 3.30, page_highway.cpp; game::kHighwayPreview): the preview at the rows'
  // right, or the gallery of the player's pictures over it (a popup: its own focus and buttons), the folder's dialog.
  void HighwayPanel(const ImRect& rect);
  // GXNova's Customize > Highway (Gustavo's WoR-Personalizar-Highway and -Highway-Galeria): the preview card, and the
  // gallery over the rows and the panel (a popup: its own focus, LB / RB its lists), its panel the picture and the
  // highway with it. HighwayPrepare: the game's textures and the folder's pictures read, the folder's list drawn.
  void HighwayPrepare();
  void HighwayPreviewBoard(const ImRect& rect);
  void HighwayGalleryBoard(const ImRect& area);
  void HighwayGalleryWindow();
  // The Folder row's list (launcher 3.30.1): open the folder in Explorer, or change it; under the row's right side.
  void HighwayFolderMenuWindow();
  struct HighwayFolderMenu {
    bool open = false;
    bool opened = false;
    ImRect anchor;  // the row
  };
  HighwayFolderMenu folder_menu_;
  void OpenHighwayGallery();
  void ChooseHighwayFolder();
  void PollHighwayFolder();
  highway::Look HighwayLook(std::string_view picture) const;
  // The highway with `texture` (null: the game's own) in a rounded place: as the game draws it (game::kHighwayScene), or
  // the approximation. One place a frame.
  void DrawHighway(const ImRect& area, const highway::Texture* texture, const highway::Look& look, float rounding_dp);
  // The same in some colours and at a moment of its loop.
  void DrawHighway(const ImRect& area, const highway::Texture* texture, const highway::Look& look,
                   const gem_colors::Colors& colors, double time, float rounding_dp);
  // The picture the preview shows: the one chosen, each of Random's for 3 seconds, or "" for the game's own.
  std::string ShownHighwayPicture() const;
  // The Image row's value: Original, Random or the picture's name.
  std::string HighwayImageLabel() const;
  std::unique_ptr<highway::GameTextures> highway_game_;
  std::unique_ptr<highway::Pictures> highway_pictures_;
  std::unique_ptr<highway::Renderer> highway_scene_;  // with game::kHighwayScene
  struct HighwayGalleryState {
    bool open = false;
    bool opened = false;
    int filter = 0;        // 0 all, 1 favorites, 2 recent
    std::string focus;     // the tile in focus: a picture's name, "" Original, kHighwayRandom Random
    bool focus_valid = false;
    std::string hovered;   // the mouse's tile (the preview follows it)
    bool hovered_valid = false;
    ImRect rect;           // where the preview's card is (the gallery opens over it)
    int position = 0;      // the focus's place among the tiles, and how many
    int count = 0;
    bool refocus = false;  // the focus given again (the filter changed)
  };
  HighwayGalleryState gallery_;
  // Customize > Highway > Note colors (page_gem_colors.cpp; where game::kHighwayScene has a colors_cvar): the profiles'
  // list and their editor, over the rows and the panel as the gallery.
  struct GemColorsState {
    bool open = false;
    bool opened = false;
    bool refocus = false;       // the focus given to the chosen row again
    bool editing = false;       // the editor, else the list
    std::string focus;          // the profile in focus, or the one the draft was made from, by its option's value
    std::string error;          // at the foot: what could not be written
    gem_colors::Profile draft;  // the editor's: nothing is written until it is saved
    bool is_new = false;        // the draft is no profile of the player's yet
    bool changed = false;       // and has changes that are not saved
    int entry = 0, part = 0;    // the editor's: what has a colour, and which of its parts
    bool in_sliders = false;    // the focus is on a slider
    int hue_of = -1;            // the part the next two are of
    float hue = 0, saturation = 0;  // kept while the colour passes through grey and black, which have none
  };
  GemProfiles& Gems();
  std::string GemColorsName(std::string_view value);
  void OpenGemColors();
  void UseGemColors(const std::string& value);
  void EditGemColors(const std::string& value);
  void GemColorsBoard(const ImRect& area);
  bool GemColorsWindow(const ImRect& area, bool input);  // true: closed
  void CloseGemColors();
  // Out of the editor, to the profiles or to the page's rows; changes that are not saved are asked about first.
  void LeaveGemColorsEditor(bool to_rows);
  void SaveGemColors();  // asks its name
  bool GemColorsList(const ImRect& list, const ImRect& inner, bool input);
  bool GemColorsEditor(const ImRect& list, const ImRect& inner, bool input);
  // The highway in some colours, over the stretch of its loop that shows an editor's entry (-1: all of it).
  void GemColorsPreview(const ImRect& rect, const gem_colors::Colors& colors, int entry);
  std::unique_ptr<GemProfiles> gem_profiles_;
  int gems_frame_ = -1;
  GemColorsState gems_;
  std::shared_ptr<DialogResult> highway_dialog_ = std::make_shared<DialogResult>();  // the Highway section's folder

  // The Mods tab's Characters section (launcher next, character_import.h, page_characters.cpp; game::kCharacterImport):
  // each source game's state (its files found through the profile store, its pack, the looks imported), read on a
  // thread when the section is first shown and after each change; an import on a thread of its own, its progress in
  // the source's card (Cancel stops it); a disc image or a game folder's default.xex chosen by the player. Each look
  // switched on or off (Options::imported_off); a character's switch sets all its looks.
  struct CharacterSource {
    SourceGame game = SourceGame::kGh3;
    std::filesystem::path found;      // its files (an installed recomp's), empty: not found
    std::string found_name;           // that recomp's name in the profile store
    bool imported = false;            // its pack is in the Mods folder
    uint64_t bytes = 0;               // the pack's archive and definitions
    std::vector<ImportedLook> looks;  // in the definitions' order
    std::vector<ImportedInstrument> instruments;  // the pack's guitars and basses
    std::vector<ImportedVenue> venues;            // the Mods folder's venues of this game
    size_t own_venues = 0;                        // of them in its own pack (venue_import.h)
    size_t own_highways = 0;                      // its pack's highways in the gallery's folder (highway_import.h)
    size_t songs = 0;                             // its songs in the DLC folder (song_import.h)
    std::vector<ImportedSong> song_list;          // them, with their titles (GXNova's DLC > Import)
    std::vector<std::string> highway_names;       // its highways' pictures' file names (UTF-8), in the gallery's folder
    std::vector<WtdeMod> mods;                    // GHWT:DE: the mods of its folder (Custom > Characters)
    std::map<std::string, ImportResult::LeftOut> left_out;  // GHWT:DE: those its last import left out, by folder
    // The kinds imported by an older version of their importer (import_versions.h), by name: importing again brings
    // what changed. DLC > Import, its section and the DLC tab say so.
    std::vector<std::string> outdated;
  };
  struct CharacterImportJob {
    SourceGame game = SourceGame::kGh3;
    std::string source;  // UTF-8, for the card and the log
    std::atomic<int> done{0}, total{0};
    std::atomic<bool> cancel{false};
    std::future<ImportResult> result;
    std::chrono::steady_clock::time_point start;
  };
  // The content index of every package (game::kDlcIndex, dlc_index.h): made off the UI thread when Play is pressed,
  // Play waiting for it (HoldsPlay); not again within kDlcIndexRepeat of the last (Play pressed again once it is done).
  void PollDlcIndex();
  std::future<DlcIndexResult> dlc_index_job_;
  std::chrono::steady_clock::time_point dlc_index_at_{};

  // The downloaded World Tour songs' charts (game::kDlcCharts, dlc_charts.h; page_dlc_charts.cpp): looked at each time
  // the DLC folder is read or a package is switched, those the player accepts converted, and the window that offers it.
  struct ChartsJob {
    std::atomic<bool> cancel{false};
    std::atomic<int> done{0};
    int total = 0;
    bool quiet = false;  // accepted before: no window
    std::future<DlcChartsResult> result;
  };
  struct ChartsWindow {
    bool wanted = false, open = false, opened = false;
    bool asked = false;  // looked again for a package the player said is there
    int step = -1;
    float height = 0;
    std::optional<DlcChartsResult> result;
  };
  void StartCharts(std::vector<DlcChartSong> songs, bool quiet);
  void PollDlcCharts();
  void DrawDlcCharts();
  std::future<DlcChartsSurvey> charts_looking_;
  std::optional<DlcChartsSurvey> charts_;
  bool charts_again_ = false;    // the content changed while it was looked at
  bool charts_offered_ = false;  // the window opened by itself this session
  std::unique_ptr<ChartsJob> charts_job_;
  ChartsWindow charts_window_;

  // DLC > Setlist Manager (setlists.h, page_setlists_board.cpp; game::kSetlistManager).
  void SetlistsBoard(const ImRect& window);
  void ReadSetlists();
  void PollSetlists();
  void SaveSetlistsNow(Setlists lists, const std::string& done);
  std::future<SetlistSurvey> setlists_looking_;
  std::optional<SetlistSurvey> setlist_survey_;
  bool setlists_stale_ = false;  // the packages changed since the survey
  Setlists setlists_;
  std::string setlists_chosen_;            // the row: "f:<path>", "i:<path>", "s:<crc>", "reload"
  std::set<std::string> setlists_folded_;  // the folders folded by the player
  uint32_t setlists_preset_ = SetlistPresets().front().crc;  // the game chosen in the panel
  std::string setlists_notice_;            // what the last change did, or why it could not
  bool setlists_failed_ = false;
  int setlists_frame_ = -2;  // the last frame the page was drawn in
  int setlists_hint_ = 0;    // the focused row: 1 a folder, 2 a source

  void CharactersCategory(const ImRect& rect);
  void PollCharacters();
  void ReadCharacterSources();
  void BrowseCharacterSource(SourceGame game);
  void StartCharacterImport(SourceGame game, const std::filesystem::path& source, const ImportWhat& what = {});
  void RemoveImportedCharacters(SourceGame game);
  void SetLooksOn(const std::vector<std::string>& ids, bool on);
  bool CharacterImportRunning() const { return character_import_ != nullptr; }
  std::future<std::vector<CharacterSource>> character_scan_;
  std::optional<std::vector<CharacterSource>> character_sources_;
  bool character_rescan_ = false;  // a change while the sources were read: read them again
  std::unique_ptr<CharacterImportJob> character_import_;
  std::shared_ptr<DialogResult> character_dialog_ = std::make_shared<DialogResult>();
  SourceGame character_dialog_game_ = SourceGame::kGh3;
  std::string characters_notice_;  // under a source's name: what the last import or removal did
  bool characters_notice_error_ = false;
  int characters_looks_on_ = 0;  // the looks on in packs that are on, against game::kCharacterImportMaxLooks
  SourceGame characters_notice_game_ = SourceGame::kGh3;  // the source game it is about
  int characters_focus_kind_ = 0;  // the footer's hints: 0 a button, 1 a character, 2 a look, 3 a game, 4 a band
  std::string character_pack_to_enable_;  // a pack just imported: switched on once the Mods folder is read again

  // The Mods tab's Import section (page_import.cpp; game::kCharacterImport): a row per source game (not GH III, Gustavo
  // 2026-12-02), its kinds ticked (all at first), Import or Import again for its ticked kinds, Choose…, Delete; Import
  // all ticked queues every found game's. Characters and instruments are imported now; venues and highways come later.
  void ImportCategory(const ImRect& rect);
  bool ImportTicked(SourceGame game, const char* kind);
  void StartImport(SourceGame game, const std::filesystem::path& source);
  std::map<std::string, bool> import_unticked_;  // "<game>/<kind>" the player unticked
  std::vector<SourceGame> import_queue_;         // Import all ticked: the games waiting for their turn
  int import_focus_kind_ = 0;                    // the footer's hints: 0 a button, 1 a tick
  // GXNova's DLC tab (page_import_board.cpp; Gustavo's 2026-12-11 design, WoR-DLC-Importar*): Import's list of source
  // games (a card each: its state, its buttons, its switch for all it brought) with the chosen one's panel, a source
  // game's page (at its left the way back, its card and what it brought; its songs with a search, characters with
  // their band and guests, instruments, venues with their encore, highways; the chosen row's panel), and Custom's
  // (coming soon). Each switch is written at once into the options; the game reads them when it starts.
  void ImportListBoard(const ImRect& window);
  void ImportGameBoard(const ImRect& window);
  void CustomBoard(const ImRect& window);
  void CustomCharactersBoard(const ImRect& window);  // page_custom_board.cpp
  void CustomSongsBoard(const ImRect& window);       // page_custom_songs_board.cpp
  // Everything a source game brought on or off: its songs, looks, instruments, venues and highways (its pack switched
  // on too when it was off).
  void SetGameAllOn(SourceGame game, bool on);
  // What a source game brought, and how much of it is on (its pack switched off: its characters, instruments off).
  struct GameCounts {
    int songs = 0, songs_on = 0;
    int looks = 0, looks_on = 0;
    int instruments = 0, instruments_on = 0, guitars = 0, basses = 0;
    int venues = 0, venues_on = 0;
    int highways = 0, highways_on = 0;
    bool pack_off = false;
    int Total() const { return songs + looks + instruments + venues + highways; }
    int On() const { return songs_on + looks_on + instruments_on + venues_on + highways_on; }
  };
  GameCounts CountsOf(const CharacterSource& source) const;
  SourceGame import_game_ = SourceGame::kGhvh;  // the game whose page is open
  int import_part_ = 0;                          // its part: 0 songs, 1 characters, 2 instruments, 3 venues, 4 highways
  std::string import_list_chosen_;               // Import's chosen card (a game's id) or "all"
  std::string import_row_[5];                    // each part's chosen row
  std::string import_search_;                    // the songs' search (UTF-8)
  int import_venue_column_ = 0;                  // the venues' switch the controller is on: 0 active, 1 encore
  // The footer's hints: 0 a button, 1 a source's card, 2 a row with a switch, 3 a row with values, 4 the search, 5 a
  // group's row, 6 a venue's row.
  int import_board_hints_ = 0;

  // Custom > Characters (page_custom.cpp): GHWT:DE's folder, its mods and the preview of the one chosen.
  void CustomCharactersCategory(const ImRect& rect);
  // Custom > Songs (page_custom_songs.cpp): Clone Hero's, read and converted by clonehero_import.h on a thread.
  struct CloneHeroJob {
    std::atomic<int> done{0}, total{0};
    std::atomic<int> phase{0};             // CloneHeroProgress::phase
    std::atomic<double> seconds_left{-1};  // while converting; < 0: not known yet
    std::atomic<bool> cancel{false};
    std::chrono::steady_clock::time_point start;
    std::future<CloneHeroResult> result;
    std::shared_ptr<const CloneHeroChoice> choice;  // none: everything that changed
  };
  void ReadCloneHero();    // the library the last scan left
  // The same on a thread, while the drum generation writes the library (a library of 100,000 songs takes 0.5 s to read
  // and 1 s to sort into its lists): TakeCloneHeroRead puts it in place once read, and keeps the lists when the songs
  // are the same ones in the same folders (only their drums changed).
  void ReadCloneHeroLater();
  void TakeCloneHeroRead();
  struct LibraryRead {
    CloneHeroLibrary library;
    int charters = 0;
  };
  std::future<LibraryRead> songs_reading_;
  int songs_read_serial_ = 0;   // one more at each read; a read on the thread started before another is dropped
  int songs_reading_serial_ = 0;
  void BrowseCloneHero();  // a folder chosen: added to clonehero_folders and read (PollCloneHero)
  void StartCloneHero();
  // A scan of what the player chose (the scan's window, a song converted again); `only`: a chosen folder, or the folder
  // that holds the songs, read alone.
  void StartCloneHero(std::shared_ptr<const CloneHeroChoice> choice, std::filesystem::path only = {});
  void PollCloneHero();
  // The scan's window (page_rescan.cpp): what changed, by reason and by folder, each with
  // what converting it takes on this PC; the player ticks what is converted now.
  struct RescanJob {
    std::atomic<bool> cancel{false};
    std::future<CloneHeroSurvey> result;
    std::optional<CloneHeroSurvey> survey;
    std::filesystem::path only;                // a chosen folder, read alone
    std::vector<std::filesystem::path> under;  // a playlist's folders: only the songs under them
    std::set<std::string> ids;                 // a playlist without folders: only its songs
    std::string subject;                       // the folder's or the playlist's name
    std::vector<int> group_of;                 // each pending song's folder group
    std::vector<std::string> groups;           // the groups' names
    std::vector<bool> group_on;
    bool reason_on[size_t(CloneHeroReason::kCount)] = {};
    bool opened = false, focused = false;
    float height = 0;
  };
  void OpenRescan(std::filesystem::path only = {}, std::vector<std::filesystem::path> under = {},
                  std::set<std::string> ids = {}, std::string subject = {});
  void PollRescan();
  void DrawRescan();
  std::unique_ptr<RescanJob> songs_rescan_job_;
  // The sheet that adds a folder (what it holds, then its drummers) or makes the drummers of songs already in the
  // library (page_song_generation.cpp).
  struct AnalysisJob {
    std::filesystem::path scope;  // the folder being added
    bool adding = false;
    std::set<std::string> ids;    // the library's songs it is about, empty: all
    std::string subject;          // their playlist's name, or the song's
    bool opened = false;
    int step = 0;                 // 0 what was found, 1 the drummer
    bool step_shown = false;      // the step's first control has had the focus
    bool again = false;           // the songs of an earlier detector or another method too
    bool chosen = false;          // the player picked `choice` (until then: the one recommended)
    bool speed_asked = false;     // PollDrumSpeed, once a sheet
    DrumRates rates;              // the kept ones, until drum_rates_
    float height = 0;             // the sheet's, as last drawn
    CloneHeroDrums choice = CloneHeroDrums::kAi;
    std::atomic<int> done{0}, total{0};
    std::atomic<bool> cancel{false};
    std::future<SongAnalysis> result;
    std::chrono::steady_clock::time_point start;
    std::optional<SongAnalysis> report;
  };
  struct GenerationJob {
    DrumQueue queue;
    std::atomic<int> done{0}, failed{0}, remaining{0};
    std::atomic<double> rate{0};
    std::atomic<bool> cancel{false};
    std::future<void> result;
  };
  void AddSongFolder(std::filesystem::path scope);
  void AnimateDrummers(std::set<std::string> ids, std::string subject);
  bool BeginSongAnalysis();
  // How fast this PC hears the drums, and whether the AI starts: kept between launches, measured while the sheet is
  // open the first time.
  struct DrumSpeedJob {
    std::atomic<bool> cancel{false};
    std::future<DrumRates> result;
  };
  std::unique_ptr<DrumSpeedJob> drum_speed_;
  std::optional<DrumRates> drum_rates_;
  void PollDrumSpeed();
  void PollSongGeneration();
  void FinishSongGeneration();
  void QueueSongGeneration(const SongAnalysis& analysis, CloneHeroDrums choice, bool again);
  void ForgetSongGeneration(const std::filesystem::path& root = {});
  void ChangeSongGeneration(bool paused, bool cancel);
  // The generation's line of the page, `y` its top: what is being made, Pause and Cancel. Its height, 0 with nothing to say.
  float DrawSongGeneration(float left, float right, float y, std::vector<ImGuiID>& buttons);
  bool generation_finished_ = false;  // it ended while the launcher was open: said until the page is left
  bool generation_finished_seen_ = false;
  void DrawSongAnalysis();
  void SongAnalysisStep(AnalysisJob& job, float left, float width, float& y);
  std::unique_ptr<AnalysisJob> songs_analysis_;
  std::unique_ptr<GenerationJob> generation_job_;
  DrumQueue generation_queue_;
  bool generation_read_ = false;
  bool generation_hold_ = false;
  std::string generation_error_;
  int generation_seen_done_ = 0;
  std::chrono::steady_clock::time_point generation_refresh_;
  std::filesystem::file_time_type generation_library_time_;  // library.txt's when the page last read it
  std::optional<SongAnalysis> songs_after_scan_;
  std::filesystem::path songs_add_root_;
  CloneHeroDrums songs_after_scan_choice_ = CloneHeroDrums::kNone;
  void FilterCloneHero();  // songs_shown_: the rows of the search, the filter and the order
  // The library as playlists (playlists.h), in the order shown, made again when the library or the folders change. Each
  // holds its songs itself, so that the playlists a player makes (to come) can share them with the folders'.
  struct SongList {
    std::string key;      // PlaylistKey, kNoPlaylist for the songs in none
    std::string name;
    std::string own;      // its name when not renamed
    bool renamed = false;
    int depth = 0;
    bool parent = false;  // it has playlists inside
    std::vector<std::filesystem::path> folders;  // on the disk
    std::vector<int> songs;  // its songs and those of the playlists inside it, in their order: indices of the library's
  };
  void BuildCloneHeroLists();
  std::vector<SongList> songs_lists_;
  std::vector<std::vector<std::string>> songs_places_;  // each song's playlist and those inside it, by the names shown
  std::vector<int> songs_order_;                        // each song's place among all, playlist after playlist
  void AskSongListName(const std::string& key);  // the sheet that renames a list
  // "" its own name again. Why it cannot, else "" (renamed).
  std::string RenameSongList(const std::string& key, const std::string& name);
  std::string songs_list_;                      // the playlist shown, "" none: the songs of songs_view_
  std::set<std::string> songs_open_;            // the playlists unfolded (all folded at first)
  std::string songs_lists_key_;                 // the folders they were made from
  bool songs_lists_stale_ = true;
  ImGuiID songs_back_to_ = 0;                   // the list above the one with the focus (B goes there)
  std::unique_ptr<CloneHeroJob> songs_job_;
  std::shared_ptr<DialogResult> songs_dialog_ = std::make_shared<DialogResult>();
  CloneHeroLibrary songs_library_;
  int songs_charters_ = 0;
  bool songs_read_ = false;
  bool songs_rescan_ = false;
  std::shared_ptr<const CloneHeroChoice> songs_rescan_choice_;  // what that scan converts (none: everything changed)
  std::filesystem::path songs_rescan_only_;
  bool songs_dirty_ = true;
  std::vector<int> songs_shown_;  // indices into the library's songs, or its songs left out
  std::string songs_search_;
  enum class SongsView { kSongs, kDuplicates, kLeftOut };
  SongsView songs_view_ = SongsView::kSongs;  // without a playlist: every song, or those left out of the library
  uint32_t songs_part_ = 0;   // a CloneHeroPart the songs shown must have, 0: any
  void ShowSongs(SongsView view, std::string list = {});
  ImGuiID songs_panel_first_ = 0;     // the panel's first button, as last drawn (Right from a row)
  int songs_folder_menu_ = -1;        // the folders' menu: the folder chosen in it, its own menu to open
  int songs_folder_remove_ = -1;      // the folders' menu: the folder to stop reading
  // The folders compared with the library when the page opens, on a thread: the songs to add.
  struct ChangesJob {
    std::atomic<bool> cancel{false};
    std::future<CloneHeroChanges> result;
  };
  std::unique_ptr<ChangesJob> songs_changes_job_;
  std::optional<CloneHeroChanges> songs_changes_;
  std::chrono::steady_clock::time_point songs_changes_at_{};
  void LookForSongChanges();
  bool songs_upgrade_seen_ = false;   // whether the library was looked at for lists of before the playlists
  int songs_page_frame_ = -1;         // the frame the page was last drawn in
  bool songs_list_focused_ = false;   // the footer's hints: a list of the column has the focus (X is its options)
  enum SongSort { kSortTitle, kSortArtist, kSortYear, kSortCharter, kSortLength, kSortLevel, kSortPlaylist, kSortAlbum, kSortCount };
  int songs_sort_ = kSortTitle;
  bool songs_sort_picked_ = false;  // by the player; until then a playlist in its own order and All by title
  bool songs_descending_ = false;
  int songs_index_ = 0;   // the row chosen
  bool songs_scroll_top_ = false;
  std::string songs_notice_;
  bool songs_notice_error_ = false;
  std::future<std::optional<Rgba>> songs_art_loading_;
  std::string songs_art_wanted_, songs_art_shown_ = "-";  // the song whose album picture it is
  ImTextureID songs_art_ = ImTextureID_Invalid;
  int custom_focus_kind_ = 0;  // the footer's hints: 0 a button, 1 a character in the game, 2 one not imported, 3 a list, 4 one not compatible
  std::string custom_view_;            // the column's choice: "" all, "ghwtde" its own, "list:<name>"
  std::string custom_search_;          // the search's text (UTF-8)
  std::string custom_selected_;        // the look shown (its id), or a mod's folder when it is not imported
  CharacterPreview preview_;
  float preview_yaw_ = 0.0f;
  bool preview_dragging_ = false;
  double preview_touched_ = -10.0;     // when the player last turned it (it turns by itself 3 s after)
  bool preview_shown_ = false;         // drawn this frame (Busy: it turns)
  // Custom > Characters' lists (settings_.o.custom_lists): a small menu under a row (a character's: its list, a new
  // one; a list's: rename, up, down, delete), as Mods > Highway's folder menu; the name typed in the text sheet.
  struct CustomMenu {
    bool open = false;
    bool opened = false;
    ImRect anchor;
    float width = 300.0f;
    std::vector<std::string> labels;
    std::vector<ui::Icon> icons;
    int checked = -1;
    std::function<void(int)> pick;
  };
  CustomMenu custom_menu_;
  std::string custom_reveal_;  // after a list change: the row to focus and scroll to (a group, or "list:" and a name)
  void CustomMenuWindow();
  void AskCustomListName(int list, std::string group);  // list -1: a new list, `group` put in it
  void SetCustomList(const std::string& group, int list);  // -1: in none (GHWT:DE)
  // After a GHWT:DE import: a list for each folder under the chosen one holding two or more of its characters, for
  // the characters in no list yet (ImportResult::folders).
  void SuggestCustomLists(const std::vector<std::pair<std::string, std::string>>& folders,
                          const std::filesystem::path& root);
};

}  // namespace launcher
