# Changelog

GXNova Launcher's versions (`include/launcher_version.h`), newest first. Each game shows its own version beside it.
Versions up to 3.46.0 were released as RecompLauncher. The paths in older entries are of the tree as it was then.

## Unreleased

- **Linux.** The launcher builds and runs on Linux as one program, without `gxnova.dll`. The pages and services are the
  same files; `src/posix/` has the part of Win32 they use (its `windows.h` is among the include directories only outside
  Windows), and SDL's GPU API, stb_image and libcurl take the place of Direct3D 11, WIC and WinHTTP. A game includes
  `RecompLauncher.cmake` and calls `recomp_launcher_add` on every system, and gives `kLauncherExecutable` without `.exe`
  there. It needs libcurl's development files. Not there yet: updates from the launcher (the releases are for Windows),
  the drum charts' AI (the songs get the charts made without it), MIDI drum kits and crash dumps (the system's core
  dump instead). The launcher's background takes JPEG, PNG, BMP and GIF pictures there.
- Guitar Hero: `gh_import` (`tools/gh_import.cpp`, `recomp_launcher_add_import_tool`), the import of the other games and
  of the DLC folder from the command line, with the launcher's own importers.
- The controllers a game ignores (`hid.sdl.gamepad_ignore` in its base settings file) are left out in the launcher too,
  and the game's `hid.sdl.mappings_file` is read. An adapter whose empty port reads as a stick held all the way over
  kept the pages from answering anything else. A game that sets neither sees no change.
- On Linux the texts no longer speak of Windows (its default device, its volume, its language, its Explorer), and
  Upscaling does not offer FSR 3.1 and DLSS, which NativeXRenderer does not have there.

## 4.5.0

- Play looks for missing files of the game first (a folder copied by hand, a tool that extracted part of it): a window
  says how many are missing and where, and offers to install the game again from the disc image, which replaces its files
  and leaves the saves and settings alone, or to play anyway. Under RecompLauncher it quits instead, and Set Up installs
  them again. A game lists its folders and how many files its disc has in each in `game::kGameFolders` (`game_types.h`;
  none by default, and nothing is looked for). It only counts them: a file whose contents are wrong is not found.
- The setup step (`--prepare`) installs the game again when files are missing and a copy is given, and refuses a folder
  that lacks some, saying which.
- Installing the game over itself asks only for the space it needs, and when it is cancelled the files that were there
  stay.
- A dialog may have a third button (`ConfirmDialog::other_label`, X).
- Settings > General > Background: the picture behind the launcher. The launcher's own (as before), a picture of the
  player's (PNG or JPEG, any size; a copy scaled to 5120x2880 at most is kept in `userdata\launcher`), or the game's own
  art, read from the installed game and said to be of lower resolution. A game lists its art in `game::kBackdropArt`
  (`game_types.h`; none by default, and the choice is then without it) and its module reads it (`Module::ReadBackdropArt`).
  Written as `launcher_background`, only when it is not the launcher's own.
- Guitar Hero: when Play is pressed and a newer importer converts something of the player's better (a game imported from
  its disc, GHWT:DE's characters, the player's own songs), a window says what it is and what the new version brings, and
  offers to convert it before playing (Convert now), to ask the next time the launcher opens (Remind me later) or not to
  ask until another version (Ignore). A game imported again brings the kinds its import had, and a pack that was off stays
  off. The own songs are compared in the background after the launcher opens, once for each version when none is behind.
  Play never waits for any of it. Each entry of `kBumps` says what it brings (`ImportNews`).
- `Module::AsksBeforePlay`: a module may ask something in a window of its own before the game starts.
- Guitar Hero: where each game was last imported from is kept (`launcher_import_sources`), for the notice to import it
  again without asking for its disc image.
- Guitar Hero: GH5's characters bring the 20 outfits that were left out for being in Warriors of Rock too (Lars 3 and 4,
  Casey 3 and 4, Clive 2 to 4, Pandora 3 and 4, Eddie 2 to 4, Axel 3 and 4, Judy 4, Izzy 2 to 4, Johnny 3 and 4), as they
  looked in GH5: 41 looks. A new import (GH5's characters, version 2).
- Guitar Hero: the character looks past the game's cap (`game::kCharacterImportMaxLooks`) are marked "Left out" in DLC >
  Import and DLC > Custom > Characters, with how many they are and why. Only the older pages said it.
- Guitar Hero: the long hair of GHWT:DE's characters moves. Their mods carry no cloth, so the import finds the hair on the
  model itself (the colors of the crown and of the skin, and what is joined to it) and makes the game's cloth of it; what
  lies on the scalp or above the eyes stays with the head. A character without hair long enough, or whose hair cannot be
  told apart, is as before. DLC > Custom > Characters: X on such a character keeps its hair still, or lets it move again
  (`imported_characters_still`, the ids separated by `|`, read by the game). A new import (GHWT:DE's characters, version 3).
- Guitar Hero: when the hair that moves shares its material with another mesh of the character, each mesh gets a copy of
  its own, under another key (the game finds the hair's mesh by it).
- Guitar Hero, the player's own songs:
  - `keys`, and `vocals_2` in a song without `vocals`, are listed with the song's stems (they never played). One of
    them that cannot be read is left out by itself, not the whole song.
  - The rhythm guitar beside a bass is measured at the level of the band's track, where the game plays it.
  - Lyrics drawn as an animation (the same words again every few milliseconds, the line growing) become the words as they
    come, each once, in phrases of their own.
- Guitar Hero: the video screens of GH Van Halen's Berlin. The zone's textures had a key made with forward slashes, and the
  band's cameras were not drawn on them (GH Smash Hits' London had the same key, and no screens).

## 4.4.0

- Guitar Hero, Customize > Highway: the community's dark highway is an entry of the pictures' gallery, after the game's
  own and Random, in place of a row of its own (`HighwayGallery::dark_entry`, false by default: a game that sets it takes
  `"<dark>"` as its picture, and drops its style row). A settings file with the old row's `dark` starts with it.
- The highway's preview darkens Star Power's color with the picture's darkening too, as the game does.
- Guitar Hero: a song with more than 8,191 notes in a part (whole albums, long medleys) gets a second chart with all of
  them (`charts\<id>_full_song.pak.z`, `file_full` and `notes_past` in the library), for a game that has room for them;
  one that has not reads the first as before. Songs converted before are offered again as "Long songs that were cut
  short". By shreddingvegeta.

## 4.3.0

- Controls: MIDI drum kits (games with `game::kHasDrums`, and an SDK with `src/hid/sdl3/midi_input.cpp`, which the launcher
  compiles too). Each MIDI input is a device of the list; its page has a switch to play drums with it (off by default; it
  turns the keyboard on, which does the menus), the color of each of the kit's pieces, and the least strength that counts.
  Hitting a pad goes to its row and lights it, and a note of no known piece gets a row of its own. Written as `midi_drums`.
- Mods > Packs: a pack may have a `textures` folder, images drawn in place of the game's textures, alone or with `files`
  and `patches` (`game::kModPackTextures`, false in `game_types.h`: a game that gives them to NativeXRenderer's
  `SetTexturePacks` sets it). The pack's panel says how many textures it replaces, and two packs on that replace the same
  one say so. The packs that replace the same thing are looked for when a switch changes, not at every frame.
- Guitar Hero: the songs imported from a disc bring the band's animations as their own game plays them; the six games'
  songs ask to be imported again (version 2 of the songs' importer).
  - GH Metallica's guest songs: their motion capture clips are among the game's globals and were left out, so their
    cameras showed members playing something else (Hell Bent for Leather, Mother of Mercy).
  - The drummers' captures that a song starts with an event of their own (GH Metallica's guests, World Tour), and
    animations the songs name that are in another pak of the disc.
  - The drummers' hands follow every capture of World Tour's: they stayed where the capture began, because its hands stand
    still on their sticks and the later games move the hands and not the sticks. The same in parts of a few of GH
    Metallica's (Turn The Page, Seek & Destroy, Orion, ...).
  - Every game's body loops, in an archive of the songs' folder (`loops/data/pak/archive/anim_loops_<game>`), each under
    a name of its own (`_ghm`, `_ghwt`, ...): the game has other versions of many under the same name, and played those.
    A game that takes these songs puts each `loops` folder over its files, registers the archive and adds the lists of
    `loops.txt` (a line with one key on the left) to `g_gh5_anim_sets`; it also loads the song's `rhythm` list for a
    singer it gives an instrument (a characters' block with `vocalist_guitar`). GHWoRRecomp does.
  - A moment camera whose animation is on no file of the disc is written as `none`, for the game not to cut to it.
  - The cut to a clip's camera is at the clip's own time, as on the disc: it was up to 33 ms before it, and began with a
    flash of where that camera was before.
  - The songs' events for the band that were left out: back to the idle animation (which ends a clip before its file
    does), the animations' tempo, the microphone's stand, the automatic strums and a few more.
  - GH Metallica's singers who play (James, Lemmy): the poses of the left hand on the neck, which that game adds to the
    capture at each note of their part and the later ones do not, are in the animations, and their clips have `chord` off
    for the singer. The thumb came out through the neck.
  - GH Metallica's songs in the round (Battery, Master of Puppets and four more; version 3 of its songs' importer): the
    cuts to its sides' cameras, a numbering of that game's alone, have notes of our own, 128 to 147 (five shots of each
    side: singer, guitarist, bassist, the stage, the audience). A game that takes these songs gives them to the round
    stage's `cameras_Side_A` to `_D`, or to a fixed shot in a venue without them (GHWoRRecomp does). As the member's
    close-up of every venue, which they were for a while, the camera ended on the member.
- Guitar Hero: Lemmy sings World Tour's Overkill without his bass, which floated beside him: that song's captures hold the
  microphone. GH Metallica's characters ask to be imported again (version 4).
- Guitar Hero: GHWT:DE's custom characters at the size their mod gives them (`Scale=` in `character.ini`), written as
  `scale=` in the definitions; on aleximberdata's idea. They ask to be imported again (version 2 of their importer), and
  Custom > Characters now says when an import is of an older version, which it never did.
- Guitar Hero: GHWT:DE's custom characters take the heels or platforms their mod asks for (`DiffAnim=`), and none without
  it: one based on Pandora had hers. With the same new import.
- Guitar Hero: GH5's Casey Lynch in her second outfit is written with the platforms' name in Warriors of Rock
  (`female_heels_plat_d`); by GH5's name the game found no animation. GHWoRRecomp also takes the old name, so she is not
  to be imported again.
- Guitar Hero: GH Metallica's Meadowlands and The Forum are written with `in_the_round=1`, for a game to set their stage
  in the round in its six songs. GHWoRRecomp knows the two by name as well, so they are not to be imported again.
- Guitar Hero: the lights in the venues of World Tour, GH Metallica, GH Van Halen and GH Smash Hits; these venues ask to be
  imported again (version 4 of the venues' importer).
  - The spotlights no longer burn a light-colored floor (Heilm's Keep's white tiles). Those games add a light's color to the
    floor as it is, and the game these venues go to adds 4 times it, multiplied by the floor's texture: the same over a
    dark floor, up to 4 times as much over a white one. The importer measures each stage's floor and lowers the light by it.
  - A spotlight whose snapshot has no range or no radius no longer lights the stage: it covered all of it, and three at
    a time turned the floor white in The Forum's strobe (GH Metallica). Since 4.2.0, which lit these venues' spotlights.
  - A light with a pattern in its beam or on the floor that names no scale for it gets 1, as in its own game: the beam
    was as good as black (The Forum's three turning green lights in the encore).

## 4.2.0

- **License: GPL 3.0 only, with additional terms** (`ADDITIONAL-TERMS.md`), instead of MIT, the importers included. A
  game shared with this launcher has to be open source under GPL 3.0 and keep the credit. Earlier versions stay MIT.
- The tree is in folders: `include/` (the headers a game includes), `src/core/`, `src/pages/`, `src/services/`,
  `src/ui/` and `modules/guitar_hero/`. A game changes nothing that builds through `RecompLauncher.cmake`; one that
  names a launcher file by its path updates it.
- A new README, `docs/integrating-a-game.md`, `CONTRIBUTING.md` and GitHub templates. `LICENSE` no longer carries
  another project's note.
- Comments, documents and the files the launcher writes no longer point at private notes of the games' projects.
- The log says how a failed "Compiling shaders" ended: the process's exit code, how many shaders and pipelines were
  done, and which of the game's logs has the details.
- PS4 Rock Band guitars on their USB dongles (the Mad Catz Stratocaster's, PDP Jaguar's and Riffmaster's, CRKD's
  Gibson SG) are listed in Controls, as guitars: their IDs are named as PS4 controllers for SDL before its gamepads
  start (`SDL_HINT_GAMECONTROLLERTYPE`, as the SDK does). SDL took another vendor's PS4 controller only after Sony's
  feature report answered, and the Stratocaster's dongle did not (GHWoRRecomp issue #23). Not tried on the hardware.
- Guitar Hero: DLC > Import, a game's characters, "In its songs": a "Who plays them" row (Everyone / Bots only / Nobody),
  the parts a song's band and guest artists take in every imported game, for a game that names its cvar
  (`game::kAutoAssignCharactersCvar`; GHWoRRecomp issue #30). The game's own menu sets the same value.
- Guitar Hero: Customize > Highway's preview draws the highway as the game's engine does (`highway_render.h`,
  `highway_scene.cpp`), for a game whose profile sets `kHighwayScene` (`game_types.h`; Warriors of Rock's). Every
  sprite of the game's in its place, order and blending, checked against captures of its frames, and a loop of notes
  that are hit: plain, hammer-ons, taps, open notes, a star phrase and Star Power. The Note effects rows hide their
  flames, sparks and waves there too. A game without it keeps the approximation, which still says so.
- Guitar Hero: Customize > Highway > Note colors, for a game whose `kHighwayScene` has a `colors_cvar`: profiles of the
  notes' colors (`page_gem_colors.cpp`, `gem_profiles.h`), one `.toml` each in `GemColors` in the game's user data
  folder. The list has the game's own, the player's and the sets of the game's disc (read from the player's files,
  `HighwayScene::scripts`); the editor has the lanes' notes, rims and buttons, the open note, the star notes, Star Power,
  the flames and the sparks, with the preview in those colors. Changes are a draft until **Save profile**, which asks
  the profile's name (with a controller, on the on-screen keyboard). `include/gem_color_profile.h` (what follows from
  each choice) and `include/gem_color_file.h` (the file) are for the game too, which draws them.
- Customize > Highway's preview keeps its distance: a highway's scale and length are seen as they are, not enlarged to
  fill the picture. Star Power's light up the middle follows the scale.
- A question opened with the mouse takes Enter for its main button, as the button says.
- Guitar Hero: World Tour's downloaded songs without the official "Guitar Hero World Tour DLC Patch" (or the community's
  Hendrix package), for a game that sets `kDlcCharts` (`game_types.h`; Warriors of Rock's). Without those packages the
  game lists the songs, grey, and asks for an update. The launcher looks for them after it reads the DLC folder, and a
  window says which package is missing and what for: put it in the folder, turn it on when it is there and off, or have
  the songs converted from the player's own packages (`dlc_charts.h`, `page_dlc_charts.cpp`). They are DLC in the game, in
  a content folder of the launcher's (`gxnova-dlc-charts`), and their notes are the official package's
  (`song_official_ghwt_dlc.bin`, numbers only). An official chart that turns up wins, and ours of that song is deleted.
- Guitar Hero: Custom > Songs reads the songs made for GHWT: Definitive Edition (`wtde_song.h`), in the player's folders
  beside Clone Hero's and Rock Band's: a folder with its `song.ini` and its `Content`. They have a list of their own in
  the game, "WT:DE", with their animations, cameras and lights; a song that brings none gets the show made for the
  other songs. Their audio is read where it is, at the loudness of the game's songs. A `category.ini` names a playlist.
- Guitar Hero: `gh::DecodeTexture` reads a texture of 16 texels or fewer on a side from its place in the packed mips,
  and `gh::DecodeVolume` a volume texture.
- Guitar Hero: the venues of World Tour, GH Metallica, GH Van Halen and GH Smash Hits get the spotlights' light on the stage
  and the band's shadows in it. Their light snapshots have no projector intensity (a field of GH5's), and it was written as
  0, without the shadow their light nodes ask for. Import those games' venues again (their importers' version 2).
  GH Metallica's Meadowlands has yellow paint hidden with an opacity of 0.001, which that light would show: made black.
- Guitar Hero: **DLC > Setlist Manager**, by Jazzverso, for a game that sets `kSetlistManager` (`game_types.h`; with
  `kDlcIndex`): the player's downloaded songs told apart in the game's song list by the game they come from. A folder or
  a package of the DLC folder is given one of 20 games, and its songs move to a source of that game's (`setlists.h`,
  `page_setlists_board.cpp`). The content index of every package carries each source's list and props, and
  `songlist_sources.txt` names them for the game to add. Nothing assigned: the index is what it was.

## 4.1.0

- Guitar Hero: the importers have versions, one per source game and kind (characters, instruments, venues, highways,
  songs; `guitar_hero/import_versions.h`). An import records them
  (`import_versions.txt` in the pack and in the songs' folder; what has none counts as version 1, launcher 4.0.0's), and
  a game imported by an older importer says "Update: Instruments - import again" in DLC > Import (its card, its panel, a
  tag by the kind), with a count beside the Import section and a dot on the DLC tab (`Module::PageBadge`). First raised:
  GH Van Halen's instruments, version 2 (the drill below).
- Guitar Hero: Ozzy's hair no longer flies off his head in Crazy Train. 17 of World Tour's
  singers' animations move the accessory bones the hair hangs from up to 180 degrees and a metre off the head, and the
  rigid share of the hair followed them. GH World Tour's, GH Metallica's, GH Smash Hits' and GH Van Halen's characters'
  skins now hang from the body bone instead (`gh::HoldAccessoryBones`); the cloth moves the hair, as before. Import the
  characters of GH World Tour (version 4) and GH Metallica (version 3: Tuesday's Gone has two of those animations) again.
  World Tour's hair also has no walls on the torso (`MakeHairCloth`'s `hair_follows_head`), which kept a few edges
  stretched, and thicker particles there instead.
- Guitar Hero: Zakk Wylde's beard is held at his chin (`MakeHairCloth`'s `pin_at_face`). Its 87
  particles reached no pin and hung by one edge of 18 cm from the back of his head, so it stretched and bounced about.
  A group of hair that touches the face is pinned there now: his, Rob Trujillo's dreadlocks, Zach Harmon's. The other
  characters of World Tour, GH Metallica and GH Van Halen are the same as before, GH5's and Band Hero's too.
