// The launcher's settings: the game's base settings and the options file (game::kConfigFile, game::kOptionsFile),
// the monitors, and the resolutions the game and NativeXRenderer will use. Ported from the Win32 launcher it
// replaces; the file it writes keeps that launcher's keys, which the game loads at startup (src/options.cpp),
// plus the keyboard's, and the game's own options (game.h).

#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "game.h"

namespace launcher {

// The game always renders its frame (game.h; its Direct3D presentation parameters are hard-coded; the console
// video mode only drives the output scaler): resolution is raised with the SDK render scale
// (draw_resolution_scale_x/y, integers, per axis), or by NativeXRenderer at any size.
constexpr int kGuestWidth = game::kFrameWidth;
constexpr int kGuestHeight = game::kFrameHeight;
constexpr int kMaxScale = 3;

using Size = std::pair<int, int>;  // width, height

enum Display : int { kFullscreen, kBorderless, kWindow };

// NativeXRenderer's antialiasing on the finished scene (native_x_renderer_antialiasing, D41): SMAA, FXAA or none. With
// a temporal upscaler (below) the upscaler's mode is written there instead.
enum NativeAntialiasing : int { kSmaa, kFxaa, kAaOff, kNativeAntialiasingCount };
inline constexpr const char* kNativeAntialiasingNames[] = {"smaa", "fxaa", "off"};

// NativeXRenderer's upscaling (Settings > Graphics > Upscaling since 3.28; Video before, launcher 3.9), the choices
// other PC games give:
// - off: the image at the internal resolution, stretched bilinearly into the window (native_x_renderer_scaling bilinear);
// - AMD FSR 1, NVIDIA Image Scaling: the finished image enlarged into the window (D115: fsr, nis), from an internal
//   resolution the quality sets (native_x_renderer_resolution_scale);
// - AMD FSR 3.1, NVIDIA DLSS, where the game marks its views (game::kHasDlaa): the 3D view rebuilt from several frames,
//   its antialiasing too (D47-D49, D116), at the screen's resolution; the quality is their mode
//   (native_x_renderer_antialiasing: fsr_native / dlaa, fsr_quality / dlss_quality...). DLSS needs an NVIDIA RTX GPU;
//   elsewhere NativeXRenderer falls back to SMAA.
enum Upscaler : int { kUpscaleOff, kUpscaleFsr1, kUpscaleNis, kUpscaleFsr3, kUpscaleDlss, kUpscalerCount };
// The Frame generation row (launcher 3.11): hidden for now in every game (Gustavo, 2026-11-04: GH Metallica's note
// highway still shows artifacts and the stage ghosts at camera cuts). The options file's
// native_x_renderer_frame_generation is then kept as it is, for tests by hand.
inline constexpr bool kFrameGenerationRow = false;

// DLSS's model (Settings > Graphics > Upscaling > DLSS model, launcher 3.24, game::kHasDlssModel; NativeXRenderer's
// native_x_renderer_dlss_model, D156): Transformer, NVIDIA's own choice for each mode (render preset 0), Transformer K,
// the first Transformer model in every mode (preset K, launcher 3.26: NVIDIA's own choice is K for DLAA, Quality and
// Balanced, the heavier M and L for Performance and Ultra Performance), or CNN, the earlier model (preset F, which
// DLSS 310.9 takes).
enum DlssModel : int { kDlssTransformer, kDlssTransformerK, kDlssCnn, kDlssModelCount };
inline constexpr const char* kDlssModelNames[] = {"transformer", "k", "cnn"};

inline constexpr bool IsTemporal(int upscaler) { return upscaler == kUpscaleFsr3 || upscaler == kUpscaleDlss; }
inline constexpr bool IsSpatial(int upscaler) { return upscaler == kUpscaleFsr1 || upscaler == kUpscaleNis; }

// The upscaling's quality: how much smaller the image is drawn, per axis (AMD's FSR ratios; NVIDIA's NIS and DLSS
// presets are the same within a few pixels). Native only for FSR 3.1 and DLSS (their antialiasing alone: Native AA,
// DLAA); ultra quality only for FSR 1 and NIS. FSR 3.1's and DLSS's other modes are experimental (D53).
enum UpscaleQuality : int {
  kQualityNative,
  kQualityUltra,
  kQualityQuality,
  kQualityBalanced,
  kQualityPerformance,
  kQualityUltraPerformance,
  kUpscaleQualityCount
};
inline constexpr double kUpscaleRatios[] = {1.0, 1.3, 1.5, 1.7, 2.0, 3.0};
// launcher_upscaling_quality's values, and the temporal modes' suffixes (fsr_quality, dlss_balanced...).
inline constexpr const char* kUpscaleQualityNames[] = {"native",  "ultra_quality", "quality",
                                                       "balanced", "performance",   "ultra_performance"};

// The sharpening (native_x_renderer_sharpness, D115), after the HUD: off, low, medium (what AMD and NVIDIA recommend)
// or high. Each filter's own values: FSR 1's RCAS (2 × (1 - s) stops: 1, 0.2 as AMD's default, 0), NIS's (0.5 its
// default), and AMD CAS on the image otherwise (off, FSR 3.1, DLSS).
enum Sharpness : int { kSharpnessOff, kSharpnessLow, kSharpnessMedium, kSharpnessHigh, kSharpnessCount };
inline constexpr double kSharpnessFsr1[] = {0.0, 0.5, 0.9, 1.0};
inline constexpr double kSharpnessNis[] = {0.0, 0.25, 0.5, 0.8};
inline constexpr double kSharpnessCas[] = {0.0, 0.3, 0.6, 1.0};

// The keyboard's controls: the SDK's keybind_* cvars (thirdparty/rexglue-sdk/src/input/mnk), in the Keyboard
// page's order. Each is a comma-separated list of key names; the page edits the first two (primary and
// secondary) and keeps any others.
enum class Bind : int {
  kLStickUp,
  kLStickDown,
  kLStickLeft,
  kLStickRight,
  kLStickPress,
  kRStickUp,
  kRStickDown,
  kRStickLeft,
  kRStickRight,
  kRStickPress,
  kA,
  kB,
  kX,
  kY,
  kLeftShoulder,
  kRightShoulder,
  kLeftTrigger,
  kRightTrigger,
  kDpadUp,
  kDpadDown,
  kDpadLeft,
  kDpadRight,
  kStart,
  kBack,
  kCount
};

struct BindInfo {
  const char* cvar;
  const char* sdk_default;  // the SDK's default, as REXCVAR_DEFINE_STRING gives it
};
extern const BindInfo kBinds[int(Bind::kCount)];

// Online play's UDP port by default (the SDK's online_port: Xbox Live's).
inline constexpr int kOnlinePort = 3074;

// The index of each of the game's rows with several values' default (game::kChoices, launcher 3.29).
constexpr std::array<int, game::kChoices.size()> DefaultChoices() {
  std::array<int, game::kChoices.size()> out{};
  for (size_t i = 0; i < game::kChoices.size(); ++i) {
    for (size_t j = 0; j < game::kChoices[i].values.size(); ++j) {
      if (std::string_view(game::kChoices[i].values[j]) == game::kChoices[i].default_value) out[i] = int(j);
    }
  }
  return out;
}

struct Options {
  int monitor = 1;  // cvar monitor: 1 = primary, in SDL order
  int display = kBorderless;
  Size window{kGuestWidth, kGuestHeight};  // window size in physical pixels
  int scale = 0;                           // 0 = automatic; 1..kMaxScale = chosen
  int frame_rate = game::kFrameRateDefault;  // game::kFrameRateCvar's value (a game::kFrameRates value)
  bool any_frame_rate = false;  // launcher_any_frame_rate: every rate, also those above the monitor's refresh rate
  bool no_msaa = false;                    // game::kNoMsaaCvar (src/msaa.cpp)
  int anisotropic = 5;                     // anisotropic_override (SDK): 5 = 16x, 4 = 8x, 3 = 4x, 2 = 2x, 0 = off
  bool vulkan = false;                     // gpu_backend = "vulkan" (otherwise "d3d12")
  // V-Sync: frames shown once, never torn (NativeXRenderer's present mode "vsync", D107: FIFO; the SDK's presenters
  // without their tearing modes; the game's vertical blank following the monitor's, vblank_follows_display), or each
  // shown as it is ready ("immediate": IMMEDIATE, tearing).
  bool vsync = true;
  bool native = game::kHasNativeXRenderer && game::kNativeXRendererDefault;  // native_x_renderer: NativeXRenderer draws
  // native_x_renderer_antialiasing without a temporal upscaler: a NativeAntialiasing.
  int native_aa = kSmaa;
  // The image's aspect ratio (native_x_renderer_fill_screen and native_x_renderer_aspect, game::kUltrawideCvar): 0 = the
  // screen's, which it fills; kAspect16x9 = the game's own (bars on a wider screen); another (kAspect21x9,
  // kAspect32x9) with NativeXRenderer only, with bars where the screen is narrower or wider.
  double native_aspect = 0.0;
  int native_height = 0;    // native_x_renderer_resolution_scale × the frame's height without upscaling: the internal
                            // resolution's height; 0 = automatic (with LowersScene, launcher_internal_height)
  // What a lower internal resolution or FSR 1 / NIS lowers (game::kLowResolutions, launcher_lower_resolution): the 3D
  // scene only (true, NativeXRenderer's D174) or the whole image (false).
  bool lower_scene = true;
  int upscaler = kUpscaleOff;              // an Upscaler
  int upscale_quality = kQualityQuality;   // an UpscaleQuality (launcher_upscaling_quality)
  int sharpness = kSharpnessOff;           // a Sharpness
  int dlss_model = kDlssTransformer;       // a DlssModel (game::kHasDlssModel)
  // native_x_renderer_frame_generation (NativeXRenderer D123): AMD FSR 3.1's, a frame between each two of the game's,
  // with FSR 3.1 or DLSS where the game marks its views (game::kHasDlaa). The choice; Settings::FrameGenerationOn says
  // whether it applies.
  bool frame_generation = false;
  // native_x_renderer_shadow_scale (NativeXRenderer's D92): 0 = the shadow maps like everything else, 1 = at least
  // twice the game's resolution (2), 2 = at least four times (4).
  int shadow_quality = 0;
  // native_x_renderer_ao (launcher 3.31, game::kAmbientOcclusion): 0 = off (the game's own), 1-4 = low, medium, high,
  // ultra.
  int ambient_occlusion = 0;
  // native_x_renderer_texture_lod_bias (launcher 3.31, game::kTextureDetail): 0 = 0, 1 = -0.5, 2 = -1.
  int texture_detail = 0;
  // native_x_renderer_upscaler_lod_bias (launcher 3.31, game::kTextureDetail): with DLSS or FSR 3.1, one more texture
  // level (-1), the upscalers' vendors' advice.
  bool upscaler_texture_detail = false;
  // The game's own options (game.h): its language (an index of game::kLanguages: user_language and its variant
  // cvar) and its switches. game::kUltrawideCvar follows native_aspect (the image format).
  int language = 0;
  std::array<bool, game::kToggles.size()> toggles{};
  // The game's rows with several values (game::kChoices, launcher 3.29): the index of each one's value.
  std::array<int, game::kChoices.size()> choices = DefaultChoices();
  // Settings > Audio (launcher 3.19). The sound through WASAPI in exclusive mode (the SDK's audio_wasapi_exclusive,
  // recomp change 64): less delay, and other programs silent on that device while the game runs.
  bool audio_exclusive = false;
  // The SDK's changes 85 and 117: the output device by its name ("" = Windows' default: audio_output_device), the
  // channels (audio_channels: kAudioAuto, kAudioStereo, kAudioMono), the volume (audio_volume, 0-200; the SDK's 117,
  // 0-100 before it) and the silence while the window is in the background (audio_mute_unfocused).
  std::string audio_device;
  int audio_channels = 0;
  int audio_volume = 100;
  bool audio_mute_unfocused = false;
  // Settings > Graphics: the GPU (the SDK's gpu_adapter, change 86: "VVVV:DDDD", its PCI IDs; "" = automatic).
  std::string gpu_adapter;
  // The SDK's developer keys (debug_hotkeys: F3 the debug overlay, F4 its settings window, ` the console); off, those
  // keys do nothing in the game. A key bound to a control plays it either way.
  bool debug_hotkeys = false;
  // The Mods tab's Highway section (game::kHighwayPreview, launcher 3.30), game::kHighwayGallery's cvars: the folder of
  // pictures (its default, game::kHighwayGallery.folder in the game's user data folder, set by LoadSettings), the
  // picture ("" the game's own, kHighwayRandom a random one at each song), a random one among the favorites only, the
  // favorites (file names), the darkening of every picture (kHighwayDims' values) and each picture's own (a file name
  // and its value), and the gallery's recent pictures (launcher_highway_recent, the newest first).
  std::string highway_folder;
  std::string highway_default_folder;
  std::string highway_image;
  bool highway_random_favorites = false;
  std::vector<std::string> highway_favorites;
  std::string highway_dim = "off";
  std::vector<std::pair<std::string, std::string>> highway_image_dims;
  std::vector<std::string> highway_recent;
  // The Mods tab's Characters section (launcher next, game::kCharacterImport): the imported characters left out of the
  // game, by their id in the definitions (imported_characters_off, '|' between them).
  std::vector<std::string> imported_off;
  // Mods > Instruments and Mods > Stage (GHWoRRecomp 2026-12-02): the imported guitars and basses and the imported
  // venues left out, by their ids (imported_instruments_off, imported_venues_off, '|' between them).
  std::vector<std::string> instruments_off;
  std::vector<std::string> venues_off;
  // Play's offer to import from the player's other Guitar Hero recomps, until Mods > Import is first opened
  // (launcher_import_offer_seen).
  bool import_offer_seen = false;
  // The folder of GHWT:DE custom characters last chosen in Mods > Import (UTF-8; launcher_ghwtde_folder): its row
  // imports from it again without asking.
  std::string ghwtde_folder;
  // Custom > Songs' folders of Clone Hero songs (UTF-8; launcher_clonehero_folders, '|' between them).
  std::vector<std::string> clonehero_folders;
  // Custom > Characters' lists (GHWoRRecomp 2026-12-10, imported_character_lists): each a name and its characters (the
  // definitions' group, which an import again keeps), in the player's order; a character is in one list at most. Names
  // without | = , (the file's separators).
  struct CustomList {
    std::string name;
    std::vector<std::string> groups;
  };
  std::vector<CustomList> custom_lists;
  // Each source game's band in its songs (SourceGameInfo::band_cvar): its cvar -> one of its band_looks ("off" when
  // the file has none of them). Also a drummer's kit outside its venues (SourceGameInfo::kit_cvar: "1".."5").
  std::map<std::string, std::string> band_looks;
  // Each source game's imported venues' brightness (SourceGameInfo::venue_brightness_cvar): its cvar -> percent, one of
  // kVenueBrightness (100 when the file has none of them).
  std::map<std::string, int> venue_brightness;
  // Settings > Online (launcher 3.20, game::kHasOnline): online play between friends, the SDK's online_play. This PC's
  // game hosts (online_host "") or joins the friend at `online_address` ("a.b.c.d:port": online_host), through its
  // UDP port (online_port); Steam adds the Steam friends, invites and relays (online_steam: rexsteam.exe, experimental).
  // The friend's address is kept while hosting (launcher_online_address).
  bool online = false;
  bool online_join = false;
  std::string online_address;
  int online_port = kOnlinePort;
  bool online_steam = false;

