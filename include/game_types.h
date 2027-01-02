// The types of a game's profile (the game's launcher/game.h): what each of its lists holds. The same for every game.

#pragma once

#define GXNOVA_HAS_MIDI_PROFILE 1

#include "gxnova_mode.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace launcher::game {

// The Graphics page's frame rate row (game.h's kFrameRates): a value of kFrameRateCvar and the frame rate it gives. A
// boolean cvar (kFrameRateIsBool: the values are 0 and 1, as a game's 60 FPS switch) or a number (the emulated vblank's
// rate, video_mode_refresh_rate, which some games follow). A rate above 60 is offered only where the monitor reaches
// it, and marked experimental.
struct FrameRate {
  int value;
  int fps;  // 0: "Unlimited" (launcher 3.31), the game's own ceiling
};

// Settings > General's streamer mode (game.h's kStreamer): the game writes the song playing to a text file for OBS. Its
// switch's cvar, its format's (a text with placeholders: %s the song, %a the artist, ...) and that format's
// default, and the folder in the game's user data where the file is (a row opens it).
struct StreamerMode {
  const char* on_cvar = nullptr;
  const char* format_cvar = nullptr;
  const char* default_format = "";
  const char* folder = "";
};

// One of the game's own venues (game.h's kGameVenues, the Guitar Hero module's Customize > Stage): the game's key for
// it, as the list of those switched off has it (kGameVenuesOffCvar), and its name.
struct GameVenue {
  const char* id;
  const char* name;
};

// A language of the game (game.h's kLanguages, the Game page's language row): an XLanguage id (user_language:
// 1 English, 2 Japanese, 3 German, 4 French, 5 Spanish, 6 Italian, 7 Korean, 8 Traditional Chinese, 9 Portuguese,
// 10 Simplified Chinese, 11 Polish, 12 Russian) with its name in its own words (UTF-8; the launcher draws other scripts
// with Windows' fonts). A game with two versions of a language lists it twice, the second with a boolean cvar set when
// it is chosen (Kameo's Latin American Spanish). Until one is chosen, the Windows display language's: the entry whose
// `locales` (a locale name prefix, "es-ES") matches the user's locale best, or the first with that id.
struct Language {
  uint32_t id;
  const char* name;
  const char* variant_cvar;  // null: none
  const char* locales;       // null: any locale of the language
};

// Where a switch of the game's own is shown in the Settings tab (launcher 3.28, Gustavo's "propuesta A v2": Display,
// Graphics, Effects, Audio, Game, Mods, Online):
// - kGame: the Game category, under "Other" (before 3.28 the Game category's only place; a game that has not chosen
//   another keeps its switches there);
// - kScreenEffects: the Effects category, the game's post-processing (each turned off by a cvar of its src/);
// - kStart: the Game category, "Starting the game" (the intro videos);
// - kSmoothness: the Display category, "Smoothness", after the frame rate and V-Sync;
// - kUpscaling: the Graphics category, under Upscaling (NativeXRenderer only; `shown` says with which upscaling);
// - kModsHighway, kModsHighwayLook, kModsStage, kModsSound, kModsTools: the Mods tab's sections (launcher 3.30): the
//   Highway section's "Shape" and "Look" groups, Stage, Sound, and Tools (before the launcher's Debug keys);
// - kModsNoteEffects, kModsVenues (launcher 3.37): the Highway section's last group, "Note effects" (the flames and
//   sparks on the strike line), and the Stage section's "Venues in Quickplay" (the venues the game may pick at random),
//   each with its group's title only where the game has rows in it;
// - kModsGameplay (launcher 3.38): the Mods tab's Gameplay section, after Highway (how the game takes your input: GH
//   Warriors of Rock's infinite front-end and sustain drop leniency), shown where the game has rows in it.
// - kModsTiming (GXNova, GHWoRRecomp 2026-12-13): the Customize tab's Hit window section, after Gameplay (how the game
//   judges a note: its window, the strum and HOPO leniencies, anti-ghosting), usually rows governed by a preset (a
//   Choice's `preset`, kPresetValues), shown where the game has rows in it.
enum class ToggleGroup {
  kGame, kScreenEffects, kStart, kSmoothness, kUpscaling, kModsSound, kModsTools, kModsHighway, kModsStage,
  kModsHighwayLook, kModsNoteEffects, kModsVenues, kModsGameplay,
  // GXNova: what applies to every imported venue (the module's DLC > Import, a game's venues).
  kImportedVenues, kModsTiming
};