- Guitar Hero: Eddie Van Halen's drill in Intruder / (Oh) Pretty Woman, for whoever plays guitar (based on
  shreddingvegeta's fix). GH Van Halen's instruments import the drill's three meshes out of
  the EddieDrill skin (`gh::WtSkinOnlyRecords`; `TexRecoded`, its two textures decoded and compressed again, since a
  look's .tex shares its small textures' memory; `DecodeTexture` reads a size-0 texture to the file's end;
  Wibble_D_N_S's rule in `WtTemplates()`) as a hidden microphone part (`CAS_Mic`, `MIC_GHVH_Drill`) on its own bone,
  and a `[song_prop]` block (`WtProp`: the song, the part, the prop's and the hand's bones, the distance). The game
  builds the song's guitarist with it and shows it while it is in the hand. Import GH Van Halen's instruments again
  to have it.
- GXNova's modes and modules (`gxnova_mode.h`): started by RecompLauncher
  (`RECOMPLAUNCHER=1`) the launcher no longer updates itself (Settings > Updates says RecompLauncher does) nor starts the
  GameInput installer (its button opens the game's folder). With the game's `recomplauncher.json`
  (`RECOMPLAUNCHER_DATA`) also: everything in that data folder (`userdata\`, `logs\`, the options, `profile_store\`: a
  profiles' store of the game's own; `profile_store.h`), no first run from the ISO (Home says to set the game up in
  RecompLauncher when its files are missing), no save backups (Settings > Saves says RecompLauncher does them). Each
  game says where each module runs: `game.h`'s `kModules` (`gxnova::kDefaultModules`). Standalone, nothing changes.
- `--prepare [--game=<ISO or folder>]` (`prepare.h`): the first run and "Compiling shaders" with no window, for
  RecompLauncher's setup step: RecompLauncher's progress lines, `wrong-input game <why>` for a wrong copy,
  `progress 1 Already built` when this version is set up (`gxnova_prepared.toml`).
- The data of before (`data_import.h`): a folder played standalone and then started by RecompLauncher has its
  `userdata\`, its settings and the shared profiles offered once at the start, and in Settings > Saves while there is
  something: moved (the profiles copied) at the player's press, the launcher started again.
- Achievements for RecompLauncher (GHWoR-Ultimate-Edition issue #24): an installation's own unlock files are renamed
  `<TITLEID>.toml.migrated` once its data is in a profile (`profiles::SetAsideOldUnlocks`, by `Migrate` and at the
  start for one migrated before), so that RecompLauncher no longer takes the stale copy for the game's.
- The watchdog stops once the launcher has closed and its process only waits for the launcher started again in its
  place (after an update, or the data move): that wait wrote a `launcher_NNN_closing.dmp` after 10 s for nothing.
- The data move in steps: its dialog stays and says the move runs (on a thread, no buttons), then what came (profiles
  copied, items moved) and counts the launcher's new start down from 5 s, with Restart now; a failure says why, with
  Close. Pressing Move and import closed the launcher at once, which looked like a crash.
- The confirmation's buttons: two, the action alone, or none (a step that runs), and a turning ring for a step.
- The window opens whole: its background picture is read while it starts (shown with it, half a second at most), and
  it is shown before its first frame, which is then drawn at its size on screen (in a full screen the first frame had
  the windowed size, in a corner on black). The achievements' list for the other launchers is copied on a thread (1.7 s
  after the data move), and the profile's games are never read twice at once (a future replaced waited for the first:
  0.1 s).
- The confirmation's Cancel can have its own label and action (`ConfirmDialog::cancel_label`, `decline`).

## 4.0.0

- Guitar Hero: the imported games' bands in their songs and their guest artists on by default (GHWoR: Ultimate
  Edition): GH Metallica's and GH Van Halen's bands in their normal looks, every game's
  guests on. An options file written before (`launcher_import_defaults` missing or 1) has its "off" values turned on
  once, and the file remembers it (`launcher_import_defaults = 2`). The import page marks the new defaults.
- Guitar Hero: Guitar Hero World Tour and Guitar Hero: Aerosmith as import sources.
  World Tour: its 86 songs (the version-0 animations converted to WoR's, `ska_v0`), its nine guest characters, its 16
  highways (World Tour's own Punk, Glam, Goth, Pop and Clive Winston named "... (2008)") and its 17 venues (its 0x70
  scene records laid out as GH Van Halen's 0x90). GH Aerosmith: its characters (styles 1-4 too) and its four new
  highways.
  World Tour's venues as in their game (read from both engines' code): a
  burning particle gets `burnpervertex = [1, 1, 1, 1]` (World Tour has none, and WoR's burn shader multiplies the burn by
  it, so every burn was a plain alpha blend covering what was behind it: its colored washes turned into haze), and an
  object without a light group joins `imported_none` (a missing one gets no light in WoR: Times Square's ball was black).
  GH Metallica's and GH Van Halen's venues too, the same engine: their burning
  particles (160 and 44, mostly smoke) and the objects without a light group (73 and 109: speaker cones, walkways,
  light rigs, Meadowlands' encore bulbs). GH Metallica's smoke no longer has its burn halved: without burnpervertex the
  halving changed nothing, with it the smoke burns as in GH Metallica. Smash Hits unchanged.
  DLC > Import: Import again for a game imported from a disc image or a folder chosen by hand (no installed recomp
  found, as World Tour's ISO) asks for it again; it was missing.
- Guitar Hero: Custom > Songs' Scan again asks first (`feat/rescan-choice`). A window
  counts what changed in the player's folders by reason (new songs, notes or song.ini changed, audio changed, a newer
  chart converter, a newer audio measure, songs not compatible before, songs gone) and by folder (each chosen folder
  and its playlists), with what converting each takes on this PC; what is ticked is converted, the rest stays as it was
  and is offered again. A newer converter, a newer measure and the songs left out are not ticked by default. Each part
  of a song keeps its own version in library.txt (`chart_files`, `audio_files`, `converter`, `rock_band`,
  `audio_measure`, `channels`; a library of before is recognized by its stamps, nothing converted), so a converter
  change converts the notes again without reading any audio: the audio's numbers are reused (1,996 songs from two hard
  disks in 61 s, every pak the same byte for byte). This PC's speed is measured at each scan, per drive
  (`scan_rates.txt`), and the state line says the time left. A cancel keeps the songs converted until then. A folder
  (its menu) or a playlist (its menu) is scanned again alone; a song is converted again from its panel (its notes only,
  or its audio too), and a song left out is tried again. The drummers' generation converts only the notes too.
- Controllers through adapters and PS4 / PS5 Rock Band guitars (GHWoRRecomp issues #19 and #23, `feat/controller-adapters`):
  `gamecontrollerdb.txt` beside the launcher is read, as the game reads it (`UseGamepadMappingsFile`, AletheiaXeno's
  patch: a Wii guitar through a raphnet adapter has no mapping in SDL and was missing from Controls); the updater puts
  that file in place only when there is none and never deletes it (`PlayersOwn`); the menus' layout assigns the D-pad's
  four directions (`gamepad_device_remap`'s `dpup` ... `dpright`, the SDK's next-7) instead of a fixed row, and a game's
  functions on the D-pad (a guitar's strum) are rows too; a PS4 or PS5 Rock Band guitar's tilt meter shows the
  accelerometer's X from 0 to 7998 (`IsPlayStationRockBandGuitar`, the SDK's next-8).
- Settings > Saves (every game): the saves backed up at Play when they changed since a
  backup kept (`save_backups.h`: the profile's `B13EBABEBABEBABE\<TITLEID>\` and `<TITLEID>\`, in
  `<store>\save_backups\<profile>\<TITLEID>\`; not the achievements nor the playtime), up to 10 automatic ones
  (`launcher_save_backups`, `launcher_save_backups_kept`), pinned ones kept, Back up now, and any backup restored (the
  current saves kept first as "before restoring"; a restore costs no backup, since the next start finds the saves
  already kept). A backup's row: A restores, X pins, Y deletes.
- Settings > Updates lists the versions (stable ones, betas with "Get beta versions"), the newest stable one marked;
  any of them installed, an older one too after a question, the saves backed up first ("before changing version").
  The updater writes `install-files.txt` and deletes, at the next update, the listed files the new archive lacks.
  After an update the launcher's own program is started when there is one (an older version's game program would
  start the game).
- Guitar Hero: Band Hero's Don't Speak and Just A Girl play every clip of No Doubt's capture. Band Hero keeps some of
  their clips' animations in "moment" loop paks (`L_<part>_Moment_<song>_anims.pak.xen`) that WoR never loads, so in
  Don't Speak the guitarist stayed on the bassist's spot; `WithMomentAnims` puts them into the song pak (8 and 4
  animations). Every other song unchanged byte for byte. Import Band Hero's songs again to have it.
- Guitar Hero: GH III's band among its imported characters: Male Singer, Female
  Singer, Bret Michaels, Bassist and Drummer (`kGuests` with a sex; their band profiles' skeletons, 121 / 125 / 100
  bones), and GH III's template 4EC03414 (the male singer's and Bret's) as SkinShader's seven parameters. The other 70
  looks unchanged byte for byte; the Python prototype (build_gh3_cast.py) gives the same pack. Import GH III's
  characters again to have them.
- Guitar Hero: the guest artists play their songs of other games and their downloads too: `[song]` blocks by WoR's name
  of the song only (`song=dlcNNN`, no title or artist keys: a download's are not in our tables), `WtSong::wor_song` and
  `singer_plays` (`vocalist_guitar`, `vocalist_bass`). GH5: Kurt Cobain right-handed in About A Girl, Heart-Shaped Box
  and the six Nirvana downloads, Matt Bellamy in Assassin without a guitar. Band Hero: No Doubt in Spiderwebs,
  Ex-Girlfriend and New, Adam Levine in Harder To Breathe and This Love, Taylor Swift in Our Song. GH Metallica: Lemmy
  with his bass in Overkill, Jailbait, Iron Fist and Love Me Like A Reptile; the band in Trapped Under Ice and The End
  Of The Line. GH III: Tom Morello the guitarist of Killing In The Name, Bret Michaels the singer of Nothin' But A Good
  Time and Every Rose Has Its Thorn, with GH III's own "Guest artists" row (`imported_guests_gh3`, off). Import those
  games' characters again to have them.
- Guitar Hero: GH Van Halen's Ice Cream Man gives David Lee Roth his acoustic (`vocalist_instrument = VH_DLR_Acoustic`
  in `kGhvhSongs`): he sang it with his look's Red Frankenstrat. Import GH Van Halen's characters again to have it.
- Guitar Hero: Rock Band's songs keep their own show (`guitar_hero/rb_performance.*`), translated to the game's: the
  cameras' cuts and who is in each, the lights with their flashes, strobes and silhouettes, the spots and the pyro; when
  each member rests, plays softly, hard or a solo; the left hands' places on the neck; the drummer's strokes, hand by
  hand. The singer is still not shown silent, and a shot of over eight seconds, a dark or a strobe of over six, are cut
  short. The Beatles' songs have only the hands and Ringo's strokes; a song without any of it has the show made from its
  chart, as before. Every song is converted again at the next scan (converter 13).
- Guitar Hero: the others of the band sing too in the player's own songs (`guitar_hero/backing_voices.*`), only while
  they do. The Beatles' songs: each one by his own face animation. Rock Band's: the guitarist, the bassist and the
  drummer where the song marks them singing along, with the harmonies' own words (HARM2, HARM3) where it has them, else
  the singer's. A chart: the guitarist and the bassist sing the lyrics in parentheses; without any, every other line of
  the choruses (all of the last one's), but in metal. Each one a little behind the singer, with eyes of their own. Every
  song is converted again at the next scan (converter 12).
- Guitar Hero: the band of the player's own songs changes its faces with the song's parts: the game's own sets (hard, a
  frown, the teeth clenched, the mouth open, a smile, the eyes shut), by the part, the instrument and the genre, on the
  cameras' cuts, and the guitarist's every few seconds in a solo. The singer's changes only while nothing is sung.
  **Fixed with it:** the set's name was written as a name and not as a text, so the game looked for one that does not
  exist and left the faces of the whole band still, without blinking, in every song but the pop ones. Every song is
  converted again at the next scan (converter 11).
- Guitar Hero: the face made from a song's lyrics moves as Rock Band's own singers' (`guitar_hero/lip_sync.*`). Each
  word's sounds come from the CMU Pronouncing Dictionary (129,057 words, 0.7 MB in the launcher: `lip_words.bin`), a
  word cut in syllables read whole, else from its spelling; Spanish's and the others' as they are written. The mouth's
  shapes over each sound and their timing were learned from 170 songs with their own face (`lip_model.inc`), as the
  length of a syllable whose end the chart does not say. Against the originals, where there is singing, the lips'
  opening correlates 0.80 (0.65 before) and they open as much (they opened a half more). The eyes half close and shut on
  long notes, the brows change every second or two, all harder in a chorus and in harder genres; the clips no longer
  overlap. Every song is converted again at the next scan.
- Guitar Hero: Rock Band's songs keep their own singers' faces (`guitar_hero/rb_face.*`). A
  package's `.milo_xbox` holds the face animation made for its song, which was dropped and one made from the lyrics
  instead. Its shapes are now turned into the game's face (`rb_poses.inc`, learned from songs both games have): the mouth, the
  brows, the squints and the blinks. The Beatles' have their own controls, by hand, and a face a member: the one who
  sings is used, and blinks where the original leaves the eyes open. A song with no such file, or one that does not go
  with its singing, has the face from the lyrics as before. Every Rock Band song is converted again at the next scan.
- Guitar Hero: the band of the player's own songs changes what it does. Each of the guitarist,
  the bassist and the singer had one animation for the whole song, the singer's a singing one; now, as in Warriors of
  Rock's own songs, one for the verses, one for the choruses, one for the calm parts and one for solos, changed on the
  cameras' cuts (`band_playloop`, the loops listed in the song's `gh6_actor_loops`; `guitar_hero/band_loops.inc`).
  In a pause of 4 seconds or more the singer takes the microphone down. The cameras take the singer only while there is
  singing, and a lyric that is a whole line counts for all of it. Every song is converted again at the next scan.
- Guitar Hero: the content index may be 4 MiB less 64 KB (`kDlcIndexMaxBytes`), not 960 KB: GH Warriors of Rock makes
  `heap_downloads` 4 MiB (`ghwor_downloads_heap_extra_mb` 3). A collection of 500 packages with an index made 1008 KB, was not
  written, and the game loaded only the highest package's songs (GHWoRRecomp 2026-12-15, its docs/dlc.md). A game
  that keeps the console's 1 MiB heap must set the cap back to 960 KB.
- Guitar Hero: Custom > Songs by playlists, redrawn (GHWoRRecomp 2026-12-15).
  - Playlists as Clone Hero's (`guitar_hero/playlists.*`): the first folder inside the chosen one, the folders inside it
    its sections, song.ini's `playlist` / `sub_playlist` over them; the same name in two chosen folders is one playlist;
    songs in `playlist_track`'s order. The library's `list=` no longer starts with the chosen folder, and `track=` is
    new: a library of before is read again once, when the launcher opens. Names given to folders go to their playlists.
  - The page: the folders in a button's menu (open, stop reading, add, take all out), the parts as filters over the table
    that work inside a playlist, vocals among them, album, charter and drummer columns where the window is wide,
    duplicates apart from the songs that can't be used, each part's difficulty, the song's folder to open, and the songs
    added to the folders since the last scan announced when the page opens.
  - Adding a folder reads that folder only (it read every chosen one, twice).
  - The sheet that animates the drummers says what they are, what each way does and how long it takes, in two steps; a
    single song's from the panel; songs of the earlier detector offered in plain words. This PC's speed is measured once
    and kept (`drum_rates.txt`), and counts the whole work (the time said was under half of the real one).
  - The older page (`--launcher_old_pages`) is gone.
- Work on a thread with only a progress bar moving draws 30 frames a second, not the display's (`Module::Progressing`).
- Guitar Hero: no crash on leaving Custom > Songs' "Can't be used" for a list.

- Guitar Hero: the drummer's pieces told apart in a song's separated drums (`guitar_hero/drum_classify.*`). The AI's
  hits were a kick, a snare, or a cymbal only where neither sounded, so a hi-hat under a kick or a snare was never heard
  (23 % of the cymbals) and a tom never. Now each onset of five bands (low, body, snare's snap, the high band and the
  top) is described by 36 numbers (how its bands rose, fell and rang) and a small model per piece, trained on 48 songs
  with real drum charts (24 rock, 24 metal), says which pieces it is: kick, snare, hi-hat, ride, crash and a tom, high /
  middle / floor by its pitch. Against the charts (each song left out of its own training): kick 92-95 % found (90 %
  right; was 73 %), snare 81-84 % (87 %), hi-hat 46-68 % (48-51 %; was 23 %), crash 41-42 % (29-39 %), toms 36-50 %; the
  ride is not told from the hi-hat (5-10 % found). Records made by the AI are version 2: "Also redo older records" makes
  them again, the others stay as they are. `drum_model.inc` is made by our training scripts (not in this repository).

- The detail panel explains the chosen value only (GHWoRRecomp 2026-12-15, Gustavo: every value's explanation at once took
  the room of the values): a row's help may be split by value with '|' ("what the row is|first value|second|...",
  `OptionRow::Help`, `help_parts`, `help_part`), in the shared rows (renderer, upscaling, its quality, DLSS's model, what a
  lower resolution lowers, ambient occlusion, texture detail, the channels, hosting or joining) and in the games' own
  (`GameTexts::choice_help`); a text without '|' shows whole, so other games need no change.
- A row with several values may be shown only while another one uses it (`Choice::shown_row` / `shown_values`), and
  Customize > Hit window lists the preset, the switches that work with any preset, then what the preset sets under a title
  of its own (`group_preset_values`, five languages), no longer indented. GH Warriors of Rock's went from thirteen rows to
  ten at most.

- Guitar Hero: the content index of every package (`guitar_hero/dlc_index.*`, `game::kDlcIndex`). A game of Guitar Hero
  5's engine loads the song lists of one package only, the one whose content index (`cdl<N>.pak`) has the highest
  number, so a community package's songs were missing whenever another package's number was higher (GH Warriors of Rock:
  "El Noa Noa" behind "GH World Tour Missing Exports", the official track packs' 83 songs behind it too unless "GH:WoR
  Customs Database" was on, which leaves out every package it does not list). Before each Play the launcher merges the
  indexes of everything the game reads into one of its own, numbered 2147483647, in the DLC folder (`gxnova-dlc-index`):
  each source's song list and its props, the disc's first, the higher index winning a song both define; `gh_songlist`
  left out (the game's own sources, Clone Hero's among them, stay), what a package changes of a disc source's heading or
  icon written to `songlist_sources.txt` for the game to apply ("BH2 Missing Exports" names the disc's "GH 5 2" "Band
  Hero 2"); a list that comes out as the disc's not written; the texts the written items name. Made again only when a
  source's index files or the disc's scripts change (`sources.txt`), off the UI thread, Play waiting for it. Past 960 KB
  (the game's `heap_downloads` is 1 MiB) it is not written and the game loads the highest package's, as before.
- `dlc.h`: `ReadRootFiles` (the files at a package's root, STFS or a folder), `GameContentSources` (the game's package
  list and the DLC folder's folders), `IsLauncherFolder` (`gxnova-`: left out of the DLC page and the copies' search).

- A row a preset governs shows every value the preset sets: one the row does not list (a preset may set a value the
  player cannot choose, e.g. GH Warriors of Rock's 216 ms window) as the value and the row's suffix instead of "-", and
  a game may name them in its own texts (`GameTexts::preset_values`, in `kPresetValues`' order; optional, read only
  where the game's `GameTexts` has it, so other games need no change).

- The game's own rows read again when the game ends (`ReloadGameRows`, called by `App::GameExited`; The Beatles: Rock
  Band's 3.46.0 on its own branch): its switches and rows with several values, and the module's options (Guitar Hero:
  the highway's picture and its darkening), as the game left them in the options file. GH Warriors of Rock's in-game
  menu (BACK in a song's pause) changes them while it runs; the launcher's next save no longer undoes that.

- Guitar Hero's custom songs at the game's loudness: `guitar_hero/loudness.*` (in `recomp_launcher_audio`, which the
  game links too) measures a song's integrated loudness by ITU-R BS.1770-4 over the whole song, its stems weighted as
  the game mixes them (guitar +0.7 dB, bass +6, drums +2, vocals +1.5 against the band's track; the crowd left out), and
  brings it to `kTargetLufs` (-11.64: WoR's disc songs play at -24.2 LUFS in the game's mix) from -30 to +12 dB. Where
  the gain would take the true peak over -1 dBTP, a limiter's envelope (10 ms steps) is kept in the library (`limit=`)
  and the game applies it to every stem. The library also notes `loudness=<LUFS> <dBTP>`.
- A part's notes are kept to 8,191 a section: the game holds them in arrays of 8,192 inside its note track, and a song
  with more (solo medleys, whole albums) crashed it as it loaded. The notes past them, and the star power phrases and tap
  spans after the last kept, are left out (the launcher's log says how many). Converter version 8: the next scan
  converts and measures every song again.

- GXNova's Customize tab: a Hit window section (`Page::kModsTiming`, `game::ToggleGroup::kModsTiming`), after Gameplay,
  where the game has rows in it. A row with several values may be governed by a preset row (`Choice::preset`): unless
  the preset is at `game::kPresetCustom` the row shows the preset's value (`game::kPresetValues`) and is locked;
  choosing Custom starts the rows from the preset chosen before. Texts in five languages. **Every game's game.h now
  defines `kPresetValues`** (an empty `std::array<PresetValue, 0>` where it has none). GH Warriors of Rock's: Default,
  Casual, Precise, Custom.

- Guitar Hero's custom songs have vocals: the lyrics become the game's vocal chart (`guitar_hero/vocal_chart.*`):
  `PART VOCALS`'s notes (else `HARM1`'s), slides, talkies where there is no pitch (a `.chart`, a whole line split into
  words), phrases, lines and star power, in the characters of the game's lyric font (another alphabet: no vocals). Rock
  Band's vocal difficulty rates them. Converter version 7: the next scan converts the songs again.

- Guitar Hero's highway preview: a game may give a width row (`HighwayGallery::width_cvar`), and may scale the highway
  toward a y other than its strike line (`HighwayAssets::scale_anchor`).

Custom > Songs' counts in the launcher's language and in the singular: the views' "%s songs" was English in every
language, and one song read "1 canciones · 1 charters". Counts are pairs of forms (`n_songs`, `n_charters`,
`n_excluded`, `n_drum_charts`, `n_drum_stems`, `n_generated`, `n_failed`, `songs_done_one`; `CountText`) in five
languages, used by the views, the folders' card, the scan's notice and the generation dialog and strip. The stacked
folders' card is as tall as its three lines and the buttons' row (at 1920x1080 the buttons covered its last line).

Custom songs with large libraries (measured with 10,000 songs):
- The scan let go of each chart after reading it: `w.chart = {}` kept the vector's memory, so every chart stayed until
  the scan ended (722 MB at its peak; 107 MB now). Adding a folder (its analysis) 1.0 GB -> 0.4 GB.
- The drummer generation writes library.txt and generation.txt at most every 15 s and when it stops, instead of after
  every song (7.4 MB written a song; 0.5 MB now, the song's own pak). The page reads the library again only when it
  was written.
- Accepting the generation dialog takes the chosen songs out of the queue in one pass (124 ms of frozen page -> 14 ms).
- A new song id is kept off another id's QBKey and off dlc1..dlc2999's (the game knows a song by that 32-bit key; at
  100,000 songs about one clash is expected). Ids songs already have are kept.
- The song paks are written compressed (`<id>_song.pak.z`: "GXZ1", the size, raw deflate; the game inflates one when it
  opens it): 89 MB -> 44.6 MB for 159 songs, about 50 GB -> 25 GB at 100,000. Paks of earlier scans stay as they are
  and are used.
- The scan uses the processor's threads but one, up to 16 (was 6), and nothing that runs on several threads asks for
  more threads than the processor has (a processor of 4 threads: 3). 10,000 songs: 30.6 s with the compression (33 s
  before without it, 65 s with it on 6 threads).
- While the drummer generation writes the library, the page reads it on a thread and keeps its lists when the songs are
  the same ones (100,000 songs: a 630 ms freeze every time the library was written -> 17 ms at most).
- New ids are also kept off the QBKeys of the songs on the game's disc (its data\compressed\SONGS; 167 in Warriors of
  Rock).
- Past 25,000 songs, Custom > Songs says under the folders' card that the game takes longer to start and to open its
  song list (`songs_many`, five languages; ~27 s and ~11 s with 100,000 songs).

Custom Songs analyzes folders before adding them and estimates the time to generate drummers with or without AI.
Generate can also retry failed songs and refresh records made with an older version or a different method. The
background queue saves progress after each song and can pause, resume or cancel. It stops for Play, scans and
imports. Completed songs keep their animation. Generation stores hit times only.

An on-screen keyboard: every text field can be typed with a controller.
- ui/keyboard.{h,cpp}: the SDK's keyboard (recomp change 128) in the launcher's look. The same keys, four sets of
  characters and buttons: move, A press, X erase, Y space, LB / RB the caret, LT Shift, RT symbols, Start done, B
  cancel; the hints draw the controller's own buttons.
- It opens with A on a text field (searches, a profile's name and motto) and by itself with a text sheet opened from a
  controller (a list's new name), whose Done is Save. Nothing under it gets the controller, the keyboard or the mouse.
  With the mouse or the keyboard a field is typed as before.

Custom songs: a drummer heard in the audio, lists renamed, no folder inside another.
- drum_hits.{h,cpp}: for a song without a drum chart, the drummer's hits (kick, snare, cymbal) heard in its audio, in
  its drums stem alone when it has one. For the drummer's animation only; no part, note or highway comes from them.
  Kept for good in clonehero\drums\<key>.txt, the key made from the audio itself (library.txt's audio_key=), so a song
  taken out and put back, moved or renamed finds them. The launcher schedules new records through the generation queue.
- Any list can be renamed from Custom > Songs (its menu: the controller's X or F, the right button, its dots); an empty
  name gives the folder's own back. Names kept in clonehero\list_names.txt; library.txt's list= carries them.
- A folder inside a chosen one, holding one or chosen twice is not added, and a notice says which. One inside another
  from before is marked in its list.
- A controller's X that opens a menu no longer leaves it without a focused item; with a list focused the footer says
  "options" for X; a notice too long for the folder card is written whole under it.

Custom songs: lists from the player's folders, and ids kept for good.
- clonehero_import.cpp: every song in library.txt gets `list=`, the chosen folder's name and each folder down to the
  song's own (`|` between them; two chosen folders of one name: " (2)"). ids.txt keeps every id ever given, by the
  chart's hash, so a song taken out and put back, renamed or moved keeps its id and its scores.
- Custom > Songs shows the folders as lists, folded at first, each with its number of songs; a folder's loose songs are
  "Unsorted". The search looks in all of them and shows each song's list.

GXNova: Custom > Songs.
- page_custom_songs_board.cpp: views (All, Guitar, Bass, Drums, Can't be used) and the folders in the left column, the
  folder card, search and sort, a table of songs with its parts, and the album and facts at the right. Custom's two cards
  are links now.

GXNova's redesign begins (4.0.0, 2026-12-11): Home.
- page_home.cpp in place of the Play page, board_shell.cpp (the bar of sections, the hints, the question before quitting,
  "Starting the game…"), on a 1920 x 1080 board (ui/board.h) that fits any window; the cards keep their size at the left
  of a wide one. The hints at the bottom take the mouse. The other screens stay shell.cpp's until each is redrawn, and
  open with `--launcher_old_pages` only.
- The background is a picture of the game's (`art/background.jpg`, IDR_ART_PICTURE; ui/backdrop.h), read on a thread.
- Cancel on "Starting the game…" (its button, Escape) ends the game. A game that is missing or cannot start is a notice on
  Home instead of a message box. A new version is downloaded from its card on Home (or Y).
- Home's offer to import is gone (`Module::PlayOffer`).
- The profile's screens and Achievements in the redesign (WoR-Perfil-*, WoR-Logros): who plays, the profile (summary
  and games), a game's achievements, editing and creating a profile, the first profile and the saves' question as
  dialogs, over the background blurred (ui/backdrop.h). The avatars are the design's (64-unit art on a dark disc) and
  the profiles' six colors are its: a profile keeps its color's index, so an older launcher shows it in its old color.
  Dates with the month's name ("3 de diciembre").
- The first run's four steps (WoR-Instalar-1 to -4) and "Compiling shaders" in the redesign: the game's name, the steps
  and Support in the first run's bar; Enter (or the footer's A) presses the step's main button. "Review settings" leads
  to Settings > Display.
- Settings in the redesign (WoR-Ajustes-*, page_settings_board.cpp): General (the languages, the start, online play and
  the launcher's own rows), Display, Graphics, Effects, Audio and Updates at the left, changed with LT and RT (Z and C on
  the keyboard; `PadButton::kLT`/`kRT`); the rows in the middle, left and right change the chosen one; at the right its
  panel with its values (a click picks one), the volume's bar, why a row is locked or only tells, what it changes
  elsewhere, and X resets that row to its default (from the defaults' own rows; "N changes" counts them). The rows are
  `App::SettingsRowsOf`'s, shared with the older pages; `OptionRow` gains `default_index`, `info`, `slider`,
  `lock_note`, `affects`, `warn` and `group_note`. A row's panel shows as many of its values as fit under its help. Online play is a group of General. Updates has the design's card
  (new version, up to date, downloading with Cancel, an error) and the new version's notes in its panel.
- Controls in the redesign (WoR-Controles-*, page_controls_board.cpp; a device's rows as data, control_rows.h, built by
  page_controls.cpp, page_keyboard.cpp and page_microphone.cpp): the devices at the left, the chosen one's rows in the
  middle under its name and Reset buttons, the chosen row's panel at the right (its buttons or keys, up to two, its
  default, what a new button does to the others; its values; a sensor's live position and its calibration's steps; the
  microphone's level). A assigns the focused slot, X clears it, Y the tips, B back to the list.
- An assignment waits 6 s for a controller's button too (the keyboard's did already) and ends unchanged; a whammy bar's
  or tilt's calibration shows each step's 10 s.
- A controller and the keyboard playing guitar or drums (Gustavo, 2026-12-11): In a song (the game's groups: frets,
  strum and effects, pads, kick) and In the menus (the Xbox 360 controller's buttons), apart; Auto strum in place of the
  play style (on: Guitar Hero III's layout; off: strummed, "strum", with Strum up and down); the whammy bar and the
  tilt also on an axis calibrated in a third slot. The SDK's `gamepad_strum_song_binds`, `gamepad_drum_song_binds`,
  `keybind_song_*`, `keybind_drum_*` and `keybind_song_only` (the SDK's song binds for every instrument); the frets'
  strum on each press (`gamepad_tap_target`, `mnk_tap_target`) written empty where a game has Guitar Hero III's layout.
- Settings' and Controls' rows of values (Gustavo, 2026-12-11): the focused row has a white outline and left and right
  do nothing; A starts changing it (the accent's outline and arrows), left and right (the D-pad or a stick) step it,
  up and down stay, A or B ends it (B no longer leaves the page meanwhile: the row being changed is read as the frame
  begins, `ui::EditingRowId`). The mouse's arrows still step it. The accent marks a row at work: a value changed, a
  button awaited, a calibration.
- The DLC tab in the redesign (WoR-DLC-*, page_dlc_board.cpp; games whose `kDlcMode` is kFolder): its sections at the
  left (LT and RT), the official DLC (the folder's card, the packages by game with a square per game, `ui::GameBadgeOf`;
  a mixed switch for a game partly on; the copies an earlier launcher extracted) and the chosen row's panel (state, size,
  format, game, file). `LibraryDlc::format` (LIVE, PIRS, CON). New pages `kDlcImport`, `kDlcImportGame`, `kDlcCustom`
  and `Module::DrawBoard` for a module's sections. ui/board.h gains `PanelNote`, `PanelFact`, `OutlineChip`; a mixed
  switch is the accent dimmed with a dash.
- Guitar Hero (page_import_board.cpp): DLC > Import lists every source game (GH III's characters too) as a card, its
  switch for all it brought, its panel (what it brings, Import again, Delete; before an import, the kinds to tick). A
  game's page: its songs (search, title, artist, year, length, with MOCAP; `ReadImportedSongs` reads them from the
  folder's own texts and banks), characters (the band in its songs, its guests, the drummer's kit, the looks),
  instruments, venues (active and **each its encore stage**, `imported_venue_encores_off`; the brightness) and highways
  (pictures, **each switched off**: `HighwayGallery::hidden_cvar`, left out of the gallery and of Random). **Each
  imported song switched off**: `imported_songs_off`. DLC > Custom says coming soon.
- Customize in the redesign (WoR-Personalizar-*): Highway, Gameplay (with Sound's rows), Stage and Packs at the left
  (LT and RT), on Settings' board (`App::ModsSections`). Highway: the rows, the module's preview card and a short panel
  under it (its help in whole sentences, A's action, X reset, the default); the gallery as a page of its own over them
  (`Module::BoardOverlay`: All / Favorites / Recent on LB and RB, six tiles a row with the game of an imported picture,
  a favorite's star and "In use", its panel the picture and the highway with it). Packs (page_mod_packs_board.cpp):
  the Mods folder's card, a row per pack with its switch and Delete, its panel (state, files it replaces, size,
  `ModPack::bytes`). The older sections' new homes: Import, Characters and Instruments are DLC > Import's, Sound is
  Gameplay's, Tools (the debug menu, the debug keys) Settings > General's, and the imported venues' encore animation
  (`ToggleGroup::kImportedVenues`) a game's venues' page.
- `game::Choice::off_switch` (game_types.h): the cvar of a switch a row with several values replaced, whose first value
  is that switch off; an options file with the switch false reads as that value. GH Warriors of Rock's Effects: the
  depth of field's and the motion blur's strength rows, with 0 % (off), in place of their switches.
- Settings > General > On-screen buttons: a controller's buttons drawn as Xbox's or PlayStation's whatever it is
  (`launcher_glyphs`, 0 automatic).
- **A game that moves to it adds to its `res/launcher.rc`** the fonts IDR_FONT_UI_REGULAR .. IDR_FONT_TITLE and the
  picture, and to its `palette.h` kGlass, kGlassCard, kGlassDark, kVeil and kAvatar (GHWoRRecomp's are the example).

GXNova as a DLL (2026-12-11): a game's launcher in a program of its own, or inside the
game's.
- `recomp_launcher_add` makes `gxnova.dll`, the launcher, and `<target>`, now a small program that opens it
  (gxnova_host.cpp). Both ship, side by side.
- `IN_GAME <game target>`: the game's executable opens it too. Its main calls `gxnova::OpenLauncher` (gxnova.h, the only
  file it needs) first; Play starts the same executable again with `--gxnova_play`, which is the game. Without gxnova.dll
  the executable is the game alone.
- An update starts again the program it ran in, and no longer needs the launcher's own program in the release. **A game
  released with a launcher before this one keeps shipping it: those launchers refuse a release without it.**
- A game's `res/launcher.rc` should leave its fonts and art out with `GXNOVA_HOST` defined (they are in the DLL).

The launcher in two parts (2026-12-11, towards GXNova Launcher): the common launcher, and
what only Guitar Hero games have as a module of it.
- `guitar_hero/`: the Highway section's preview and gallery, Import, Characters, Instruments and the imported venues, the
  Custom tab, their converters, options (gh_options.h) and texts (gh_texts.h). The common code reaches it through module.h
  only, and builds without it (module_none.cpp). Nothing changes on screen or in the options file.
- **A game that sets `kHighwayPreview` or `kCharacterImport` adds `MODULES guitar_hero` to its `recomp_launcher_add`**;
  without it the build stops and says so. `kHighwayPreview` is false by default now.

Custom > Songs (GH Warriors of Rock, 2026-12-10): the player's Clone Hero songs.
- page_custom_songs.cpp: the folders' card (Choose… / Change…: several folders, each read at any depth; Scan again; Take
  out; the scan's progress), a search (every word, in the title, artist, album and charter, accents ignored), filters
  (All, Guitar, Bass, Drums, Can't be used), the songs a row each sorted by any column, the rows in view drawn only
  (3,000 songs), and the one chosen's album picture and facts. The folders: `launcher_clonehero_folders`.
- clonehero_import.cpp: each song's notes.chart or notes.mid converted to the game's format (song_import.cpp's `CustomSongPak`) with
  Clone Hero's rules, its audio measured (stb_vorbis, vorbis.cpp) but never copied: `<user data>\clonehero\library.txt`,
  `left_out.txt`, `charts\`. Several threads (155 songs in 0.8 s; 2,980 in 26 s, again 0.8 s: only what changed). A song
  keeps its id, and its scores, in its folder or moved with the same chart. Difficulties a chart lacks (or has empty)
  play its Expert; the chart's Offset and song.ini's delay are applied; a song without a song.ini takes the chart's names.
  Left out, each with its reason: no part it can play, no audio or of another format, the same chart twice.
- Checked note by note against scan-chart (MIT, used as a reference only): 217,477 notes in 250 tracks of 155 songs, no
  difference in times, frets, HOPOs, taps, lengths or star power. 1,070 damaged songs under the sanitizers: no error.
- lip_sync.cpp: the singer's mouth from a song's synced lyrics (.chart's, or .mid's PART VOCALS): face animations in the
  game's own format, the shapes of the mouth its own singers' (lip_poses.inc). Every song is converted again once.
- stage_show.cpp: each song's show from its chart, by the game's own songs' rules: the light show and pyro, the camera cuts
  and zooms, the hands on the necks, the drummer (a song with a drum chart), the crowd, the band's loops by genre.
- Play waits for a scan as it waits for the mod packs.
- rockband_import.cpp: Rock Band's songs too, from the Xbox 360 packages in those folders (songs.dta, the .mid, where the
  Ogg Vorbis is in the package and what each of its channels plays); the audio stays in the package (span_file.h reads a
  file's parts as one). Loose files too (a songs.dta, and each song's .mid and .mogg or .ogg by its paths). A song whose
  audio is encrypted is left out with that reason.
- The drums too (.chart and .mid, four and five lanes, the second kick): 777,909 notes against scan-chart, one different.
  A song with drums only is in. Every song is converted again once.
- The other formats: audio in Opus, MP3 and WAV as well as Ogg Vorbis (audio_file.h, told by the file's contents), and
  Clone Hero's .sng files (sng_file.cpp), read where they are. The decoders are a library of their own,
  `recomp_launcher_audio()` in RecompLauncher.cmake, that the game links too.

The Custom tab (GH Warriors of Rock, 2026-12-10, Gustavo's choice
A of his mockup):
- A tab after Mods, "Custom" in every language, in a game that imports characters (`kCharacterImport` and
  `kHasModPacks`): the community's content, apart from what Mods > Import brings from the official games.
- Custom > Characters (page_custom.cpp): GHWT:DE's folder of mods (Choose… / Change…, Import / Import again, Delete),
  the folder's characters a row each (its mod's name, [ModInfo] Author and Version, In the game / Not imported / Can't
  be read, its switch: imported_characters_off) and the chosen one drawn in 3D at their right. GHWT:DE is no longer in
  Mods > Import, Mods > Characters (its looks still in the count of looks on) or Play's offer to import.
- The preview (character_preview.cpp): the imported pack's skin and textures, the files the game draws, read on a
  thread of its own and drawn with Direct3D 11 into a texture of its own (4x MSAA): the bind pose, meshes in the file's
  order with depth written, translucent ones blended by alpha, opaque ones tested against their cutoff, the colour
  texture the first of a material's that is not a normal map, lit from the viewer's side; it turns by itself and is
  dragged with the mouse. Only characters already imported (Gustavo). `ListWtdeMods`, `ImportedLook::mesh`.
- Mods it cannot use: each left out with the step it failed in (`ImportResult::left_out`, written to the pack's
  left_out.txt): Not compatible on its row, the reason under its name (its character.ini, model, skeleton, textures, or
  too large), the import's own words in the preview. A mod none of whose skin's textures is in its own .tex is left out
  too (it was imported without textures). Checked with twelve damaged copies under AddressSanitizer: no crash, no read
  outside a file.
- The player's lists (Gustavo: a character in one list at most, each list straight in the game's menu, folders suggest
  lists, the custom characters only): `Options::custom_lists`, written as `imported_character_lists` ("name=group,group"
  separated by |, in the player's order; the group survives an import again). The page shows a section per list after
  GHWT:DE's; each character's row shows its list in a pill (a list-with-a-plus icon, `Icon::kListPlus`, and the list's
  name, GHWT:DE when none); X on a character (or a click on the pill) opens a menu (GHWT:DE, the lists, New list…), A on a list's header
  another (Rename…, Move up, Move down, Delete the list); names typed in the text sheet (Latin letters, no | = ,, 24 at
  most). After a GHWT:DE import, each folder under the chosen one holding two or more characters becomes a list for the
  characters in none (`ImportResult::folders`; its name as the folder has it). GHWoRRecomp reads the setting at its start.

GHWT:DE custom characters (GH Warriors of Rock, 2026-12-09):
- Guitar Hero World Tour: Definitive Edition's custom characters: Choose… a folder of mods (each a folder with its
  character.ini; any depth), remembered for Import again (launcher_ghwtde_folder). One pack, imported-ghwtde
  (cas_imported_ghwtde); the game lists its characters under GHWT:DE. Its place: Custom > Characters (above).
- Each character: its skins as one WoR full body (wtde_skin.cpp: the PC World Tour skin read, its meshes in the GH5
  layout, translucent meshes last with their cards from the inside out and blend 3 written as 9), its textures made
  Xbox 360 dictionaries (xenos_tex.cpp: DDS DXT1 / DXT5 / 32-bit as they are, PNG pictures compressed to DXT here),
  its own skeleton or WoR's stock one (a T-pose brought to WoR's A-pose, its vertices with it), the closest WoR preset
  of its sex as its base, the drum sticks by the game's rule.
- Within WoR's budget for a full body (1200 KB of skin, 7850 KB of textures): the skin simplified to a target with
  meshoptimizer (MIT, vendored in thirdparty/meshoptimizer: version 1.3's simplifier; a hair mesh card by card), the
  textures brought to 1024 texels first and then reduced from the heaviest, hair's last.
- `SourceFiles::List`, `ModsFolderSource`; `gh::BuildSkeleton` keeps the parents a caller names (a custom's skeleton is
  WoR's own format). C++ = the Python prototype (build_wtde_pack.py) on 13 sample mods: skins, textures and
  definitions byte for byte; the skeletons within 1e-10 (the matrix inverse).
- Based on KleitonMustaine's research (github.com/KleitonMustaine/Guitar-Hero-WoR-Character-conversion); our own code.

Band Hero's Mall of Fame Tour: the band moments' cameras (GH Warriors of Rock, 2026-12-09):
- Mall is the only imported zone without `<zone>_cameras_moments` (Band Hero's own has none), and WoR's cut of a moment
  there showed a still shot from the floor: a WoR song's moments (Bohemian Rhapsody's four faces) were lost. The venue
  import gives a zone without its own WoR's `default_cameras_moments` under the zone's name (Moment01-10 on
  `moment_cam_lock_target_NN`); WoR's qb.pak / qb.pab are now always read for it. C++ = Python on Band Hero's 10 zones;
  only Mall changes. Players re-import Band Hero's venues.

GH5's and Band Hero's guest songs: the singer with a guitar's mic stand (GH Warriors of
Rock, 2026-12-09):
- Johnny Cash's, Matt Bellamy's and Taylor Swift's (You Belong With Me) singing captures were made on GH5's guitar
  singer's mic stand (Bone_Mic_Adjust_Height 1.1587, _Angle 0.3507 / 0.0147) and WoR plays them on its own (1.3709;
  0.0574): the hands' slave targets hang from the mic, so the strumming arm reached 20 cm out. The import shifts those
  12 clip animations' two translation tracks by the difference (`GuitarSingerStand`, `kGuitarSingerStand`, chosen by
  forward kinematics in the prototype: the targets on the palms within 0.1-5 cm). C++ = Python on the songs.

GH5's and Band Hero's guests' guitars and basses (GH Warriors of Rock, 2026-12-09):
- Mods > Import offers GH5 and Band Hero the Instruments tick: their guests' own instruments (Johnny Cash, Carlos
  Santana, Matt Bellamy, Kurt Cobain, Shirley Manson; Tom Dumont, Tony Kanal, Taylor Swift, Adam Levine), 13 presets,
  each guest look's guitar= / bass=, the guest songs' band instruments. Only these, not the games' whole
  create-a-guitar.
- GH5's instrument parts are static models: `gh::Gh5StaticToWor` (positions 3 x float32 -> 4 x float16, the stride 4
  smaller, the format | 0x8001, the data laid out again; Panchovix's appendix B read for the facts). Against his 58
  converted models: 58 of 58 byte for byte (6 from Band Hero's copy of the same key).
- Their child parts are placed on the body's node array (`node_meshes`, the body's `.mqb` copied, `AddKeyed` keeps its
  `.qb` path with the `.mqb` kind), so each new part's whole descriptor goes in the definitions (`desc=`, the game's
  value text: keys as #XXXXXXXX, the games' factored structs inlined, the paint layers' masks left out with WoR's hero
  user_layer_settings); `[instrument_parent]` adds a new body to a WoR part's placements, `[global]` a string struct
  WoR lacks; the ids WoR uses for other parts (Band Hero's GTR142_neckhead, GTR_Pickup_Type2_PAF1) are ported with
  `_BH`. Part names from the game's own texts.
- Checked against the prototype (`build_gh5_instruments.py`): GH5 34 of 34 blocks and 59 of 59 files, Band Hero 35 of
  35 and 53 of 53 identical.
- GH5's and Band Hero's songs (below) were not run by Mods > Import: the GH5 / Band Hero branch of `ImportCharacters`
  never called `ImportSongs`; it does now, with the songs ticked.

GH5's and Band Hero's songs (GH Warriors of Rock, 2026-12-09):
- Mods > Import offers GH5 and Band Hero the Songs tick: their 85 and 65 songs WoR's disc defines (`dlc501`-`dlc586`,
  `dlc601`-`dlc668`) into `imported-songs-gh5` / `imported-songs-bh`, under WoR's names, so the game and online play
  take them as the official songs. Their song paks are the GH5 / WoR engine's already: renamed only
  (`RenamedSongPak`, the prototype's `gh5_song.convert`: the index's keys, the keys inside the .qb and .note files at
  each word and inside the .perf at any byte, the .perf's gh5_actor_loops header), the disc's banks re-keyed. Against
  the prototype: 425 of 425 files the same for GH5, 325 of 325 for Band Hero. The guests' songs get no
  `default_band` note: the game plays their clips while that game's guests are on.

Imported characters' shared textures (GH Warriors of Rock, 2026-12-08; GHWoRRecomp's crash at the main menu):
- A look's skin may name textures its own .tex lacks: its game's shared ones (`DATA/COMPRESSED/PAK/global_model_tex`,
  `ZONES/global`). GH Smash Hits' Mario Greendale and GH Metallica's Zach Harmon (both looks) wear their game's
  create-a-rocker male skin, whose normal map DC8B816A WoR does not keep loaded: WoR left it null and its light-volume
  pass read it (the game crashed at the main menu with Mario in the band). Each look's .tex now gets every texture its
  materials name that neither it nor WoR's resident dictionaries (`compressed\PAK\global_model_tex`, `ZONES\global`)
  hold, copied from its game's shared ones (`gh::TexWithTexture`); one found nowhere is written to the log. GH III's,
  GH Van Halen's, GH5's and Band Hero's looks need none; GH Smash Hits and GH Metallica are imported again.

Imported characters' hair and clothes physics (GH Warriors of Rock, 2026-12-08):
- A group of cloth particles with no pin of its own was pinned where it lay, rigid on its vertex's body bone: GH Van
  Halen David Lee Roth's sash (look 2) was held at knee height on the pelvis, James Hetfield's hair ends (GH Metallica,
  look 2) on his back. Such a group is now joined by an edge to the nearest particle outside it (never across the
  legs; when there is none, pinned as before).
- Clothes hanging from the torso get walls only on the torso's bones and within 8 cm of them: a wall on a thigh took
  the sash along with a kick and stretched it. Farther particles hang free; the collision bones keep them out of the
  legs.
- `hair_cloth.cpp` follows the prototype (`hair_clt.py`) again: GH Metallica's 15 and GH Van Halen's 7 cloth files the
  same within 9e-8; only the cloth files change (11 of GH Metallica's, 2 of GH Van Halen's), the players import again.

GH Smash Hits' character, guitars and highways (GH Warriors of Rock, 2026-12-08):
- Mods > Import offers GH Smash Hits the Characters and Instruments ticks too. Characters: Mario Greendale, its only
  full body (CAS_Full_Body FolkSpecial), through the World Tour path as GH Metallica's looks (`kGhsh`, prefix GHSH, no
  cloth comes out); its 14 rockers are create-a-rocker profiles, not imported.
- Instruments: its five licensed guitars (PRS Custom 24, PRS SC 250, Schecter Series C, Ultra III, Devil Spine), every
  part of them (64, the alternate fretboards and knobs among them) and the five factory presets of its
  `cas_preset_guitars` with their finish and inlay layers; the 30 images WoR lacks from its guitar paks and
  `cas_guitarpak_finishes_0` (`kGhshParts`, `kGhshPresets`, `kGhshImages`, made by GHWoRRecomp's
  `build_sh_instruments.py --table`). The pack's files and definitions are the Python prototype's byte for byte.
- Highways: its 23 (`highway_import.cpp` `kGhsh`): 17 of its own as "GH Smash Hits - <name>", and six World Tour
  pictures it names otherwise ("Tribal" is World Tour's "Rock") under World Tour's English name
  (`Highway::world_tour_name`): the same files GH Metallica's import writes, so the gallery has each once.

GH Smash Hits' venues (GH Warriors of Rock, 2026-12-08):
- Mods > Import's Venues tick for GH Smash Hits: its 8 venues (Amazon Rain Forest, Grand Canyon, The Great Wall of
  China, Polar Ice Cap, London Sewerage System, The Sphinx, The Lost City of Atlantis, Quebec City) into
  `Mods\imported-ghsh`, as GHWoRRecomp's Python prototype writes them (`convert_ghsh.py`): the World Tour-era path with
  GH Metallica's engine rules (its props' skins, the smoke's halved burn, the light group None), London renamed
  `z_ghsh_london` (GH Van Halen's London is `z_london`; its encore's stream renamed in the bank) and played as
  Medium_INT, the encores' sounds from its `streamall`, `jumbotron=` its Amazon screen's texture; `venue_recipes.inc`
  (`k_ghsh_venues`, from `gen_recipe_ghsh.py`). Mods > Stage's brightness row (`imported_venue_brightness_ghsh`).
- Its own rules: the scene templates D_LM (as WoR's D_3ChkBox_Pass0) and D_N_S_E_1 (without its 5th parameter)
  (`gh::WtMaterialToGh5` with a parameter list), particle materials of a full burn made additive (Atlantis' black
  squares), the object profiles of the group None in `imported_none` (Amazon's black encore snake), the light housings
  WoR lacks (`k_ghsh_housings`: the Tentacle housings' model and texture from its ZONES/global, the `.mdl` at 0x1000:
  `ghqb::WritePak`'s `page_kind`), the encore stage told by a script table in `<zone>_Encore_Transition`.
- The 8 zones, the definitions and the encores' bank are the Python's byte for byte; GH5's, Band Hero's, GH Metallica's
  and GH Van Halen's venues unchanged.

GH Smash Hits' songs (GH Warriors of Rock, 2026-12-08):
- `SourceGame::kGhsh` ("Guitar Hero: Smash Hits", title 4156083E), its songs only for now: Mods > Import offers it
  the Songs tick (no characters yet), its recomp's `assets\` found as the others'.
- Its 48 songs WoR's disc defines (dlc401 .. dlc448) into `imported-songs-ghsh` (cdl 2108072, `gh4_2_songlist`), as
  the Python prototype writes them (`ghm_package.py` with `GHM_SOURCE=ghsh`): its clips from the game's globals, its
  own easy / medium / hard star power; `song_official_ghsh.inc` (`GhshOfficialTable`: the official import's vocals,
  vocal star power and band moments for its 21 songs, AddyMills's for WoR's 26 placeholders with their durations and
  difficulty ratings; Killer Queen's vocal star power by the rule), `song_recipes_ghsh.inc`.
- `SongSource::song_sets`: the `.perf`'s anim structs take each song's own loop sets (`SongAnimStructs`);
  `band_loops` off (its songs' sets are WoR's); `rebuild_drums`: the drummer's animation layer of `_drums_notes`
  (notes 73-85 = the hits + 13) made again where under 90 % of the hits have theirs (`RebuiltDrumLayer`; 44 of 48 songs,
  Beast and the Harlot's drummer at half speed before).
- `Autocut` leaves out the camera notes it never keeps before taking the frames: Smash Hits' note 110 beside each cut
  had dropped most cuts. GH Metallica's and GH Van Halen's packages are the same byte for byte.

GH Van Halen's songs and Alex Van Halen's kits (GH Warriors of Rock, 2026-12-07):
- Mods > Import's Songs tick for GH Van Halen: the 47 songs WoR's disc defines (dlc451 .. dlc497) into
  `imported-songs-ghvh`, as GHWoRRecomp's Python prototype writes it (`ghm_package.py` with `GHM_SOURCE=ghvh`):
  `SongSource` per game (its songs, loop sets, folder and cdl, WoR's list `gh4_3_songlist`); its clips copied from the
  game's globals into each song's scripts (`WithGlobalClips`: GH Van Halen keeps them there), Alex's capture for WoR's
  drummer skeleton; every difficulty's star power expert's, and AddyMills's "GHVH Export Pack" vocal star power, band
  moments and songlist fields (duration, difficulty ratings: WoR's entries are placeholders) in
  `song_official_ghvh.inc` (`GhvhOfficialTable`, numbers only); `song_recipes_ghvh.inc`. Ice Cream Man's singer with
  his acoustic (`parts_with_mic`).
- The chart's rules, both games: green's accent in the fret byte's 0x80 (not "any accent"); on drums a second note at
  the same time (the cymbal's kick) kept as its own element; a drum fill before 0 starts at 0. GH Metallica's official
  table made again without the notes these give (613 -> 560 elements): its 49 songs as before but All Nightmare
  Long's `.note`.
- Alex's five kits (`WtKit` with several `WtKitModel`, `kGhvhKit`): GH Van Halen's `vh_drumset01`..`05`, each with
  the venues that gave it in GH Van Halen (`kit_venues=`), Alex's two looks' drummer skeletons with GH Van Halen's kit
  bones; `WtTemplates` takes `1F7A935A` (D_N_S_4ChkBox, kits 1 and 4). Mods > Characters: "Alex's drum kit" (1-5,
  `SourceGameInfo::kit_cvar` = `imported_kit_ghvh`), the kit outside GH Van Halen's venues, a row under the band's
  (the band row's drawing shared). Texts in five languages.
- Guest artists by game (Mods > Characters, a row under GH Metallica's, GH5's and Band Hero's: `guests_cvar`,
  `imported_guests_<game>`, off / on): GH5's and Band Hero's guests' songs as `[song]` blocks with `guest=1`
  (`kGh5GuestSongs`, `kBhGuestSongs`: Kurt Cobain, Santana, Shirley Manson, Matt Bellamy, Johnny Cash; No Doubt whole,
  Taylor Swift, Adam Levine; `vocalist_guitar=1` where the singer plays), GH Metallica's Lemmy and King Diamond moved
  from the band's row to it (`WtSong::guest`). Texts in five languages.

GH Metallica's songs (GH Warriors of Rock, 2026-12-07):
- `song_import.cpp` / `.h`: the 49 songs WoR's disc defines (dlc351 .. dlc399) converted from the player's own GH
  Metallica (a recomp, a disc image or a folder) into the DLC folder's `imported-songs-ghm` (dlc.h's imported
  folders), as GHWoRRecomp's Python prototype (`118_ghm_songs/ghm_package.py`) writes it, byte for byte: the chart
  (`.note`, `.perf`, `.mid.qb`, the section names in five languages), the song scripts, GH Metallica's motion capture
  and clips (the mic chain shifted by who played each anim, the drummer's sticks made for WoR's drummer skeleton), its
  band loops (`loops.txt`), the clips' cameras and moments, the kit notes, the round stage's flags, the banks
  re-keyed, the list entries and texts, the manifest, `songs.txt`. `song_recipes.inc` (written by
  `118_ghm_songs/gen_song_recipe.py`): the songs' names, the band loop sets' anims and names, the World Tour-era
  drummer skeleton's four bind translations (GH Metallica ships no drummer skeleton). `song_official.inc` (written by
  `118_ghm_songs/gen_song_official.py`, `GhmOfficialTable`): what the official import has otherwise, as numbers only,
  so the 39 official songs' `.note` is the official import's byte for byte (online play takes them alike): the vocal
  star power, band moments, note corrections and vocal timings, and the lyric syllables and vocal marker lines as
  pieces of the player's own disc (no text). The 9 songs of AddyMills's "GHM Missing Exports" take his vocal star
  power and band moments, All Nightmare Long the rule.
- Mods > Import: a Songs tick for GH Metallica (`ImportWhat::songs` / `songs_folder`, `ImportResult::songs`); the
  game's row counts them, Delete removes them with its pack; only Songs ticked leaves the pack as it is. Texts in five
  languages.
- `gh_qb_files.cpp` / `.h`: the paks' and QB files' helpers moved out of `venue_import.cpp` for both importers (the
  venues' packs unchanged, checked byte for byte).

GH Metallica's instruments and Lars Ulrich's kit (GH Warriors of Rock, 2026-12-07):
- Mods > Import's Instruments tick for GH Metallica: the 42 guitars and basses James, Kirk and Rob play in its songs
  and four of its profiles' own (`kGhmParts`, `kGhmPresets`, made by `121_ghm_instruments/build_ghm_instruments.py`):
  174 parts WoR lacks (a part WoR has by its id stays WoR's), each look's guitar and bass by its character
  (`WtLookInstruments`). The presets carry GH Metallica's hardware colours (`colors=`, its chosen_materials) and
  fretboard inlays (`cap=`, its create-a-part layers, the images by WoR's names); the 18 images WoR lacks go into the
  pack (`kGhmImages`): 16 of GH Metallica's layer `.img` as they are, 2 base textures made `.img` from their part's
  `.tex` (`gh::TexEntryToImg`, checked on 379 of WoR's 407 pairs). `WtTemplates`: 97631405 (GH5's 14 parameters, then Gh5SkinToWor's rule), 295D9C09
  and 9893D156 (one parameter). A preset is whole when every part of the game's table it names came out.
- GH Metallica's songs' band (`kGhmSongs`, 39 songs: 37 of Metallica's, Death Magnetic's among them, by WoR's lists; Lemmy
  in Ace of Spades, King Diamond in Evil), with WoR's title and artist keys, and each member's instrument in the song
  (`guitarist_instrument`, `bassist_instrument`, `vocalist_instrument`: James sings with his guitar). Mods > Characters
  shows "Band in their songs" for GH Metallica (`imported_band_look_ghm`: off, normal, young, zombie).
- Lars Ulrich's own kit, with the characters (`WtKit`, `kGhmKit`): his `lars_drumkit` without the sticks' records
  (`gh::WtSkinWithoutRecords`), a hidden `CAS_Drums` part, and each Lars look's drummer skeleton with the kit's bones
  from GH Metallica's own (`gh::TakeKitBones`, `kit=` / `kit_skeleton=`).

The Characters section (GH Warriors of Rock):
- GH5 and Band Hero (2026-12-01, `SourceGame::kGh5` / `kBh`, `ImportGh5`): every full body WoR lacks or replaced (its
  WoR twin lacks some of the look's material names), one per mesh: GH5 21 looks, Band Hero 37 (`kGh5Looks` /
  `kBhLooks`, names and numbers of the games' scripts). Their skins are already in the GH5 layout; the GH5 -> WoR
  step has four templates more (`628704FE`, `87BAF27A`, `652E79E8`, `97631405`) and `Gh5EyeCubeMaps` (an opaque eye
  material's cube slot `DEC273CB` takes WoR's `7A3DD394`). Their own skeletons (the drummer one from
  `ZONES/global.pak`, or made from the guitar one); moving hair and clothes, the hair alone when the clothes' nodes do
  not fit before the skin's 4 KB boundary (`Gh5NodeRoom`). The names and outfits read from the player's game texts
  in the launcher's language (`ImportTexts::language`, `qs*.pak`). `SourceFiles::ReadRange` reads an archive's file
  from its place (a 500 MB `cas_pieces.pab`, from a folder or a disc image).
- `gh::Unwrap`'s LZSS starts its window filled with spaces (0x20), as the game's decoder does, not zeros: 4 of
  GH Metallica's skeletons (`global_rag_skel`) came out with some bytes different.
- GH5's and Band Hero's looks with their own large hands and heels (2026-12-02, `BodyFields`): `large_hands=0|1` and
  `diff_anim=<name>|none` from their games' `CAS_Full_Body`, written for every look (the game used its WoR like's:
  Shirley Manson, Casey and Midori without heels, Band Hero's Pandora Luna Bleue with Pandora's). GH5's left-handed
  Kurt Cobain is not imported: WoR lacks GH5's left-handed strums and he was not drawn.
- Johnny Cash's and Matt Bellamy's mic stand as WoR's (`gh::TakeLocalBones`): GH5 sets it lower and tilted for them,
  the hands' IK slaves hang from its mic, and in the band lobby their left hand reached for it.
- The count of looks switched on (2026-12-06, `game::kCharacterImportMaxLooks`, 0 = none; GH Warriors of Rock
  1,024): the section's foot counts the looks on in the packs that are on against the game's cap ("152 of 1024
  looks on"), and past it says how many the game leaves out, in red, five languages.

The Mods tab's **Import** section and the imported things' places (GHWoRRecomp 2026-12-02, Gustavo's plan; games
with `game::kCharacterImport`; the others' Mods tab opens on its first section with rows, as before):
- `Page::kModsImport`, the Mods tab's first section (`page_import.cpp`): a row per source game (GH III left out for
  now), its state, Choose…, Import or Import again, Delete, Cancel; under it a tick per kind it offers, all ticked at
  first: Characters, Instruments (GH Van Halen's guitars and basses), Venues and Highways. Import all
  ticked imports every found game, one after another (`import_queue_`). `ImportWhat`: characters and instruments
  apart (`ImportCharacters`' new argument; a pack of instruments alone, or characters without their game's guitar).
- Mods > Characters only switches looks on and off (its import buttons moved to Import); with nothing imported, a
  line and a button to Import.
- `Page::kModsInstruments` after Characters: a game's row that folds, a switch per guitar or bass under it
  (`imported_instruments_off`, `ReadImportedInstruments`); shown once some are imported.
- Mods > Stage: the imported venues of the Mods folder's packs under "Imported venues", a game's row that folds and a
  switch per venue (`imported_venues_off`, `ReadImportedVenues`); the rows above scroll with them.
- Mods > Stage: a **Brightness** row first under each game's venues (2026-12-03, Gustavo: GH Metallica's venues too
  dark): 80-200 % by 10, 100 = as converted (`kVenueBrightness`, `SourceGameInfo::venue_brightness_cvar`, the game's
  `imported_venue_brightness_<game>`; the game multiplies the venue's 3D picture by it, not the highway or the HUD).
  `fold_group` takes rows of the game's own to push first while it is open.
- Settings rows that fold (`OptionRow::fold`, as Mods > Characters' games): a chevron, a count ("13 of 13 on") and a
  switch for all, mixed while some are on; A or a click opens or closes it, its switch, Left / Right or X sets all
  (X there is not the section's reset).
- Play: an offer to import from the player's other Guitar Hero recomps found with nothing imported, a button at the
  strip's right to Import, until that section is first opened (`launcher_import_offer_seen`; the update's button
  first when there is one).

GH5's and Band Hero's **venues** (GHWoRRecomp 2026-12-02; Import's Venues tick, ticked at first):
- `venue_import.cpp` (`ImportVenues`, `ImportWhat::venues`): each venue WoR lacks (GH5 13, Band Hero 10) converted
  from the player's files into the game's pack, written as GHWoRRecomp's Python converter writes it, byte for byte (all
  23 zones, the encores' bank and the definitions checked): the scenes' records re-laid and their materials WoR's
  (`gh::Gh5MaterialToWor`), the crowd's skins WoR's own copies, the Havok collision stubbed, the zone's scripts with the
  venue's size as a checksum, the godrays at WoR's scale and its own particle definitions, the globals and scripts it
  needs that WoR lacks in a QB file of its own (with `<zone>_2D_crowd_models`), the skeletons and particle textures
  WoR's `global.pak` lacks, its LUT (and the LUTs WoR also has renamed), its lighting snapshots baked into WoR's `.snp`,
  the encores' sounds in a bank of their own (`files\data\streams\imported_encores_<game>`),
  `imported_venues_<game>.txt`. About 3 s a game.
- `venue_recipes.inc`: what the converter decides from the games' executables and debug names (which globals and
  scripts WoR lacks, a stub, the particle definitions, skeletons and textures to bring, the skins WoR has its own
  copy of, the LUT, the visualizer), written by GHWoRRecomp's `gen_recipe.py`: names and keys only.
- `qb_script.{h,cpp}`: GHWoRRecomp's QB compiler (`src/qb_script.*`), its values' codec public (`qb::DecodeValue`,
  `qb::EncodeData`).
- Import shows "13 venues" in the game's row; the notice at the end says what came ("Done in 8 s: 21 characters ·
  13 venues, switched on."); Delete names the whole pack (characters, instruments and venues); a venue in two packs
  is listed once.

GH Metallica's and GH Van Halen's **venues** (GHWoRRecomp 2026-12-05; Import's
Venues tick for both games):
- `ImportVenues` takes `SourceGame::kGhm` (10 venues) and `kGhvh` (8), written as GHWoRRecomp's Python converter
  writes them, byte for byte (all 18 zones, GH Metallica's encore bank and both games' definitions checked; GH5's and
  Band Hero's unchanged): World Tour's scenes and props in the GH5 layout first (`venue_wt.h`,
  `venue_wt_models.cpp`), WoR's crowd peds in place of the games' own, the zones' particles and light groups read as
  in their games (`imported_none`, their own definitions under `<name>_<game>`, WoR's near fade and look for the big
  additive glows), `saturation=0.6` and `tone_map=none`, GH Metallica's band encore clips in WoR's format with the mic
  chain's tracks (`venue_wt_anims.cpp`), a venue whose encore changes the stage listed twice (`encore=1`), Tushino's
  `encore_flag=LS_ENCORE_POST2`, Berlin as `z_ghvh_berlin` (Band Hero's Paris is also `z_paris`).
- WoR's crowd sounds by the venue's size (Z_Festival's, Z_PunkStage's or Z_Barbarian's `.wav`), left out of a zone
  that would not fit the game's zone heap (37,046,272 bytes: GHWoRRecomp's heap_zones with its 4 MiB more).
- The zones' scripts printed with their own game's names too, so every effect only that game names gets its fix.

GH Metallica's and GH Van Halen's **highways** (GHWoRRecomp 2026-12-02; Import's Highways tick,
ticked at first; games with the Highway gallery):
- `highway_import.cpp` (`ImportHighways`, `ImportWhat::highways` / `highway_folder`): each game's highways
  (`CAS_Highways_List`: GH Metallica 28, GH Van Halen 21, World Tour's 9 among them in both with the same pixels)
  decoded from the player's files (`highway_*.pak.xen`, a 512 x 1024 DXT1 texture each) into PNG pictures of the
  gallery's folder: "GH Metallica - Master Of Puppets.png", "GH Van Halen - Rockets.png", "GH World Tour - Goth.png",
  named by the game's own texts in the launcher's language (World Tour's by their English names, alike in both
  games). The pack lists them (`highways.txt`); deleting the pack (Import's Delete, Mods > Packs) and another import
  take its pictures out of the folder, but those another pack lists. GH5's and Band Hero's only highway is WoR's own
  (no tick). About 1.4 s, 30 MB for both games.
- `gh::DecodeTexture` and `gh::EncodePng` (`gh_formats`): the preview's texture decoder moved there from
  `highway.cpp`, shared with the import.
- The game's texts (`ReadGameTexts`) read the translated lines too, not only the `\L` names (GH Van Halen's
  "Cohetes", "Altavoces"); GH5's, Band Hero's, GH Metallica's and GH Van Halen's characters and venues came out the
  same in English and Spanish.
- Import shows "28 highways" in the game's row and in the notice at the end; Delete names them.

Songs imported from the player's discs (GHWoRRecomp 2026-12-03; the songs'
importer itself still to come):
- Their content folders are `imported-songs-<game>` in the game's `00000002` folder (`kImportedSongsPrefix`,
  `IsImportedSongsFolder`, `ImportedSongPaks`); the DLC page does not list them.
- A downloadable package whose every song (`b*_song.pak.xen`) one of them already has is turned off unless the player
  turned it on (`InstalledDlc::covered`, `LibraryDlc::covered`), with the note "Imported from your disc" (five
  languages, `dlc_covered_by_import`). A package that shares only some songs stays on: the game resolves the imported
  folders first (GHWoRRecomp's `Downloads_EnumContent` patch).

## 3.45.1

The Controls page reads Xbox One guitars' tilt through GameInput with the ReXGlue SDK 0.13 too (2026-12-07): that SDK
keeps GameInput's reader in `src/hid/sdl3` (its feat/sdk-0.13 changes 110 and 114), where `RecompLauncher.cmake` now
looks first, before the older SDKs' `src/input/sdl`. Without either the page reads those guitars as SDL gives them, as
before.

## 3.45.0

Builds with the ReXGlue SDK 0.13 too (2026-12-07, The Beatles: Rock Band's move to it): that SDK builds Dear ImGui into
its rexbase library and SDL3 as a DLL, with no `imgui` target, so `RecompLauncher.cmake` compiles ImGui's sources itself
when the SDK has no such target, and links SDL3's DLL (beside the game's executable already). Nothing else changes:
the launcher still writes the settings' names before SDK 0.13, which that SDK reads as aliases (its feat/sdk-0.13
change 141), so one launcher serves the games on either SDK.

## 3.44.0

Guitar Hero III's layout in a game whose own controller code plays it (2026-12-06, The Beatles: Rock Band and Rock
Band 2: Harmonix's joypad guitar, frets on LT, LB, RB, RT and A, a fret pressed strums, Overdrive on Back; their
`src/controller_layout.cpp`):
- `game::kHasOpenNote` (game_types.h's defaults, true): false hides the "In a song" rows' open note, for a game without
  open notes. The SDK's binding of it is left as it is.
- Three optional texts of the game's own (`GameTexts`, game.cpp), read only where the game's game.h declares them
  (`requires`): `gh3_layout_tip` and `gh3_keyboard_tip`, the help's tips for a controller's and the keyboard's Play
  style (the launcher's say "Guitar Hero III's own controller code" and name the open note), and `song_star`, the
  "In a song" row of Star Power (Rock Band's Overdrive, Beatlemania).
A game that declares none of them is as before: no change needed.

## 3.43.0

Song packages told apart by their songs (2026-12-04, The Beatles: Rock Band: testers whose DLC folder also held the
other Rock Bands' packages got their songs in the game's list, which did not play, and the game can close at its start
with the first Rock Band's):
- `DlcRule::song_origin` (game_types.h): the game reads a package whose `songs\songs.dta` gives a song this
  `game_origin` (`"beatles"`); the others are turned off as any package the rule leaves out, and the player can turn
  them on. The DLC folder's scan reads that file of each package (`ReadPackageInfo`, along its blocks: a few KB, at
  most 16 MB), the extracted packages' check (kInstall) its copy on disk. The header's title ID cannot tell: the
  community's packages for one game carry its title ID or another one (the dashboard's FFFE07D1).
- `DlcForeign::kSongsFail`: the page's note for them, "its songs are in the song list but do not play, and some close
  the game" (`dlc_foreign_songs`, in the five languages).
- The DLC page names the group of the game's own title ID after the game (`game::kName`), not after its packages'
  headers: The Beatles: Rock Band's community packages say "Rock Band 3" there, and its group looked like Rock Band 3's
  packages turned on. Every game: its own group shows its name (its official packages spelled it in several ways).
- With `song_origin`, a package whose songs the game reads is in the game's own group whatever its header's title ID:
  The Beatles: Rock Band's community packages carry 454108B1 or the dashboard's FFFE07D1 ("Rock Band 0", a group of
  its own before).
A game without `song_origin` (every other game) reads the packages as before: no change needed.

## 3.42.0

The Mods tab's **Characters** section (2026-11-30, GH Warriors of Rock: characters of the player's other Guitar Hero
games; `game::kCharacterImport`, needs `kHasModPacks`; a game without it needs no change):
- `character_import.h`: the other game's files from an installed recomp (found through the profile store: its
  launcher's `assets\`, or a development build's repository), a disc image (`iso.h`) or a game folder (its
  `default.xex`); GH III's cast converted into the game's formats (`gh_formats`, `gh_models`: GH paks and WoR's
  archives, skeletons, GH III's skins through the GH5 layout to WoR's) and written as a mod pack of its own,
  `Mods\imported-<game>` (beside it first, put in place once whole), switched on.
- `page_characters.cpp`: one list, as the DLC page's (Gustavo, 2026-12-01: the cards above the list left it too
  little room): a row per source game (found or not, imported looks, Choose…, Import, Delete with its question,
  the progress and Cancel, and the switch for all its looks, which also switches its pack on when Mods > Packs
  has it off), folded at first; opened (A), its characters, each with its looks' count and a switch for all of
  them (X), opened to a switch per look. The looks switched off are `Options::imported_off`, written as
  `imported_characters_off` (`|` between ids), which the game reads at its start.
- Play waits for an import still running; closing the launcher cancels it.
- Sources: GH III (70 looks), GH Metallica (16 looks: its "GZ" skins and "LZSS" skeletons unwrapped, the World
  Tour-era skin through the GH5 layout) and GH Van Halen (8 looks, the same World Tour-era reader: stream A's first UV
  set after the colour and the format's fourth word, GH5's SkinShaderEnvMap_Mask_VertexColor list); a title per game
  over the characters when there are two.
- A converted skeleton keeps the source game's parent for its accessory bones (Bone_ACC_*): GH Metallica's and
  GH Van Halen's hair hangs from the head (it hung from the WoR body's pelvis and followed the hips).
- `hair_cloth`: GH Metallica's and GH Van Halen's looks get moving hair, a WoR cloth file (.clt) made from each one's own skin and
  skeleton: particles from the vertices on the head's accessory chains every 2.5 cm, pinned on the scalp; edges
  to their neighbours; a wall box a free particle on the body's surface under it (the hair never goes into the
  shoulders, chest or back); each hair vertex wrapped on its 3 nearest particles. The skin gets its Control_Hair
  node and the definitions `cloth`, `cloth_coll_skeleton`, `cloth_coll_bones` (GH Warriors of Rock reads them).
  No cloth when every particle is on the scalp (nothing would move: GH Van Halen's David Lee Roth 1).
- Clothes too (`MakeHairCloth`'s `clothes`): the chains hanging from the torso (a pendant, a chain) and from the
  legs (King Diamond's coat) become the cloth's Control_Torso and Control_Leg pieces when they carry clothes (30
  vertices at least, a quarter of them at 0.5 or more on the chain; weaker ones are the body's own sway and stay
  rigid). Pinned where the vertex is mostly on the body, its blend its share on the body, its walls at its own
  level (clothes do not lie in the body at bind). A mesh moves with one piece; the skin gets a node a piece and the
  definitions a collision list a piece. The first mesh's third stream leaves room for 4 nodes (King Diamond's 3
  did not fit before the 4 KB boundary).
- GH Van Halen's guitars and basses (2026-12-01): the 71 part models of its 9 guitars and 3 basses (its four CAS
  paks) go into its pack (`WtInstrumentToGh5`: every vertex rigid on Bone_Guitar_Body, the vertex colours kept,
  WoR's instrument shaders multiply by them; a chrome record's two UV sets; `WtInstrumentTex`: each painted
  1_5_5_5 diffuse read with alpha 1, as all of WoR's), with `[instrument]` (a part: its array, id, mesh, a body's
  parts, a bridge's string placement) and `[instrument_preset]` (a whole instrument) definitions, and its looks
  play the Red Frankenstrat and the Blue Bass (`guitar=` / `bass=`); the Characters page reads only the `[character]` blocks as looks. Its 28 songs with a band as `[song]` blocks (title and artist keys, the members,
  Eddie's guitar in each: `kGhvhSongs`), read by the game's auto-assignment of characters to their songs; each
  GH Metallica and GH Van Halen look says which band it belongs to (`look=` 1, 2 or zombie: the game's own, its
  alternate, its zombie band), so the game can give a song the band in another look. Under GH Van Halen's row, a row
  of values "Band in its songs" (`SourceGameInfo::band_cvar`, `imported_band_look_ghvh`): Off, the players' own
  characters (the default), Normal or Young (its alternate band), as Settings' rows (A, then left and right; the
  arrows with the mouse; `ui::ArrowButton`, moved from page_settings.cpp), in the five languages, with a paragraph
  in the help (Y). The tables of parts and presets
  (`kGhvhParts`, `kGhvhPresets`) are names and numbers of the game's own scripts; the models come from the
  player's copy.
- `thirdparty/stb/stb_image_write.h` (v1.16) for its deflate compressor. Texts in the five languages.

## 3.41.0

The keyboard as the singer's controller (2026-11-29, Rock Band 2, Gustavo: with Vocals chosen, no guitar's frets,
strum and effects, "en voz solo necesitas un micrófono y control"; then the best layouts to emulate an Xbox 360
controller, "la actual está algo confusa"):
- While the keyboard's Instrument is Vocals (`game::kHasMicrophones`), the Keyboard page shows an Xbox 360
  controller's controls in their groups (movement, camera, buttons, D-pad), as for a game without functions of its
  own, and the key notices name them so (`BindName`); the "strum when a fret is pressed" switch is the guitar's only.
- Its keys are its own (`Options::pad_binds`, `launcher_pad_keybind_*`), written as `keybind_*` while the keyboard
  sings, the guitar's kept as `launcher_guitar_keybind_*` (as the drums' since 3.19.1): the guitar's and the drums'
  keys do not change. Before 3.41 the keyboard sang with the guitar's keys; those stay the guitar's.
- A Layout row (`kPadLayouts`, settings.cpp) fills them: Recommended (Gustavo's after trying the others: WASD or the
  arrows for the D-pad and WASD the left stick, Enter = A, Backspace = B, X / Z = X / Y, Q / E = LB / RB, 1 / 3 the
  triggers, Escape = Start, Tab = Back, no right stick),
  Windows menus (arrows = D-pad, Enter = A, Escape = B, Space = Start, Tab = Back, PageUp / PageDown = LB / RB), PCSX2's
  WASD + IJKL, RetroArch's arrows + Z/X, and Xenia's (the SDK's defaults); the first is the default and Reset applies
  it; keys changed by hand read as the player's own. Researched from the emulators' keyboard defaults and Windows'
  conventions; a help tip describes them.
- Escape can be assigned like any other key (Gustavo: "quiero que me dejes asignar ESC"), in every key set: it no
  longer cancels an assignment, which ends by itself after 6 seconds without a key (`App::kListenTimeout`) or with B on
  a controller; the Esc tip says so.
Guitar and drums as before; a game without microphones unchanged.

## 3.40.0

Saved games read as downloadable content (2026-11-28, Rock Band 2: the songs exported from the first Rock Band, each a
saved game of its title, 45410829, with its `songs` folder at the root; Gustavo's 55 of them were passed by):
- `game::kDlcSavedGames` (game_types.h's `DlcSavedGames`: title IDs and a root folder): the DLC folder's scan (kFolder)
  takes those saved-game packages (content type 1) besides the downloadable content, groups them by their game as the
  others and writes them to `content_packages.txt`, which the SDK lists as downloadable content from its change 129.
  Another save of the same game without the folder (Rock Band's `netcache`, the music store's data) is left out.
- The scan reads the folders at a package's root too (`PackageInfo::root_folders`); `root_files` stays files only.
A game without `kDlcSavedGames` (every other game) passes the folder's saved games by, as before: no change needed.

## 3.39.0

The Mods tab's highway preview without the player's pictures (2026-11-27, GH Metallica: Gustavo wanted the preview, not
the gallery):
- `kHighwayPictures` (settings.h): the Highway section's pictures (Background's Folder, Image and Random among, Dim
  bright pictures, the gallery, the options file's picture keys and `launcher_highway_recent`) only where the game reads
  them, `kHighwayGallery.folder_cvar` not null. A game that leaves the gallery's first seven fields null keeps the
  preview, drawn with its own highway, and the shape and look rows; the caption starts with the shape.
- A preview part not in `kHighwayAssets.dictionary` is looked up in the pak's other .tex dictionaries (GH Metallica's
  string is in z_in_game.tex, its gems in basic_gems.tex).
- `HighwayAssets::gem_cap_scale` (1 by default): the gem's cap drawn narrower than the gem (GH Metallica's chrome cap
  inside its cup's ring, 0.6).
Nothing changes for a game with the pictures.

## 3.38.0

The Mods tab's **Gameplay** section (2026-11-26, GH Warriors of Rock's infinite front-end and sustain drop leniency):
`Page::kModsGameplay` after Highway, `game::ToggleGroup::kModsGameplay` for its switches and rows with several values,
shown where the game has a row in it (a game without them needs no change); its name and intro in the five languages
(`group_gameplay`, `mods_intro_gameplay`), Reset with it (`ResetModsGameplay`).

## 3.37.0

Two groups of a game's own switches in the Mods tab, and the art under the other pages darker (2026-11-26, GH Warriors
of Rock's note effects and venues; Gustavo: "el gráfico de fondo en otras pantallas ... más oscura").
- `game::ToggleGroup::kModsNoteEffects`: the Highway section's last group, **Note effects** (the flames and sparks on
  the strike line), after Look. `kModsVenues`: the Stage section's **Venues in Quickplay**, after its own switches
  (the venues the game may pick at random, a switch each). Each group's title is drawn only where the game has a
  switch in it, and Reset puts them back with their section. Titles in the five languages (`group_note_effects`,
  `group_venues`). A game without them needs no change.
- The art under the pages other than Play (3.35's `App::BackgroundFaint`) at 4 % instead of 9 %, in every game: in GH
  Warriors of Rock's bright orange art the mockup's 9 % stood out against the rows.

## 3.36.0

Mod packs: the players' mods as folders of files the game reads in place of its own (2026-11-24, GH Warriors of
Rock's mod packs).

- `game::kHasModPacks` (false in `game_types.h`; a game that reads the packs, the SDK's `game_data_overlays` set by the
  game from `enabled.txt` when it starts, sets it in its game.h): the Mods tab's last section, **Packs**
  (`Page::kModsPacks`, `mod_packs.h`, `page_mod_packs.cpp`). A pack is a folder of `Mods\` in the game's user data
  folder (`ModsFolder`, beside `Highways`; made when a first pack is added): its `mod.toml` (`format = 1`, `id`,
  `name`, `version`, `author`, `description`, `title_id`; optional `name_<language>` and `description_<language>`, the
  launcher's keys `en`, `de`, `fr`, `es`, `it`), and `files\` (whole files at the game data's paths), `patches\` (the
  same paths with `.delta`) or both. Without a Mods folder nothing is read and nothing logged.
- The section: the Mods folder's card (its path, how many packs and how many on; **Add mod…**, a file dialog for a
  pack's `.zip` or its `mod.toml`, and the folder in Explorer; a zip or a folder dropped on the window is added too),
  then a row for each pack: its name, version and author, its description as the second line, and its switch. The
  second line says the pack's state instead when there is one: to be prepared (and how much it writes), its
  preparation's progress (with a bar; A cancels it), made for other game files (the first file that is not the
  player's), made for another game, broken (no readable `mod.toml`, a newer format, no files, a patch that is none or
  whose result would be over 16 GiB, a folder whose name starts with `#`), "cannot be read right now" (a `mod.toml`
  another program holds: left as it was), or "replaces files that <pack> also replaces" when two packs on hold the same
  file. At the foot: mods never change the game's files, they apply when the game starts, and online they may not work
  with players who lack them. Y: what a pack is, how one is added and prepared, the load order. Its hints: Turn on or
  off, Cancel, More info. The rows wait while the folder is read again or a pack is added.
- A pack's **Delete** (its row, or X; the confirmation's card first): its folder renamed to `Mods\.removing <folder>` (refused while
  a file of it is open), out of `enabled.txt`, then deleted without following a link inside it; the list read again.
- Adding (`AddModPack`, on a thread, never throwing): the zip (the updater's reader: the whole archive in memory, no
  ZIP64) or the folder with its `mod.toml` at its top or one folder down, installed as `Mods\<id>\` through
  `Mods\.adding <id>\`. Every name of the zip is checked first (valid UTF-8, relative, a name Windows takes in each
  part: no device name, no trailing dot or space); the id too, and it cannot be `enabled.txt`. A folder of that name
  with another pack (or none) is left as it is; the same pack is replaced once the player says so (the version
  installed and the new one). A `.7z` or `.rar` gets a line saying a `.zip` or a folder is needed.
- Preparing (`ModPackPreparation`, on a thread, never throwing; `ApplyModPatch`): each patch applied to the player's
  own file, the base checked (size and SHA-256) before anything is written, the result streamed to `<file>.part<pid>`
  in `files\` and renamed once its SHA-256 is the patch's; cancelled between files and within one, leaving no file. It
  starts by deleting the `*.part<digits>` an earlier one left (never mounted), and never writes through a link (a
  `files` folder, a folder on the way or a result that is one, or a result outside the pack's folder). The free space
  is asked first; sums from the headers saturate. `prepared.txt` beside `files\` records what was made (the patch's
  size and time, the result's size and SHA-256) and the bases found to differ: a pack prepared is not read again at
  every start, an updated one is prepared again. A pack switched on with patches is prepared first and switched on when
  that ends; a patch refused leaves the results before it, and the pack off.
- `Mods\enabled.txt`: the packs on, a folder a line in the order of their names (a later one's file wins), written
  whole (a failed write puts the switch back and says so); the launcher's switches are read back from it. A pack
  listed that cannot be mounted as it is (to be prepared, made for other files or another game, broken, gone) is
  taken out of it when the folder is read (when the launcher opens and after each change), with a line saying so.
- `GameDataRoot` (install.h): the game files the game reads, a `--game_data_root` on the launcher's command line
  (which Play passes on) or `GameFilesFolder`; the patches' base. `GameFilesFolder` is unchanged.
- SHA-256 with Windows' CNG (bcrypt, already linked for the updater); no new dependency.
- Texts in the five languages: the section's name (Packs, Pakete, Packs, Paquetes, Pacchetti), its intro, the card,
  the rows' states, the replace question, the note and the help.

## 3.35.1

The first run's Quit works again (2026-11-25, Gustavo, GH Aerosmith's installer): since 3.22.0 Quit asks first
(`App::AskQuit`, a confirmation), but the install screens and "Compiling shaders" returned before the frame drew the
confirmation (`App::ConfirmWindow`), so the dialog never showed and the launcher waited for it, its footer showing the
dialog's keys; Donate's question before the browser did the same there. Both screens now draw it after themselves. No
game needs a change.

## 3.35.0

The art under the pages other than Play, as Gustavo's mockups draw it (2026-11-25, his GH Aerosmith mockup's "arte
atenuado en otras páginas", for every game, his word): the whole art, covering the window and cropped around
`kArtFocusX` / `kArtFocusY` as on Play, at 9 % over the window's color (`App::BackgroundFaint`, the mockups' "opacity:
.09"), no longer a corner of it at half its size (`App::BackgroundCorner`). `ui::DrawArt` gains an alpha (1 by default);
`ui::DrawArtPart` is gone. `game::kArtCorner` and `kArtCornerRise` are read no more, kept so that a game.h that sets
them (GH Metallica's) still builds: no game needs a change.

## 3.34.0

The Mods tab's highway preview reads Guitar Hero III's files (2026-11-24, Guitar Hero: Aerosmith's highway pictures):
- A pak that is one raw deflate stream (Guitar Hero III's engine), not CHNK chunks, is inflated whole, and its
  `.pab.xen` beside it is read after it (the pak's entries reach into it as if the two were one file).
- `game::HighwayAssets` gains `lane_gems` and `lane_collars` (five keys each, green to orange; nullptr by default):
  a game whose notes and strike line rings are a texture per lane draws them as they are, not GH5's grey layers
  tinted by the lane. The layers' keys may then be 0.
No game needs a change to build.

## 3.33.2

The keyboard's own functions for a game with `game::kGuitarControlsApart` (2026-11-24, Guitar Hero: Aerosmith): its
keyboard plays as a guitar in the menus (green selects, red goes back) and on the game's controller layout in a song
(the SDK's `keyboard_guitar_layout = "gh3"` for a keyboard the game is told is a gamepad, rexglue-sdk change 126), so
the Keyboard page names its keys with `game::GameKeyboardControlsFor` (new; game.cpp defines it with
`kGuitarControlsApart`), no longer with the controller's `GameControlsFor` (the frets on the triggers, the bumpers and
A). Only GH Aerosmith sets `kGuitarControlsApart`: no other game needs a change to build.

## 3.33.1

3.31.1 (GH5's, made on a branch beside 3.31.0) merged into 3.33: the Mods tab's highway preview reads the highway's
texture from another pak where a game keeps it apart from the gems (2026-11-18, GH5's port of GH Warriors of Rock's
mods): `game::HighwayAssets` gains `highway_pak` and `highway_dictionary` (nullptr / 0 by default: the highway from
`pak` and `dictionary`, as before). GH5 keeps its highway, `Highway_Judy_fm_01`, in
`data/compressed/ZONES/global.pak.xen`'s `judy_1_highway.tex` and the gems in `z_in_game.pak.xen`'s `basic_gems.tex`. No
game needs a change to build.

## 3.33.0

The keyboard plays on Guitar Hero III's controller layout too (2026-11-23, GH Warriors of Rock; the SDK's change 125,
`keyboard_guitar_layout`).

- With `game::kHasGh3PadLayout`, the Keyboard page has a **Play style** row while the keyboard plays guitar (not drums,
  not the vocals): Controller · GH III (the default) or Guitar · Xbox 360, the same values as a controller's.
  `Options::gh3_keyboard`, written as `keyboard_guitar_layout = "gh3"` or `"guitar"`; read as GH III unless the file
  says "guitar". Reset to defaults puts it back on GH III.
- On GH III the strum switch (`mnk_tap_target`) is hidden, as a controller's on its page; the help says what the
  layout does (`help_tip_gh3_keyboard`, five languages).

Nothing changes for a game without `kHasGh3PadLayout`. A game with it (GH5 too) gets the row when it moves to this
version; the keyboard plays on the layout only with an SDK that has `keyboard_guitar_layout` (rexglue-sdk change 125)
and the game's hooks that ask `PlaysGh3Layout` (an older SDK logs the line as an unknown setting and ignores it).

## 3.32.0

A switch under a row with several values (2026-11-19, GH Warriors of Rock's notes' speed with the highway perspective).

- `Toggle::needs` may name a row with several values (`kChoices`) of the same group: the switch is drawn right under
  that row, indented, and locked with its value while the row is at its default, its hint then "Only when <row> is not
  <default>" (`needs_other_value`, five languages). A switch that needs another switch is drawn as before.
- The Highway section's preview: `HighwayGallery::keep_speed_cvar` (null by default) names a switch that keeps the
  notes' speed at the strike line whatever the perspective; while it is on, the preview's notes take the time the game
  gives them (the time on the highway times the perspective's speed at the strike line: 0.78 at 75 %, 1.51 at 150 %).

Nothing changes for a game that does not use them.

## 3.31.0

GH Warriors of Rock's ambient occlusion, texture detail, speakers and frame rates above 240 (2026-11-18).

Settings > Graphics' Image group gains two rows, each behind a flag of `game_types.h` (off by default, so a game's
`game.h` turns it on), locked to their first value with Xenos:
- **Ambient occlusion** (`game::kAmbientOcclusion`): Original, Low, Medium, High, Ultra, written as NativeXRenderer's
  `native_x_renderer_ao` (`off`, `low`, `medium`, `high`, `ultra`). Original leaves the game's own.
- **Texture detail** (`game::kTextureDetail`): Normal, Sharper, Sharpest, written as
  `native_x_renderer_texture_lod_bias` (0, -0.5, -1): the main 3D view's textures half a mip level or a whole one
  sharper.
- **Extra texture detail** (under Upscaling, with DLSS or FSR 3.1; `game::kTextureDetail`): Off, On, written as
  `native_x_renderer_upscaler_lod_bias` (0, -1), the upscalers' vendors' one more level.

Settings > Audio's Channels row offers 5.1 where the game has `game::kSpeakerChoice` (the SDK's
`audio_speaker_config_from_output`, which the game sets): Automatic, 5.1, Stereo, Mono, written as `audio_channels`
auto, surround, stereo, mono (a game that keeps its timing whatever it is told, as GH Warriors of Rock's
`ghwor_dolby_timing`, says so in the row's help).

Frame rates above the monitor's: the Frame rate row offers every rate of `game::kFrameRates` whatever the monitor
(before, only with `launcher_any_frame_rate`), and a rate with `fps` 0 is "Unlimited". With V-Sync on a rate above the
monitor's runs at the monitor's (the game's side; Gustavo: "V-Sync manda"), as the row says; above 240 the row says it
is experimental.

Texts in the five languages; the Low / Medium / High labels are the sharpness row's.

## 3.30.1

The Highway section's folder and preview (2026-11-17, Gustavo's look at 3.30.0).

- **Folder** opens a list under its value, as the selectors' (A or a click; B, Esc or a click outside closes it):
  **Open in Explorer** (the folder made first when it does not exist yet) or **Change folder...** (the folder dialog).
  Its footer hint "Open or change"; its help says so.
- The preview:
  - the highway's picture no longer zigzags: each strip was a trapezoid drawn as two triangles, which bent the picture
    along their diagonal; each is now 16 narrow pieces;
  - the strike line's rings sit on the line, and the notes on their place: each sprite is placed by its visible part
    (the game's sprites leave room around theirs; a gem's three layers share theirs). `highway::Texture` gains
    `content_min` / `content_max`.

## 3.30.0

Mods as a tab of its own, Updates in Settings, and the note highway's gallery and preview (2026-11-17, Gustavo's
"mods-galeria" mockup; GH Warriors of Rock's highway pictures).

- The header's tabs: **Play · DLC · Achievements · Mods · Controls · Settings**. Mods leaves Settings: its sections
  **Highway, Stage, Sound, Tools** (`Page::kModsHighway` to `kModsTools`), each with its intro, its Reset and the note
  "Mods change the game itself. Some are experimental."; a section without rows in a game is left out (Tools always:
  the Debug keys). The Updates tab becomes Settings' last category, **Updates**: the version with the launcher's and
  the last check, a card with the state and its button (Update, Check again), Check when the launcher opens, Get beta
  versions, and Release notes (A or Y: the info sheet, 600 dp, with every version's notes and the full history link).
- Play: a new version is a button of its own at the strip's right ("Update 1.0.0-beta.3 →", Y too), which opens
  Settings > Updates; the strip no longer says "All up to date".
- `game::kHighwayPreview` (game.h): the Highway section's gallery and preview, with `game::kHighwayGallery` (the
  game's cvars: the pictures' folder, the picture, Random among, the favorites, the darkenings; the default folder's
  name in the game's user data folder; the choices the preview follows) and `game::kHighwayAssets` (the game's pak,
  its texture dictionary and the textures' keys, the highway's shape). Its rows:
  - Background: **Folder** (A: a folder dialog; the default `Highways` in the game's user data folder, written
    whole), **Image** (A: the gallery; its line counts the pictures and favorites), **Random among** (All,
    Favorites);
  - Look, after the game's choices: **Dim bright pictures** (Off, Automatic, 90-40 %).
- The preview (highway.cpp): the installed game's own textures, read from its pak (CHNK chunks of raw deflate), its
  `.tex` dictionary (Xenos fetch constants; mip 0 untiled, DXT1/3/5, 8888, 8_8, swizzled) on a thread, and drawn
  animated with the game's projection (rows linear in time, the length and perspective as the game changes them, the
  scale at the strike line): the highway with the picture (stretched; darkened, black with the dark style, the
  opacity's venue behind), its strings, sidebars, beat lines, the strike line's rings and notes with a sustain. No file
  of the game ships with the launcher. Without the game's files it says so.
- The gallery (over the preview, a popup): All (Original, Random, the folder's pictures by name), Favorites (Random
  among them, the favorites) and Recent (the last 12 used, `launcher_highway_recent`), on LB / RB or the chips; a tall
  preview of the tile in focus (Random: each picture of its pool for 3 s); A or a click uses it, X marks a favorite
  (a star), Y gives it its own darkening (as every picture's, Off, Automatic, 90-40 %: a half disc), B closes it
  unchanged. Thumbnails decoded on a thread (WIC, `LoadStretchedPicture`); a file that cannot be read has a red
  border and cannot be used; a TGA (which the game reads and Windows does not) shows no thumbnail. The line under
  them: the name, the file's size, favorite, the darkening. Five footer hints there.
- `game::Choice::needs`: a row under a switch, locked with its value while it is off (GH Warriors of Rock: the miss
  volume under "Lower the track on a miss").
- `ToggleGroup::kModsHighwayLook`: the Highway section's "Look" group.
- Texts (five languages): the Mods sections' intros and note, Updates' intro, the Highway rows, the preview, the
  gallery, its hints, Updates' card and Play's button.
- A game moving to 3.30.0 sets `kHighwayPreview = false` (and an empty `kHighwayGallery` / `kHighwayAssets`) unless
  it has the highway's pictures.

## 3.29.0

Rows of the game's own with several values, and the Mods category's Highway and Stage groups (2026-11-17, GH Warriors
of Rock's mods: the note highway's scale, length and style, the crowd).

- `game::Choice` (game_types.h) and `game::kChoices` (each game's game.h): a row of the game's own with several
  values. It is a cvar written as one of its `values` (a number, or with `quoted` a string in quotes). Its fields:
  - `default_value`, one of those values;
  - a `group` (`ToggleGroup`); in a group the rows come after its switches;
  - a `suffix` for the values shown as they are (" %").
  
  Its title, hint and help are `GameTexts::choices` and `choice_help`; its values' names are
  `GameTexts::choice_values` (null: the value and the suffix). The options file is read as text, or as the same
  number for an unquoted value; a value that is none of them reads as the default. The category's Reset sets the
  defaults back. `Options::choices` holds each row's index (`DefaultChoices()`).
- `game::ToggleGroup` gains `kModsHighway` and `kModsStage`: Mods' new first groups "Highway" and "Stage", before Sound
  and Tools. Reset mods covers them.
- Texts (five languages): `group_highway` (Highway, Notenbahn, Piste de notes, Highway, Pista delle note),
  `group_stage` (Stage, Bühne, Scène, Escenario, Palco).
- A game moving to 3.29.0 must add to its game.h:
  - `kChoices`, empty unless it has such rows: `inline constexpr std::array<Choice, 0> kChoices{};`;
  - in `GameTexts`: `choices`, `choice_help` and `choice_values`, as GH Warriors of Rock's.

## 3.28.0

The Settings tab reordered by intention (2026-11-17, Gustavo's "propuesta A v2"; the other tabs unchanged).

- Its categories: **Display, Graphics, Effects, Audio, Game, Mods, Online** (were Game, Video, Graphics, Audio,
  Online). The tab opens on Display. Effects only where the game has screen effects to turn off; Online only with
  `game::kHasOnline`.
  - **Display**: "Screen" (Monitor, Display mode, Resolution under it, Image format) and "Smoothness" (Frame rate,
    V-Sync, then the game's `kSmoothness` switches).
  - **Graphics**: "Renderer" (Renderer, Graphics API under it with Xenos, Graphics card); with NativeXRenderer
    "Upscaling" (Upscaling, then under it Quality, DLSS model, Internal resolution, Lower resolution for and the game's
    `kUpscaling` switches) and "Image" (Antialiasing, Sharpness, Anisotropic filtering, Shadow quality). With Xenos, a
    notice under Graphics card says what only NativeXRenderer has, and "Image" holds the internal resolution (the
    scale), the game's MSAA, Anisotropic filtering and Shadow quality. "Graphics API: ..." is no longer written at the
    intro's right.
  - **Effects**: the game's screen effects (`kScreenEffects`), a switch that needs another under it.
  - **Game**: "Language" (the launcher's, the game's), "Starting the game" (`kStart`), "Other" (`kGame`).
  - **Mods**: "Sound" (`kModsSound`) and "Tools" (`kModsTools`, then the SDK's Debug keys, moved from Game).
- The look: rows of 48 dp (were 60), the focused one 86 dp with 4 dp around it and 14 dp corners; its title 19 dp,
  its line of help 15 dp. Group titles in Oswald 18 dp with a line under them. A row that depends on the one above is
  indented under it (its text 46 dp in, its focus 38 dp in) with a line at its left. The categories in Oswald 26 dp,
  46 dp apart, from 112 dp; the title at 12 dp; the intro 17 dp at 28 dp; the Controls note and the foot's note 15 dp.
- `game::ToggleGroup` gains `kStart`, `kSmoothness`, `kUpscaling`, `kModsSound` and `kModsTools`; `kGame` is now the
  Game category's "Other" group, so a game that has not moved its switches keeps them in Game. A switch's
  `game::ToggleShown` (new, after `needs`) shows it always, while something enlarges the 3D scene (FSR 3.1, DLSS, their
  antialiasing alone, or `SceneFraction`), or while DLSS upscales (not DLAA); hidden, it keeps its value.
- `Page::kVideo` is `Page::kDisplay`; `Page::kEffects` and `Page::kMods` are new; `IsSettingsPage()`. Each category has
  its Reset: `ResetDisplay` (was `ResetVideo`, now with the frame rate and V-Sync), `ResetGraphics` (with the upscaling,
  the internal resolution and, new, Lower resolution for), `ResetEffects`, `ResetGame`, `ResetMods`.
- `SceneFraction()` and `SceneUpscaled()` in settings.h (`SaveOptions` writes `native_x_renderer_scene_scale` from the
  first).
- Not in it yet, from the proposal: a quality preset (Performance / Balanced / Quality / Custom, its values to define),
  and the Mods that do not exist (the highway's scale and style, the crowd, the whammy's sound, the track's volume on a
  miss).
- Texts (five languages):
  - renamed: `nav_video` -> `nav_display`, `settings_intro_video` -> `settings_intro_display`;
  - new: `nav_effects`, `nav_mods`, `settings_intro_effects`, `settings_intro_mods`, `group_screen`,
    `group_smoothness`, `group_image`, `group_language`, `group_start`, `group_game_other`, `group_sound`,
    `group_tools`, `xenos_notice`, `xenos_notice_dlss`, `xenos_notice_msaa`;
  - changed: `settings_intro_display`, `settings_intro_graphics`, `settings_intro_game`, `renderer_xenos_sub` ("Try it
    if the game looks wrong."), `antialiasing_hint` and `antialiasing_by_upscaler` (no "Video"),
    `frame_generation_help` and `frame_generation_needs_rate` (the frame rate is in Display), `done_text`;
  - removed: `screen_effects` (the Effects category has no title over its switches).
- A game moving to 3.28: give its switches their groups in game.h (the intro videos `kStart`, a debug menu
  `kModsTools`), and check that its own texts and README name the new places.

## 3.27.0

Resolutions below the game's own (2026-11-17), for a game that sets `game::kLowResolutions`; nothing changes for a
game without it. Needs NativeXRenderer's D174 (`native_x_renderer_scene_scale`) and D175
(`native_x_renderer_resolution_scale` below 1). With an older NativeXRenderer the game ignores the first key and draws
at least its own lines.

- Settings > Video > **Internal resolution** also offers 540, 480 and 360 lines, below the screen's.
- FSR 1's and NIS's **Quality** offers its five steps below the game's 720 lines too. On a 1080p screen: Ultra Quality
  831 lines, Quality 720, Balanced 635, Performance 540, Ultra Performance 360. Each step shows its size.
- **Lower resolution for**, a new row after Internal resolution, chooses what a lower internal resolution or FSR 1 /
  NIS lowers. It is shown with NativeXRenderer, without FSR 3.1 or DLSS, in a game whose views NativeXRenderer finds
  (`game::kHasDlaa`).
  - **The 3D scene only** (recommended). The scene is drawn smaller and enlarged before the HUD and the game's effects,
    which stay at the screen's resolution, as FSR 3.1 and DLSS do. Written as `native_x_renderer_scene_scale` (the
    scene's fraction of the screen's lines; FSR 1 / NIS: 1 / the step's ratio) with
    `native_x_renderer_resolution_scale = 0`. The internal resolution's row says "The 3D scene only" under it. Without
    FSR 1 or NIS the image is enlarged bilinearly, sharpened by AMD CAS when a sharpness is chosen.
  - **The whole image**, the lightest. Everything is drawn smaller, the HUD and the text too. Written as
    `native_x_renderer_resolution_scale` below 1, as before 3.27 above it.
  - Kept as `launcher_lower_resolution` (`scene` or `image`), with `launcher_internal_height`, the height chosen for
    the scene without FSR 1 or NIS (the internal resolution is the screen's then).
- `SceneLowerable()`, `LowersScene()`, `kLowestHeight` (360), `kLowestSpatialHeight` (180; NativeXRenderer's D175 takes
  a quarter of the game's lines) in settings.h. `NativeRenderSize` lets a chosen height go below the game's.
- Texts (five languages):
  - new: `lower_for`, `lower_for_hint`, `lower_for_help`, `lower_scene`, `lower_scene_sub`, `lower_image`,
    `lower_image_sub`, `scaling_help_low`, `quality_help_low`;
  - changed: `internal_scene_help` no longer names FSR 3.1 and DLSS.

## 3.26.0

DLSS's Transformer K model in every mode (2026-11-16), for a game that sets `game::kHasDlssModel` (nothing changes for
a game without it). Relies on NativeXRenderer's D156, the one 3.24.0 already needs: `native_x_renderer_dlss_model`
also takes a render preset's letter, A to Z, for every mode.

- Settings > Video > **DLSS model** has three choices: Transformer (recommended, as before), **Transformer K** and CNN.
  Transformer K is NVIDIA's first Transformer model (render preset K) in every mode, written as
  `native_x_renderer_dlss_model = "k"` and read back from `k` or `K`. Transformer, NVIDIA's own choice (preset 0), is K
  for DLAA, Quality and Balanced but the heavier M for Performance and L for Ultra Performance: K is lighter there and
  the same elsewhere, which helps older cards. Another letter or an unknown name still reads as Transformer, and
  Video's Reset still sets Transformer.
- The options file's comment above the key lists `k`.
- Texts: `dlss_model_transformer_k_sub` (five languages). `dlss_model_help` describes the new choice, and it and
  `dlss_model_transformer_sub` speak of NVIDIA's current models, one for each mode.

## 3.25.0

The volume up to 200 % (2026-11-15), for games that sound quiet. Needs the SDK's change 117 (`audio_volume` clamped to
0-200): with an older SDK the game takes anything above 100 as 100.

- Settings > Audio > **Volume** from 0 to 200 % in steps of 10 (21 values; it was 0 to 100). Written as
  `audio_volume`, read and written clamped to 0-200 (`settings.cpp`). The default stays 100 %.
- Above 100 % it is a gain above the game's own, with no limiter: the loudest moments can distort. The help says so
  (`audio_volume_help`, five languages).

## 3.24.0

DLSS's model for a game that sets `game::kHasDlssModel` (2026-11-12; false by default, nothing changes for a game that
leaves it out). Needs NativeXRenderer's D156 (`native_x_renderer_dlss_model`): with an older NativeXRenderer the game
ignores the key.

- Settings > Video > **DLSS model**, right after Quality while NVIDIA DLSS is the upscaler: Transformer (recommended:
  NVIDIA's own model for each mode, render preset 0) or CNN (the earlier one, preset F, which DLSS 310.9 takes),
  written as `native_x_renderer_dlss_model = "transformer"` or `"cnn"` whatever the upscaler (NativeXRenderer
  reads it with DLSS only). Video's Reset sets Transformer.
- Per game: `kHasDlssModel` in a game's `game.h`. Optional, as `kArtTitleSize`: false by default
  (`game_types.h`), so a game without it shows no row and its options file gains no key.
- Texts: `dlss_model`, `dlss_model_help`, `dlss_model_transformer_sub`, `dlss_model_cnn_sub` (five languages).

## 3.23.1

- A game without drums builds again (Kameo, the first since 3.19.1 to move): `game::kHasDrums`, the drum keys
  (`kDrumKeyboardDefaults`, `...FourLanes`) and `GameDrumControlsFor` have defaults in `game_types.h`'s
  `launcher::game::defaults` (no drums, empty lists), as the profile's other optional settings. A game.h that defines
  them, as every Guitar Hero's does, hides them: nothing changes there (GH Warriors of Rock's launcher built with it).

## 3.23.0

Gustavo's request of 2026-11-14 (a player's PDP Riffmaster for Xbox, seen by none of the games):

- **Xbox One guitars** (GIP instruments, neither XInput nor HID: the PDP Riffmaster and Jaguar, the Mad Catz
  Stratocaster, the CRKD / RedOctane Stage Tour guitar). SDL reads them through Microsoft GameInput's raw reports once
  the SDK builds it against GameInput's API 3 (the SDK's change 110, which this version needs for the rest; with an
  older SDK the launcher builds and behaves as 3.22.0). The Controls page reads their tilt as the game does, their
  GameInput report's byte (SDL gives it only as the right shoulder, and their pickup selector as the right stick's Y):
  the tilt's meter, and its calibration, which finds it as the source `gip`. Through `gameinput_instruments.cpp` of
  the SDK, compiled in here.
- **Microsoft GameInput missing** (`game::kHasWhammy` games): the Controls page lists "Xbox One guitars · GameInput
  missing · Install" last among the devices, when `GameInputRedist.msi` is beside the launcher (a release
  ships it). Pressed, it asks first, then runs the installer (`msiexec /passive`; Windows asks for an administrator's
  consent) and, when it ends, starts the gamepad subsystem again so that SDL finds GameInput; the row goes. A failure
  stays on the row ("did not install · Try again"). The log says at the start whether GameInput 3 answers.
- **GameInput's raw reports only with an Xbox One instrument connected** (the SDK's change 114): before each start of
  SDL's gamepads, `ChooseGameInputReports` counts the Xbox One guitars and drum kits GameInput sees
  (`CountRawInstruments`) and sets SDL_HINT_JOYSTICK_GAMEINPUT_RAW. With the reports on, SDL's GameInput driver also
  took Xbox 360 instruments: a wired X-plorer came as a gamepad, a wireless guitar twice. One connected later shows from
  the next start of the launcher.
- **GameInput's twins left out.** With GameInput's raw reports on, SDL also lists a plain controller a second time,
  through GameInput (its GUID's driver byte 'g'): the Controls page showed it twice. `Gamepads()` (controllers.h) is
  SDL's list less those that are not an instrument, everywhere the launcher lists the controllers; the log's
  controllers line marks them "GameInput's twin: left out". The SDK's change 110 does the same for the game.
- **Guitar Hero III's controller layout** (`game::kHasGh3PadLayout`, the SDK's change 112, `gamepad_guitar_layout`;
  Gustavo's request for GH Warriors of Rock, on by default there). A selector "Play style" on each controller playing
  guitar, its own (the SDK's `gamepad_device_guitar_layout`, its change 115; an entry only where it is not every
  controller's, `gamepad_guitar_layout`): "Controller · GH III" or "Guitar · Xbox 360" (a guitar through an adapter
  that Windows sees as a controller plays as before, while a DualSense plays as in GH III). As a controller, in a
  song the game plays it with Guitar Hero III's own controller code (the game's
  hooks), its frets on LT, LB, RB, RT and A, the open note on B, no strum (pressing a fret plays, releasing one never
  does), Star Power on the D-pad or Back, the whammy bar on either stick; the menus as they are. While on, the strum
  switch and the whammy bar's and the tilt's rows go (nothing to strum, no tilt; a calibration would make the SDK take
  the controller for a guitar), and its rows are two groups (Gustavo: an orange fret on Triangle must not move the
  menus' Accept). **In a song**: the five frets, the open note, Star Power and the whammy bar, each with two chips,
  any of the controller's buttons, triggers, D-pad directions or sticks (the SDK's `gamepad_song_binds`, its change
  113; GH III's own by default: Star Power on Back and the D-pad, the bar on the left and the right stick). An input
  given to one chip leaves any other (the D-pad's chip goes when one of its directions is taken); X, Delete or a right
  click clears one; a whammy bar on a button is all or nothing in the game. **Navigation**: the Xbox 360 controls of
  the menus and the pause menu, the controller's `gamepad_device_remap` as before. Reset puts both groups and the
  play style back. As a guitar:
  "guitar", as before. Texts in five languages, and a tip in the controller's help.
- **A selector opens a list** (Gustavo: "deberían desplegar una lista y poder seleccionar una opción"): Instrument,
  Drum kit and Play style. A or a click on the row opens its values under the chip (over it when the page ends first),
  the current one checked and focused; up and down move, A or a click picks, B, Escape or a click outside closes it
  unchanged (`SelectorRow` takes the values and the current index and answers the one picked; `ChoiceList`, drawn last
  on the Controls page). Before, A started a change stepped with left and right, and a click stepped to the next value.
- **Play from the first run's last step** (a player who already had a profile, e.g. from another game: GH Warriors of
  Rock's first two-PC test). Its Play left the first run on, and its screen was drawn before "Compiling shaders", which
  never showed; the preparation's poll, there only, never ran either. Play pressed again started a second compile and
  waited for the first on the main thread (8.5 s without answering, a watchdog dump); the game started at a later
  Play, and once more, unasked, when "Review settings" ended the first run. Now Play ends the first run, "Compiling
  shaders" comes before the install's screens, and a Play during a preparation waits for it. The busy line names
  "compiling shaders".

## 3.22.0

Gustavo's requests of 2026-11-14 (GH Metallica first; the other games move later):

- **Betas from the launcher.** Updates has a second switch, "Get beta versions" (`launcher_beta_updates`, off): with
  it, the newest release offered may be a GitHub pre-release; without it, only published ones, as before (a player on a
  beta stays on it until a newer final version). The check keeps the pre-releases (drafts still left out), so an
  installed beta now shows its own notes (they were left empty: "Check for updates to see the notes"). Versions with a
  suffix compare as Semantic Versioning says: `1.0.0-beta.2` < `1.0.0-beta.10` < `1.0.0-rc.1` < `1.0.0` (before, two
  betas of one version compared equal, and beta.2 was never offered over beta.1). Checked with `--launcher_update_url`
  on a local list: off, up to date with beta.1's notes; on, beta.10 offered with beta.10's and beta.2's notes.
- **Settings' rows as an accordion with the mouse.** The row under the mouse opens after resting on it 80 ms (crossing
  the list opens nothing): it grows over 200 ms, eased in and out, while the open one closes at the same pace, so the
  rows under the mouse stay where they are. Its line of help fades in under the label, the value's two looks (the
  small row's, the big row's between its arrows) crossfade; it stays open when the mouse leaves the rows. The
  controller and the keyboard are as before (the focus's row is the big one; a move or A gives the choice back to
  them). Windows' animation effects off: no animation.
- **A click changes a value only on its control.** In Settings and Updates a switch flips on a click on it, a value
  steps with its arrows; a click elsewhere on the row only opens it. Rows that open something (a list, a sheet) open
  from anywhere on them. The controller's A is unchanged.
- **Asked first** (`App::AskConfirm`, a card over a veil, Cancel with B, Escape or a click outside it; the action with
  A): a page opening in the browser (Donate, Updates' full history) names its address, and quitting the launcher (B or
  Escape on Play, the Quit buttons on Play and the first run's welcome) asks "Quit the launcher?". Not asked: the
  window's own close button, Alt+F4 and Windows shutting down.

## 3.21.3

The DLC tab emptied itself (2026-11-14, Gustavo with GH Metallica 1.0.0-beta.1: the DLC folder chosen, then "Remove
copies"; the log: "DLC folder: , 0 packages" right after the copies were deleted, though `dlc_library.txt` still named the
folder). `GameUserDataFolder` wrote and deleted `userdata\.write_test` at every call to see whether the folder can be
written, and the DLC page reads its two lists on two threads at once (after the copies are deleted, and when the
launcher opens): now and then one found the other deleting the file, took the folder for read-only and looked in
Documents, where there is no DLC folder setting, so the tab listed nothing and the game's `content_packages.txt` was
deleted (a Play then would start the game without the folder's DLC). Measured with the old test on two threads: 13
failures in 2,000 calls each, none on one. Now decided once per folder, under a lock, with a file of the launcher's own
(`.launcher_write_test_<process>`; the game's own test uses `.write_test`).

## 3.21.2

`game::kGuitarControlsApart` (2026-11-13; false by default, nothing changes for a game that leaves it out): for a game
whose controllers play on a layout of their own. GH Aerosmith (Guitar Hero III's engine) plays a plain controller with
the frets on LT, LB, RB, RT and A and no strum, and a guitar on its frets (A, B, Y, X, LB): a real guitar's page then
names its controls with the game's `GameGuitarControlsFor`, a controller's and the keyboard's with `GameControlsFor`.

## 3.21.1

`game::kHasFourLaneDrums` (2026-11-13; true by default, nothing changes for a game that leaves it out): false for a game
whose drums are five lanes only. The Drum kit row (five or four lanes) is then not shown on a controller's page nor the
keyboard's, and a kit's `:1` flag left in the options file reads as five lanes. Added for Guitar Hero 5's engine, which
then turned out to have the four-lane highway too (GH5, Band Hero and Warriors of Rock: a drum kit's type 11 kept
unless its capability flags have bit 0, and `UseFourLaneHighway`, as GH Metallica's): no game sets it false yet.

## 3.21.0

Settings > Online through Steam only (2026-11-13, Gustavo's choice after the first game between two homes): playing by
address waits until online play has been tried more widely.

- `game::kOnlineByAddress` (false by default): with it false, Settings > Online shows Online play and Through Steam
  only. Connection (Host / Join a friend), the friend's address, Your address, Internet and Port are not shown, and
  the Steam row is locked: on while online play is on (locked off with `steam_api64.dll` missing, as before). The
  options file gets `online_steam` = `online_play`, an empty `online_host` and `online_upnp = false` (no port asked of
  the router). Online play's hint and help, the Steam row's and the category's line speak of Steam friends (texts in
  the five languages). The friend's address typed before is kept in `launcher_online_address`.
- A game that sets `kOnlineByAddress` true gets 3.20's page.

## 3.20.0

Settings > Online (2026-11-13, on the `online` branch with the SDK's online play, changes 89-97): online play between
friends, experimental, for a game that sets `game::kHasOnline` (Guitar Hero: Metallica). Nothing changes for the
others.

- A fifth Settings category, Online (`Page::kOnline`, under the Settings tab), after Audio. Its rows: Online play
  (`online_play`, a switch marked experimental); Connection, Host or Join a friend; the friend's address while joining
  (`online_host`), or Your address while hosting (this PC's IPv4 address with the port; chosen, it goes to the
  clipboard, and its help lists every address with its adapter's name: `net::LocalAddresses`, iphlpapi); Port
  (`online_port`, 1024-65535, 3074 by default); Through Steam (`online_steam`, experimental; locked off where
  `rexsteam.exe` or Valve's `steam_api64.dll` is not next to the game). While online play is off the other rows are
  locked with their values. Reset sets them back but keeps the friend's address.
- An Internet row under Your address while hosting (the SDK's change 99 forwards the port by UPnP): the router's
  internet address as it reports it by UPnP (`net::AskRouter`: an SSDP search on the LAN, the router's description,
  GetExternalIPAddress; read only, on a thread, again a minute after each answer). A public address is shown with the
  port and copied when chosen; a private one is "Not reachable" with a CGNAT badge (the provider's carrier-grade NAT,
  or a second router: no forwarding reaches the PC); no answer is "Unknown" (UPnP off: the port by hand). Your
  address's help now points at it.
- The address and the port are typed in a sheet at the right (`App::OpenTextSheet`, `TextSheetWindow`: the field typed
  in from the start, Save with A or Enter, Cancel with B or Escape, what is wrong under the field). The address takes
  "a.b.c.d" or "a.b.c.d:port" (3074 when it names none), written as the SDK's `online_host` takes it
  (`OnlineEndpoint`); while hosting it is kept in `launcher_online_address`.
- A Settings row can do something when chosen instead of stepping a value (`OptionRow::activate`, with an icon before
  its value), and give the help panel a list (`OptionRow::bullets`); a switch shows its chip (EXPERIMENTAL) before it.
- Texts: `nav_online`, `settings_intro_online` and the `online_*` rows' (five languages).

## 3.19.1

A patch of 3.19 (Gustavo: these changes as 3.19.1; the commits before this one called it 3.20.0): drums on the
keyboard and the controllers (2026-11-11), rows of values changed after A, Settings' focus without a jump. Needs the
SDK's change 87 for four lanes.

- The Instrument row has three parts: the game's instrument (the guitar), Drums (`game::kHasDrums`) and Vocals. A
  controller or the keyboard playing drums is XInput's drum kit in `gamepad_device_subtypes` (`8`).
- A Drum kit row under it, and on a real drum kit: 5 lanes (Guitar Hero) or 4 lanes (Rock Band, `8:1`: the kit's
  capability flag that Guitar Hero: World Tour's engine takes as a Rock Band kit, playing its own four-lane highway;
  the SDK's change 87). A real kit is named in the list only for four lanes.
- Its rows show the drums' functions (`game::GameDrumControlsFor`, five or four lanes): the pads, the kick pedal,
  Star Power and the menus' controls; no strum switch, whammy bar or tilt.
- The keyboard's drum keys are kept apart from the guitar's (`Options::drum_binds`, `launcher_drums_keybind_*`): while
  it plays drums they are written as `keybind_*` and the guitar's as `launcher_guitar_keybind_*`, and its frets'
  strum is off (`mnk_tap_target`). Their defaults are the game's (`game::kDrumKeyboardDefaults` and
  `...FourLanes`); changing the kit while they are the defaults takes the other kit's. The keyboard's Reset resets the
  keys of what it plays.
- `gamepad_device_subtypes` is written when the game has drums or microphones; the parsing moved to settings.cpp
  (`PartOf`, `FourLanes`, `WithPart`). A selector row (`App::SelectorRow`, 224 dp chip) serves the part and the kit.
- Texts: `part_drums`, `drum_kit`, `drum_kit_five`, `drum_kit_four`, `help_tip_drum_kit`; `help_tip_part` names the
  drums (five languages).
- A row of values changes only after A, as before 3.18 (Gustavo: left on a Settings row changed its value instead of
  reaching the categories): A starts changing it, left and right then step it and up and down stay, until A or B or
  the focus leaves (`ui::RowEditing`, `SetRowEditing`, `EditingStep`; the arrows, or a selector's chip, in the
  accent meanwhile; the footer says "Change value" and "Done"). Otherwise left goes to the column at the left (the
  Settings categories, the Controls devices). A switch flips with A at once; the mouse steps a value with a click or
  the arrows. For Settings' rows, the microphone's and the Instrument and Drum kit selectors.
- Settings: the big row follows the focus from the start of a frame. Up and down through the rows go by
  `ColumnNav`'s `RequestFocus`, given when the target row is drawn, in the middle of the frame; the big row changed
  there, so the rows before it and after it were drawn small: one frame with no row outlined, a jump. Now chosen
  before the rows from the focus or the focus waiting to be given (`ui::PendingFocus`); checked with bursts of
  screenshots, ten moves up and down without that frame.
- The keyboard back on drums takes its kit's default keys while they are the other kit's (`FitDrumKeys`, also when
  the options file is read).
- Settings: the dot of the current category 8 dp further left, clear of the focus's outline.

## 3.19.0

Settings > Audio and the GPU (Gustavo, 2026-11-11). Needs the SDK's changes 85 and 86 (on `ghmetal`): with an older
SDK the game ignores the new rows' settings.

- Settings has a fourth category, Audio (`Page::kAudio`, after Game, Video, Graphics): the output device (Windows
  default, or one of SDL's playback devices by name; a chosen one not connected stays chosen, marked "not
  connected"; asked again every two seconds), the channels (Automatic, Stereo, Mono), the volume (0-100 % in tens),
  mute in the background, and low latency audio, moved here from Game. Its Reset (X) resets them. Options file:
  `audio_output_device`, `audio_channels`, `audio_volume`, `audio_mute_unfocused` (the SDK's change 85).
- Settings > Graphics: the graphics card (`gpu_adapter`, the SDK's change 86, and NativeXRenderer's D141): Automatic,
  or one of DXGI's hardware adapters by its PCI IDs (`EnumerateGpus`); for every renderer. Graphics' Reset sets it
  back to Automatic.
- Texts: `nav_audio`, `settings_intro_audio`, the audio rows' and the GPU row's (five languages).

## 3.18.0

Gustavo's redesign ("Camerino", his 2026-11-11 mockup): a calmer
launcher, the accent kept for the main action, one focus style, flat rows instead of nested cards, long help on demand.

- One focus style for every item (`ui::FocusRing`, `ui::FocusRow`): a white outline 2 dp wide 3 dp outside the item, or
  on a row's own edge over a faint fill; drawn once a frame over every window (`ui::DrawFocusFrame`), sliding 120 ms
  from the item that had the focus. A page fades in over 160 ms (`ui::StartFade`, `ui::DrawFade`). Neither moves
  while Windows' animation effects are off (`ui::MotionEnabled`); `ui::Animating` keeps the launcher drawing meanwhile.
- The shell: the art in full only on Play; under the other pages the window's color and a faint corner of the art
  (`App::BackgroundCorner`, `ui::DrawArtPart`; a game's `kArtCorner` and `kArtCornerRise`, `game_types.h`'s defaults).
  The header's brand on two lines ("METALLICA · LAUNCHER"), the tabs in Oswald 500 without capitals between small LB
  and RB pills (none on the profile's pages), Donate an outline with its heart, the avatar 40 dp with an accent dot
  under it on the profile's pages. The footer: four hints at most, never the tabs' bumpers nor Donate.
- The controller's glyphs on a dark disc, each letter or symbol in its color; the bumpers and View on the chips' grey.
  Ghost buttons, links and the switch in the mockup's quieter style (`ui::DrawToggle`, a mixed state); chips beside a
  value (`ui::DrawChip`); a slimmer scroll bar.
- Play: the game's name (a game's `kArtTitleSize`, GH Metallica's 120 dp), its line, Play and Quit, and a strip of the
  state in place of the three cards: the last session, the achievements, the screen and frame rate, the updates (each
  of the last three opens its tab). Y no longer opens Donate: the header's button does.
- Settings: Game, Video, Graphics in that order (the tab opens on Game), as text with a dot on the current one; up and
  down on them change it at once. The options as flat rows, their value as text, on/off as a switch; the row in focus
  grows to show its line of help, the arrows and its place among the values. Left and right change the value, A (or a
  click) the next one, B goes back to the categories, X resets the category, Y opens the row's whole help. No help
  column, no "Current value" box.
- "More info" (`App::OpenInfo`): a panel at the right over a flat veil, with its own footer (B closes it).
- Controls (phase 2): two columns. The devices as rows (icon, name, a dot and the status), an accent dot by the chosen
  one; the mapping's title with Reset at its right (above the rows in the controller's path) and "Experimental" as a
  chip for the keyboard and the microphone. Flat rows 44 dp high (`MappingRow` with the focus's look, `RowFocused`),
  chips in the field's grey (`MappingChip`, `MappingChipRect`; the keyboard's two 128 dp), switches as whole rows
  (`SwitchRow`), the part a selector with a chevron, the whammy bar's and tilt's live meters 120 x 6. The microphone's
  rows like Settings' (56 dp, the value as text, left and right step it, its arrows when focused) and its level over
  three faint zones. No help column: Y opens "Tips" (the device's kind, what to do, its tips) in the panel; the footer
  A, X, Y, B.
- DLC (phase 2, the folder mode): two columns without cards. The folder's column: its heading, two sentences
  (`dlc_folder_short`; the long text in "More info"), the folder as a line with its count (the path cut in its
  middle), the drop hint, the copies' notice, Change folder (an outline once a folder is chosen, the accent before)
  and the Open link. The list: groups as rows (A folds, X or the switch sets all of it, the switch mixed while some are
  on) and packages as rows (A or a click toggles; "Not for this game" a quiet note; an extracted one's Remove by X).
  Right from the folder's column enters the list. The footer's hints follow the focus.
- Achievements (phase 3): the totals beside the title (unlocked, gamerscore, its bar and percentage), the filters as
  text tabs with their counts (X steps them), a grid of four columns of cards 100 dp high (the chosen one raised,
  a locked one faint with a lock by its points, "Secret" a chip), and a strip under the grid with the one in focus:
  its name, description, when it was unlocked and its points. No detail column: A reveals a secret one in focus (or
  hides it again), the footer saying so only then.
- Updates (phase 3): two columns without cards. The state as an icon and a heading (the version, up to date,
  checking, a new version, a failed check) with its line, the installed version (and the launcher's) and the last
  check as plain values, the main button as Play's (check, check again, update now; grey while it checks or updates)
  with the update's progress under it, checking at start as a switch row, the history link; the release notes at the
  right. The footer's A says what the button does.
- The profile (phase 4), no cards anywhere: "Who's playing" as tiles (the current one marked by a dot), See my profile
  the main action, Edit (X) beside it, Y creates one. The profile's page: the avatar, name, motto and level at the left,
  the sections as text tabs between LB and RB and Edit at the right; the summary a strip of the totals and three
  columns (the week's bars, neutral with today in the accent; the recent achievements and the showcase as rows,
  without the games' colors); My games a row each, its columns lined up (one bar and one percentage, the gamerscore's,
  as the Achievements tab), Play the accent only on this launcher's game. A game's achievements: back (B), its name,
  totals and bar, the filters as text tabs, two columns of flat rows (`AchievementCard`) with the showcase's star.
  Editing and creating: the preview without a card, the form with the shared pickers (`AvatarPicker` with an accent
  badge, `ColorPicker` with a check, `FieldLabel`); the last profile's Delete disabled with its reason shown (not on
  hover only). The first profile's dialog over a flat veil with its own footer; text fields show the focus's outline.
  LB and RB on the profile's page move the focus into the new section.
- The first run (phase 5): each step a column over the art without a card, the steps in the header (circles 28 dp,
  the current one white with the accent under it, a finished one with a check). Welcome: the title, what it needs as
  rows, Start and Quit. The ISO: a dashed zone to drop it on with Browse (the accent until the file is valid, then an
  outline on X), the file's line (checking, then valid with its size), a wrong file's block (the file and the game
  found, "Choose another file" the accent), Extract and install. Extracting: the percentage, the time left, the bar,
  the file being written and the check; Cancel in the error's color. Ready: a check, the title, deleting the ISO as a
  note, Play and Review settings (X). The footer's A says what the step's main button does. "Compiling shaders" the
  same column, Skip (B) an outline.
- The extracting DLC page (`kInstall`, phase 5) in the folder page's style: the column with the dashed zone, Choose
  folder and the Open link; the installed packages as rows with their switch and Remove (X); "Not for this game" a
  quiet note. Removing a DLC and a profile's conflict over the flat veil, each with its own footer.
- Checked in German (phase 5): the mapping chips 156 dp wide ("Steuerkreuz hoch"), the photo's caption on two lines
  where it needs them, the Settings title kept clear of its intro. A link shows the focus a little away from its words.
- Texts: `more_info`, `close`, `strip_achievements`, `strip_completed`, `strip_streak`, `tips`, `dlc_folder_short`,
  `dlc_drop_hint`, `dlc_not_for_game`, `dlc_hint_fold`, `dlc_hint_all_on`, `dlc_hint_all_off`, `dlc_hint_toggle`;
  `recommended`, `format_your_screen` and `screen_effects` in sentence case; `hint_choose_folder` gone (the column's A
  says Select).

## 3.17.0

- The DLC page's mode per game: `kDlcMode` in a game's `game.h` (`game_types.h`'s `DlcMode`). `kFolder` is 3.16's
  DLC folder, read by the game where it is (it needs the SDK's change 80); `kInstall`, the default, is 3.15's page
  back: the packages of a folder the player chooses extracted by the game (`--install_content`), each with its switch
  (`page_dlc_install.cpp`; `DlcPackage`, `FindDlcPackages`, `DlcInstall` and their texts again, in a block of their
  own). So a game whose DLC has not been tried in place keeps extracting it; the Guitar Heroes set `kFolder`
  (Gustavo, 2026-11-10). `DlcPage` and `PollDlc` choose by it, and a folder dropped on the page goes to either.
- With main's 3.14.3 (`kOffersTemporalUpscalers`), merged into this branch: one launcher for every game again.

## 3.16.0

- The DLC page's folder is the player's DLC folder: their Xbox 360 packages (LIVE, PIRS, CON), as many games' as they
  like, read by the game where they are (the SDK's `content_packages.txt`, its change 80), so nothing is copied and
  every game's launcher can use the same folder. Choose it (or drop it on the window); the launcher reads each
  package's header and file table (`ReadPackageInfo`: the names at its root, along the hash tables' chain), checks it
  against `kDlcRule` by those names (`FitsByNames`: the rule's files, the package's own manifest, the disc's list),
  and writes the game's list with the packages on: those the game reads, unless the player turned them off, and
  those it does not read that the player turned on (`dlc_library.txt`: the folder and the choices, by the path in the
  folder). Read again when the launcher opens, so new packages come in before Play.
- The list shows the folder's packages and those extracted by earlier launchers, each with its switch; Remove only on
  the extracted (the folder's are the player's files, never written or deleted).
- An extracted copy of a package of the folder (`FindCopies`: a folder named as the package's file, as earlier
  launchers named it, or one whose header has the package's name, the only one of that name on both sides, holding
  95-100 % of its content size) shows as one row, the copy's, with a note; the package stays out of the game's list
  while the copy is there (no song twice). "Remove copies" above the list (with their count and size) asks "Are you
  sure you want to delete these files?", saying which copies and where, and that the originals are not touched; then
  deletes the copies (`RemoveDlcCopies`) and the folder's packages take their place.
- The list is grouped by the game each package was made for (the header's title ID; the extracted copies a group of
  their own): a header that folds the group open or shut, the game's name as its headers spell it most, "N of M on",
  and a switch for the whole group; this game's group first, then the copies, then the games it reads, then the rest;
  folded from the start past 12 packages. The game's "where" text is a line under the title, and the copies' notice
  with Remove copies sits in the folder's card under the folder (a row: the icon, the folder and what it holds), so the
  list keeps the card's height. Installing by extraction is gone,
  with its texts (`dlc_install_*`, `dlc_installing_short`, `dlc_installed_*`, `dlc_failed`, `dlc_listed_hint`,
  `dlc_all_installed`, `dlc_new_tag`, `dlc_turned_off_*`); new: `dlc_library_*`, `dlc_list_title`,
  `dlc_change_folder`, `dlc_in_folder`.

## 3.15.0

- The DLC page turns packages on and off: a switch on each installed package. Off, the package's folder waits in
  `<title ID>\Disabled DLC`, beside the content folder, where the game does not look; on, it goes back.
- A package the game does not read is turned off when it is installed, and for one installed before when the launcher
  opens (not only when the DLC page is shown: before Play), with a note on what the game would do with it on; the
  player can turn it on, and it stays on ("turned on by the player.txt" in that folder). Which packages a game reads is `kDlcRule` in its `game.h` (`game_types.h`'s `DlcRule`): files a package
  must hold (GH Metallica: Death Magnetic's `adl1.pak.xen`) and Neversoft's manifests (Guitar Hero 5, GH Warriors of
  Rock: a package known by the QBKey of its display name, named in a `bmanifest_` / `cmanifest_` file of its own or of
  another package, or in the list on the game's disc). Optional: without it nothing is checked and every package stays
  on, as before. Found from a player's Guitar Hero 5, where a package of another game made the game report a damaged
  package and turn off every DLC.
## 3.14.3

- AMD FSR 3.1 and NVIDIA DLSS per game: `kOffersTemporalUpscalers` in a game's `game.h`, false to leave them out of
  Video > Upscaling (Off, FSR 1 and NIS) in a game that has them (`kHasDlaa`). They stay an option of the options file
  (`native_x_renderer_antialiasing = "dlaa"`, `"fsr_native"`, `"dlss_quality"`...): the row shows the one chosen there
  while it is in use, the launcher writes it back as it is, and it goes once the player chooses another; the
  Antialiasing row's hint no longer points to them. Pirates of the Caribbean: At World's End is the first. Optional,
  as `kArtTitleSize`: no other game changes.

## 3.14.2

- The Game page's "Low latency audio" row per game: `kHasLowLatencyAudio` in a game's `game.h`, false to hide it where
  the sound's delay does not matter (Pirates of the Caribbean: At World's End: no rhythm to play to, no audio
  calibration). Such a game reads and writes `audio_wasapi_exclusive` as off, whatever an older launcher left in its
  options file. Optional, as `kArtTitleSize`: without it the row is there as before, so no other game changes.

## 3.14.1

- The Play page's title size per game: `kArtTitleSize` in a game's `game.h`, in dp. Optional: without it the title is
  96 dp as before (`game_types.h`'s `defaults`, which a game's own definition hides), so no other game changes. Band
  Hero's 84: Oswald draws "BAND HERO" 464 dp wide at 96, past the start of its art's bass at 1280x760, where its mockup's
  narrower font ended beside it.

## 3.14.0

- "Compiling shaders" before Play, for a game with NativeXRenderer's pipeline list (`game::kHasPipelineList`, its D129;
  `pipelines.h`, `page_pipelines.cpp`). The game ships `<TITLEID>.pipelines.list` beside its executable, the pipelines its
  developers' play made, named by hash; Play first runs the game's `--native_x_renderer_prepare_pipelines`, which rebuilds
  the shaders from the player's copy of the game and compiles them and the player's own stored pipelines for this GPU and
  driver, with a progress bar and Skip (B, Escape or a click: the game then compiles as it draws, as before). It runs
  again only when the game's executable, the SDK's libraries, the list or the graphics driver changed (the stamp the game
  leaves, `<user data>/cache/native_x_renderer/<TITLEID>.prepared`; the driver read through the Vulkan loader, without its
  implicit layers), and only when the game draws with NativeXRenderer. GH Metallica on an RTX 4070 Ti: 0.7 s.
- Every game's `game.h` needs `kHasPipelineList` (false for a game without a list).

## 3.13.2

- `launcher_any_frame_rate = true` in a game's options file offers every frame rate the game has, also those above the
  monitor's refresh rate, and keeps the one chosen (`FrameRates(monitor, any)`). Before, a rate above the monitor's was
  never offered, and `FitFrameRate()` reset one written in the file to 60 when the launcher opened (GH5 at 240 on a
  165 Hz monitor, 2026-11-07). Off by default, and written back only when on. Such a rate needs V-Sync off: with V-Sync
  on GH5 at 240 ran at 156 FPS on that monitor, with 20 ms frames.

## 3.13.1

- A version with a suffix ("0.3.1-beta.1") comes before the same numbers without one, as in Semantic Versioning: the
  suffix was ignored, so a player on a beta was never offered that version's final release. Pre-releases themselves are
  still not offered by the Updates page.

## 3.13.0

- A Tilt row beside the Whammy bar's, on guitars and controllers playing guitar: how far the game reads it, and Assign:
  tilt the neck up as for Star Power and hold it, then go back to your playing position. Any axis of the controller, or
  its accelerometer (where a PS3 guitar's tilt is), becomes the right stick's Y (the SDK's `gamepad_tilt_calibration`,
  recomp change 72). A Wii guitar's reported through a program that shows it as an Xbox 360 controller, whose tilt axis
  ends with the neck straight up: the game takes only the axis's very end. X clears it, Reset too.

## 3.12.0

A CRKD guitar's player, 2026-11-05: no whammy bar, or yellow and blue swapped, and the launcher deaf to the guitar on
its P3 setting. Checked with SDL's virtual controllers, not yet with that guitar.
- Every controller is kept open (`controllers.cpp`). SDL reports only an open controller's buttons and axes, and ImGui's
  backend opens just the first, so the Controls page could assign nothing on any other and its whammy bar read 0 (the
  calibration always ended in "no movement"). SDL lists HIDAPI controllers first: with a DualSense connected, a guitar
  was never the first.
- The last controller that pressed a button navigates (at first SDL's first, as before): one at a time, not merged, as a
  guitar's whammy bar and tilt rest over. Before, only the first did, so a guitar behind another controller looked dead.
- A trigger is no longer "a button held" (`ui::AnyGamepadButtonDown`). A guitar's tilt rests on one past ImGui's
  threshold (an Xbox 360 guitar's right trigger at half), so after a button was assigned on it the launcher waited for
  all to be up forever: no navigation and no shortcuts on any controller until it was closed.
- A PS3 Guitar Hero guitar (12BA:0100, as a CRKD guitar on P3 should be), as the SDK's `guitar_ps3_protocol` (recomp change 71):
  yellow and blue put right in SDL's mapping, a mapping for it where SDL's PS3 driver did not take it (`game::kHasWhammy`
  games), the Whammy bar row's reading from the middle of the axis.
- The Whammy bar row assigns: "Assign" and "Assign again" for "Calibrate" and "Calibrate again", in five languages, and
  the axis it is on ("Whammy bar · assigned (RT)"). The steps are the same.
- The log: every joystick SDL sees with its gamepad type, kind, USB IDs and GUID, the ones without a gamepad mapping
  too; the whammy bar's assignment, or where the axes were when it found no movement.

## 3.11.4

Gustavo, 2026-11-04 (`launcher_007.log`): back from the game, every Present took exactly 3 s for half a minute, until
another window came in front; with his guitar the only controller, the log said "a controller held" all the time, and
the glyphs turned to the Xbox controller's at every mouse click.
- The swap chain is made again when the launcher comes back from the game, and after a Present of half a second or more
  (at most once every 5 s; `ui::gfx::RecreateSwapChain`, logged).
- A controller "held" (keeps the launcher drawing, for the menus' repeat) is one of the controls that navigate: the
  D-pad, the face buttons, LB, RB, Start, Back and the left stick. A guitar's whammy bar rests on the right stick, fully
  over, and its tilt on a trigger. A stick or trigger event counts as input when it crosses the dead zone.
- The glyphs follow a controller when a button is pressed or a stick or trigger crosses its threshold, not while it
  rests over it (the whammy bar's noise switched them back at once after the mouse).

## 3.11.3

- Settings > Graphics > V-Sync's help, in five languages: On is the one recommended, also with G-Sync or FreeSync (it
  never tears and, with the game's vertical blank following the display, adds none of V-Sync's usual delay: no queue);
  Off can tear without them and moves less evenly with them. 3.4-3.11.2 said Off was for G-Sync and FreeSync monitors:
  in GH Metallica, V-Sync off at 160 FPS on a 159.96 Hz G-Sync monitor tore (the game at the panel's ceiling), and at
  the display's exact rate it did not tear but its frames reached the screen as the renderer finished them, less even
  than with V-Sync (Gustavo, 2026-11-04).

## 3.11.2

- The Frame generation row hidden in every game (`kFrameGenerationRow = false`, settings.h; Gustavo, 2026-11-04: GH
  Metallica's note highway still shows artifacts with it, and the stage ghosts at camera cuts). The options file's
  `native_x_renderer_frame_generation` is written back as it was read, so a test by hand stays; the V-Sync row and the
  frame rate row's text are as without it.

## 3.11.1

Gustavo, 2026-11-04: back from the game the launcher kept freezing for seconds and coming back; a CPU core was busy
while it was in front (sampled from outside: 300-580 ms of CPU every half second), and its log had one 5.5 s stop
(the watchdog's "stopped answering Windows").
- The launcher idles again. Every SDL event counted as input and reset the idle count: a DualSense's sticks move a few
  units at rest all the time, and its sensors report, so it drew at the display's rate without stopping. Now a stick or
  trigger counts only outside ImGui's dead zone (8000) or crossing it, sensors and the touchpad not at all, and such
  events wake the loop without drawing a frame (one every quarter of a second at most while idle). A controller held
  (as ImGui last read it) keeps it drawing, for the menus' repeat.
- The page's first focus (`focus_page_`, set at the start and back from the game) waited for a control to focus
  forever on a page with none, and during the first run's screens, keeping the launcher busy: it gives up after 30
  frames, and is not "busy" during the first run. On a hidden desktop: 1547-1600 frames every 10 s before, idle after
  (172 ms of CPU in 12 s with the game's files, 125 ms on the first run).
- The log: a Present over 100 ms (with how many and the longest, at most a line a second); the main loop's heartbeat
  (`Heartbeat`): a pass late by 3 s outside a wait on purpose (the game running, a message box) is logged and the
  run's first dumped (`launcher_NNN_stall.dmp`), as Windows' 5 s "not responding" misses a thread blocked a few
  seconds at a time; the focus lost (with the program that has the foreground) and back, the window occluded,
  minimized or restored; "drawing all the time" every 10 s while it draws more than 30 frames a second, with what
  keeps it busy (`App::BusyReasons`), whether a controller is held and the events' types.

## 3.11.0

- Settings > Video > **Frame generation** (where the game marks its views, `game::kHasDlaa`): Off or AMD FSR 3.1
  (experimental), NativeXRenderer's D123 (`native_x_renderer_frame_generation`). Locked to Off without AMD FSR 3.1 or
  NVIDIA DLSS in Upscaling; in a game with a frame rate row, below 120 FPS (the rate chosen there is the one shown and
  the game runs at half: the game's `src/options.cpp`, GH Metallica's first); in a game at its own rate, on a monitor
  under 120 Hz. On: the frame rate row says the rate is the one shown, V-Sync is locked on and written so
  (`native_x_renderer_present_mode = "vsync"`, `vblank_follows_display`), and the value says "the game at 80 FPS, 160
  on screen". Written as it applies (off when the upscaler or the rate does not allow it). Texts in five languages.
  Checked on copies of GH Metallica's options (DLSS at 160: on, V-Sync written on over "immediate"; DLSS at 60 and SMAA
  at 160: off).

## 3.10.0

The launcher's own log and a watchdog (`launcher_log.{h,cpp}`). Gustavo, 2026-11-04: back from the game, the launcher
showed but did nothing until he closed it from the taskbar, and nothing said why (the launcher had no log; Windows
logged no hang).

- `logs/launcher_NNN.log` next to the executable (in `Documents\<game::kDocumentsFolder>\logs` where that folder cannot
  be written), one per run, the newest 20 kept with their dumps: the launcher's and the game's versions, Windows', the
  window, the Direct3D adapter, the controllers in SDL's order (ImGui navigates with the first), each one connected or
  disconnected, the pages opened, each run of the game (started, its window shown, exited with its code, the launcher
  back in front or not, with or without the keyboard focus), the first input after the game, a controller that still
  reads a button as held 3 s after the game (the controller does not navigate until all are up), Present's and
  ResizeBuffers' errors (a lost device), the game run to write the achievements list, the errors shown, why it closed
  and each step of closing (the background reads still running named).
- The watchdog: a thread asks Windows every half second whether the window answers (`IsHungAppWindow`, Windows' "Not
  responding"); 10 s without an answer writes `launcher_NNN_hang.dmp` (a minidump: every thread's stack), and the log
  says when it answers again. A closing that takes more than 10 s writes `launcher_NNN_closing.dmp`, a crash
  `launcher_NNN_crash.dmp`. Checked with a test program (a hidden window that stops taking its messages for 17 s, a
  closing stuck 12 s, a null write: the three dumps open in cdb at the stuck or faulting line) and the launcher on a
  hidden desktop (its log from the start to "closed").

## 3.9.1

- Settings > Video > Internal resolution with AMD FSR 3.1 or NVIDIA DLSS: the size the 3D scene is drawn at (the
  quality's: 2293 × 960 for Quality at 3440 × 1440), "The 3D scene only", where 3.9 showed the screen's (the HUD's and
  the effects', which the upscaler rebuilds the scene at). Gustavo read 3.9's as the quality not lowering anything; the
  game's log says it does ("DLSS Quality: 2293x960 to 3440x1440"). DLSS's Balanced size is NGX's (58 % per axis:
  1995 × 835 at 3440 × 1440, as the game logs it), not AMD's 1 / 1.7.

## 3.9.0

The upscaling rows as other PC games name them (Gustavo, 2026-11-03: 3.8's Upscaling only did something when the
internal resolution was lowered, and its quality was a number of lines). The options file's keys are the same; a game
needs nothing new.

- Settings > Video, with NativeXRenderer: "Upscaling": Off, AMD FSR 1, NVIDIA NIS, and where the game marks its views
  (`game::kHasDlaa`) AMD FSR 3.1 and NVIDIA DLSS. Then "Quality": FSR 1 and NIS Ultra Quality, Quality, Balanced,
  Performance, Ultra Performance (77, 67, 59, 50, 33 % of the screen's lines, those above the game's 720; written as
  `native_x_renderer_resolution_scale`); FSR 3.1 and DLSS Native (Native AA, DLAA) and their four modes, marked
  experimental (`native_x_renderer_antialiasing`: `fsr_native`, `dlaa`, `fsr_quality`, `dlss_quality`...). Each value
  says the size the image is drawn at. The internal resolution is chosen only without upscaling; with it the row shows
  the one the quality sets. The quality is kept as `launcher_upscaling_quality`.
- "Sharpness": Off, Low, Medium, High, with each filter's own values (FSR 1's RCAS 1, 0.2 and 0 stops; NIS 0.25, 0.5,
  0.8; AMD CAS 0.3, 0.6, 1); Medium is AMD's and NVIDIA's recommendation. FSR 1 and NIS start at Medium when chosen
  with it off, and leave it off again.
- Settings > Graphics > Antialiasing: SMAA, FXAA, None; DLAA and FSR 3.1 moved to Upscaling (DLSS / FSR 3.1 at Native),
  and the row is locked to them while one is chosen. The Play page names the upscaler (FSR 1, NIS, FSR 3.1, DLSS or
  DLAA) beside the antialiasing; 3.8 read past its names with FSR 3.1.

## 3.8.0

Needs NativeXRenderer's D115 and D116 (its `ghmetal` branch until merged): a game on an older NativeXRenderer ignores
the two new keys and takes `fsr_native` for SMAA.

- Settings > Display, with NativeXRenderer: an "Upscaling" row, how the image is scaled to the screen when the
  internal resolution is lower than the screen's: Bilinear (as before), AMD FSR 1 or NVIDIA NIS
  (`native_x_renderer_scaling`: bilinear, fsr, nis). Then a "Sharpness" row: Default, Off, Low, Medium, High
  (`native_x_renderer_sharpness`: -1, 0, 0.3, 0.6, 1). Default is AMD's and NVIDIA's recommendation for FSR 1 and
  NIS, and none with the bilinear stretch; with it, AMD CAS sharpens the image. Sharpening works at the screen's own
  resolution too. The category's Reset puts both back (Bilinear, Default).
- Settings > Graphics > Antialiasing, where the game marks its views (`game::kHasDlaa`): "FSR 3.1" after DLAA
  (`native_x_renderer_antialiasing = "fsr_native"`, AMD FSR 3.1's native AA, NativeXRenderer's D116, on any GPU); the
  hint says so. The options file's FSR 3.1 modes (`fsr_quality` and the others) are kept as the DLSS ones, marked
  experimental.

## 3.7.0

Needs the SDK's recomp changes 67 and 68 (`ghmetal` branch until merged): a game on an older SDK ignores
`debug_hotkeys` and never fires a bare modifier key.

- Controls > Keyboard: Shift, Ctrl or Alt pressed and released alone is assigned, its side's key ("LAlt", shown as
  "Left Alt"), where it used to say that a modifier only works with another key. The SDK then takes it for that
  control's key and not a modifier (Alt held for Star Power leaves the frets as they are). When another control needs
  that modifier held ("Shift+Left"), a notice says those combinations now work with the other side's key.
- Settings > Game: a "Debug keys" row, off by default: the SDK's `debug_hotkeys`, F3 the debug overlay, F4 the SDK's
  settings window and ` the console. Off, those keys do nothing in the game, so they can be played. A key on one of
  the keyboard's controls only presses it either way (the SDK, change 68): on, the row names those keys and their
  controls; assigning one of them (or F7, the achievements) on the Keyboard page shows a notice. The SDK's default
  is on: a game that moves to this version has them off until the player turns them on.

## 3.6.0

Every game's `game.h` defines `game::kHasDlaa` (`true` only where the game's hooks mark its views for NativeXRenderer,
`native_x_renderer::BeginView` and `EndViewGeometry`, as POTCAWE's). `game::kHasGamePage` is no longer read (a game's
`game.h` may drop it and its `HasToggles`).

