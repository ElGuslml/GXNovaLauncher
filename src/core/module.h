// What a module adds to the launcher: pages, options and files that only some games have (Guitar Hero's imports, songs and
// note highway: modules/guitar_hero/). A game takes a module with recomp_launcher_add's MODULES; without one the launcher is the
// common pages alone (module_none.cpp), and nothing of a module's is compiled.
//
// The common code calls a module through this file only. A launcher has one module at most: MakeModule and the two option
// functions are defined once, by the module's files or by module_none.cpp.

#pragma once

#include <imgui.h>
#include <imgui_internal.h>

#include <filesystem>
#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "settings.h"

namespace launcher {

// kDlc only when the game takes downloadable content (game::kHasDlcPage). The Settings tab's categories, kDisplay to
// kOnline (launcher 3.28): kEffects only when the game has screen effects to turn off, kOnline only when the game plays
// online (game::kHasOnline); the others always. kProfiles .. kProfileEdit are not tabs: the header's avatar opens
// kProfiles, the others follow from it.
// Launcher 3.30 (Gustavo's "mods-galeria" mockup): Mods is a tab of its own, its sections kModsHighway to kModsTools,
// and Updates the Settings tab's last category. Launcher next: kModsPacks, the mod packs, only when the game has them
// (game::kHasModPacks); kModsCharacters, the characters imported from other games (game::kCharacterImport); then
// (GHWoRRecomp 2026-12-02, Gustavo's plan) kModsImport first, where the other games' characters, instruments, venues
// and highways are imported, and kModsInstruments after Characters, the imported guitars and basses (both with
// game::kCharacterImport). The tab is kModsImport: a game without it opens on its first section with rows.
enum class Page : int {
  kPlay, kDlc, kAchievements, kModsImport, kModsHighway, kModsGameplay, kModsTiming, kModsStage, kModsSound, kModsTools, kModsPacks,
  kModsCharacters, kModsInstruments, kCustomCharacters, kCustomSongs, kControls,
  kDisplay, kGraphics, kEffects, kAudio, kGame, kOnline, kUpdates,
  // GHWoRRecomp 2026-12-17: Settings > Saves, the saves' backups (save_backups.h); drawn before Updates.
  kSaves,
  kProfiles, kProfile, kProfileGame, kProfileEdit,
  // GXNova's DLC tab (Gustavo's 2026-12-11 design, WoR-DLC-*): kDlc the official DLC, then the module's Import (its
  // source games), a source game's page (what its import brought, switched on and off) and Custom (coming soon); under
  // the DLC tab, in GXNova's board. kDlcSetlistManager: the downloaded songs told apart by their game (by Jazzverso).
  kDlcImport, kDlcImportGame, kDlcCustom, kDlcCustomCharacters, kDlcCustomSongs, kDlcSetlistManager, kCount
};
// The DLC tab's sections (GXNova): the official DLC and the module's.
inline constexpr bool IsDlcPage(Page page) {
  return page == Page::kDlc || (page >= Page::kDlcImport && page <= Page::kDlcSetlistManager);
}
// The Settings tab's categories, kDisplay to kSaves.
inline constexpr bool IsSettingsPage(Page page) { return page >= Page::kDisplay && page <= Page::kSaves; }
// The Mods tab's sections, kModsImport to kModsInstruments.
inline constexpr bool IsModsPage(Page page) { return page >= Page::kModsImport && page <= Page::kModsInstruments; }
// The Custom tab's sections (GHWoRRecomp 2026-12-10: the community's content), kCustomCharacters to kCustomSongs.
inline constexpr bool IsCustomPage(Page page) { return page >= Page::kCustomCharacters && page <= Page::kCustomSongs; }

// The footer's hints (shell.cpp): kA .. kY and kView are ui::Button's (the same order).
// kUpDown: up and down in a box (GXNova's "Navigate"), kArrows left and right.
enum class HintKey { kA, kB, kX, kY, kLB, kRB, kView, kBumpers, kArrows, kUpDown };
struct Hint {
  HintKey key;
  const char* label;
};
using Hints = std::vector<Hint>;

// Where a section of the Mods or Custom tab goes (page_settings.cpp's layout), in pixels.
struct SectionLayout {
  ImRect page;       // the page: between the header and the footer
  float rows_left;   // the rows' column, under the intro's line
  float rows_right;
  float top;         // its first row
  float foot_top;    // the line at its foot, 52 dp high
  float intro_y;     // the intro's line
};

// A module's notice on the official DLC's page (GXNova's): a card under the folder's, its button, and what its panel says.
struct DlcNotice {
  std::string title;
  std::string text;
  std::string action;  // empty: no button
  std::string more;    // the panel's text; empty: `text`
  bool warning = false;
};

class App;
class SettingsRows;

class Module {
 public:
  virtual ~Module() = default;

