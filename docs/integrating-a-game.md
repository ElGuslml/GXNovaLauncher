# Integrating GXNova Launcher in a game

The code is the same for every game. What belongs to one game stays in the game's repository.

## What a game provides

| File | What it is |
|---|---|
| `launcher/game.h` | The game's profile in `namespace launcher::game`: names, files, disc, look, options, languages, keyboard defaults, which pages it has and where its releases are. The types are [`include/game_types.h`](../include/game_types.h)'s. |
| `launcher/game.cpp` | Its texts in the five languages (`GameTextsFor`) and its controls in its own words (`GameControlsFor`). |
| `launcher/palette.h` | Its colors (`namespace col`) and corner scale. |
| `launcher/art/` | The art under every page: `background.svg` (1280x760; nanosvg draws no `<use>` and no CSS) and, optionally, `background.jpg`. |
| `res/launcher.rc` | The icon, the file properties, and the embedded fonts (`fonts/...`, from this repository) and art (`art/...`). |
| `res/version.h` | The game's version (`RECOMP_VERSION`, `RECOMP_VERSION_STR`): the one the updater compares. |
| `src/project.h` | The names and options the game executable and the launcher share. |

The quickest start is to copy these from a game that already has them and change them.
[GHWoR: Ultimate Edition](https://github.com/ElGuslml/GHWoR-Ultimate-Edition) uses everything the launcher has.

## CMake

```cmake
set(RECOMP_LAUNCHER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/recomp_launcher" CACHE PATH "The GXNova Launcher tree")
include("${RECOMP_LAUNCHER_DIR}/RecompLauncher.cmake")
recomp_launcher_add(mygame_launcher
    OUTPUT_NAME "My Game Launcher"
    GAME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/launcher"
    RC "${CMAKE_CURRENT_SOURCE_DIR}/res/launcher.rc"
    SDK_DIR "${REXSDK_DIR}"
    INCLUDE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/res"
    DEFAULT_GAME_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/assets")
```

| Argument | What it is |
|---|---|
| `OUTPUT_NAME` | The launcher's program name, without `.exe` |
| `GAME_DIR` | The folder with `game.h`, `game.cpp`, `palette.h` and `art/` |
| `RC` | The game's resource script |
| `SDK_DIR` | The ReXGlue SDK tree. Its targets `SDL3::SDL3` and, before SDK 0.13, `imgui` must exist |
| `INCLUDE_DIRS` | More include directories (for `project.h` and `version.h`) |
| `DEFAULT_GAME_ROOT` | A development build's game files: the launcher then skips the first run |
| `IN_GAME <target>` | Put the launcher in the game's executable too |
| `MODULES guitar_hero` | Add the Guitar Hero module |

To try a working copy of the launcher in a game, configure the game with `-DRECOMP_LAUNCHER_DIR=<the working copy>`.

## Profiles

The game executable reads which profile it runs with:

```cmake
recomp_launcher_add_profiles(<game target> SDK_DIR "${REXSDK_DIR}")
```

Its startup code then sets the SDK's `profile_root` and `profile_name` from `launcher::profiles::ForGame`
([`include/profile_store.h`](../include/profile_store.h) has the store's layout).

## The launcher inside the game's executable

With `IN_GAME <game target>`, the game's `main` asks first:

```cpp
#include "gxnova.h"

int wmain() {
  if (int code = 0; gxnova::OpenLauncher(&code)) return code;  // the launcher was open and closed
  // ...the game, as always
}
```

Play starts the same executable again with `--gxnova_play`, which starts the game, and the launcher is back when it
ends. A shortcut with `--gxnova_play` starts the game at once. The game's own command line reader should ignore that
argument. Without `gxnova.dll` beside it, the executable is the game alone.

## Releases and the updater

`game.h`'s `kReleasesApi` and `kReleasesPage` point at the game's GitHub releases. A game with an empty URL has no
updates. For the launcher to install a release:

- the tag is `vMAJOR.MINOR.PATCH`, with an optional suffix (`v1.2.0-beta.1`);
- it has a `.zip` with the game's executable (with several `.zip` files, the one with `windows` in its name);
- it gives the archive's SHA-256: GitHub's own digest of the asset, or a `<archive>.sha256` asset.

## Modules

What only some games have is a module, in a folder of its own under `modules/`. A game takes it with `MODULES`;
without it none of its code is built. The common code knows a module through `module.h` alone: its pages, its options
and what it does each frame. A game's own switches and rows need no module (`kToggles`, `kChoices`).

## RecompLauncher

A game listed in [RecompLauncher](https://recomplauncher.com) is started by it, and the launcher turns off what
RecompLauncher does itself (updates, the install from the disc image, save backups). `game.h`'s `kModules` says where
each of these runs; `gxnova::kDefaultModules` is what RecompLauncher's rules ask for
([`include/gxnova_mode.h`](../include/gxnova_mode.h)).

## Moving to a new version

[`CHANGELOG.md`](../CHANGELOG.md) says what each version needs from a game. After moving the submodule, build the game
and open the launcher: a new field that `game.h` or `game.cpp` lacks stops the build.


## Versioned MIDI setup

A game using the SDK's versioned Rock Band MIDI protocol can opt in without adding launcher-specific input code:

```cpp
#ifdef GXNOVA_HAS_MIDI_PROFILE
inline constexpr MidiDrumProfile kMidiDrumProfile{true, true, true};
#endif
```

The fields select the Rock Band layout, verify the runtime capability, and persist MIDI settings in the base config. Defaults are false, preserving current games' behavior. The feature macro lets a game profile also compile with older launcher headers. Keep newer font resource entries conditional on their resource IDs when supporting older launchers.

The MIDI reader and protocol remain in the SDK. The launcher compiles its reader from `src/hid/sdl3` or the older `src/input/sdl`. Without a reader, an opted-in game gets an unavailable-MIDI explanation. With a reader, a data-only resource check of `rexruntime.dll` requires `REX_INPUT_CAPABILITIES` to advertise protocol 1 and the Rock Band layout before the page opens a port or permits editing.

Protocol 1 is the SDK's `midi_drums` string, with each four-lane kit marked `layout=rock_band`. `midi_drums_config_version` records its schema. Unsupported/future schemas are read-only and preserved. Breaking changes require a new schema/capability version; do not reinterpret old fields. MIDI settings are atomically saved as flat keys in the game's base config, preserving other lines, comments and encoding. Older launchers rewrite their options file only, leaving the MIDI base configuration intact. An unversioned existing MIDI setting is treated as protocol 1.

Dependency pins describe the tested source combination. They do not replace runtime capability checks for separately updated installed binaries. Test old/new launcher and runtime combinations, future schemas, and monitor-to-game port handoff. The standalone tests are `cmake -S tests/midi -B out/midi-tests`, build, then CTest. The SDK's device/state tests belong to the SDK.