- Settings > Game: a "Launcher language" row, the first: Automatic (the Windows display language, as before, named
  in the value) or English, Deutsch, Español, Français, Italiano. The texts change at once, the game's own texts
  (`game.cpp`) and the achievements' names with them; the choice is `launcher_language` in the options file (0 =
  automatic) and the launcher starts in it. The Game category is now in every game's Settings, and the game's
  language row is titled "Game language" next to it. Its Reset also puts back the Low latency audio row (left out in
  3.5.0).
- Settings > Graphics > Antialiasing offers DLAA only in a game with `game::kHasDlaa`; elsewhere SMAA, FXAA and None,
  with a hint of its own. In a game that does not mark its views DLAA turned SMAA and FXAA off and DLSS never ran: no
  antialiasing (Guitar Hero: Warriors of Rock). An options file with `dlaa` there reads as SMAA.

## 3.5.0

- Settings > Graphics > V-Sync on also writes the SDK's `vblank_follows_display` (recomp change 61): the game's
  vertical blank follows the monitor's, so the game never runs ahead of the display; NativeXRenderer's "vsync" is FIFO
  (D107). Measured in GH Metallica at 160 FPS on a 160 Hz display: 4 ms from present to display, no frame dropped,
  where NVIDIA's MAILBOX queued three frames (16-19 ms). Its help text says the game runs in step with the screen.