// When a switch under Upscaling is shown (it is ignored otherwise; its value is kept): always, while something enlarges
// the 3D scene (AMD FSR 3.1 or NVIDIA DLSS, their antialiasing alone included, or a lower resolution on the 3D scene
// only), or while NVIDIA DLSS upscales (not DLAA).
enum class ToggleShown { kAlways, kSceneUpscaled, kDlssUpscales };

// A switch of the game's own (game.h's kToggles): a boolean cvar with a row in the Settings tab; its title, hint and help
// are game.cpp's (GameTexts::toggles and toggle_help, in the same order). `needs`: another switch's cvar that must
// be on for this one to be (GH Metallica's grain needs its color correction); while that one is off, this one is off
// and cannot be changed, and its row is drawn under that one's, indented. Launcher 3.32: `needs` may name a row with
// several values (kChoices) of the same group instead: the switch is drawn right under that row, indented, and locked
// with its value while the row is at its default (GH Warriors of Rock's notes' speed under the highway perspective).
struct Toggle {
  const char* cvar;
  bool default_value;
  ToggleGroup group = ToggleGroup::kGame;
  const char* needs = nullptr;
  ToggleShown shown = ToggleShown::kAlways;
};

// A row of the game's own with several values (game.h's kChoices, launcher 3.29): a cvar written as one of `values`
// (as they go into the options file: a number, or with `quoted` a string in quotes), `default_value` one of them. Its
// title, hint and help are game.cpp's (GameTexts::choices and choice_help, in kChoices' order); each value is shown
// by its label in GameTexts::choice_values, or where that has none by the value itself followed by `suffix` (" %").
// In its group the rows come after the group's switches. A value in the file that is none of them reads as the
// default.
struct Choice {
  const char* cvar;
  std::span<const char* const> values;
  const char* default_value;
  ToggleGroup group = ToggleGroup::kGame;
  const char* suffix = "";
  bool quoted = false;
  // Launcher 3.30: a switch's cvar this row is under (indented); while that switch is off the row is locked.
  const char* needs = nullptr;
  // GXNova: the cvar of a switch this row replaced (its first value is that switch off, e.g. a strength of 0 %): an
  // options file with that switch false reads as the first value.
  const char* off_switch = nullptr;
  // GXNova (GHWoRRecomp 2026-12-13): the cvar of a preset row (another Choice) this row is governed by. While that row
  // is not at kPresetCustom the row shows the preset's value (kPresetValues; "-" where the preset has none) and is
  // locked; at kPresetCustom it takes its own. Choosing kPresetCustom starts the rows from the preset chosen before.
  const char* preset = nullptr;
  // GHWoRRecomp 2026-12-15: the row is shown only while another row (a Choice's cvar) is at one of these values,
  // separated by '|' (the preset's value where a preset governs that row): a setting the other one does not use.
  const char* shown_row = nullptr;
  const char* shown_values = nullptr;
};

// A preset row's value that leaves the rows it governs to the player (Choice::preset).
inline constexpr const char* kPresetCustom = "custom";

// What a preset sets (game.h's kPresetValues, GXNova): while the row `preset_cvar` is at `preset`, the row `cvar`
// (governed by it) shows `value`, one of its values.
struct PresetValue {
  const char* preset_cvar;
  const char* preset;
  const char* cvar;
  const char* value;
};