  // Keyboard and mouse: the SDK's controller emulation (mnk_mode, mnk_mouse, mnk_sensitivity, keybind_*).
  bool mnk = false;
  bool mnk_mouse = false;
  // The keyboard's frets strum as they are pressed (game::kKeyboardTapTarget: the SDK's mnk_tap_target).
  bool keyboard_tap = false;
  // The same for every controller playing guitar (game::kKeyboardTapTarget: the SDK's gamepad_tap_target).
  bool gamepad_tap = false;
  // Every controller playing guitar plays a song on Guitar Hero III's controller layout (game::kHasGh3PadLayout: the
  // SDK's gamepad_guitar_layout, "gh3"; off: "guitar").
  bool gh3_pad = true;
  // The keyboard playing guitar plays a song on Guitar Hero III's controller layout too (game::kHasGh3PadLayout: the
  // SDK's keyboard_guitar_layout, "gh3"; off: "guitar", an Xbox 360 guitar's controls, the arrows strumming).
  bool gh3_keyboard = true;
  float mnk_sensitivity = 1.0f;
  std::array<std::string, int(Bind::kCount)> binds;
  // The keyboard's keys while it plays drums (game::kHasDrums, launcher 3.19.1), the same controls kept apart so that the
  // guitar's stay as they were: launcher_drums_keybind_* in the options file. While the keyboard is a drum kit
  // (gamepad_device_subtypes' keyboard=8) they are written as keybind_*, the guitar's as launcher_guitar_keybind_*.
  std::array<std::string, int(Bind::kCount)> drum_binds;
  // The keyboard's keys while it is the singer's controller (game::kHasMicrophones, its Instrument on Vocals; launcher
  // 3.41): an Xbox 360 controller's, apart from the guitar's and the drums' so that neither changes:
  // launcher_pad_keybind_* in the options file, written as keybind_* while the keyboard sings (the guitar's then as
  // launcher_guitar_keybind_*). The Keyboard page's Layout row fills them from kPadLayouts.
  std::array<std::string, int(Bind::kCount)> pad_binds;

