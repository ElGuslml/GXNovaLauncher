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
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app.h"
#include "character_import.h"
#include "character_preview.h"
#include "clonehero_import.h"
#include "gh_options.h"
#include "gh_texts.h"
#include "highway.h"
#include "module.h"
#include "settings_rows.h"

namespace launcher {

class GuitarHero final : public Module {
 public:
  explicit GuitarHero(App& app);
  ~GuitarHero() override;

  void Poll() override;
  std::vector<const char*> BusyWith() const override;
  bool HoldsPlay() const override;
  void WaitForTasks() override;
  void ReleaseTextures() override;
  bool HasPage(Page page) const override;
  void Prepare(Page page) override;
  bool DrawPage(Page page, const SectionLayout& at) override;
  bool PageRows(Page page, SettingsRows& rows) override;
  float RowsWidth(Page page) const override;
  void DrawPanel(Page page, const ImRect& rect) override;
  void ResetPage(Page page) override;
  std::optional<Hints> WindowHints() const override;
  std::optional<Hints> PageHints(Page page) const override;
  void PlayOffer(const ImRect& rect) override;
  std::function<void()> PackGoes(const std::filesystem::path& folder) override;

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
  void InstrumentRows(SettingsRows& rows);

  // The Mods tab's Highway section (launcher 3.30, page_highway.cpp; game::kHighwayPreview): the preview at the rows'
  // right, or the gallery of the player's pictures over it (a popup: its own focus and buttons), the folder's dialog.
  void HighwayPanel(const ImRect& rect);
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
  // The Image row's value: Original, Random or the picture's name.
  std::string HighwayImageLabel() const;
  std::unique_ptr<highway::GameTextures> highway_game_;
  std::unique_ptr<highway::Pictures> highway_pictures_;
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
    std::vector<WtdeMod> mods;                    // GHWT:DE: the mods of its folder (Custom > Characters)
    std::map<std::string, ImportResult::LeftOut> left_out;  // GHWT:DE: those its last import left out, by folder
  };
  struct CharacterImportJob {
    SourceGame game = SourceGame::kGh3;
    std::string source;  // UTF-8, for the card and the log
    std::atomic<int> done{0}, total{0};
    std::atomic<bool> cancel{false};
    std::future<ImportResult> result;
    std::chrono::steady_clock::time_point start;
  };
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
  // Custom > Characters (page_custom.cpp): GHWT:DE's folder, its mods and the preview of the one chosen.
  void CustomCharactersCategory(const ImRect& rect);
  void CustomSongsCategory(const ImRect& rect);
  // Custom > Songs (page_custom_songs.cpp): Clone Hero's, read and converted by clonehero_import.h on a thread.
  struct CloneHeroJob {
    std::atomic<int> done{0}, total{0};
    std::atomic<bool> cancel{false};
    std::chrono::steady_clock::time_point start;
    std::future<CloneHeroResult> result;
  };
  void ReadCloneHero();    // the library the last scan left
  void BrowseCloneHero();  // a folder chosen: added to clonehero_folders and read (PollCloneHero)
  void StartCloneHero();
  void PollCloneHero();
  void FilterCloneHero();  // songs_shown_: the rows of the search, the filter and the order
  std::unique_ptr<CloneHeroJob> songs_job_;
  std::shared_ptr<DialogResult> songs_dialog_ = std::make_shared<DialogResult>();
  CloneHeroLibrary songs_library_;
  int songs_charters_ = 0;
  bool songs_read_ = false;
  bool songs_rescan_ = false;
  bool songs_dirty_ = true;
  std::vector<int> songs_shown_;  // indices into the library's songs, or its songs left out
  std::string songs_search_;
  int songs_filter_ = 0;  // 0 all, 1 guitar, 2 bass, 3 drums, 4 the songs left out
  int songs_sort_ = 0;    // the column: 0 title, 1 artist, 2 year, 3 charter, 4 length, 5 level
  bool songs_descending_ = false;
  int songs_index_ = 0;   // the row chosen
  bool songs_scroll_top_ = false;
  std::string songs_notice_;
  bool songs_notice_error_ = false;
  std::future<std::optional<Rgba>> songs_art_loading_;
  std::string songs_art_wanted_, songs_art_shown_ = "-";  // the song whose album picture it is
  ImTextureID songs_art_ = ImTextureID_Invalid;
  int custom_focus_kind_ = 0;  // the footer's hints: 0 a button, 1 a character in the game, 2 one not imported, 3 a list, 4 one not compatible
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
