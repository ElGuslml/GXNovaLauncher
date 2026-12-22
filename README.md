# RecompLauncher

The launcher of Gustavo's Xbox 360 recompilations (KameoRecomp, PiratesAtWorldsEndRecomp, GRAWRecomp,
GHMetalRecomp): one program per game, `<Game> Launcher.exe`, next to the recompiled executable. It holds the
game's options, installs the game from the player's ISO the first time, shows its achievements, installs its
downloadable content and updates it from the game's GitHub releases. "Play" starts the game, and the launcher
comes back when it closes.

The players' profiles are shared by every launcher (`profile_store.h`, `%APPDATA%\ElGuslml Recomps\`): each game
keeps the current profile's saves, settings and achievements in the profile's folder. Each launcher registers its
game there with its achievement list, so the profile's pages show every recompilation the player has run: level,
Gamerscore, each game's achievements and a showcase of pinned ones, the time played (counted by the launcher from Play
to the game's exit) with its streaks and the week's activity, and Play on another game, which opens that game's
launcher.

Each game takes this repository as a submodule, `recomp_launcher/`. The code is the same for every game; what
belongs to one game stays in its own repository.

## What a game provides

| File | What it is |
|---|---|
| `launcher/game.h` | The game's profile in `namespace launcher::game`: names, files, disc, look, options, languages, keyboard defaults, which pages it has (the types are `game_types.h`'s). |
| `launcher/game.cpp` | Its texts in the launcher's five languages (`GameTextsFor`) and its controls in its own words (`GameControlsFor`). |
| `launcher/palette.h` | Its colors (`namespace col`) and corner scale. |
| `launcher/art/background.svg` | The art under every page, 1280 x 760 (nanosvg: no `<use>`, no CSS). |
| `res/launcher.rc` | The icon, the file properties, and the embedded fonts (`fonts/...`, from here) and art (`art/...`). |
| `res/version.h` | The game's version: the releases', the one the updater compares. |
| `src/project.h` | The names and options the game executable and the launcher share. |

KameoRecomp's, PiratesAtWorldsEndRecomp's or GHMetalRecomp's files are examples; recomp-tools' `New-RecompProject.ps1`
writes a new game's.

## One program or two

The launcher is `gxnova.dll`. A game ships it either way, or both:

- **A program of its own.** `recomp_launcher_add`'s target, `<OUTPUT_NAME>.exe`: a small program that opens the DLL. The
  game's executable is the game alone.
- **Inside the game's.** `IN_GAME <game target>` in `recomp_launcher_add`, and the game's main asks first
  (`gxnova.h`, nothing to link):

  ```cpp
  #include "gxnova.h"
  if (int code = 0; gxnova::OpenLauncher(&code)) return code;  // the launcher was open and closed
  ```

  The executable opens the launcher; Play starts the same executable again with `--gxnova_play`, the game, and the
  launcher is back when it ends. A shortcut with `--gxnova_play` starts the game at once. The game's own command line
  reader should leave that argument out.

## Modules

What only some games have is a module, in a folder of its own: `guitar_hero/` (the note highway's preview and pictures,
the imports from other Guitar Hero games, the Custom tab). A game takes it with `MODULES guitar_hero` in its
`recomp_launcher_add`; without it none of its code is built. The common code knows a module through `module.h` alone:
its pages, its options, what it does each frame. A game's own switches and rows need no module (`kToggles`, `kChoices`).

## Building

From the game's `CMakeLists.txt`:

```cmake
set(RECOMP_LAUNCHER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/recomp_launcher" CACHE PATH "The RecompLauncher tree")
include("${RECOMP_LAUNCHER_DIR}/RecompLauncher.cmake")
recomp_launcher_add(mygame_launcher
    OUTPUT_NAME "My Game Launcher"
    GAME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/launcher"
    RC "${CMAKE_CURRENT_SOURCE_DIR}/res/launcher.rc"
    SDK_DIR "${REXSDK_DIR}"
    INCLUDE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/res"
    DEFAULT_GAME_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/assets")
```

The game executable reads which profile it runs with (`profile_store.h`): `recomp_launcher_add_profiles(<game target>
SDK_DIR "${REXSDK_DIR}")`, and its `src/startup.cpp` sets the SDK's `profile_root` and `profile_name` from
`launcher::profiles::ForGame` (KameoRecomp's `ConfigureProfile`).

Windows, and macOS (Apple silicon: Xcode's clang; CHANGELOG.md's Unreleased, `platform.h`). It needs the ReXGlue SDK tree (SDL3, Dear ImGui, toml++ and stb, and the SDK's `imgui` and
`SDL3::SDL3` targets) and builds with the game's toolchain (LLVM/Clang, Ninja, the Windows SDK). To try a working
copy of this repository in a game, configure the game with `-DRECOMP_LAUNCHER_DIR=<the working copy>`.

## Versions

`launcher_version.h` holds the launcher's version, the same in every game, shown in the footer and on the Updates
page beside the game's own. `CHANGELOG.md` lists what each version brought. A change here is committed and pushed
first, then each game moves its submodule to it and is checked (recomp-tools' `Test-Games.ps1`).

## Contributing

- Pull requests target `main`. Since 3.45.0 one launcher builds with either ReXGlue SDK (the old `recomp` line and 0.13),
  so every game follows `main`; `ghmetal` (3.44.0) is kept until every game has moved past it.
- A pull request adds its `CHANGELOG.md` entry under `## Unreleased` and leaves `launcher_version.h` as it is: the
  version is given at merge, in the order merged.
- A row only some games can use is behind a flag in `game_types.h` (off where a game does not set it); every new
  text comes in the five languages.
- How the games and their submodules move together (feature branches, merges into `dev`): GHWoRRecomp's
  [`docs/development.md`](https://github.com/ElGuslml/GHWoR-Ultimate-Edition/blob/dev/docs/technical/development.md#contributing-branches-and-pull-requests).

## License

MIT (`LICENSE`). The fonts and nanosvg have their own licenses: `THIRD_PARTY_NOTICES.md`.