// Launcher 3.30: the Mods tab's Highway section (game.h's kHighwayPreview): a gallery of the player's pictures for the
// note highway (a folder, one picture or a random one at each song, favorites, bright ones darkened toward black) and a
// preview drawn from the installed game's own files. The cvars the game reads (its src/), and where its files are.
// Launcher 3.39: a game without the pictures leaves the first seven fields null (folder_cvar to folder): the section
// keeps the preview and the shape and look rows, without the Background group, Dim bright pictures and the gallery.
struct HighwayGallery {
  const char* folder_cvar;      // the pictures' folder (null: no pictures, launcher 3.39)
  const char* image_cvar;       // a picture of it, "<random>", or "" for the game's own
  const char* random_from_cvar; // "all" or "favorites"
  const char* favorites_cvar;   // names separated by |
  const char* dim_cvar;         // "off", "auto" or a percent, for every picture
  const char* image_dims_cvar;  // name:value separated by |
  const wchar_t* folder;        // the default folder's name in the game's user data folder
  // The rows the preview follows (game::kChoices' cvars, percentages): the scale, the length, the perspective, the
  // opacity; the style's and its value for the black highway (with dark_entry, no row but the key of older files).
  const char* scale_cvar;
  const char* length_cvar;
  const char* perspective_cvar;
  const char* opacity_cvar;
  const char* style_cvar;
  const char* dark_style;
  // Launcher 3.32: a switch's cvar (kToggles) that keeps the notes' speed at the strike line whatever the perspective
  // (the time on the highway times the perspective's speed there, as the game does); null: none.
  const char* keep_speed_cvar = nullptr;
  // GXNova: the pictures switched off (DLC > Import, a game's highways; names separated by |): out of the gallery and of
  // a random choice. Null: none.
  const char* hidden_cvar = nullptr;
  // The row that narrows or widens the highway at the same height (game::kChoices' cvar, percentages); null: none.
  const char* width_cvar = nullptr;
  // Launcher next: the black highway is an entry of the gallery, after Original and Random (image_cvar "<dark>", which
  // the game draws), in place of the style's row. A file with style_cvar at dark_style is read as that entry.
  bool dark_entry = false;
};

// Launcher next: a folder of the installed game (relative to assets\, with /) and how many files the disc has in it, not
// in its subfolders. Play counts them (install.h, FindMissingFiles).
struct GameFolder {
  const char* path;
  int files;
};

// Launcher next: a picture of the game's own files that the launcher's background can be (game.h's kBackdropArt;
// Settings > General > Background): an .img of one of its paks, read from the player's copy.
struct BackdropArt {
  const char* id;         // in the launcher's options
  const char* name;       // shown under it, a name that is the same in every language
  const wchar_t* pak;     // relative to the game's files
  uint32_t key;           // the .img entry's full name key
  bool venue = false;     // a place, else a character: its group in the gallery
  bool other = false;     // the same character's other form (the launcher says "warrior" after its name)
  // The part that stays in view when the window's shape cuts it, across and down (0-1).
  float focus_x = 0.5f, focus_y = 0.5f;
  // Its shape as the game draws it, when it is not its pixels' (a 1024 x 512 one over the whole 16:9 screen); 0: its
  // pixels'.
  float aspect = 0.0f;
};

// The preview's assets in the installed game (launcher 3.30): a Neversoft pak (CHNK-compressed; launcher 3.34: or one
// raw deflate stream, with its .pab beside it as Guitar Hero III's engine keeps them), the texture dictionary in it,
// and the textures by their keys (the dictionary's keys); and the highway's shape, the game's own values (in the game's
// 1280 x 720; its src/mods.cpp changes them the same way).
struct HighwayAssets {
  const wchar_t* pak;           // relative to the game's files, e.g. data/compressed/ZONES/z_in_game.pak.xen
  uint32_t dictionary;          // the .tex entry's full name key
  // The highway, a sidebar, a string, a beat line, the strike line's ring, a gem's rim, its colored body and its cap,
  // a sustain.
  uint32_t highway, sidebar, string, fretbar, collar, gem_base, gem_color, gem_cap, sustain;
  float playline;               // the strike line's y
  float height;                 // from the far end to it
  float top_width, bottom_width;
  double perspective_fact, perspective_exp;  // GeneratePosTable's f and e
  int rows;                     // its rows (real_highway_lines)
  float crossing_time;          // seconds a note takes over the highway (Expert)
  float highest_top;            // the far end no higher than this y (the game's length limit)
  float tiling;                 // the texture's repeats over the highway (ghighwaytiling)
  // Launcher 3.31.1: the highway's texture from another pak and dictionary (GH5 keeps it in global.pak.xen's
  // judy_1_highway.tex, the gems in z_in_game.pak.xen's basic_gems.tex); nullptr: from `pak` and `dictionary`.
  const wchar_t* highway_pak = nullptr;
  uint32_t highway_dictionary = 0;
  // Launcher 3.34: a game whose notes and strike line rings are a texture per lane (Guitar Hero III's engine: green,
  // red, yellow, blue, orange), drawn as they are; nullptr: GH5's grey layers (gem_base, gem_color, gem_cap, collar)
  // tinted by the lane's color, and those keys may then be 0.
  const uint32_t* lane_gems = nullptr;
  const uint32_t* lane_collars = nullptr;
  // Launcher 3.39: the gem's cap drawn this much narrower than the gem (GH Metallica's nb_cap1_base_01, a chrome cap
  // that sits inside the cup's ring); 1: as wide, as GH5's layers.
  float gem_cap_scale = 1.0f;
  // The y the highway's scale keeps still (the strike line and the far end move toward it); 0: the strike line.
  float scale_anchor = 0.0f;
};

