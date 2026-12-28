// The Guitar Hero module's texts (texts.h), in the launcher's five languages.

#pragma once

#include <string>

#include <cstdint>

namespace launcher {

struct GuitarHeroTexts {
  const char* preview_kicker;  // upper case when drawn
  // The Highway section's groups and rows.
  const char* group_highway_background;
  const char* highway_folder;
  const char* highway_folder_sub;
  const char* highway_folder_help;
  const char* highway_image;
  const char* highway_image_sub;
  const char* highway_image_sub_empty;
  const char* highway_image_help;
  const char* highway_original;
  const char* highway_random;
  const char* highway_dark;
  const char* highway_dark_help;  // after highway_image_help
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
  const char* gallery_dark;
  const char* gallery_no_favorites_title;
  const char* gallery_no_favorites;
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
  const char* characters_looks_count;   // %d looks on (in packs that are on), %d at most (kCharacterImportMaxLooks)
  const char* characters_looks_over;    // %d at most, %d left out by the game
  const char* characters_left_out;      // the same in few words, of one game's: %d left out, %d at most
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
  // Launcher next: a drummer's kit outside its game's venues (SourceGameInfo::
  // kit_cvar; GH Van Halen's Alex), the row under the band's: its name and line, and a value (%s: 1-5).
  const char* characters_kit;
  const char* characters_kit_hint;
  const char* characters_kit_value;
  // Launcher next: a game's guest artists in their songs (SourceGameInfo::guests_cvar),
  // a row under the game's: its name and line (its values are off / on).
  const char* characters_guests;
  const char* characters_guests_hint;
  const char* characters_help_band;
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
  // Customize > Stage: the game's own venues (game::kGameVenues), their group's title, a venue's line and the help (Y).
  const char* venues_game_title;
  const char* venues_game_hint;
  const char* venues_game_help;
  // Mods > Stage: a game's imported venues' brightness, the first row under the game (its line and its help, Y).
  const char* venues_brightness;
  const char* venues_brightness_sub;
  const char* venues_brightness_help;
  // Play: the offer to import from another Guitar Hero recomp found on the PC (one game: its name; several).
  // Custom > Songs (Clone Hero's): the card, the search and the filters, the columns, why a song is left out, the help.
  const char* songs_hint_folder;
  const char* songs_scan;
  // Custom > Songs: the drummer's animation (page_song_generation.cpp), its button, its sheet and its progress.
  const char* gen_generate;
  const char* gen_title;
  // The sheet of a folder being added: its title, while it is read, what it holds, its buttons (%s a count).
  const char* gen_add;
  const char* gen_analyzing;
  const char* gen_analyzing_counts;
  const char* n_found[2];
  const char* n_found_drums[2];
  const char* n_found_silent[2];
  const char* n_found_duplicates[2];
  const char* n_found_left_out[2];
  const char* gen_next;
  const char* gen_back;
  const char* n_add_songs[2];
  const char* gen_start;
  // The drummer's step: what is missing, what it changes, which songs (a library's), the choices with their time.
  const char* n_silent[2];
  const char* gen_what;
  const char* n_older[2];
  const char* gen_scope_missing;
  const char* gen_scope_again;
  const char* gen_ai;
  const char* gen_plain;
  const char* gen_none;
  const char* gen_recommended;
  const char* gen_ai_text;
  const char* gen_plain_text;
  const char* gen_none_text;
  const char* gen_on_gpu;
  const char* gen_on_cpu;
  const char* gen_measuring;
  const char* gen_made;
  const char* gen_ai_unavailable;
  const char* gen_ai_reason;
  const char* gen_background;
  const char* gen_under_min;
  const char* gen_minutes;
  const char* gen_min_range;
  const char* gen_hours;
  const char* gen_hour_range;
  const char* gen_progress;
  const char* n_finished[2];
  const char* gen_pause;
  const char* gen_paused;
  const char* gen_resume;
  const char* gen_cancel_confirm;
  const char* gen_cancel_action;
  const char* gen_failed_audio;
  const char* gen_failed_record;
  // A song's drummer, in the table and the panel: where his hits come from, and its button.
  const char* drummer_name;
  const char* drummer_chart;
  const char* drummer_stem;
  const char* drummer_ai;
  const char* drummer_older;
  const char* drummer_plain;
  const char* drummer_none;
  const char* drummer_queued;
  const char* drummer_failed;
  const char* drummer_make;
  const char* drummer_update;
  // Custom > Songs: the playlists at the left (playlists.h), the songs' order in one, the chosen folders' menu.
  const char* songs_playlists;
  const char* songs_no_playlist;
  const char* songs_duplicates;
  const char* songs_col_playlist;
  const char* songs_col_album;
  const char* songs_col_genre;
  const char* songs_difficulty;
  const char* songs_filter_vocals;
  const char* songs_letter_vocals;
  const char* n_folders[2];
  const char* songs_open_folder;
  const char* songs_stop_reading;
  const char* songs_remove_all;
  const char* songs_list_nothing;
  const char* n_new[2];
  const char* n_gone[2];
  const char* songs_update;
  const char* songs_folder_add;
  // A list's menu and name, and why a folder is not added (it shares songs with a chosen one).
  const char* songs_list_own_name;
  const char* songs_list_sheet_text;
  const char* songs_list_error_bar;
  const char* songs_list_error_write;
  const char* songs_folder_again;
  const char* songs_folder_inside;
  const char* songs_folder_holds;
  const char* songs_choose_text;
  const char* songs_empty;
  const char* songs_none;
  const char* songs_searching;
  const char* songs_converting;
  const char* songs_counts;
  const char* songs_done;
  // Counts with their singular: [0] for one, [1] otherwise; %s the number (CountText).
  const char* n_songs[2];
  const char* n_charters[2];
  const char* n_failed[2];
  const char* songs_done_one[2];  // songs_done for one song: [0] unchanged, [1] new or changed
  const char* songs_missing;
  const char* songs_many;  // past kManySongs: the game takes longer to start (%s the count)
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
  const char* songs_singer_gender;
  const char* songs_singer_male;
  const char* songs_singer_female;
  const char* songs_col_reason;
  const char* songs_letter_guitar;
  const char* songs_letter_bass;
  const char* songs_letter_drums;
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
  const char* custom_state_left_out;  // on, but past what the game takes at once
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
  // GXNova's DLC tab (Gustavo's 2026-12-11 design; page_import_board.cpp): Import's list and panel, a source game's
  // page (its column, songs, characters, instruments, venues, highways) and Custom's. %d / %s as each says: gx_on_*
  // "%d of %d"; gx_band_from "%s" the band; gx_venue_on_text, gx_encore_text and gx_from "%s" a game's or venue's name.
  const char* gx_import_intro;
  const char* gx_import_foot;
  const char* gx_imported_kicker;
  const char* gx_not_imported;
  const char* gx_import_some_off;
  const char* gx_import_all_on;
  const char* gx_import_all_off;
  const char* gx_import_choose_text;
  const char* gx_what_it_brings;
  const char* gx_what_to_bring;
  const char* gx_count_of;
  const char* gx_count_looks;
  const char* gx_count_guitars_basses;
  const char* gx_with_mocap;
  const char* gx_brings_none;
  const char* gx_on_word;
  const char* gx_open;
  const char* gx_all;
  const char* gx_all_songs;
  const char* gx_all_items;
  const char* gx_delete;
  const char* gx_import_waiting;
  // What an older importer brought (import_versions.h): the card's line and the panel's ("%s" the kinds, joined), and a
  // kind's tag in the panel.
  const char* gx_import_update;
  const char* gx_import_update_text;
  const char* gx_import_update_tag;
  const char* gx_changes_on_start;
  const char* gx_what_it_brings_short;
  const char* gx_on_songs;
  const char* gx_on_looks;
  const char* gx_on_items;
  const char* gx_on_venues;
  const char* gx_search_songs;
  const char* gx_col_title;
  const char* gx_col_artist;
  const char* gx_col_year;
  const char* gx_col_length;
  const char* gx_song_on;
  const char* gx_song_off;
  const char* gx_mocap_chip;
  const char* gx_from;
  const char* gx_in_quickplay;
  const char* gx_shown;
  const char* gx_hidden;
  const char* gx_song_off_note;
  const char* gx_band_from;
  const char* gx_no_songs;
  const char* gx_no_match;
  const char* gx_characters_intro;
  const char* gx_in_its_songs;
  const char* gx_characters_looks;
  const char* gx_band_row_desc;
  const char* gx_band_panel;
  const char* gx_band_off_desc;
  const char* gx_band_normal_desc;
  const char* gx_band_young_desc;
  const char* gx_band_zombie_desc;
  const char* gx_guests_row;
  const char* gx_guests_note;
  // Who plays a song's band and guests (game::kAutoAssignCharactersCvar): the row, its line, its three values.
  const char* gx_who_plays_row;
  const char* gx_who_plays_desc;
  const char* gx_who_all;
  const char* gx_who_bots;
  const char* gx_who_off;
  const char* gx_character_kicker;
  const char* gx_look_kicker;
  const char* gx_look_off_note;
  const char* gx_look_on_text;
  const char* gx_look_off_text;
  const char* gx_instruments_intro;
  const char* gx_guitars;
  const char* gx_basses;
  const char* gx_instrument_on;
  const char* gx_instrument_off;
  const char* gx_instrument_on_text;
  const char* gx_instrument_off_text;
  const char* gx_type;
  const char* gx_comes_from;
  const char* gx_in_creator;
  const char* gx_instrument_note;
  const char* gx_venues_intro;
  const char* gx_col_venue;
  const char* gx_col_encore;
  const char* gx_col_active;
  const char* gx_no_encore;
  const char* gx_venue_kicker;
  const char* gx_venue_with_encore;
  const char* gx_venue_on_text;
  const char* gx_venue_off_text;
  const char* gx_encore_title;
  const char* gx_encore_text;
  const char* gx_encore_note;
  const char* gx_hint_active_encore;
  const char* gx_highways_intro;
  const char* gx_pictures;
  const char* gx_highway_on;
  const char* gx_highway_off;
  const char* gx_highway_on_text;
  const char* gx_highway_off_text;
  const char* gx_where_used;
  const char* gx_highway_step1;
  const char* gx_highway_step2;
  const char* gx_highway_note;
  const char* gx_no_highways;
  const char* gx_custom_intro;
  const char* gx_custom_characters;
  const char* gx_custom_characters_text;
  const char* gx_custom_songs;
  const char* gx_custom_songs_text;
  // GXNova's Customize > Highway and Stage (page_highway.cpp's preview and gallery, guitar_hero.cpp's rows).
  const char* gx_group_around_band;
  const char* gx_preview_kicker;
  const char* gx_preview_note;
  const char* gx_gallery_kicker;
  const char* gx_gallery_all;
  const char* gx_gallery_favorites;
  const char* gx_gallery_recent;
  const char* gx_gallery_foot;
  const char* gx_in_use;
  const char* gx_gallery_picture;
  const char* gx_gallery_on_highway;
  const char* gx_gallery_your_folder;
  const char* gx_gallery_own_dim;
  const char* gx_favorite;
  const char* gx_unfavorite;
  const char* gx_gallery_title;
  const char* gx_only_with_random;
  // GXNova's Custom > Characters page (page_custom_board.cpp): the panel's facts.
  const char* gx_cc_author;
  const char* gx_cc_version;
  const char* gx_cc_status;
  const char* gx_cc_list;
  // A character whose hair moves: the panel's fact and its two values, and its menu's action.
  const char* gx_cc_hair;
  const char* gx_cc_hair_moves;
  const char* gx_cc_hair_still;
  const char* gx_cc_hair_stop;
  const char* gx_cc_hair_move;
  const char* gx_cc_folder_kicker;
  // GXNova's Custom > Characters page: the column's views and the search.
  const char* gx_cc_all;
  const char* gx_cc_search;
  const char* gx_cc_no_match;
  // GXNova's Custom > Songs page (page_custom_songs_board.cpp).
  const char* gx_cs_sort;
  // Custom > Songs: the scan's window, what to convert (page_rescan.cpp).
  const char* rs_title;
  const char* rs_looking;
  const char* rs_up_to_date;       // %s: the songs
  const char* rs_why;
  const char* rs_where;
  const char* rs_reason[8];        // CloneHeroReason's order
  const char* rs_reason_text[8];   // what is read for each
  const char* rs_convert[2];       // the button: %s songs
  const char* rs_nothing;
  const char* rs_rest;
  const char* rs_about;
  const char* rs_comparing;        // %d of %d
  const char* rs_left;             // %s: a time ("about 3 min")
  const char* rs_cancelled_kept[2];  // %s songs converted before the cancel
  const char* rs_pending[2];       // %s songs with changes left as they were
  const char* rs_conversion;       // the panel's row
  const char* rs_again;
  const char* rs_again_chart;
  const char* rs_again_all;
  const char* rs_try_again;
  const char* rs_folder_again;
  const char* rs_list_again;
  // Customize > Highway > Note colors (page_gem_colors.cpp).
  const char* gc_group;
  const char* gc_title;
  const char* gc_sub;
  const char* gc_help;
  const char* gc_kicker_edit;
  const char* gc_foot;
  const char* gc_group_own;
  const char* gc_group_disc;
  const char* gc_kind_game;
  const char* gc_kind_own;
  const char* gc_kind_disc;
  const char* gc_game_text;
  const char* gc_own_text;
  const char* gc_disc_text;
  const char* gc_new;
  const char* gc_new_sub;
  const char* gc_default_name;     // a new profile's
  const char* gc_reading;
  const char* gc_preset[12];       // gem_colors::kPresets' order
  const char* gc_edit;
  const char* gc_edit_copy;
  const char* gc_duplicate;
  const char* gc_delete;
  const char* gc_delete_title;
  const char* gc_delete_text;      // %s: the profile's name
  const char* gc_entry[11];        // the lanes, a star's edge, Star Power, the flames, the sparks
  const char* gc_entry_text[5];    // of those after the lanes
  const char* gc_part[4];          // a lane's: the note, its rim, its button, the button lit
  const char* gc_follows;
  const char* gc_hue;
  const char* gc_saturation;
  const char* gc_brightness;
  const char* gc_game_color;
  const char* gc_as_note;
  const char* gc_code;
  const char* gc_code_text;
  const char* gc_code_error;
  const char* gc_save;
  const char* gc_save_text;
  const char* gc_name_error;
  const char* gc_name_used;
  const char* gc_save_error;
  const char* gc_hint_part;
  const char* gc_unsaved;
  const char* gc_leave_title;
  const char* gc_leave_text;       // %s: the profile's name
  const char* gc_leave;
  const char* gc_stay;
  const char* gc_to_rows;          // the button back to Customize > Highway: that page's name
  // The downloaded World Tour songs' charts (page_dlc_charts.cpp).
  const char* dc_title[2];  // %s songs: the window
  const char* dc_text;
  const char* dc_from_activision;  // who made each package
  const char* dc_from_community;
  const char* dc_not_there;  // how the player's is
  const char* dc_is_off;
  const char* dc_choice;  // %s: the megabytes
  const char* dc_still;
  const char* dc_again;
  const char* dc_turn_on;
  const char* dc_convert[2];  // %s songs
  const char* dc_later;
  const char* dc_looking;
  const char* dc_ready;
  const char* dc_ready_text;
  const char* dc_working;
  const char* dc_progress;  // %d of %d
  const char* dc_done[2];  // %s songs
  const char* dc_done_text;
  const char* dc_none_made;
  const char* dc_failed[2];  // %s songs
  const char* dc_error;  // %s: why
  const char* dc_card_missing[2];  // the DLC page's notice
  const char* dc_card_missing_text;
  const char* dc_card_open;
  const char* dc_card_made[2];
  const char* dc_card_made_text;
  const char* dc_card_made_more;
  const char* dc_remove;
  const char* dc_remove_title;
  const char* dc_remove_text;