- Settings > Game: a "Low latency audio" row (Windows), off by default: the SDK's `audio_wasapi_exclusive` (recomp
  change 64), the output device in exclusive mode, past Windows' audio engine; other programs cannot play on it
  meanwhile, and the shared output is used when it refuses. In GH Metallica on a Focusrite Scarlett 2i2: 77 ms from
  the game's frame to the driver playing it, 20 ms with it.

## 3.4.0

Every game's `game.h` defines `game::kHasWhammy` (`false` where the game has no whammy bar).

- Controls: a controller's assignments are its own, kept by its serial number or GUID (the SDK's
  `gamepad_device_remap`, recomp change 59), no longer shared by every controller of its type: an Xbox 360 guitar's
  and an Xbox 360 controller's were one layout. A layout saved per type (`gamepad_remap`) is still each controller's
  start. Only the controller being edited is listened to.
- Controls: a trigger is taken as the button pressed only if it was released when the wait began and is then pressed
  past 90 %. An Xbox 360 Guitar Hero guitar's accelerometer is on its triggers, at half when still: the slightest
  movement assigned a trigger before the fret was pressed.
- Controls, for a game with `game::kHasWhammy`: a Whammy bar row on each guitar and each controller playing guitar,
  with how far the game reads the bar now and a calibration: push the bar all the way and hold it, then let it go.
  The axis that moved, its value all the way and at rest go to the SDK's `gamepad_whammy_calibration` (recomp change
  60); X (or Delete) clears it, as Reset does. A help tip says when to use it.