  // The controllers' buttons moved to other Xbox 360 controls: the SDK's gamepad_remap (recomp change 36: one layout
  // per type of controller, as launchers before 3.4 wrote them) and gamepad_device_remap (change 59: one per
  // controller, by its serial number or GUID, applied after the type's), edited by the Controls tab
  // (page_controls.cpp).
  std::string gamepad_remap;
  std::string device_remap;
  // Each controller's own buttons in a song on Guitar Hero III's layout (game::kHasGh3PadLayout), apart from the
  // menus' above: the SDK's gamepad_song_binds (recomp change 113), "controller:action=input|input,..." sections joined
  // by ';', a controller by its serial number or GUID; an action left out keeps Guitar Hero III's.
  std::string song_binds;
  // Each controller's own play style (game::kHasGh3PadLayout): the SDK's gamepad_device_guitar_layout, "controller=gh3"
  // or "controller=guitar" comma-separated, a controller by its serial number or GUID; one not named plays on gh3_pad's.
  std::string guitar_layouts;
  // The whammy bars calibrated on the Controls tab (game::kHasWhammy): the SDK's gamepad_whammy_calibration (change
  // 60), "controller=axis:rest:full" comma-separated, a controller by its serial number or GUID.
  std::string whammy_calibration;
  // The tilts assigned there: the SDK's gamepad_tilt_calibration (recomp change 72).
  std::string tilt_calibration;