// The preview drawn as the game's engine draws its highway (the Guitar Hero module's highway_render.h): every sprite in
// its place, and a loop of notes that are hit, with the flames, the sparks, a star phrase and Star Power. For a game on
// Guitar Hero 5's engine whose kHighwayAssets dictionary has the textures by Warriors of Rock's names; without it the
// preview is the module's approximation.
struct HighwayScene {
  bool drawn = false;
  // The switches (game::kToggles' cvars) that hide an effect, off in the preview too; null: always shown.
  const char* hit_cvar = nullptr;         // the flame and the sparks of a hit
  const char* star_power_cvar = nullptr;  // the same in Star Power
  const char* sustain_cvar = nullptr;     // a held note's sparks
  const char* open_note_cvar = nullptr;   // an open note's wave
  // The notes' colours (gem_color_profile.h), Customize > Highway > Note colors; null: no such row. The game reads the
  // option (a profile's file name, or one of its disc's sets) and the profile's file (gem_color_file.h).
  const char* colors_cvar = nullptr;
  // Its scripts, <scripts>.pak.xen and .pab.xen relative to its files, where the disc's own sets are; null: none shown.
  const wchar_t* scripts = nullptr;
};

// A control's keys by default where they are not the SDK's (game.h's kKeyboardDefaults: the Keyboard page's "Reset to
// defaults", and a control the files do not set): a keybind_* cvar and its keys, as the game's src/startup.cpp writes
// them.
struct KeyDefault {
  const char* cvar;
  const char* keys;
};

// A function of the game, as the Keyboard and Gamepad pages show it in place of the Xbox 360 control it is on (game.cpp's
// GameControlsFor; GH Metallica's mockup: "Green fret" where the launcher said "A button"): its chip, a square of a
// color or a short text on grey, and its names.
struct GameControl {
  int bind;              // the Xbox 360 control: a Bind of settings.h
  const char* chip;      // the chip's text (UTF-8; an up or down arrow draws one), or "": color only
  uint32_t chip_color;   // 0xRRGGBB
  uint32_t chip_text;    // 0xRRGGBB
  const char* name;      // the function, in the launcher's language
  // The Controls tab's value for a control the controllers cannot move (the D-pad, a stick): its name on the
  // controller ("Right stick").
  const char* on_pad = nullptr;
};
struct GameControlGroup {
  const char* title;
  std::vector<GameControl> controls;
};
// A real guitar's functions, for a game that sets kGuitarControlsApart (game.cpp defines it then): a controller's are
// GameControlsFor, on the controller's own layout.
const std::vector<GameControlGroup>& GameGuitarControlsFor(uint32_t language);
// The keyboard's functions, for a game that sets kGuitarControlsApart (game.cpp defines it then, launcher 3.33.2): the
// keyboard plays as a guitar in the menus and on the game's controller layout in a song (the SDK's
// keyboard_guitar_layout = "gh3" for a keyboard the game is told is a gamepad, its change 126), so its page names a
// guitar's frets on its own keys, without a strum.
const std::vector<GameControlGroup>& GameKeyboardControlsFor(uint32_t language);

