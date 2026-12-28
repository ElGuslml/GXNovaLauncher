// The launcher's texts, UTF-8: English, German, French, Spanish and Italian (the Spanish ones are the mockup's), in
// the language chosen in Settings > Game (launcher_language) or else the Windows display language. The game's own
// language is another row there, or the game asks for it in its first menu.

#pragma once

#include <cstddef>
#include <cstdint>

namespace launcher {

struct Texts {
  // The sidebar.
  const char* nav_play;
  const char* nav_achievements;
  const char* nav_controls;
  const char* nav_settings;
  const char* nav_display;  // the Settings tab's first category (launcher 3.28; Video before it)
  const char* nav_graphics;
  const char* nav_game;
  const char* nav_updates;
  const char* donate;
  const char* version;  // %s: the version
  const char* launcher_version;  // %s: the launcher's version (the Updates page)
  // The controller's hints, under the sidebar.
  const char* hint_select;
  const char* hint_back;
  const char* hint_play;

  // Shared by the pages.
  const char* autosave;
  const char* reset_defaults;

  // Play.
  const char* tagline;
  const char* quit;
  const char* play;  // upper case
  const char* achievements_card;
  const char* see_achievements;
  const char* achievements_after_play;
  const char* never;

  // Video.
  const char* monitor;
  const char* monitor_hint;
  const char* display;
  const char* display_hint;
  const char* fullscreen;
  const char* borderless;
  const char* window;
  const char* resolution;
  const char* resolution_hint_screen;
  const char* resolution_hint_window;
  const char* format;
  const char* format_hint;
  const char* format_hint_16x9;
  const char* format_hint_xenos;
  const char* format_fills;       // per value of the Format row
  const char* format_bars_sides;
  const char* format_bars_top;
  const char* format_your_screen;  // badge on the screen's own aspect ratio
  const char* internal;
  const char* internal_hint;
  const char* internal_hint_xenos;  // %d × %d: the game's frame
  const char* automatic;
  const char* original;

  // Graphics.
  const char* graphics_api;
  const char* recommended;  // a chip beside the value (launcher 3.18: in sentence case)
  const char* native_text;
  const char* native_missing;
  const char* xenos_text;
  const char* framerate;
  const char* framerate_hint;
  const char* antialiasing;
  const char* antialiasing_hint;
  const char* antialiasing_hint_xenos;
  const char* none;
  const char* experimental;
  const char* anisotropic;
  const char* anisotropic_hint;
  const char* off;
  const char* on;
  const char* shadows;
  const char* shadows_hint;
  const char* shadows_hint_xenos;
  const char* shadows_high;
  const char* shadows_ultra;
  const char* api_hint;
  // Launcher 3.4: V-Sync.
  const char* vsync;
  const char* vsync_hint;
  const char* vsync_help;
  // Launcher 3.5: the sound through WASAPI in exclusive mode (audio_wasapi_exclusive).
  const char* audio_exclusive;
  const char* audio_exclusive_hint;
  const char* audio_exclusive_help;
  // Launcher 3.6: the antialiasing row's hint where the game has no DLAA (game::kHasDlaa).
  const char* antialiasing_hint_no_dlaa;
  // Launcher 3.6: the launcher's own language (Settings > Game, launcher_language).
  const char* launcher_language;
  const char* launcher_language_hint;
  const char* launcher_language_help;
  const char* launcher_language_automatic;  // %s: the Windows display language's name
  // Launcher 3.7: the SDK's developer keys (Settings > Game, debug_hotkeys).
  const char* debug_keys;
  const char* debug_keys_hint;
  const char* debug_keys_help;
  const char* debug_keys_conflict;  // %s: the keys on controls and the controls ("F4 (Red)")
  // Launcher 3.9: NativeXRenderer's upscaling, its quality and the sharpening (Settings > Video; its D115, D116), as other
  // PC games name them.
  const char* scaling;
  const char* scaling_hint;
  const char* scaling_help;
  const char* scaling_help_low;  // with game::kLowResolutions (3.27): below the game's lines, scene or image
  const char* scaling_off;
  const char* scaling_off_sub;
  const char* scaling_fsr_sub;
  const char* scaling_nis_sub;
  const char* scaling_fsr3_sub;
  const char* scaling_dlss_sub;
  const char* quality;
  const char* quality_help;
  const char* quality_help_low;  // the same (3.27)
  const char* quality_native;
  const char* quality_ultra;
  const char* quality_quality;
  const char* quality_balanced;
  const char* quality_performance;
  const char* quality_ultra_performance;
  const char* quality_from;        // %s: the size the image is drawn at ("Drawn at 2293 × 960")
  const char* quality_native_sub;  // FSR 3.1's and DLSS's native: their antialiasing alone
  const char* internal_by_quality;       // the internal resolution's line when the upscaling sets it
  const char* internal_scene_only;       // the same with an upscaler that draws only the 3D scene smaller (3.9.1)
  const char* internal_scene_help;
  // What a lower resolution lowers (3.27, game::kLowResolutions): the 3D scene only or the whole image.
  const char* lower_for;
  const char* lower_for_hint;
  const char* lower_for_help;
  const char* lower_scene;
  const char* lower_scene_sub;
  const char* lower_image;
  const char* lower_image_sub;
  const char* antialiasing_by_upscaler;  // the antialiasing row's line while FSR 3.1 or DLSS does it
  const char* sharpness;
  const char* sharpness_hint;
  const char* sharpness_help;
  const char* sharpness_off;
  const char* sharpness_low;
  const char* sharpness_medium;
  const char* sharpness_high;
  // Launcher 3.11: frame generation (NativeXRenderer D123).
  const char* frame_generation;
  const char* frame_generation_hint;
  const char* frame_generation_help;
  const char* frame_generation_help_fixed;
  const char* frame_generation_on_sub;  // %d the game's FPS, %d those shown
  const char* frame_generation_on_sub_fixed;
  const char* frame_generation_needs_upscaler;
  const char* frame_generation_needs_rate;
  const char* frame_generation_needs_monitor;
  const char* framerate_with_generation;
  const char* vsync_by_frame_generation;