- Settings > Graphics: a V-Sync row, on by default: no tearing (NativeXRenderer's `native_x_renderer_present_mode`
  `"vsync"`, D106: a game moves its NativeXRenderer with this version; the SDK's presenters without their tearing
  modes), or off: each frame as soon as it is ready (`"immediate"`, for G-Sync and FreeSync displays).

## 3.3.0

- Controls: a controller (not a guitar or a drum kit) has the keyboard's strum switch too, for a game with
  `game::kKeyboardTapTarget`: its frets strum as they are pressed, one switch for every controller playing guitar
  (the SDK's `gamepad_tap_target`, recomp change 57), with its tip in the help.

## 3.2.0

Two colors more in each game's palette (`launcher/palette.h`; every game's defines them), for a design whose accent
buttons are written in white (GH Van Halen's mockup, "GHVanHalen Launcher"):

- `col::kGlyphOnAccent`: the controller button's disc inside an accent button (PLAY, Choose a folder, Check for
  updates), and the key cap or pill there. It was `kOnAccent`, the button's text; a game whose text on the accent is
  dark sets it to `kOnAccent` and looks the same.
- `col::kDonateIcon`: Donate's heart. It was `kOnDonate`, the button's text; likewise.

## 3.1.1

- Settings: a click on a row's arrow steps its value at once; the mouse no longer needs the row started with A or
  Enter first (the row took the click: its arrows are drawn over it, and ImGui gave the click to the row).