// What the game does with an installed package it does not read (DlcRule): the DLC page's note on such a package.
enum class DlcForeign {
  kUnused,       // it passes it by (GH Metallica reads only Death Magnetic's adl1.pak)
  kDamaged,      // it reports the package damaged at start (GH Warriors of Rock)
  kDisablesAll,  // it reports a damaged package and turns off every DLC (Guitar Hero 5)
  kSongsFail,    // it lists the package's songs, which do not play, and some close it (The Beatles: Rock Band)
};

// Which installed packages the game reads (game.h's kDlcRule; the DLC page, dlc.cpp). One it does not read is turned
// off, moved out of the game's content folder, until the player turns it on. With none of `files`, `manifest_prefix`
// and `song_origin`, every package is read: no check.
struct DlcRule {
  // The package holds one of these files at its root, in lower case (GH Metallica: "adl1.pak.xen").
  std::span<const char* const> files;
  // Neversoft's manifests (Guitar Hero 5 and later): the game knows a package by the QBKey of its display name, made
  // lower case with every other character than a letter or a digit an underscore, of its first `name_length`
  // characters. It reads a package whose key is in a manifest: "<manifest_prefix><key, %x>.pak.xen" in the package
  // itself, another package's file of that prefix, or `known_names`, the list on the game's disc.
  const char* manifest_prefix = nullptr;
  size_t name_length = 128;
  std::span<const uint32_t> known_names;
  // Harmonix's song packages (launcher 3.43): the package's songs\songs.dta gives a song this game_origin, in lower
  // case (The Beatles: Rock Band's "beatles"; the other Rock Bands' songs say rb1, rb2, rb3, ugc or nothing). The
  // header's title ID cannot tell: the community's packages for a game carry its title ID or another one.
  const char* song_origin = nullptr;
  DlcForeign foreign = DlcForeign::kUnused;
};

// Launcher 3.40: saved-game packages (content type 1) the game reads as its downloadable content (game.h's
// kDlcSavedGames; the DLC page in kFolder mode, the SDK's change 129 listing them as such). Rock Band 2's songs exported
// from the first Rock Band: each a saved game of 45410829 with the songs folder at its root, read as a song DLC.
// Without title IDs (the default), the DLC folder's saved games are passed by, as before.
struct DlcSavedGames {
  std::span<const uint32_t> title_ids;  // the games that saved them
  const char* root_folder = nullptr;    // a folder they hold at their root, in lower case (another save of the same
                                        // game, Rock Band's "netcache", has none); null: any
};

// A part of the game's art, in the art's own units (its SVG's viewBox): game.h's kArtCorner (unused since 3.35).
struct ArtPart {
  float left, top, right, bottom;
};

// How the DLC page gives the game its downloadable content (game.h's kDlcMode).
enum class DlcMode {
  // The packages of a folder the player chooses are extracted into the game's content folder, each by the game itself
  // (its --install_content tool mode, the SDK's change 44), as the launchers before 3.16 did.
  kInstall,
  // The player's DLC folder, every game's packages in one place, read by the game where they are (the SDK's
  // content_packages.txt, its change 80: nothing copied); the packages extracted before are still read. The Guitar
  // Heroes.
  kFolder,
};

// The profile's optional settings: what a game whose game.h does not define one gets. A game.h's own definition in
// launcher::game hides the default here, because a qualified name (game::kArtTitleSize) finds a namespace's own
// declaration before looking in the namespaces it uses; so the launcher's code names them qualified, always.
// Optional MIDI integration needs. Defaults preserve existing games' behavior.
struct MidiDrumProfile {
  bool rock_band = false;
  bool verify_runtime = false;       // require the runtime's MIDI protocol resource before enabling setup
  bool persistent_settings = false;  // keep MIDI settings in the base config so older launchers retain them
};