  // DLC > Setlist Manager (page_setlists_board.cpp).
  const char* sl_intro;
  const char* sl_reload;
  const char* sl_reading;
  const char* sl_found[2];  // %s songs
  const char* sl_none;
  const char* sl_folders;
  const char* sl_sources;
  const char* sl_no_sources;
  const char* sl_several;
  const char* sl_present;  // %d of %d
  const char* sl_assign_kicker;
  const char* sl_assign_text[2];  // %s songs
  const char* sl_move;
  const char* sl_put_back;
  const char* sl_put_back_done;  // %s: a folder, a package or a source
  const char* sl_source_kicker;
  const char* sl_source_text;
  const char* sl_remove_title;  // %s: a source
  const char* sl_remove_text;
  const char* sl_save_failed;  // %s: why
  const char* sl_help;
  const char* sl_help_songs;
  const char* sl_help_off;
  const char* sl_help_play;

  // PLAY's notice of what a newer importer converts better (page_import_notice.cpp).
  const char* in_title;
  const char* in_text;
  const char* in_news[10];  // what it brings, in ImportNews's order (import_versions.h)
  const char* in_from;     // %s: a disc image or a folder
  const char* in_no_source;
  const char* in_choose;
  const char* in_other;
  const char* in_note_discs;
  const char* in_note;
  const char* in_ignore;
  const char* in_later;
  const char* in_convert;
  const char* in_working;
  const char* in_step;  // %d of %d
  const char* in_done;
  const char* in_cancelled;
};

// In the language of the launcher's texts; a text it lacks is the English one.
const GuitarHeroTexts& GhTextsFor(uint32_t language);

// A count as its text: forms[0] for one, forms[1] otherwise, the number grouped by thousands ("12 431").
std::string CountText(const char* const (&forms)[2], int n);

}  // namespace launcher