  // Keyboard.
  const char* mnk;
  const char* mnk_hint;
  const char* group_movement;
  const char* group_camera;
  const char* group_buttons;
  const char* group_dpad;
  const char* group_mouse;
  const char* binds[24];  // in launcher::Bind order
  const char* unbound;
  const char* press_key;
  const char* modifier_bound_alone;    // Launcher 3.7. %s: the key ("Left Alt"), %s: Shift, Ctrl or Alt
  const char* key_debug_bound;         // Launcher 3.7. %s: F3, F4 or `
  const char* key_achievements_bound;  // Launcher 3.7. %s: F7
  const char* mouse_camera;
  const char* mouse_sensitivity;
  const char* key_space;
  const char* key_enter;
  const char* key_backspace;
  const char* key_delete;
  const char* key_insert;
  const char* key_home;
  const char* key_end;
  const char* key_page_up;
  const char* key_page_down;
  const char* key_caps_lock;
  const char* key_num_lock;
  const char* key_scroll_lock;
  const char* key_print_screen;
  const char* key_pause;
  const char* key_numpad;  // the prefix of the numeric keypad's keys
  const char* key_shift;
  const char* key_ctrl;
  const char* key_alt;
  const char* key_left_side;   // Launcher 3.7. %s: Shift, Ctrl or Alt
  const char* key_right_side;
  const char* mouse_left;
  const char* mouse_right;
  const char* mouse_middle;

  // Gamepad.
  const char* pad_buttons[14];  // A B X Y LB RB LT RT LS RS Start Back D-pad Guide
  const char* press_button;
  const char* controller;  // a controller of unknown type

  // Achievements.
  const char* achievements_title;
  const char* filter_unlocked;  // %d
  const char* filter_locked;    // %d
  const char* gamerscore;       // upper case
  const char* unlocked;
  const char* locked;
  const char* achievements_empty_title;
  const char* achievements_empty;
  const char* achievement_secret;       // a secret achievement's name while locked
  const char* achievement_secret_hint;  // and its description
  const char* achievements_filter_empty;

  // Updates.
  const char* updates_title;
  const char* check_updates;
  const char* up_to_date;
  // The Game page (the game's own options, game.h).
  const char* game_language;
  const char* game_language_hint;
  const char* updates_off;  // the game has no releases to look for (game.h)
  const char* check_on_start;
  const char* check_on_start_hint;
  const char* beta_updates;  // launcher 3.22: the Updates page's switch for pre-releases
  const char* beta_updates_hint;
  const char* open_browser_title;  // launcher 3.22: asked before a page opens in the browser
  const char* open_browser_text;   // %s: the address
  const char* open_browser_action;
  const char* quit_title;  // launcher 3.22: asked before the launcher quits (its button: quit)
  const char* quit_text;
  const char* release_notes;  // upper case; %s: the version
  const char* release_notes_none;
  const char* whats_new;  // %s: the version
  const char* checking_updates;
  const char* check_failed;  // %s: the error
  const char* check_rate_limited;
  const char* update_published;  // %s: date, %s: size in MB
  const char* update_now;
  const char* update_downloading;  // %s of %s MB
  const char* update_verifying;
  const char* update_installing;
  const char* update_failed;  // %s: the error
  const char* updated_to;  // %s: the version
  const char* update_card_available;  // %s: the version
  const char* see_whats_new;
  const char* cancel;
  const char* update_no_checksum;
  const char* update_checksum_mismatch;
  const char* update_in_use;  // %s: the file
  const char* full_history;

  // The first run (page_install.cpp).
  const char* step_welcome;
  const char* step_iso;
  const char* step_install;
  const char* step_done;
  const char* welcome_title;
  const char* welcome_text;
  const char* need_iso;
  const char* need_iso_hint;  // %s: the game
  const char* install_here;
  const char* install_here_hint;  // %s: the recompiled executable
  const char* need_space;
  const char* need_space_hint;  // %s: GB needed, GB free
  const char* own_copy;
  const char* start;
  const char* choose_title;
  const char* choose_text;  // %s: the game
  const char* drop_here;
  const char* checking_iso;
  const char* iso_valid;
  const char* iso_detail;  // %s: the game, the region
  const char* back;
  const char* extract;
  const char* wrong_game_title;
  const char* wrong_game_text;  // %s: the game
  const char* wrong_version_title;
  const char* wrong_version_text;  // %s: the game, the region
  const char* unreadable_title;
  const char* unreadable_text;
  const char* file_label;
  const char* detected_label;
  const char* detected_none;
  const char* detected_no_xex;
  const char* choose_other;
  const char* or_drop;
  const char* no_space;  // %s: GB needed, GB free
  const char* extracting_title;
  const char* extracting_text;
  const char* extracted_title;
  const char* extracted_text;
  const char* time_left;  // %s: mm:ss
  const char* current_file;  // upper case
  const char* iso_verified;  // %s: the game
  const char* cancel_install;
  const char* continue_label;
  const char* extract_failed_title;
  const char* extract_failed_text;  // %s: the file, the system's message
  const char* done_title;
  const char* done_text;
  const char* delete_iso;
  const char* review_settings;
  const char* iso_filter;  // the file dialog's filter
  const char* decimal_separator;  // in sizes (7,3 GB)

  // Errors.
  const char* game_missing;  // %s: the game's executable, %s: the launcher
  const char* starting_game;      // over the launcher until the game's window shows
  // "Compiling shaders" before Play (page_pipelines.cpp): the title, what it does, the count (%d of %d), Skip and
  // what skipping does.
  const char* compiling_title;
  const char* compiling_text;
  const char* compiling_count;
  const char* compiling_skip;
  const char* compiling_skip_hint;
  const char* game_closed_error;  // %s: the exit code
  const char* open_logs;
  const char* save_failed;  // %s: the options file
  const char* no_direct3d;  // %s: the launcher

  // The DLC page.
  const char* nav_dlc;
  const char* dlc_title;
  const char* dlc_subtitle;
  const char* dlc_library_title;
  const char* dlc_library_text;
  const char* dlc_choose_folder;
  const char* dlc_open_folder;
  const char* dlc_list_title;
  const char* dlc_remove;
  const char* dlc_remove_confirm;

  // The Keyboard and Gamepad pages with the game's own functions (game.h, GameControlsFor).
  const char* group_other;  // the controls no function is on

  // The profiles (profile_store.h): the first profile's dialog, the migration of an installation's saves.
  const char* profile_create_title;  // the first profile's dialog
  const char* profile_new_title;  // another profile's dialog
  const char* profile_create_text;
  const char* profile_name;
  const char* profile_name_hint;
  const char* profile_avatar;
  const char* profile_photo;  // a button under its camera icon: short
  const char* profile_photo_error;
  const char* profile_color;
  const char* profile_create;  // the dialog's button
  const char* profile_save_error;  // %s: why
  const char* migrate_conflict_title;  // %s: the game's name
  const char* migrate_conflict_text;
  const char* migrate_keep_installation;  // a button
  const char* migrate_keep_profile;  // a button
  const char* migrated;  // %s: the game's name
  const char* migrate_error;  // %s: why
  const char* profiles_newer;
  const char* saves_moved_note;  // a text file left in the game's user data folder; %s: the profile's folder