namespace defaults {
inline constexpr auto kModules = gxnova::kDefaultModules;
inline constexpr std::array<PresetValue, 0> kPresetValues{};
inline constexpr MidiDrumProfile kMidiDrumProfile{};
// The Play page's title (kArtTitle) in dp: 96, the mockups'. Smaller where the launcher's display font makes the name
// wider than in the game's mockup and it runs over the art (Band Hero's 84).
inline constexpr float kArtTitleSize = 96.0f;
// The Game page's "Low latency audio" row (the SDK's audio_wasapi_exclusive). False for a game where the sound's delay
// does not matter (no rhythm to play to, no audio calibration): the row is hidden and the option written off.
inline constexpr bool kHasLowLatencyAudio = true;
// The DLC page's check of installed packages: none, every package stays on.
inline constexpr DlcRule kDlcRule{};
// The DLC page's saved-game packages read as downloadable content (launcher 3.40): none.
inline constexpr DlcSavedGames kDlcSavedGames{};
// The DLC page's mode: extracting the packages, as before 3.16 (kFolder where the game has been tried reading them in
// place).
inline constexpr DlcMode kDlcMode = DlcMode::kInstall;
// Settings > Graphics' AMD FSR 3.1 and NVIDIA DLSS, in a game that has them (kHasDlaa). False: the Upscaling row offers
// Off, FSR 1 and NIS only, and FSR 3.1 or DLSS stays an option of the options file (native_x_renderer_antialiasing =
// fsr_native, dlaa, fsr_quality, dlss_quality...): the row shows it while it is the one in use, the launcher writes it
// back as it is, and it goes once the player chooses another.
inline constexpr bool kOffersTemporalUpscalers = true;
// Read by no launcher since 3.35, kept so that a game.h that sets them still builds: the art's corner that 3.18 to 3.34
// drew under the pages other than Play (a part of the art, in its own units, at half its size and faint, its top
// kArtCornerRise dp above the window's bottom). 3.35 draws the whole art there instead, at 9 %.
inline constexpr ArtPart kArtCorner{640.0f, 380.0f, 1280.0f, 760.0f};
inline constexpr float kArtCornerRise = 145.0f;
// Settings > Online (launcher 3.20): online play between friends, the SDK's online_play (its changes 89-97 on the
// online branch): the category and the options file's online_* keys. False: neither.
inline constexpr bool kHasOnline = false;
// Settings > Online (launcher 3.21): playing by address, the Connection row (hosting, or joining a friend's address),
// this PC's addresses and the port. False: through Steam only, which turns on with Online play (Gustavo's choice while
// online play is tried between homes; the options file then has no online_host and no UPnP).
inline constexpr bool kOnlineByAddress = false;
// Drums (launcher 3.19.1; optional since 3.23.1): whether the game plays a drum kit, its functions for a controller or the
// keyboard playing drums (GameDrumControlsFor, five or four lanes; game.cpp defines it then) and the keyboard's keys
// for them. False: no drums anywhere (the Instrument row, the Controls and Keyboard pages' drum rows, the microphone's
// page); the empty list and arrays only let the launcher's code build for a game without them (Kameo, POTCAWE, GRAW).
inline constexpr bool kHasDrums = false;
inline constexpr std::array<KeyDefault, 0> kDrumKeyboardDefaults{};
inline constexpr std::array<KeyDefault, 0> kDrumKeyboardDefaultsFourLanes{};
inline const std::vector<GameControlGroup>& GameDrumControlsFor(uint32_t, bool) {
  static const std::vector<GameControlGroup> kNone;
  return kNone;
}
// Drums (game::kHasDrums, launcher 3.19.1): whether the game also plays a Rock Band kit on a four-lane highway (the
// SDK's change 87, a kit's capability flags with bit 0; the World Tour engine's games and Guitar Hero 5's: GH5, Band
// Hero and Warriors of Rock all have it). False: the Drum kit row (five or four lanes) is not shown and every kit plays
// five lanes (a "8:1" left in the options file reads as five).
inline constexpr bool kHasFourLaneDrums = true;
// A real guitar's controls apart from a controller's (launcher 3.21.2): true for a game that plays a plain controller on
// a layout of its own (Guitar Hero III's engine: the frets on the triggers, the bumpers and A, no strum), so that a guitar's
// page names its frets with GameGuitarControlsFor, a controller's with GameControlsFor and the keyboard's with
// GameKeyboardControlsFor (3.33.2; GameControlsFor before). False: one list for all (a controller reported as a
// guitar, as GH Metallica's).
inline constexpr bool kGuitarControlsApart = false;
// Guitar Hero III's controller layout for a controller playing guitar (launcher 3.23, the SDK's gamepad_guitar_layout
// = "gh3", its change 112): for a game that has no layout of its own for a controller, which it is told is a guitar
// (Guitar Hero 5 and later give a controller the vocals). In a song the frets on LT, LB, RB, RT and A, a change of the
// frets held strums, Star Power on the D-pad or Back, the whammy bar on either stick; the menus as they are. True: a
// switch on each controller playing guitar (on until the player turns it off, as the game's src/startup.cpp), its
// buttons in a song apart from the menus' (the SDK's gamepad_song_binds, recomp change 113: "In a song" and
// "Navigation"), and the options file's gamepad_guitar_layout. False: none of them.
inline constexpr bool kHasGh3PadLayout = false;
// Settings > Graphics' DLSS model row (launcher 3.24), with NVIDIA DLSS: Transformer or CNN (NativeXRenderer's
// native_x_renderer_dlss_model). False: no row, and the options file gains no key.
inline constexpr bool kHasDlssModel = false;
// Resolutions below the game's own (launcher 3.27, NativeXRenderer's D174 and D175): the internal resolution also
// offers 540, 480 and 360 lines, and FSR 1's and NIS's Quality goes below the game's lines too (on a 1080p screen
// Performance draws 540 lines, Ultra Performance 360). A row chooses what a lower resolution lowers: the 3D scene only
// (D174, native_x_renderer_scene_scale; the HUD, the menus and the game's effects stay at the screen's resolution, as
// with FSR 3.1 and DLSS; only where NativeXRenderer finds the game's views, game::kHasDlaa) or the whole image (D175,
// native_x_renderer_resolution_scale below 1). False: the internal resolution and FSR 1 / NIS lower the whole image,
// at least to the game's own lines.
inline constexpr bool kLowResolutions = false;
// Settings > Graphics' Ambient occlusion row (launcher 3.31, NativeXRenderer's native_x_renderer_ao): Original (the
// game's own, or none) or XeGTAO's Low, Medium, High and Ultra on the main 3D view. Only where NativeXRenderer finds the
// game's views and the game's profile gives the occlusion's radius. False: no row, and the options file gains no key.
inline constexpr bool kAmbientOcclusion = false;
// Settings > Graphics' Texture detail row (launcher 3.31, NativeXRenderer's native_x_renderer_texture_lod_bias): the
// main 3D view's textures as the resolution gives them, a half or a whole mip level sharper. Only where NativeXRenderer
// finds the game's views. False: no row, and the options file gains no key.
inline constexpr bool kTextureDetail = false;
// Settings > Audio's Channels row with 5.1 (launcher 3.31, the SDK's audio_speaker_config_from_output, which the game
// sets): Automatic, 5.1, Stereo, Mono, the game told the speakers it plays on (its Dolby Digital setting only with 5.1),
// written as audio_channels auto, surround, stereo, mono; the row's help says the notes' timing stays the same (the
// game keeps it, as GH Warriors of Rock's ghwor_dolby_timing). False:
// Automatic, Stereo, Mono, as before.
inline constexpr bool kSpeakerChoice = false;
// The Mods tab's Packs section (launcher next, mod_packs.h): the players' mods as folders of files in <user data>\Mods,
// each switched on or off, written to Mods\enabled.txt, which the game reads to mount them over its files (the SDK's
// game_data_overlays). False: no section, and nothing is read or written.
inline constexpr bool kHasModPacks = false;
// A pack's textures\ folder (launcher next): images that the game draws in place of its textures, each named by a texture's
// hash (16 hexadecimal digits, then anything), as NativeXRenderer's SetTexturePacks reads them. A pack may have only
// that. False: the folder is not looked at, and a pack with nothing else is a broken one.
inline constexpr bool kModPackTextures = false;
// The Mods tab's Characters section (launcher next, character_import.h): characters of the player's other Guitar Hero
// games (an installed recomp, a disc image or a folder) converted into the game's formats as a mod pack each
// (Mods\imported-<game>), every character and look switched on or off (imported_characters_off). Needs kHasModPacks.
// False: no section, and the options file gains no key.
inline constexpr bool kCharacterImport = false;
// The Mods tab's Highway section's preview (launcher 3.30), the Guitar Hero module's. False: the section has the game's
// switches only, where it has any.
inline constexpr bool kHighwayPreview = false;
// How that preview is drawn: as the game's engine does, or the module's approximation (`drawn` false).
inline constexpr HighwayScene kHighwayScene{};
// The Guitar Hero module's Customize > Stage, the game's own venues: a group that folds
// (named kGameVenuesName), a switch per venue, those switched off written to kGameVenuesOffCvar ('|' between their
// ids). The game leaves them out of its venue lists and of the venues it picks itself. Empty: no group.
inline constexpr std::span<const GameVenue> kGameVenues{};
// The game's folders that Play and the setup step look at for missing files (launcher next). With fewer files than its
// disc has in one of them, Play says so first and offers to install the game again. More files, or files of another size
// (a mod's), are the player's. Empty: only the disc's executable is looked for, as before.
inline constexpr std::span<const GameFolder> kGameFolders{};
// Settings > General > Background: the game's own pictures it offers (the Guitar Hero module reads them). Empty: the
// launcher's own picture and the player's.
inline constexpr std::span<const BackdropArt> kBackdropArt{};
// Settings > General's streamer mode: no rows without an on_cvar.
inline constexpr StreamerMode kStreamer{};
inline constexpr const char* kGameVenuesName = "";
inline constexpr const char* kGameVenuesOffCvar = nullptr;
// The Guitar Hero module's DLC > Import, a game's characters: "Who plays them", the parts a song's band and guest
// artists take in every imported game, written to this cvar: "all" (every part, the players' too), "bots" (the parts
// no one plays) or "off". The game's own menu writes the same cvar. Null: no row, and the options file gains no key.
inline constexpr const char* kAutoAssignCharactersCvar = nullptr;
// The Guitar Hero module's content index of every package (dlc_index.h): the games of
// Guitar Hero 5's engine load the song lists of one package only, the one whose content index (cdl<N>.pak) has the
// highest number, so a community package's songs were missing whenever another package's number was higher. Before
// each Play the launcher merges every package's index into one of its own (DLC folder\gxnova-dlc-index), numbered
// above all of them. False: nothing is written.
inline constexpr bool kDlcIndex = false;
// The Guitar Hero module's Setlist Manager (setlists.h, DLC > Setlist Manager; by Jazzverso): the player's downloaded
// songs told apart in the song list by the game they come from. It is written into the content index above (kDlcIndex),
// and the game has to add the sources that songlist_sources.txt names. False: no page, and the files are not read.
inline constexpr bool kSetlistManager = false;
// The Guitar Hero module's charts of Guitar Hero World Tour's downloaded songs (dlc_charts.h): Warriors of Rock plays
// them only with a package of charts the player may lack. The launcher looks for those charts each time the DLC folder
// is read, says which package is missing, and converts the songs the player accepts into the DLC folder
// (gxnova-dlc-charts). False: nothing is looked for.
inline constexpr bool kDlcCharts = false;
// The looks the game takes switched on at once (its cap). Mods > Characters counts the
// looks on in the packs that are on against it, and says past it how many the game leaves out. 0: no count.
inline constexpr int kCharacterImportMaxLooks = 0;

// The "In a song" rows' open note on Guitar Hero III's layout (kHasGh3PadLayout, launcher 3.44): a Guitar Hero game's
// bass plays it. False: no row, for a game without open notes (Rock Band's), and the SDK's binding of it stays as it is.
inline constexpr bool kHasOpenNote = true;
}  // namespace defaults
using namespace defaults;

}  // namespace launcher::game