  // --- Every frame, and the launcher's end ---

  // What its threads brought, before the page is drawn.
  virtual void Poll() {}
  // What keeps the launcher drawing ("the imported characters"), for Busy and the log.
  virtual std::vector<const char*> BusyWith() const { return {}; }
  // Whether only a progress bar moves (work on a thread): 30 frames a second are enough, the rest is the work's.
  virtual bool Progressing() const { return false; }
  // Quiesce background work before testing whether Play needs to wait.
  virtual void PreparePlay() {}
  virtual bool HoldsPlay() const { return false; }
  // Optional content over the current launcher page.
  virtual void DrawOverlay() {}
  // Closing: its threads stopped or waited for.
  virtual void WaitForTasks() {}
  // Before the graphics device goes.
  virtual void ReleaseTextures() {}

  // --- Its pages ---

  // Whether it has anything for a section of the Mods or Custom tab (Page::kModsImport .. kCustomSongs): one of its own,
  // or rows in a common one. The tab shows the section then.
  virtual bool HasPage(Page) const { return false; }
  // A page with something new to see: how much (0: nothing), drawn as a count beside its section in the DLC tab; the
  // DLC tab itself has a dot when Page::kDlcImport has one. Asked each frame, so it may start its own reading.
  virtual int PageBadge(Page) { return 0; }
  // A section is about to be drawn: what it shows read, the first time.
  virtual void Prepare(Page) {}
  // A section it draws whole. False: the common rows.
  virtual bool DrawPage(Page, const SectionLayout&) { return false; }
  // A section's rows, all of them (page_settings.cpp draws them). False: the game's switches of the section only.
  virtual bool PageRows(Page, SettingsRows&) { return false; }
  // A section's rows narrower, in dp, and what is drawn at their right (DrawPanel); 0: the whole width.
  virtual float RowsWidth(Page) const { return 0.0f; }
  virtual void DrawPanel(Page, const ImRect&) {}
  // Reset (X) on a section: its own options to their defaults, after the game's switches of the section.
  virtual void ResetPage(Page) {}
  // GXNova's DLC tab (Page::kDlcImport .. kDlcSetlistManager): the page drawn in `window` (the board's, between its two bars;
  // the DLC tab's sections at the left are the common code's, but on kDlcImportGame, whose own column it draws). False:
  // nothing of its own there.
  virtual bool DrawBoard(Page, const ImRect& window) {
    (void)window;
    return false;
  }
  // GXNova's Customize sections drawn by the common board: a window of its own over the section's rows and panel
  // (`area`; Customize > Highway's gallery). True while it is open: the board then draws neither.
  virtual bool BoardOverlay(Page, const ImRect& area) {
    (void)area;
    return false;
  }
  // The footer's hints while a window of its own is open, and on a page; none: the common ones.
  virtual std::optional<Hints> WindowHints() const { return {}; }
  virtual std::optional<Hints> PageHints(Page) const { return {}; }

  // --- In the common pages ---

  // A mod pack's folder is about to be deleted; what it returns is called after it was.
  virtual std::function<void()> PackGoes(const std::filesystem::path& folder) {
    (void)folder;
    return {};
  }
  // The player's downloadable content was read (dlc.h), or a package switched on or off: called from the UI thread.
  virtual void DlcRead() {}
  // Its notice on the official DLC's page, and its button pressed.
  virtual std::optional<DlcNotice> DlcPageNotice() const { return {}; }
  virtual void DlcPageNoticePressed() {}
};

// The launcher's module, its pages on `app`; never null.
std::unique_ptr<Module> MakeModule(App& app);

// Its options: read with the launcher's (LoadSettings) and written among them (SaveOptions).
void LoadModuleOptions(const Config& config, const std::filesystem::path& exe_dir);
void SaveModuleOptions(std::ostream& file);

}  // namespace launcher