  // The profile pages (page_profile_*.cpp, profile_view.cpp).
  const char* level;  // %d: the level
  const char* see_my_profile;
  const char* edit;
  const char* profiles_shared;
  const char* used_today;
  const char* used_yesterday;
  const char* used_days_ago;  // %d: days
  const char* used_on;  // %s: a date
  const char* profile_tab_summary;
  const char* profile_tab_games;
  const char* edit_profile;
  const char* stat_achievements;  // upper case
  const char* stat_gamerscore;  // upper case
  const char* my_games;
  const char* last_seen;  // %s: today, yesterday or a date
  const char* today;
  const char* yesterday;
  const char* showcase;
  const char* showcase_empty;
  const char* recent_achievements;
  const char* recent_empty;
  const char* games_hint;
  const char* unlocked_on;  // %s: a date
  const char* profile_preview_note;
  const char* delete_profile;
  const char* delete_profile_confirm;  // the button's second press
  const char* delete_last_profile;
  const char* delete_failed;

  // The playtime (page_profile_summary.cpp, profile_view.cpp).
  const char* stat_hours;  // upper case
  const char* stat_hours_in_one;  // in one game
  const char* stat_hours_in;  // %d: games
  const char* day_one;
  const char* days_count;  // %d: days
  const char* weekly_activity;
  const char* week_total;  // %s: hours
  const char* weekdays;  // seven short names, Monday first, separated by commas
  const char* play_game;  // a game card's, not the Play page's
  const char* hours_played;  // %s: hours
  const char* open_launcher_failed;  // %s: the game's name
  // Launcher 3.0: the shell's footer and hints, the Play page.
  const char* hint_tabs;
  const char* hint_change;
  const char* hint_reset;
  const char* device_keyboard;  // the footer's controller: none connected
  const char* device_guitar;
  const char* device_drums;
  const char* device_gamepad;
  const char* settings_card;  // the Play page's card, upper case
  const char* all_up_to_date;
  const char* version_checked;  // %s: the version, %s: when updates were last checked
  const char* last_session;  // %s: when, %s: the hours played in all
  const char* no_session;
  // Launcher 3.0: the Settings tab (page_settings.cpp).
  const char* settings_intro_game;
  const char* settings_intro_display;
  const char* settings_intro_graphics;
  const char* settings_controls_note;
  const char* current_value;
  const char* reset_category;  // %s: the category
  const char* on_value;  // a switch's value
  const char* from_monitor;  // %s: the monitor's resolution
  const char* from_monitor_hint;
  const char* screen_effects_needs;  // %s: the switch it needs
  const char* needs_other_value;
  const char* set_by_preset;  // GXNova: %s the preset that sets a row (Choice::preset)  // launcher 3.32: %s the row with several values a switch needs, %s its default
  const char* group_preset_values;  // Customize > Hit window: the title over what the preset sets (GHWoRRecomp 2026-12-15)
  const char* renderer_title;
  const char* renderer_native_sub;
  const char* renderer_xenos_sub;
  // Launcher 3.0: the Achievements tab (page_achievements.cpp).
  const char* secret_tag;  // a badge, upper case when drawn
  const char* secret_revealed_tag;
  const char* reveal_achievement;
  const char* hide_again;
  const char* reveal_note;
  const char* hide_note;
  const char* secret_detail;
  const char* still_locked;
  const char* hint_view_detail;
  const char* hint_reveal;
  const char* hint_filter;
  const char* filter_all_short;
  // Launcher 3.0: the DLC tab (page_dlc.cpp).
  const char* dlc_drop_here;
  const char* dlc_drop_or;
  const char* dlc_searching_short;
  const char* dlc_none_found_short;
  const char* dlc_count_one;
  const char* dlc_count;  // %d: packages
  const char* dlc_empty_title;
  const char* dlc_empty_text;
  // Launcher 3.15: a package the game does not read (game::kDlcRule), turned off; the note by game::DlcForeign.
  const char* dlc_foreign_unused;
  const char* dlc_foreign_damaged;
  const char* dlc_foreign_all;
  const char* dlc_foreign_songs;  // launcher 3.43: DlcForeign::kSongsFail
  // Launcher 3.16: the DLC folder.
  const char* dlc_library_found;  // %d packages, %d the game reads
  const char* dlc_library_unavailable;
  const char* dlc_change_folder;
  const char* dlc_in_folder;  // after a package's size
  // An extracted copy of a package of the DLC folder (launchers before 3.16) and removing them.
  const char* dlc_copy_note;
  const char* dlc_copies_one;   // %s: their size
  const char* dlc_copies_many;  // %d copies, %s: their size
  const char* dlc_remove_copies;
  const char* dlc_free_title;
  const char* dlc_free_text;  // %d packages, %s: their size, %s: the folder
  const char* dlc_free_delete;
  const char* dlc_freeing;
  const char* dlc_freed;  // %d copies, %s: freed
  // The list's groups: by the game a package was made for.
  const char* dlc_group_on;  // %d on, %d packages
  const char* dlc_group_installed;
  // kInstall (game::kDlcMode): the DLC page that extracts the packages, as before 3.16 (page_dlc_install.cpp).
  const char* dlc_install_title;
  const char* dlc_install_text;
  const char* dlc_installed_title;
  const char* dlc_failed;            // %s: their names
  const char* dlc_installing_short;  // %s: the package, %d of %d
  const char* dlc_installed_one;
  const char* dlc_installed_many;  // %d: packages
  const char* dlc_listed_hint;
  const char* dlc_all_installed;
  const char* dlc_new_tag;          // a badge, upper case when drawn
  const char* dlc_turned_off_one;   // after an install
  const char* dlc_turned_off_many;  // %d: packages
  // Launcher 3.0: the Updates tab (page_updates.cpp).
  const char* updates_checking_title;
  const char* updates_checking_sub;
  const char* updates_failed_title;
  const char* last_review;  // upper case when drawn
  const char* installed_version_short;  // upper case when drawn
  const char* release_notes_title;  // upper case when drawn
  const char* check_again;
  // Launcher 3.0: the Controls tab (page_gamepad.cpp, page_keyboard.cpp).
  const char* devices_detected;  // upper case when drawn
  const char* keyboard_status_on;
  const char* keyboard_status_off;
  const char* connect_more;
  const char* mapping_of;  // %s: the device, upper case when drawn
  const char* mapping_select_hint;
  const char* autosaved;
  const char* hint_reassign;
  const char* hint_clear;
  const char* help_guitar_kicker;
  const char* help_guitar_title;
  const char* help_guitar_text;
  const char* help_drums_kicker;
  const char* help_drums_title;
  const char* help_drums_text;
  const char* help_pad_kicker;
  const char* help_pad_title;
  const char* help_pad_text;
  const char* help_keyboard_kicker;
  const char* help_keyboard_title;
  const char* help_keyboard_text;
  const char* help_tip_this_controller;
  // Launcher 3.4: the whammy bar's row and its calibration (game::kHasWhammy).
  const char* whammy_bar;
  const char* whammy_calibrate;
  const char* whammy_calibrate_again;
  const char* whammy_automatic;   // after the bar's name: "Whammy bar · automatic"
  const char* whammy_calibrated;  // likewise
  const char* whammy_step_hold;
  const char* whammy_step_release;
  const char* whammy_failed;
  // Launcher 3.13: the tilt's row, the same as the whammy bar's.
  const char* tilt_name;
  const char* tilt_step_hold;
  const char* tilt_step_release;
  const char* help_tip_whammy;
  const char* help_tip_tilt;
  const char* help_tip_fixed;
  const char* help_tip_escape;
  const char* help_tip_clear;
  const char* no_controller_title;
  // Launcher 3.0: the Controls tab's keyboard hint.
  const char* mapping_select_key_hint;
  // Launcher 3.0: the first run (page_install.cpp).
  const char* first_run_kicker;  // upper case when drawn
  const char* step_of;  // %d: the step, %d: the steps; upper case when drawn
  const char* install_complete;  // upper case when drawn
  const char* browse_file;
  const char* finished;
  // Launcher 3.0: the profile screens (page_profiles.cpp, page_profile_*.cpp).
  const char* profiles_title;  // upper case when drawn
  const char* profiles_subtitle;
  const char* profile_current_tag;  // a badge, upper case when drawn
  const char* profile_switch_tag;  // a badge, upper case when drawn
  const char* in_use;
  const char* create_profile;
  const char* new_player;
  const char* use_profile_of;  // %s: the profile's name; upper case when drawn
  const char* hint_use_profile;
  const char* hint_sections;
  const char* hint_pin;
  const char* hint_choose;
  const char* stat_completed;  // upper case when drawn
  const char* stat_average;
  const char* stat_streak_short;  // upper case when drawn
  const char* stat_streak_best;  // %s: days
  const char* this_launcher;  // a badge, upper case when drawn
  const char* open_its_launcher;
  const char* not_installed;
  const char* game_stats_line;  // %d / %d achievements, %d / %d G; then the showcase
  const char* showcase_count;  // %d of 3
  const char* your_name;  // the preview without a name; upper case when drawn
  const char* new_profile_sub;
  const char* motto_label;
  const char* motto_hint;
  const char* ring_color;
  const char* save;
  const char* name_needed;
  // Launcher 3.0: a Settings row changed with A (page_settings.cpp).
  const char* hint_edit;
  const char* hint_done;
  // Launcher 3.0: the View button's hint on Play (the profiles).
  const char* hint_profile;
  // Launcher 3.1: singing (game::kHasMicrophones, page_controls.cpp): the microphone among the Controls tab's
  // devices, its rows and help, and a controller's part.
  const char* device_microphone;
  const char* microphone_off;  // the device's status: no microphone chosen
  const char* microphone_device;
  const char* microphone_channel;
  const char* microphone_level;
  const char* microphone_none;
  const char* microphone_system;  // the system's default recording device
  const char* microphone_missing;  // %s: a chosen device that is not connected
  const char* microphone_all_channels;
  const char* microphone_channel_n;  // %d
  const char* microphone_mono;
  const char* microphone_singers;  // %s: the controllers whose part is the vocals
  const char* microphone_no_singer;
  const char* part;  // a controller's row: what it plays
  const char* part_instrument;  // game.cpp's word first
  const char* part_vocals;  // game.cpp's word first
  const char* help_mic_kicker;
  const char* help_mic_title;
  const char* help_mic_text;
  const char* help_mic_tip_level;
  const char* help_mic_tip_channel;
  const char* help_mic_tip_privacy;
  const char* help_tip_part;
  // Launcher 3.1: the microphone's gain, and the help of a controller that sings.
  const char* microphone_gain;
  const char* help_vocals_title;
  const char* help_vocals_text;
  // Launcher 3.3: a controller's switch for its frets' strum (game::kKeyboardTapTarget).
  const char* help_tip_gamepad_tap;
  // Launcher 3.23: a controller's switch for Guitar Hero III's controller layout in a song (game::kHasGh3PadLayout),
  // and its tip in the help.
  // The selector's row and its two values: Guitar Hero III's controller layout, or an Xbox 360 guitar's.
  const char* play_style;
  const char* play_style_controller;
  const char* play_style_guitar;
  const char* help_tip_gh3_layout;
  // Launcher 3.33: the keyboard's Play style (the SDK's keyboard_guitar_layout), its tip in the help.
  const char* help_tip_gh3_keyboard;
  // A controller's play style in Guitar Hero III's own engine (game::kGuitarControlsApart with kHasGh3PadLayout): the
  // game plays a controller on its own layout, no buttons for songs apart.
  const char* help_tip_play_style_own;
  // Its two groups of rows: the buttons in a song (the five frets, the open note, Star Power, the whammy bar, each on
  // up to two inputs: the SDK's gamepad_song_binds) and those of the menus (gamepad_device_remap); the sticks pushed.
  const char* song_section;
  const char* nav_section;
  const char* song_actions[8];
  const char* song_left_stick;
  const char* song_right_stick;
  // Launcher 3.18: the "More info" panel (Y on a page), its Close, and the Play page's status strip.
  const char* more_info;
  const char* close;
  const char* strip_achievements;  // %d: unlocked, %d: in all
  const char* tips;                // the Controls tab's Y: its help in the "More info" panel
  // Launcher 3.18: the DLC page's folder column (its long text in "More info"), a package's note, the footer's hints.
  const char* dlc_folder_short;
  const char* dlc_drop_hint;
  const char* dlc_not_for_game;
  const char* dlc_covered_by_import;  // a package whose songs the songs imported from the player's discs all have
  const char* dlc_hint_fold;
  const char* dlc_hint_all_on;
  const char* dlc_hint_all_off;
  const char* dlc_hint_toggle;
  // Launcher 3.18: the profile's strip of totals.
  const char* strip_completed;  // %d: the percentage ("%%" for the sign)
  const char* strip_streak;     // %s: the days ("6 days")
  // Launcher 3.19: Settings > Audio (the SDK's change 85) and Settings > Graphics' GPU row (change 86).
  const char* nav_audio;
  const char* settings_intro_audio;
  const char* audio_output;
  const char* audio_output_hint;
  const char* audio_output_help;
  const char* audio_output_default;
  const char* audio_output_missing;  // %s: the device's name
  const char* audio_channels;
  const char* audio_channels_auto;
  const char* audio_channels_stereo;
  const char* audio_channels_mono;
  const char* audio_channels_auto_sub;
  const char* audio_channels_stereo_sub;
  const char* audio_channels_mono_sub;
  const char* audio_channels_help;
  const char* audio_volume;
  const char* audio_volume_hint;
  const char* audio_volume_help;
  const char* audio_mute_unfocused;
  const char* audio_mute_unfocused_hint;
  const char* audio_mute_unfocused_help;
  const char* gpu;
  const char* gpu_hint;
  const char* gpu_help;
  const char* gpu_automatic;
  // Launcher 3.19.1: drums on the keyboard and the controllers (the Instrument row's third part, the Drum kit row).
  const char* part_drums;
  const char* drum_kit;
  const char* drum_kit_five;
  const char* drum_kit_four;
  // MIDI drum kits (page_midi.cpp): a device's status, its rows (the pieces in the order of kPieces, the lanes in the
  // SDK's: red, yellow, blue, orange, green, the pedal, nothing) and its help.
  const char* midi_off;
  const char* midi_on;
  const char* midi_in_use;
  const char* midi_play;
  const char* midi_play_desc;
  const char* midi_play_affects;
  const char* midi_group_pads;
  const char* midi_group_pads_note;
  const char* midi_group_others;
  const char* midi_group_strength;
  const char* midi_pieces[11];
  const char* midi_lanes[7];
  const char* midi_note;  // %d: its MIDI note
  const char* midi_pad_desc;
  const char* midi_last_hit;  // %d: the strength, %d: the MIDI note
  const char* midi_last_hit_weak;
  const char* midi_least;
  const char* midi_least_desc;
  const char* midi_help_title;
  const char* midi_help_text;
  const char* midi_help_tip_menus;
  const char* midi_help_tip_pads;
  const char* midi_help_tip_other_program;
  // The keyboard as the singer's controller (3.41): the Layout row and kPadLayouts' names (settings.cpp's ids menus,
  // pcsx2, retro, xenia), and the name of keys of the player's own.
  const char* pad_layout;
  const char* pad_layout_recommended;
  const char* pad_layout_menus;
  const char* pad_layout_pcsx2;
  const char* pad_layout_retro;
  const char* pad_layout_xenia;
  const char* pad_layout_custom;
  const char* help_tip_pad_layout;
  const char* help_tip_drum_kit;
  // Launcher 3.20: Settings > Online (game::kHasOnline).
  const char* nav_online;
  const char* settings_intro_online;
  const char* online_play;
  const char* online_play_hint;
  const char* online_play_help;
  const char* online_needs_on;
  const char* online_mode;
  const char* online_mode_host;
  const char* online_mode_join;
  const char* online_mode_host_sub;
  const char* online_mode_join_sub;
  const char* online_mode_help;
  const char* online_address;
  const char* online_address_hint;
  const char* online_address_none;
  const char* online_address_help;
  const char* online_address_sheet;
  const char* online_address_invalid;
  const char* online_your_address;
  const char* online_your_address_hint;
  const char* online_your_address_copied;
  const char* online_your_address_none;
  const char* online_your_address_help;
  const char* online_internet;
  const char* online_internet_asking;
  const char* online_internet_asking_hint;
  const char* online_internet_public_hint;
  const char* online_internet_cgnat;
  const char* online_internet_cgnat_hint;
  const char* online_internet_unknown;
  const char* online_internet_unknown_hint;
  const char* online_internet_help;
  const char* online_port;
  const char* online_port_hint;
  const char* online_port_help;
  const char* online_port_sheet;
  const char* online_port_invalid;
  const char* online_steam;
  const char* online_steam_hint;
  const char* online_steam_help;
  const char* online_steam_missing;
  // Launcher 3.21, online play through Steam only (game::kOnlineByAddress false): Online play's hint and help, and the
  // Steam row's, which turns on with it.
  const char* online_play_hint_steam;
  const char* online_play_help_steam;
  const char* online_steam_auto;
  const char* online_steam_help_auto;
  const char* settings_intro_online_steam;
  // Launcher 3.23: Xbox One guitars (GIP instruments such as the PDP Riffmaster) need Microsoft GameInput. The Controls
  // page's row while it is missing (name and status), and the question before its installer runs.
  const char* gameinput_row;
  const char* gameinput_missing;
  const char* gameinput_installing;
  const char* gameinput_failed;
  const char* gameinput_title;
  const char* gameinput_text;
  const char* gameinput_action;
  // Launcher 3.24: DLSS's model (Settings > Video, game::kHasDlssModel).
  const char* dlss_model;
  const char* dlss_model_help;
  const char* dlss_model_transformer_sub;
  // Launcher 3.26: Transformer K, the first Transformer model in every mode.
  const char* dlss_model_transformer_k_sub;
  const char* dlss_model_cnn_sub;
  // Launcher 3.28: the Settings tab by intention (Gustavo's "propuesta A v2"): its Effects and Mods categories and their
  // intros, the groups' titles (Upscaling's and Renderer's are their rows' own), and the line in Graphics while Xenos
  // draws: what only NativeXRenderer has (with DLSS where the game offers it; without the antialiasing where Xenos has
  // the game's own, game::kNoMsaaCvar).
  const char* nav_effects;
  const char* nav_mods;
  const char* settings_intro_effects;
  const char* settings_intro_mods;
  const char* group_screen;
  const char* group_smoothness;
  const char* group_image;
  const char* group_language;
  const char* group_start;
  const char* group_game_other;  // the Game category's last group (game::ToggleGroup::kGame)
  // The streamer mode (game::kStreamer): its group, its switch, its format (a row, its help with the placeholders, the
  // sheet's text) and the row that opens its folder.
  const char* group_streamer;
  const char* streamer;
  const char* streamer_hint;
  const char* streamer_help;
  const char* streamer_format;
  const char* streamer_format_hint;
  const char* streamer_format_help;
  const char* streamer_format_sheet;
  const char* streamer_folder;
  const char* streamer_folder_hint;
  const char* group_sound;
  const char* group_tools;
  // Launcher 3.29: the Mods category's groups of the note highway and the stage (game::ToggleGroup::kModsHighway,
  // kModsStage), before Sound.
  const char* group_highway;
  const char* group_stage;
  const char* xenos_notice;
  const char* xenos_notice_dlss;
  const char* xenos_notice_msaa;
  // Launcher 3.30 (Gustavo's "mods-galeria" mockup): the Mods tab, the Highway gallery and its preview, Settings >
  // Updates, Play's update button.
  // The Mods tab's sections' intros, its note, Settings > Updates' intro.
  const char* mods_intro_highway;
  const char* mods_intro_stage;
  const char* mods_intro_sound;
  const char* mods_intro_tools;
  const char* mods_note;
  const char* settings_intro_updates;
  const char* group_highway_shape;
  const char* group_highway_look;
  // Launcher 3.37: the Highway section's "Note effects" group and the Stage section's "Venues in Quickplay" one
  // (game::ToggleGroup::kModsNoteEffects, kModsVenues).
  const char* group_note_effects;
  const char* group_venues;
  // Launcher 3.38: the Mods tab's Gameplay section (game::ToggleGroup::kModsGameplay): its name and intro.
  const char* group_gameplay;
  const char* group_timing;  // GXNova: Customize > Hit window (game::ToggleGroup::kModsTiming)
  const char* mods_intro_gameplay;
  const char* see_all;
  // Settings > Updates and Play's update button.
  const char* updates_last_check;
  const char* update_available_title;
  const char* update_button;
  const char* play_update;
  const char* hint_update;
  // Launcher 3.31: Settings > Graphics' ambient occlusion and texture detail (game::kAmbientOcclusion,
  // game::kTextureDetail).
  const char* ambient_occlusion;
  const char* ambient_occlusion_hint;
  const char* ambient_occlusion_help;
  const char* texture_detail;
  const char* texture_detail_hint;
  const char* texture_detail_help;
  const char* texture_detail_normal;
  const char* texture_detail_sharper;
  const char* texture_detail_sharpest;
  const char* upscaler_texture_detail;
  const char* upscaler_texture_detail_hint;
  const char* upscaler_texture_detail_help;
  // Launcher 3.31: Settings > Audio's Channels with 5.1 (game::kSpeakerChoice).
  const char* audio_channels_auto_speakers_sub;
  const char* audio_channels_surround_sub;
  const char* audio_channels_stereo_speakers_sub;
  const char* audio_channels_speakers_help;
  // Launcher 3.31: frame rates above 240 (V-Sync off).
  const char* framerate_unlimited;
  const char* framerate_above_240;
  const char* framerate_vsync_caps;  // %d: the monitor's refresh rate
  // Launcher next: the Mods tab's Packs section (game::kHasModPacks, mod_packs.h): its name and intro, the Mods
  // folder's card and what an addition did, the replace question, a pack's lines, the note at the foot and the help (Y).
  const char* group_packs;
  const char* mods_intro_packs;
  const char* mod_packs_add;
  const char* mod_packs_open_folder;
  const char* mod_packs_count;      // %d packs, %d on
  const char* mod_packs_count_one;  // %d on
  const char* mod_packs_none;
  const char* mod_packs_reading;
  const char* mod_packs_adding;      // %s: the zip's or the folder's name
  const char* mod_packs_added;       // %s: the pack
  const char* mod_packs_replaced;    // %s: the pack, %s: its version
  const char* mod_packs_not_a_pack;  // %s: the zip's or the folder's name
  const char* mod_packs_other_pack;  // %s: the folder of Mods
  const char* mod_packs_add_failed;  // %s: what failed
  const char* mod_packs_replace_title;  // %s: the pack
  const char* mod_packs_replace_text;   // %s: the version installed, %s: the one added
  const char* mod_packs_replace;
  const char* mod_packs_empty_title;
  const char* mod_packs_empty_text;
  const char* mod_packs_version;  // %s: the version
  const char* mod_packs_by;       // %s: the author
  const char* mod_packs_needs_preparing;  // %s: the size to write
  const char* mod_packs_preparing;        // %d: percent, %s: the file
  const char* mod_packs_other_files;      // %s: the first file that is not the player's
  const char* mod_packs_other_game;       // %s: its title ID
  const char* mod_packs_broken_toml;
  const char* mod_packs_broken_format;  // %s: its format
  const char* mod_packs_broken_empty;
  const char* mod_packs_broken_empty_textures;  // a game whose packs may have textures\ (kModPackTextures)
  const char* mod_packs_broken_patch;  // %s: the patch's file
  const char* mod_packs_clash;         // %s: the other pack
  const char* mod_packs_no_space;      // %s: needed, %s: free
  const char* mod_packs_prepared;      // %s: the pack, %s: the seconds
  const char* mod_packs_prepare_failed;  // %s: the pack, %s: why (in English, or the system's message)
  const char* mod_packs_turned_off;      // %s: the packs
  const char* mod_packs_busy;
  const char* mod_packs_play_waits;  // Play pressed while the Mods folder is read or a pack added
  const char* mod_packs_remove;          // a pack's Remove (deletes its folder)
  const char* mod_packs_remove_title;    // %s: the pack (the question before it is deleted)
  const char* mod_packs_remove_text;
  const char* mod_packs_removed;         // %s: the pack
  const char* mod_packs_remove_failed;   // %s: the pack
  const char* mod_packs_remove_left;     // %s: the pack, %s: the file left
  const char* mod_packs_note;
  const char* mod_packs_help;
  const char* mod_packs_help_add;
  const char* mod_packs_help_patches;
  const char* mod_packs_help_order;
  const char* mod_packs_not_saved;
  const char* mod_packs_not_zip;        // %s: the file's name
  const char* mod_packs_broken_large;   // %s: the patch's file
  const char* mod_packs_broken_folder;
  const char* mod_packs_unavailable;
  // The names and intros of the module's sections (the rest of their texts: modules/guitar_hero/gh_texts.h).
  const char* group_characters;
  const char* mods_intro_characters;
  const char* characters_group_on;      // %d on, %d in all
  const char* group_import;
  const char* mods_intro_import;
  const char* group_instruments;
  const char* mods_intro_instruments;
  // The Custom tab (GHWoRRecomp 2026-12-10: the community's content; "Custom" in every language).
  const char* nav_custom;
  const char* group_custom_characters;
  const char* group_custom_songs;
  const char* custom_intro_characters;
  const char* custom_intro_songs;
  // GXNova's Home (launcher 4).
  const char* nav_home;
  const char* nav_customize;
  const char* support;
  const char* quit_accept;
  const char* home_achievements;  // %d of %d, %d gamerscore
  const char* home_display;
  const char* home_new;           // the new version's badge
  const char* home_update_ready;  // %s: the version
  const char* home_update_press;  // %s: the button
  const char* vsync_on;
  const char* vsync_off;
  const char* start_failed;
  const char* error_code;  // %s
  // GXNova's profiles and achievements (launcher 4).
  const char* your_profile;
  const char* achievements_unlocked_word;  // under "34 / 50"
  const char* stat_hours_short;
  const char* stat_progress;
  const char* games_opened;  // over the profile's games
  const char* showcase_free;
  const char* showcase_full;
  const char* profile_preview;
  const char* avatar_names;  // fox, owl, robot, cat, skull, between commas
  const char* photo_formats;
  const char* delete_again;
  const char* delete_note;
  const char* migrate_installation_text;
  const char* migrate_profile_text;  // %s: the profile
  const char* migrate_backups_note;
  // GXNova's first run and "Compiling shaders" (launcher 4).
  const char* first_start;
  const char* space_needed;  // %s GB
  const char* space_free;    // %s GB
  const char* extract_failed_hint;
  const char* stopped;
  const char* iso_ok;
  const char* preparing;  // names the folder backups\ itself
  const char* nav_general;  // Settings > General (GXNova)
  const char* board_intro_general;
  const char* board_intro_effects;
  const char* board_intro_audio;
  const char* board_intro_updates;
  const char* changes_none;  // how many rows differ from their default
  const char* changes_one;
  const char* changes_many;  // %d: the count
  const char* panel_options;  // the detail panel: "OPTIONS · ← → TO CHANGE" (written in capitals)
  const char* panel_to_change;
  const char* default_chip;
  const char* reset_to;  // followed by the default value
  const char* right_now;
  const char* info_only;
  const char* locked_word;
  const char* depends_on;  // %s: the row it depends on
  const char* slider_steps;
  const char* group_launcher;
  const char* native_only;
  const char* launcher_glyphs;
  const char* launcher_glyphs_help;
  // Settings > General > Background (page_background.cpp).
  const char* background;
  const char* background_help;
  const char* background_choose;
  const char* background_original;
  const char* background_own;
  const char* background_warrior;  // %s: a character
  const char* background_characters;
  const char* background_venues;
  const char* background_original_text;
  const char* background_own_text;
  const char* background_art_text;
  const char* background_another;
  const char* background_in_use;
  const char* background_foot;
  const char* background_unreadable;
  const char* background_unwritable;
  const char* framerate_warn;
  const char* online_warn;
  const char* vsync_affects;
  const char* display_affects;
  const char* renderer_affects;
  const char* scaling_affects;
  const char* quality_affects;  // %s: the quality, then the size drawn and the screen's
  const char* needs_this;  // %s: the row that needs this one
  const char* low_latency_warn;
  const char* uses_monitor;
  const char* done_by;  // %s: DLSS or FSR 3.1
  const char* hint_navigate;
  const char* installed_version;  // Settings > Updates (GXNova)
  const char* last_search;
  const char* today_at;  // %s: the time
  const char* new_version_kicker;
  const char* ready_to_install;  // %s: the version
  const char* install_keeps;
  const char* up_to_date_kicker;
  const char* latest_title;
  const char* latest_sub;  // %s: the version
  const char* check_now;
  const char* downloading_kicker;  // %d: percent
  const char* downloading_title;  // %s: the version
  const char* downloading_sub;
  const char* error_kicker;
  const char* update_failed_title;
  const char* retry;
  const char* see_details;
  const char* checking_kicker;
  const char* not_checked_kicker;
  const char* preferences;
  const char* open_whats_new;
  const char* whats_new_kicker;  // %s: the version
  const char* whats_new_title;
  const char* full_notes;
  // GXNova's Controls (page_controls_board.cpp).
  const char* controls_kicker;
  const char* devices_title;
  const char* saved_at_once;
  const char* reset_buttons;
  const char* plays_guitar;
  const char* device_connected;
  const char* calibrating_whammy;
  const char* calibrating_tilt;
  const char* instrument_desc;
  const char* instrument_affects;
  const char* group_sensors;
  const char* sensors_note;
  const char* whammy_desc;
  const char* tilt_desc;
  const char* step_saved;
  const char* step_time;  // %s: whammy_failed
  const char* live_position;
  const char* axis_of;  // %s: RX, LT...
  const char* auto_strum;
  const char* auto_strum_help;
  const char* auto_strum_affects;
  const char* section_song;
  const char* section_menus;
  const char* tilt_key_desc;
  const char* whammy_song_desc;
  const char* tilt_song_desc;
  const char* axis_slot;
  const char* tilt_sensor;
  const char* whammy_min;
  const char* whammy_max;
  const char* tilt_min;
  const char* tilt_max;
  const char* swap_nav;
  const char* swap_song;
  const char* bind_desc_nav;  // %s: a controller's button
  const char* bind_desc_button;  // %s: a game function
  const char* bind_desc_key;  // %s: a game function
  const char* dpad_fixed_desc;
  const char* song_note;
  const char* nav_note;
  const char* group_fixed;
  const char* fixed_note;
  const char* fixed_chip;
  const char* fixed_panel;  // followed by its button's name
  const char* help_tip_assign;
  const char* slots_two;
  const char* slot_one;
  const char* keys_two;
  const char* key_one;
  const char* slot_primary;
  const char* slot_secondary;
  const char* default_is;  // %s: the default buttons
  const char* hint_assign;
  const char* hint_back_list;
  const char* hint_calibrate;
  const char* calibrating;
  const char* hint_automatic;
  // GXNova's DLC tab (Gustavo's 2026-12-11 design, WoR-DLC-*; page_dlc_board.cpp): its sections, the official DLC's
  // page and its panel. gx_dlc_other_note: %s the "Not for this game" note; gx_dlc_group_text: %d on, %d in all;
  // gx_dlc_copies_text: %d copies, %s their size.
  const char* gx_dlc_official;
  const char* gx_dlc_official_intro;
  const char* gx_dlc_import;
  const char* gx_dlc_custom;
  const char* gx_dlc_setlists;
  const char* gx_dlc_drop_short;
  const char* gx_dlc_grouped;
  const char* gx_dlc_not_this_game;
  const char* gx_dlc_package;
  const char* gx_dlc_on_text;
  const char* gx_dlc_off_text;
  const char* gx_dlc_size;
  const char* gx_dlc_format;
  const char* gx_dlc_package_game;
  const char* gx_dlc_file;
  const char* gx_dlc_other_note;
  const char* gx_dlc_folder_foot;
  const char* gx_dlc_more_folder;
  const char* gx_dlc_group_kicker;
  const char* gx_dlc_group_text;
  const char* gx_dlc_copies_text;
  const char* gx_dlc_no_folder;
  const char* gx_soon;
  const char* gx_hint_section;
  // GXNova's Customize tab (Gustavo's 2026-12-11 design, WoR-Personalizar-*; page_settings_board.cpp,
  // page_mod_packs_board.cpp). gx_packs_count: %d packs, %d on; gx_pack_clash, gx_pack_clash_note: %s the other pack;
  // gx_pack_preparing: %d percent.
  const char* gx_intro_highway;
  const char* gx_intro_gameplay;
  const char* gx_intro_timing;
  const char* gx_intro_stage;
  const char* gx_intro_packs;
  const char* gx_group_playing;
  const char* gx_group_sounds;
  const char* gx_open_gallery;
  const char* gx_choose_folder;
  const char* gx_default_is;
  const char* gx_add_mod;
  const char* gx_packs_count;
  const char* gx_packs_drop;
  const char* gx_packs_foot;
  const char* gx_pack_to_prepare;
  const char* gx_pack_other_files;
  const char* gx_pack_other_game;
  const char* gx_pack_broken;
  const char* gx_pack_clash;
  const char* gx_pack_clash_note;
  const char* gx_pack_preparing;
  const char* gx_pack_patches_note;
  const char* gx_mod_on;
  const char* gx_mod_off;
  const char* gx_pack_state;
  const char* gx_pack_state_on;
  const char* gx_pack_state_off;
  const char* gx_pack_state_preparing;
  const char* gx_pack_files;
  const char* gx_pack_textures;
  const char* gx_delete_pack;
  // The on-screen keyboard a controller types a text field with (ui/keyboard.h): the text sheet's hint for A, and the
  // keyboard's own words (its Select and Cancel are hint_select and cancel).
  const char* keyboard_type;
  const char* keyboard_erase;
  const char* keyboard_space;
  const char* keyboard_shift;
  const char* keyboard_symbols;
  const char* keyboard_cursor;
  const char* keyboard_done;
  // GHWoRRecomp 2026-12-17: Settings > Saves (page_saves.cpp) and Settings > Updates' versions (page_updates.cpp).
  const char* nav_saves;  // Settings > Saves: the section's name
  const char* board_intro_saves;
  const char* saves_profile;
  const char* saves_installation;
  const char* saves_last;
  const char* saves_none_yet;
  const char* saves_auto;
  const char* saves_backup_now;
  const char* saves_backup_now_value;
  const char* saves_open_folder;
  const char* saves_list;  // "Backups (%d)"
  const char* saves_empty;
  const char* saves_kind_auto;
  const char* saves_kind_manual;
  const char* saves_kind_before_restore;
  const char* saves_kind_before_version;
  const char* saves_pinned;
  const char* saves_restore;
  const char* saves_pin;
  const char* saves_unpin;
  const char* saves_pin_hint;
  const char* saves_delete;
  const char* saves_restore_title;
  const char* saves_restore_text;  // %s: the backup's date
  const char* saves_delete_title;
  const char* saves_delete_text;  // %s: the backup's date
  const char* saves_made;
  const char* saves_unchanged_pinned;
  const char* saves_nothing;
  const char* saves_restored;
  const char* saves_failed;  // %s: why
  const char* saves_game_running;
  const char* saves_panel_title;
  const char* saves_panel_about;  // %d: the automatic backups kept
  const char* saves_panel_kept;
  const char* saves_backup_kicker;
  const char* saves_fact_size;
  const char* saves_fact_files;
  const char* saves_fact_version;
  const char* saves_restore_note;
  const char* versions_group;  // Settings > Updates' list of versions
  const char* versions_none;
  const char* version_stable;
  const char* version_beta;
  const char* version_latest_stable;
  const char* version_installed;
  const char* version_install;
  const char* version_go_back;
  const char* version_older_title;  // %s: the version
  const char* version_newer_title;  // %s: the version
  const char* version_older_text;  // %s: the chosen version, %s: the installed one
  const char* version_newer_text;  // %s: the chosen version, %s: the installed one
  // GXNova's modules under RecompLauncher (gxnova_mode.h): who does what now, the data of before (data_import.h).
  const char* gx_updates_by_recomplauncher;
  const char* gx_saves_by_recomplauncher;
  const char* gx_gameinput_by_hand;
  const char* gx_open_game_folder;
  const char* gx_setup_missing;
  // Play with files of the game missing (App::AsksAboutMissingFiles).
  const char* files_missing_title;
  const char* files_missing_text;     // %d: the missing files, %d: the game's, %s: the folders
  const char* files_missing_install;  // after the text
  const char* files_missing_setup;    // after the text, under RecompLauncher
  const char* files_missing_again;
  const char* files_missing_quit;
  const char* files_missing_play;
  const char* files_missing_folder;  // the setup step's (prepare.cpp): %d missing, %d the game's, %s: the folders
  const char* gx_data_title;
  const char* gx_data_text;
  const char* gx_data_action;
  const char* gx_not_now;
  const char* gx_data_button;
  const char* gx_data_done;
  const char* gx_data_failed;  // %s: why
  const char* gx_data_working_title;
  const char* gx_data_working_text;
  const char* gx_data_ready_title;
  const char* gx_data_ready_text;  // %d: profiles copied, %d: items moved, %d: seconds before the new start
  const char* gx_restart_now;
  const char* gx_data_failed_title;
};

// The Windows display language as an XLanguage id, like the SDK's user_language: 1 English, 3 German,
// 4 French, 5 Spanish, 6 Italian.
uint32_t SystemLanguage();
const Texts& TextsFor(uint32_t language);

// The launcher's languages, each in its own words, in the order of the Settings row (Settings > Game).
struct LauncherLanguage {
  uint32_t id;  // an XLanguage id, as SystemLanguage's
  const char* name;
};
inline constexpr LauncherLanguage kLauncherLanguages[] = {
    {3, "Deutsch"}, {1, "English"}, {5, "Español"}, {4, "Français"}, {6, "Italiano"}};
// The language of the launcher's texts: `chosen` (Options::launcher_language) when it is one of them, else the
// Windows display language's.
uint32_t TextsLanguage(uint32_t chosen);
// A launcher language's name (kLauncherLanguages), English's for another id.
const char* LauncherLanguageName(uint32_t id);

// A language's texts with the English ones where it lacks any. Every member of a struct of texts is a string, or an array
// of them.
template <typename T>
T CompleteTexts(const T& texts, const T& english) {
  static_assert(sizeof(T) % sizeof(const char*) == 0);
  T complete = texts;
  auto* entries = reinterpret_cast<const char**>(&complete);
  auto* fallback = reinterpret_cast<const char* const*>(&english);
  for (size_t i = 0; i < sizeof(T) / sizeof(const char*); ++i) {
    if (!entries[i]) entries[i] = fallback[i];
  }
  return complete;
}

}  // namespace launcher