  // Singing (game::kHasMicrophones, the Controls tab): the recording device of each of the game's USB microphones
  // (the SDK's usb_microphone_1 and _2, recomp change 55: a device's name, kSystemMicrophone for the system's default,
  // "" for none) and the channel of it the game hears (usb_microphone_1_channel and _2: 0 = all of them mixed, n =
  // channel n); each controller's part (the SDK's gamepad_device_subtypes, change 56: "serial or GUID=subtype",
  // comma-separated; a controller not in it plays the game's instrument).
  std::array<std::string, 2> microphones;
  std::array<int, 2> microphone_channels{};
  // usb_microphone_1_gain and _2: dB added to the recording (game::kMicrophoneGainDefault until changed).
  std::array<int, 2> microphone_gains{game::kMicrophoneGainDefault, game::kMicrophoneGainDefault};
  std::string device_subtypes;

  // The launcher's own.
  // launcher_language: the language of the launcher's texts (an id of kLauncherLanguages, texts.h); 0 = the Windows
  // display language's (Settings > Game).
  uint32_t launcher_language = 0;
  bool check_updates = true;    // launcher_check_updates
  bool beta_updates = false;    // launcher_beta_updates: pre-releases offered too (the Updates page, launcher 3.22)
  int64_t last_update_check = 0;  // launcher_last_update_check: when a check last answered (Unix time); 0 = never
  bool ui_fullscreen = true;    // launcher_ui_fullscreen: the launcher's window (fullscreen by default)
  bool ui_maximized = false;    // launcher_ui_maximized
  Size ui_size{0, 0};           // launcher_ui_width/height, in pixels at 100 % scaling; 0 = the default
};

// usb_microphone_1's value for the system's default recording device.
inline constexpr const char* kSystemMicrophone = "default";

// The Highway gallery (launcher 3.30): the picture's value for a random one at each song; the darkenings, every
// picture's and each one's ("off" as it is, "auto" as much as a picture is bright, a brightness in percent); how many
// recent pictures are kept.
inline constexpr const char* kHighwayRandom = "<random>";
inline constexpr const char* kHighwayDims[] = {"off", "auto", "90", "80", "70", "60", "50", "40"};
inline constexpr size_t kHighwayRecentCount = 12;
// Launcher 3.39: the Highway section's pictures (the gallery, the folder, the darkening), where the game reads them
// (kHighwayGallery's folder_cvar); without them the section has the preview and the shape and look rows only.
inline constexpr bool kHighwayPictures = game::kHighwayPreview && game::kHighwayGallery.folder_cvar != nullptr;
// A picture's own darkening ("" when it takes every picture's), and the list with it set ("" removes it).
std::string HighwayImageDim(const Options& o, std::string_view name);
void SetHighwayImageDim(Options& o, std::string_view name, std::string_view value);
bool IsHighwayFavorite(const Options& o, std::string_view name);
void ToggleHighwayFavorite(Options& o, std::string_view name);
// The picture used: first in the recent ones.
void AddHighwayRecent(Options& o, std::string_view name);

// A friend's address as typed ("a.b.c.d" or "a.b.c.d:port", spaces around it ignored) as the SDK's online_host takes
// it, "a.b.c.d:port" (`default_port` when it names none); "" when it is neither. Only IPv4 numbers: the SDK resolves no
// names.
std::string OnlineEndpoint(std::string_view text, int default_port);
// A port as typed: 1024-65535, else 0.
int OnlinePortOf(std::string_view text);

// audio_channels' values (Options::audio_channels), in the row's order.
// kAudioSurround (launcher 3.31): "surround", the game told it plays 5.1 whatever the device (game::kSpeakerChoice).
enum AudioChannels { kAudioAuto, kAudioStereo, kAudioMono, kAudioSurround, kAudioChannelsCount };

// What a controller (its serial number or GUID, as the SDK's) or the keyboard ("keyboard") plays, in the SDK's
// gamepad_device_subtypes (changes 56 and 87): the game's instrument when the list does not name it (gamepad_subtype,
// the guitar), drums as XInput's drum kit (8, four lanes with the Rock Band kit's flag: "8:1"), the vocals as a plain
// gamepad (1).
enum Part { kPartInstrument, kPartDrums, kPartVocals };
inline constexpr const char* kKeyboardKey = "keyboard";
Part PartOf(std::string_view list, std::string_view key);
bool FourLanes(std::string_view list, std::string_view key);
// The list with `key` playing `part` (kPartInstrument removes it).
std::string WithPart(std::string_view list, std::string_view key, Part part, bool four_lanes);
// The keyboard plays drums (and on four lanes).
bool KeyboardDrums(const Options& o);
bool KeyboardFourLanes(const Options& o);

// The defaults of each page's "Reset" (the game's own, src/startup.cpp; the SDK's for the keyboard). The Settings tab's
// categories (launcher 3.28) take their rows' options, the game's switches by their ToggleGroup.
void ResetDisplay(Options& o);
void ResetGraphics(Options& o);
void ResetEffects(Options& o);
void ResetGame(Options& o);
// The Mods tab's sections (launcher 3.30). Highway keeps the favorites, each picture's darkening and the recent ones.
void ResetModsHighway(Options& o);
void ResetModsStage(Options& o);
void ResetModsGameplay(Options& o);
void ResetModsSound(Options& o);
void ResetModsTools(Options& o);
void ResetAudio(Options& o);
void ResetOnline(Options& o);
void ResetKeyboard(Options& o);
// The keyboard's drum keys by default (game::kDrumKeyboardDefaults, or ...FourLanes); whether they are those.
void ResetDrumKeys(Options& o, bool four_lanes);
bool DrumKeysAreDefault(const Options& o, bool four_lanes);
// The keyboard playing drums with the other kit's default keys gets its own kit's (the kit chosen again after the
// guitar, or an options file written by hand).
void FitDrumKeys(Options& o);
// The keyboard as the singer's controller (game::kHasMicrophones, its Instrument on Vocals; launcher 3.41).
bool KeyboardSings(const Options& o);
// The keyboard's layouts as an Xbox 360 controller (launcher 3.41): a name for the texts and each control's keys, in
// Bind's order; the first is the default. The Keyboard page's Layout row while the keyboard sings applies one to
// pad_binds; PadLayoutOf says which one they are, -1 for keys of the player's own.
struct PadLayout {
  const char* id;
  std::array<const char*, int(Bind::kCount)> keys;
};
extern const std::vector<PadLayout> kPadLayouts;
int PadLayoutOf(const Options& o);
void ApplyPadLayout(Options& o, int layout);

// --- The game's base settings and the options file ---

// Minimal TOML reader ("key = value"; [x] tables are flattened as x_key, like the SDK does).
using Config = std::map<std::string, std::string>;
void ReadToml(const std::filesystem::path& path, Config& config);

// `primary_dpi`: the SDK converts window_width/height with the primary monitor's DPI.
Options OptionsFromConfig(const Config& c, unsigned primary_dpi);

// --- Monitors ---

struct Monitor {
  std::string name;  // monitor name (EDID), UTF-8; empty if Windows does not provide it
  bool primary = false;
  Size size{0, 0};  // current mode, in physical pixels
  int work_left = 0, work_top = 0, work_right = 0, work_bottom = 0;  // work area (without the taskbar)
  unsigned dpi = 96;
  std::vector<Size> modes;  // 32-bit modes, unique, largest first
  int refresh = 60;          // the current mode's refresh rate, Hz
};

// Monitors in SDL order (the one the monitor cvar uses): the primary first, then the rest in
// EnumDisplayMonitors order (SDL_windowsmodes.c, WIN_AddDisplays).
std::vector<Monitor> EnumerateMonitors();

// The frame rates the monitor reaches (game::kFrameRates, those above 60 only up to its refresh rate), or with `any`
// all of them (the options file's launcher_any_frame_rate: with V-Sync off a game can run above its monitor).
// Every rate of game::kFrameRates (launcher 3.31: those above the monitor too; with V-Sync on the game runs at the
// monitor's refresh rate then, its own src/options.cpp; before, the monitor's only unless `any`).
std::vector<game::FrameRate> FrameRates(const Monitor& monitor, bool any = false);
// The Windows display language's entry of game::kLanguages, or 0.
int SystemGameLanguage();

// Window sizes that fit (frame included) in the monitor work area: its modes from 1280x720 up,
// 1280x720 always, plus keep (the saved size) if it is not in the list.
std::vector<Size> WindowSizes(const Monitor& m, Size keep);

// 16:9 aspect ratio within 1 % (1366x768 and 1360x768 count).
bool Is16x9(Size size);

// Render scale per axis: the smallest one that covers (with 10 % tolerance) the 16:9 image inside
// the output (the presenter letterboxes other aspect ratios).
Size AutoScale(Size output);

// The image formats the Format row offers: the game's own, the usual ultrawide screen's (3440x1440), the super
// ultrawide one's (5120x1440). The wide ones as the options file writes them (4 decimals), so that the render size
// computed here is the renderer's, before and after the file is read again.
inline constexpr double kAspect16x9 = 16.0 / 9.0;
inline constexpr double kAspect21x9 = 2.3889;
inline constexpr double kAspect32x9 = 3.5556;

// Two aspect ratios within 2 % (2560x1080 is 21:9 as 3440x1440 is).
bool SameAspect(double a, double b);
// The image's aspect ratio on `output` for Options::native_aspect: the output's for 0.
double ImageAspect(Size output, double chosen);
// An aspect ratio's usual name: "16:9", "21:9", "16:10"... (the nearest within 4 %), or "2.10:1".
std::string AspectName(double aspect);

// NativeXRenderer's render size (D37, D43, D54, D104), as the renderer computes it from its swap chain, for an image
// of `image_aspect` (ImageAspect).
Size NativeRenderSize(Size output, double image_aspect, int height);

// The internal resolutions NativeXRenderer offers, as heights (D54): 0 (automatic), then lower ones.
std::vector<int> NativeHeights(Size output, double image_aspect, int keep);

// A lower resolution on the 3D scene only (launcher 3.27: game::kLowResolutions, in a game whose views NativeXRenderer
// finds, game::kHasDlaa, and Options::lower_scene; NativeXRenderer's D174): FSR 1's and NIS's quality, or a lower
// internal resolution without them, sets native_x_renderer_scene_scale, and the internal resolution is the screen's.
bool SceneLowerable();
bool LowersScene(const Options& o);
// The fraction of the internal resolution the 3D scene is drawn at on each axis (native_x_renderer_scene_scale), 0 for
// the whole of it: FSR 1's or NIS's quality, or a lower internal resolution without them, with LowersScene.
double SceneFraction(const Options& o, Size output);
// Something enlarges the 3D scene before the HUD: FSR 3.1 or DLSS (their antialiasing alone included), or SceneFraction
// (launcher 3.28: game::ToggleShown::kSceneUpscaled).
bool SceneUpscaled(const Options& o, Size output);
// The lowest internal resolution offered with game::kLowResolutions, and the lowest FSR 1 or NIS draws the whole image
// at (NativeXRenderer's D175 takes a quarter of the game's lines).
inline constexpr int kLowestHeight = 360;
inline constexpr int kLowestSpatialHeight = 180;
// The qualities an upscaler offers (UpscaleQuality values): FSR 3.1 and DLSS native and their four modes; FSR 1 and NIS
// those whose internal resolution differs, down to the lowest NativeXRenderer draws (the game's 720 lines), or their
// five with game::kLowResolutions.
std::vector<int> UpscaleQualities(int upscaler, Size output, double image_aspect);
// A quality the upscaler offers: the given one, or the nearest (native <-> ultra quality, the lowest offered).
int FitUpscaleQuality(int upscaler, int quality, Size output, double image_aspect);
// The internal resolution's height FSR 1 and NIS draw at for a quality (native_x_renderer_resolution_scale × 720).
int SpatialHeight(Size output, double image_aspect, int quality);
// The size FSR 3.1 or DLSS draw the 3D view at for a quality, from the screen's internal resolution (NGX's Balanced is
// 58 % per axis, AMD's 1 / 1.7); also FSR 1's and NIS's on the 3D scene only (LowersScene, AMD's ratios).
Size TemporalInputSize(int upscaler, Size output, double image_aspect, int quality);
// The sharpening's native_x_renderer_sharpness for an upscaler, and back (the nearest step; a negative value, the
// filter's own default, is medium for FSR 1 and NIS and off otherwise).
double SharpnessValue(int upscaler, int sharpness);
int SharpnessFromValue(int upscaler, double value);

// --- The settings being edited ---

// A graphics card (DXGI's hardware adapters, in Windows' order): its name and its gpu_adapter value ("10DE:2782").
struct GpuAdapter {
  std::string name;
  std::string id;
};
std::vector<GpuAdapter> EnumerateGpus();

struct Settings {
  Options o;
  std::vector<Monitor> monitors;
  std::vector<GpuAdapter> gpus;
  std::vector<Size> window_sizes;  // of the chosen monitor (physical pixels)
  unsigned primary_dpi = 96;
  bool has_vulkan = false;  // vulkan-1.dll present (ships with the video driver)
  std::filesystem::path options_path;

  const Monitor& CurrentMonitor() const;
  Size OutputSize() const;
  Size EffectiveScale() const;
  // After the monitor changed: its window sizes, and a size it does not offer becomes 1280x720.
  void MonitorChanged();
  // A frame rate the monitor does not reach goes back to the game's default.
  void FitFrameRate();
  // Frame generation chosen and possible: NativeXRenderer with FSR 3.1 or DLSS, and twice the game's frames within the
  // monitor's reach. With a frame rate row (a number), the rate chosen there is the one shown and the game runs at half
  // (the game's src/options.cpp), so 120 FPS or more; a game at its own 60, a monitor of 120 Hz or more.
  bool FrameGenerationPossible() const;
  bool FrameGenerationOn() const { return o.frame_generation && FrameGenerationPossible(); }
};

// Reads the game's base settings and the options file next to the executable, and what the machine offers.
Settings LoadSettings(const std::filesystem::path& exe_dir);

// Writes the options file. False if it could not be written.
bool SaveOptions(const Settings& s);

}  // namespace launcher