## 3.1.0

Singing, for a game that sets `game::kHasMicrophones` (Guitar Hero: Metallica; every game's `game.h` defines it,
`false` where the game has no microphone, and `kMicrophoneGainDefault`):

- Controls: a Microphone among the devices, under the keyboard, marked experimental. Its rows choose the PC's
  recording device the game hears as its USB microphone (none, the Windows default, or any device; one not connected
  now stays chosen, marked), the channel of it (all of them mixed, or one: an audio interface's input), its gain
  (-24 to +6 dB in steps of 6; `game::kMicrophoneGainDefault` until changed) and show its level as the game hears it,
  from the device while the rows show. Its hint says which controllers sing. The SDK's `usb_microphone_1`,
  `usb_microphone_1_channel` and `usb_microphone_1_gain` (recomp change 55).
- Each gamepad, and the keyboard, has an Instrument row: the game's instrument, or the vocals (a plain gamepad, the
  singer's). A controller that sings shows no buttons to assign, only that row and the microphone it sings with. The
  controller is kept by its serial number, or its GUID where it has none, as the game's SDL reads them: the SDK's
  `gamepad_device_subtypes` (recomp change 56). Its status in the devices list says so. `GameTexts::part_instrument`
  and `part_vocals` give the game's words.

## 3.0.0

A new design (Gustavo's mockup of 2026-10-28, "GHMetallica Launcer 2"), the same for every game; each game gives its
colors, its art and its words.

- The shell: the game's art under every page (darkened under all but Play), a header with the game's logo and name,
  the tabs between LB and RB (Play, DLC, Achievements, Controls, Settings, Updates), Donate (Ko-fi) and the profile's
  avatar; a footer with the controller connected, the version and the controller's buttons for the page. The
  sidebar is gone.
- Fonts: Oswald for titles and Source Sans 3 for text (both SIL OFL, `fonts/`), in place of Barlow.
- Play: the game's name over the art with PLAY (A) and Quit, the last session; cards for the achievements, the
  settings in use and the updates. Y opens Donate.
- Settings: one tab with its categories (Game, Video, Graphics) on the left, each option a row stepped with left and
  right, the help of the row in focus on the right, Reset (Y). The game's switches can be screen effects
  (`game::ToggleGroup::kScreenEffects`, under Graphics); a switch can need another (`Toggle::needs`: off and locked
  while that one is off).
- Controls: one tab for every device: the controllers SDL sees and the keyboard on the left, the chosen one's mapping
  in the middle (the game's functions, or the Xbox 360 controls), its help on the right. A reassigns, X clears, Y
  resets. The keyboard keeps its two keys per function, its switches and the mouse.
- Achievements: a grid with the detail of the chosen one, secret ones revealed with Y, the filter on X.
- DLC: packages install as soon as a folder is chosen or dropped; the installed list marks the new ones.
- Updates: the version's notes with their headings as tags, the last check, Check again.
- The first run: four steps in the header and a card over the art for each (Welcome, Choose your ISO and its
  invalid variant, Extracting, Ready).
- Profiles: the avatar opens "Who's playing?" (every profile, switching, creating); the profile's page with its
  summary (totals, the week, the recent achievements, the showcase) and its games (LB and RB); a game's achievements
  with a star for the showcase; editing and creating a profile in one page with a preview. A profile's level shows
  on its card for every profile.
- The controller: up from a page's top reaches the header (the tabs, Donate, the avatar), and A on a tab opens it
  with the focus in the page; View (Back) opens the profiles. Each page starts on its own control (the chosen
  device, the chosen achievement, the current category), even inside a scrolling list (`ui::RequestFocus`).
  Settings: A starts changing a row (left and right step it until A or B), otherwise left goes back to the
  categories. Controls: up and down go through the devices, A or right goes to the chosen one's mapping, left
  comes back. Achievements: All lists the unlocked ones first.
- The buttons' glyphs follow what the player uses last: an Xbox controller's letters, a PlayStation controller's
  symbols (and Create, Share or Select), a Switch controller's letters by position, or the keyboard's keys, which
  now do the same: Enter (A), Esc (B), F (X), R (Y), Q and E (LB, RB), P (View). Only A, Enter, Space or the mouse
  press a control: Y on Play opened Donate and pressed PLAY too (ImGui's navigation takes Y as its "input").
- Settings: the chosen row is outlined only while the rows have the focus.
- Video, Format: the image's aspect ratio by name, 16:9, 21:9, 32:9 and the screen's own (marked "your screen")
  in place of "fill the screen" / "16:9 with bars"; each says whether it fills the screen or has bars at the
  sides or above and below. With NativeXRenderer every one can be chosen on any screen (its D104,
  `native_x_renderer_aspect`: 21:9 on a 16:9 screen, 32:9 on a 21:9 one); with Xenos the screen's or 16:9.
  `Options::native_aspect` replaces `native_fill`; `NativeRenderSize` / `NativeHeights` take the image's aspect
  ratio.

For a game moving to 3.0.0 (its `launcher/`):
- `game.h`: `kBrandTitle` and `kBrandSubtitle` (the header's two lines) in place of `kSidebarTitle` /
  `kSidebarSubtitle`; `kArtFocusX` / `kArtFocusY` for `art/background.svg` in place of `kHeroFocusX` / `kHeroFocusY`;
  no `kInstallTitleCard` nor `kHeroTitleBar`; `kToggles` entries are `{cvar, default, group, needs}` and `GameTexts`
  has `toggle_help`; `GameControl` has no `on_guitar`; `GameTexts` has no `gamepad_nav`, `gamepad_title`,
  `gamepad_subtitle` nor `functions_column`.
- `palette.h`: the shell's colors (`kHeader` to `kGhostBorder`, see the template's), `kRoundness` 1.
- `res/launcher.rc`: the fonts `IDR_FONT_REGULAR` .. `IDR_FONT_DISPLAY_BOLD` (`fonts/SourceSans3-*.ttf`,
  `fonts/Oswald-*.ttf`) and `IDR_ART_BACKGROUND` (`art/background.svg`, 1280 x 760); no `hero.svg` nor `install.svg`.

## 2.5.0

- The game's own icon, the one the Xbox 360 dashboard shows, in place of its mark: the sidebar's logo, the first
  run's, and the game's tile in the profile pages. It is read from the player's files once the game is installed,
  never carried by the launcher: the disc's `nxeart` package (its header's title thumbnail), else the one the game
  writes with its achievements (`achievements\<title ID>\title.png`, the SDK's change 52, for discs without
  `nxeart`). A list written before the game wrote its icon has the game asked once to write it again. Until then,
  or for a game with neither, the mark on accent as before.
- The icon goes to the store (`games\<title ID>\icon.png`), so that the other launchers show it on that game's tiles;
  a game whose launcher has not left one there keeps its mark.

## 2.4.0

- Playtime: the time from Play to the game's exit goes to the profile (`profiles\<id>\games\<title ID>.toml`: the
  seconds, the first and last session, the sessions, the seconds of each local day), written each minute while the
  game runs and at its exit; the computer's sleep is not counted, nor a game that closes within seconds, nor a game
  started without its launcher.
- The profile page shows it: hours played (and in how many games) and the best streak of days with play (and the
  current one) among the totals; each game's hours on its card; the week's activity (a bar a day, Monday first,
  the week's hours, the current streak) beside the showcase; the recent achievements across.
- My games: sorted by most played too; each game's hours; Continue on the game played last and Play on the others.
- Play or Continue on another game opens that game's launcher (where it last ran) and closes this one; a game whose
  launcher is gone shows no Play.

## 2.3.0

- The profile in every launcher: a card at the bottom of the sidebar (avatar, name, level) opens a menu with the
  profile, "See my profile", "Edit", the other profiles (switching sets the current one for every launcher) and
  "Create new profile".
- The profile page: banner in the profile's color, level (100 XP a level, 1 XP per Gamerscore point), and two tabs.
  Summary: achievements, Gamerscore and games of every game on this PC, the games' cards (completion, "See
  achievements", "Play" for this one), the showcase and the latest achievements. My games: the games sorted by last
  played, completion or name.
- A game's achievements in the profile, for any game whose launcher ran on this PC: totals, completion, unlocked /
  locked / all, and a pin on each unlocked one for the showcase (at most three, kept in `profile.toml`).
- Edit profile: a preview as the launchers show it, the name, a motto (up to 40 characters), the avatar or a photo,
  the color; Delete profile sends it to the Recycle Bin with its saves after a second press, never the last one.
- Each launcher registers its game in the store (`games\<title ID>\game.toml`: name, accent, icon, launcher path,
  game version, last seen) with a copy of its achievement list, so that the other launchers can show it.

## 2.2.0

- Profiles shared by every launcher, in `%APPDATA%\ElGuslml Recomps\` (`profile_store.h`): `store.toml` (the current
  profile, a schema: a launcher that finds a newer one only reads), `profiles\<id>\profile.toml` (name of at most 15
  characters, motto, avatar, color, dates) and each profile's folder, where the game keeps its saves, settings and
  achievement unlocks (the SDK's `profile_root`, change 47).
- The first start without a profile asks for one ("Create your profile": the Windows user's name proposed, five
  avatars or a photo cropped to a circle, six colors).
- The saves, settings and unlocks this installation had before the profiles are copied into the current profile,
  checked file by file, and the installation keeps its copy with a note; a profile that already has saves of the game
  asks which to keep (the other goes to `backups\`).
- The game runs with the current profile (`recomp_launcher_add_profiles`: `profile_store.cpp` in the game executable,
  which sets `profile_root` and `profile_name`), unless the installation's saves are not copied yet.
- The Achievements page reads the profile's unlocks.
- A text field, avatars drawn from SVG, photos (Windows Imaging Component) for the launcher's pages.
- `ELGUSLML_RECOMPS_DIR`: another folder for the profiles (tests).

## 2.1.0

- Its own repository, a submodule of each game (`recomp_launcher/`), built with `RecompLauncher.cmake`. The types of a
  game's profile are `game_types.h`'s.
- The launcher's version beside the game's: the sidebar ("Version 0.2.0 · Launcher 2.1.0") and the Updates page.
- DLC page (`game::kHasDlcPage`): Xbox 360 content packages from a folder, installed by the game's `--install_content`
  tool mode (SDK change 44), listed and removed; "Open the DLC folder".
- A game's own look: corner scale (`col::kRoundness`), first-run steps (`col::kStepRadius`), the sidebar's title
  (`game::kSidebarTitle`, `kSidebarSubtitle`), the Play page's title bar (`game::kHeroTitleBar`, `col::kTitleBar`),
  titles in capitals (`game::kUppercaseTitles`), first-run and Gamepad page texts (`GameTexts`).
- The Keyboard and Gamepad pages in the game's words (`game::GameControlsFor`): functions with colored chips, the
  other controls after them; a guitar's buttons named after its frets.
- The keyboard's defaults per game (`game::kKeyboardDefaults`) and a switch that taps a control on other keys' presses
  (`game::kKeyboardTapTarget`, the SDK's `mnk_tap_target`, change 45).
- The renderer chosen until the player picks one (`game::kNativeXRendererDefault`).

## 2.0.0

The launcher as published with KameoRecomp 0.1.0 and PiratesAtWorldsEndRecomp 0.2.0 (Launcher 2): Play, achievements,
keyboard and gamepad, video and graphics settings, the game's own options, updates from GitHub releases, the first run
from the player's ISO.
