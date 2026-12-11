// The launcher's texts, UTF-8: English, German, French, Spanish and Italian (the Spanish ones are the mockup's), in
// the language chosen in Settings > Game (launcher_language) or else the Windows display language. The game's own
// language is another row there, or the game asks for it in its first menu.

#pragma once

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
  const char* needs_other_value;  // launcher 3.32: %s the row with several values a switch needs, %s its default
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
  const char* preview_kicker;  // upper case when drawn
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
  // The Highway section's groups and rows.
  const char* group_highway_background;
  const char* group_highway_shape;
  const char* group_highway_look;
  // Launcher 3.37: the Highway section's "Note effects" group and the Stage section's "Venues in Quickplay" one
  // (game::ToggleGroup::kModsNoteEffects, kModsVenues).
  const char* group_note_effects;
  const char* group_venues;
  // Launcher 3.38: the Mods tab's Gameplay section (game::ToggleGroup::kModsGameplay): its name and intro.
  const char* group_gameplay;
  const char* mods_intro_gameplay;
  const char* highway_folder;
  const char* highway_folder_sub;
  const char* highway_folder_help;
  const char* highway_image;
  const char* highway_image_sub;
  const char* highway_image_sub_empty;
  const char* highway_image_help;
  const char* highway_original;
  const char* highway_random;
  const char* highway_random_from;
  const char* highway_random_from_sub;
  const char* highway_random_from_help;
  const char* highway_all;
  const char* highway_favorites;
  const char* highway_dim;
  const char* highway_dim_sub;
  const char* highway_dim_help;
  const char* highway_dim_auto;
  // The preview and the gallery.
  const char* preview_title;
  const char* preview_badge;
  const char* preview_note;
  const char* preview_no_game;
  const char* gallery_title;
  const char* gallery_count_all;
  const char* gallery_count_favorites;
  const char* gallery_recent;
  const char* gallery_by_name;
  const char* gallery_position;
  const char* gallery_favorite;
  const char* gallery_random_all;
  const char* gallery_random_favorites;
  const char* gallery_original;
  const char* gallery_no_favorites_title;
  const char* gallery_no_favorites;
  const char* see_all;
  const char* gallery_no_recent_title;
  const char* gallery_no_recent;
  const char* gallery_empty_title;
  const char* gallery_empty;
  const char* gallery_open_folder;
  const char* gallery_unreadable;
  const char* gallery_no_preview;
  const char* gallery_dim;
  const char* gallery_dim_as_all;
  const char* hint_use;
  const char* hint_favorite;
  const char* hint_dim;
  const char* hint_choose_image;
  const char* hint_choose_folder;
  // Launcher 3.30.1: the Folder row's list.
  const char* highway_folder_open;
  const char* highway_folder_change;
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
  // Launcher next: the Mods tab's Characters section (game::kCharacterImport, character_import.h): its name and intro, a
  // source game's card (its state, its buttons, what an import did), a character's and a look's lines, the delete
  // question, the hints, the note at the foot and the help (Y).
  const char* group_characters;
  const char* mods_intro_characters;
  const char* characters_found;      // %s: the recomp's name
  const char* characters_not_found;
  // GHWT:DE's custom characters' row before a folder is chosen (Mods > Import).
  const char* characters_ghwtde_choose;
  const char* characters_imported;   // %d looks, %d on, %s: the pack's size
  const char* characters_importing;  // %d done, %d in all
  const char* characters_import;
  const char* characters_import_again;
  const char* characters_choose;
  const char* characters_done;       // %d looks, %s: the seconds
  const char* characters_failed;     // %s: why (in English, or the system's message)
  const char* characters_not_game;   // %s: the file or folder chosen
  const char* characters_cancelled;
  const char* characters_skipped;    // %d looks not converted
  const char* characters_remove_title;  // %s: the game
  const char* characters_remove_text;
  const char* characters_removed;       // %s: the game
  const char* characters_group_on;      // %d on, %d in all
  const char* characters_looks_count;   // %d looks on (in packs that are on), %d at most (kCharacterImportMaxLooks)
  const char* characters_looks_over;    // %d at most, %d left out by the game
  const char* characters_outfit;        // a look's name: "Outfit 1 · Style 2"
  const char* characters_style;
  const char* characters_zombie;        // GH Metallica's zombie looks
  const char* characters_hint_open;
  const char* characters_hint_open_game;  // a game's row: its characters shown
  const char* characters_hint_all;
  const char* characters_off_in_packs;
  const char* characters_note;
  const char* characters_help;
  const char* characters_help_sources;
  const char* characters_help_switches;
  const char* characters_help_save;
  // Launcher next: a game's band in its songs (SourceGameInfo::band_cvar; GH Van Halen's), the row under the game's:
  // its name and line, its values (off: the players' own characters; the band's normal or young looks; GH Metallica's
  // zombie looks are characters_zombie), and its paragraph of the help (Y).
  const char* characters_band;
  const char* characters_band_hint;
  const char* characters_band_off;
  const char* characters_band_normal;
  const char* characters_band_young;
  // Launcher next (GHWoRRecomp's local_docs/122): a drummer's kit outside its game's venues (SourceGameInfo::
  // kit_cvar; GH Van Halen's Alex), the row under the band's: its name and line, and a value (%s: 1-5).
  const char* characters_kit;
  const char* characters_kit_hint;
  const char* characters_kit_value;
  // Launcher next (GHWoRRecomp's local_docs/122): a game's guest artists in their songs (SourceGameInfo::guests_cvar),
  // a row under the game's: its name and line (its values are off / on).
  const char* characters_guests;
  const char* characters_guests_hint;
  const char* characters_help_band;
  // Launcher next (GHWoRRecomp 2026-12-02, Gustavo's plan): the Mods tab's Import section (game::kCharacterImport): its
  // name and intro, the kinds a source game offers (its ticks), "coming soon", Import all ticked, a game waiting for
  // its turn, nothing ticked, what a game's pack holds, and the help (Y); its note at the foot is characters_note.
  const char* group_import;
  const char* mods_intro_import;
  const char* import_kind_characters;
  const char* import_kind_instruments;
  const char* import_kind_venues;
  const char* import_kind_highways;
  const char* import_kind_songs;
  const char* import_soon;
  const char* import_all;
  const char* import_queued;
  const char* import_nothing_ticked;
  const char* import_count_characters;   // %d characters
  const char* import_count_instruments;  // %d instruments
  const char* import_count_venues;       // %d venues
  const char* import_count_highways;     // %d highways (their pictures in the gallery's folder)
  const char* import_count_songs;        // %d songs (song_import.h)
  const char* import_done;               // %s: the seconds, %s: what ("21 characters · 13 venues")
  const char* import_help;
  const char* import_help_kinds;
  // The Characters section with nothing imported, and its button to the Import section.
  const char* characters_none;
  const char* characters_to_import;
  // The Mods tab's Instruments section: its name and intro, a row's line (a guitar or a bass), its help (Y).
  const char* group_instruments;
  const char* mods_intro_instruments;
  const char* instruments_guitar;
  const char* instruments_bass;
  const char* instruments_help;
  // Mods > Stage: the imported venues, a group per game ("Venues of %s"), a venue's line and its help (Y).
  const char* venues_imported_group;  // %s: the game
  const char* venues_imported_title;  // the group of the games' venues in Mods > Stage
  // The footer's hints on a game's row that folds (Mods > Stage's venues, Mods > Instruments): A shows its items, X
  // sets all of them.
  const char* venues_hint_open;
  const char* venues_hint_all;
  const char* instruments_hint_open;
  const char* instruments_hint_all;
  const char* venues_imported_hint;
  const char* venues_imported_help;
  // Mods > Stage: a game's imported venues' brightness, the first row under the game (its line and its help, Y).
  const char* venues_brightness;
  const char* venues_brightness_sub;
  const char* venues_brightness_help;
  // Play: the offer to import from another Guitar Hero recomp found on the PC (one game: its name; several).
  const char* play_import_one;   // %s: the game
  const char* play_import_many;
  // The Custom tab (GHWoRRecomp 2026-12-10: the community's content; "Custom" in every language).
  const char* nav_custom;
  const char* group_custom_characters;
  const char* group_custom_songs;
  const char* custom_intro_characters;
  const char* custom_intro_songs;
  // Custom > Songs (Clone Hero's): the card, the search and the filters, the columns, why a song is left out, the help.
  const char* songs_hint_folder;
  const char* songs_scan;
  const char* songs_folder_add;
  const char* songs_folder_remove;
  const char* songs_choose_text;
  const char* songs_empty;
  const char* songs_none;
  const char* songs_searching;
  const char* songs_converting;
  const char* songs_counts;
  const char* songs_done;
  const char* songs_missing;
  const char* songs_failed;
  const char* songs_cancelled;
  const char* songs_search_hint;
  const char* songs_no_match;
  const char* songs_filter_all;
  const char* songs_filter_guitar;
  const char* songs_filter_bass;
  const char* songs_filter_drums;
  const char* songs_filter_left_out;
  const char* songs_col_title;
  const char* songs_col_artist;
  const char* songs_col_year;
  const char* songs_col_charter;
  const char* songs_col_length;
  const char* songs_col_parts;
  const char* songs_col_level;
  const char* songs_col_reason;
  const char* songs_letter_guitar;
  const char* songs_letter_bass;
  const char* songs_letter_drums;
  const char* songs_charter;
  const char* songs_reason_sng;
  const char* songs_reason_chart;
  const char* songs_reason_part;
  const char* songs_reason_audio;
  const char* songs_reason_audio_bad;
  const char* songs_reason_format;
  const char* songs_reason_duplicate;
  const char* songs_reason_encrypted;
  const char* songs_remove;
  const char* songs_remove_title;
  const char* songs_remove_text;
  const char* songs_note;
  const char* songs_help;
  const char* songs_help_folder;
  const char* songs_help_game;
  const char* songs_help_scores;
  const char* songs_help_soon;
  // Custom > Characters: the folder's card.
  const char* custom_folder;
  const char* custom_no_folder;
  const char* custom_choose;
  const char* custom_change;
  const char* custom_import;
  const char* custom_import_again;
  // %d: the folder's characters, %d: of them in the game.
  const char* custom_counts;
  const char* custom_none;
  // A character's state in the list.
  const char* custom_state_in_game;
  const char* custom_state_new;
  // The preview: while it reads, a character not imported, one it could not show (%s: why), the hint.
  const char* custom_preview_loading;
  const char* custom_preview_new;
  const char* custom_preview_failed;
  const char* custom_preview_drag;
  // A mod the last import left out (or whose character.ini the import cannot read): its state, then why (its step).
  const char* custom_state_incompatible;
  const char* custom_reason_ini;
  const char* custom_reason_skin;
  const char* custom_reason_skeleton;
  const char* custom_reason_textures;
  const char* custom_reason_size;
  const char* custom_reason_other;
  // The preview of a mod left out: %s the reason above, then the import's own words (English).
  const char* custom_preview_left_out;
  // The foot's note.
  const char* custom_note;
  // Y: the section's help, then its paragraphs.
  const char* custom_help;
  const char* custom_help_folder;
  const char* custom_help_import;
  const char* custom_help_switches;
  const char* custom_help_preview;
  // Custom > Characters' lists: the menus, the name's sheet and its errors, a list's line, the hints.
  const char* custom_list_new;
  const char* custom_list_new_title;
  const char* custom_list_rename;
  const char* custom_list_rename_title;
  const char* custom_list_up;
  const char* custom_list_down;
  const char* custom_list_delete;
  const char* custom_list_delete_title;
  const char* custom_list_delete_text;
  const char* custom_list_sheet_text;
  const char* custom_list_error_empty;
  const char* custom_list_error_taken;
  const char* custom_list_error_letters;
  const char* custom_list_count;
  const char* custom_list_count_one;
  const char* custom_list_move;
  const char* custom_list_options;
  const char* custom_list_suggested;
  const char* custom_help_lists;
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

}  // namespace launcher
