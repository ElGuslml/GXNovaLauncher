# GXNova Launcher

<p align="center">
  <a href="https://github.com/ElGuslml/GXNovaLauncher/tags"><img alt="Version" src="https://img.shields.io/github/v/tag/ElGuslml/GXNovaLauncher?sort=semver&label=version&style=for-the-badge"></a>
  <a href="LICENSE"><img alt="License: GPL 3.0" src="https://img.shields.io/badge/license-GPL--3.0-blue?style=for-the-badge"></a>
  <a href="https://discord.gg/XQtM5TmNs8"><img alt="Discord: join the server" src="https://img.shields.io/badge/Discord-Join%20the%20server-5865F2?style=for-the-badge&logo=discord&logoColor=white"></a>
  <a href="https://ko-fi.com/elguslml"><img alt="Ko-fi: support me" src="https://img.shields.io/badge/Ko--fi-Support%20me-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white"></a>
</p>

<p align="center">
  <a href="https://github.com/ElGuslml/ElGusRecomps"><img alt="My other work: ElGus Recomps" src="https://img.shields.io/badge/My%20other%20work-ElGus%20Recomps-2f6b45?style=for-the-badge&logo=github"></a>
</p>

**The launcher for Xbox 360 games statically recompiled with the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk).**

A recompiled game is an executable and a settings file. A player needs more: to install the game from their own disc
image, to change its options without editing files, to set up a controller, to add DLC and mods, and to get updates.
GXNova Launcher does that, with a controller, a guitar, a keyboard or a mouse. Each game takes it as a submodule and
brings its own name, art, colors and options.

![The home page, in Guitar Hero: Warriors of Rock](docs/images/home.jpg)

> [!NOTE]
> GXNova Launcher was called **RecompLauncher** up to version 3. The CMake file and its functions
> (`RecompLauncher.cmake`, `recomp_launcher_add`) keep the old name, so that games do not break. The
> [RecompLauncher](https://recomplauncher.com) that this repository's code and texts mention is another project, a
> catalogue of ports, which GXNova supports.

## Features

**For every game**

- **Install from the player's own disc image.** Nothing of the game ships with the launcher.
- **Play**, and the launcher is back when the game closes. It compiles the shaders first when that is needed.
- **Settings** for display, graphics, effects, audio and online play, each with its explanation. A game shows only the
  rows it supports.
- **Controls:** controllers, guitars, drum kits, keyboard and microphone, with remapping and calibration. The marks on
  screen follow the device in the player's hands.
- **Profiles shared by every GXNova game:** saves, achievements, Gamerscore and time played.
- **Save backups**, restored from the launcher.
- **DLC and mod packs.**
- **Updates** from the game's GitHub releases, checked against their SHA-256. An older version can be installed again.
- **Five languages:** English, German, French, Spanish and Italian.

**With the Guitar Hero module**

- Content imported from the player's own copies of other Guitar Hero games: songs, characters, instruments, venues
  and highways.
- The player's own songs, from Clone Hero's and Rock Band's formats.
- The note highway's preview, pictures and shape.

![The Guitar Hero module's Import page](docs/images/import.jpg)

## One program or two

The launcher is `gxnova.dll`. A game ships it either way, or both:

- **A program of its own**, `<Game> Launcher.exe`, beside the game's executable.
- **Inside the game's executable.** The game's `main` asks first, with one header and nothing to link:

  ```cpp
  #include "gxnova.h"
  if (int code = 0; gxnova::OpenLauncher(&code)) return code;  // the launcher was open and closed
  ```

## Requirements

**To run:** Windows 10 or 11 (x64), or macOS on Apple silicon (not in a tagged version yet: `CHANGELOG.md`,
Unreleased).

**To build:**
- a game recompiled with the ReXGlue SDK ([ElGuslml/rexglue-sdk](https://github.com/ElGuslml/rexglue-sdk)), whose
  tree provides SDL 3, Dear ImGui, toml++ and stb;
- the SDK's toolchain: LLVM/Clang, Ninja, CMake and the Windows SDK; on macOS Xcode's clang, Ninja and CMake.

The launcher does not build on its own: it is compiled as part of a game.

## Getting started

```sh
git submodule add https://github.com/ElGuslml/GXNovaLauncher.git recomp_launcher
git -C recomp_launcher checkout v4.2.0
```

```cmake
include("${CMAKE_CURRENT_SOURCE_DIR}/recomp_launcher/RecompLauncher.cmake")
recomp_launcher_add(mygame_launcher
    OUTPUT_NAME "My Game Launcher"
    GAME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/launcher"
    RC "${CMAKE_CURRENT_SOURCE_DIR}/res/launcher.rc"
    SDK_DIR "${REXSDK_DIR}")
```

The files a game provides, the options of `recomp_launcher_add` and what a release needs for the updater are in
[`docs/integrating-a-game.md`](docs/integrating-a-game.md).

## Layout

| Path | What it is |
|---|---|
| `RecompLauncher.cmake` | What a game includes |
| `include/` | The headers a game includes |
| `src/core/` | The app, its shell, the options and the texts in five languages |
| `src/pages/` | One file per page |
| `src/services/` | What the pages use: install, updates, DLC, mod packs, profiles, save backups, controllers |
| `src/ui/` | Drawing and widgets, over Dear ImGui and Direct3D 11 (Metal on macOS) |
| `modules/guitar_hero/` | What only Guitar Hero games have |
| `fonts/`, `thirdparty/` | The embedded fonts and the third-party code |

## Versions

GXNova Launcher is released as tagged versions `vMAJOR.MINOR.PATCH`, the same in every game. The footer and the
Updates page show it beside the game's own version. [`CHANGELOG.md`](CHANGELOG.md) lists what each version brought and
what a game changes for it. Pin a tag.

## Games using GXNova Launcher

| Project | Game |
|---|---|
| [GHWoR: Ultimate Edition](https://github.com/ElGuslml/GHWoR-Ultimate-Edition) | Guitar Hero: Warriors of Rock |
| [GH5Recomp](https://github.com/ElGuslml/GH5Recomp) | Guitar Hero 5 |
| [BandHRecomp](https://github.com/ElGuslml/BandHRecomp) | Band Hero |
| [GHMetalRecomp](https://github.com/ElGuslml/GHMetalRecomp) | Guitar Hero: Metallica |
| [GHVanHRecomp](https://github.com/ElGuslml/GHVanHRecomp) | Guitar Hero: Van Halen |
| [GHSmashHRecomp](https://github.com/ElGuslml/GHSmashHRecomp) | Guitar Hero: Smash Hits |
| [GHAeroRecomp](https://github.com/ElGuslml/GHAeroRecomp) | Guitar Hero: Aerosmith |
| [TBRBRecomp](https://github.com/ElGuslml/TBRBRecomp) | The Beatles: Rock Band |
| [RB2Recomp](https://github.com/ElGuslml/RB2Recomp) | Rock Band 2 |
| [KameoRecomp](https://github.com/ElGuslml/KameoRecomp) | Kameo: Elements of Power |
| [PiratesAtWorldsEndRecomp](https://github.com/ElGuslml/PiratesAtWorldsEndRecomp) | Pirates of the Caribbean: At World's End |

Games move to new versions one at a time: not all of them have version 4's screens yet.

## Documentation

| Document | Contents |
|---|---|
| [`docs/integrating-a-game.md`](docs/integrating-a-game.md) | How a game takes the launcher |
| [`CHANGELOG.md`](CHANGELOG.md) | The versions |
| [`CONTRIBUTING.md`](CONTRIBUTING.md) | How to report a problem, send a change and make a release |
| [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) | The third-party code and fonts |

## Contributing

Bug reports and pull requests are welcome: see [`CONTRIBUTING.md`](CONTRIBUTING.md). A problem that shows in only one
game is best reported in that game's repository.

## Support

If GXNova Launcher helps your project, you can support the work on [Ko-fi](https://ko-fi.com/elguslml) ☕.

## Credits

GXNova Launcher is written by Gustavo Garcia ([@ElGuslml](https://github.com/ElGuslml)). With thanks to:

- [Panchovix](https://github.com/Panchovix): the graphics card and DLSS model rows, the volume up to 200 % and mod
  packs.
- [AletheiaXeno](https://github.com/AletheiaXeno): guitars on adapters through `gamecontrollerdb.txt`.
- shreddingvegeta: the fix that Eddie Van Halen's drill is based on.
- [KleitonMustaine](https://github.com/KleitonMustaine): the research that the character conversion is based on.

## License

GXNova Launcher's own code, the importers included, is under the GNU General Public License version 3 only
([`LICENSE`](LICENSE)), with [two additional terms](ADDITIONAL-TERMS.md). A game you share that includes it has to be
open source under GPL 3.0. Versions published before this change were released under the
[MIT license](licenses/MIT-before-gpl.txt). The fonts and the third-party code keep
their own licenses: see [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

GXNova Launcher is not affiliated with Microsoft, Activision or any other owner of the games named here. It contains
no game code or assets; the screenshots show games running from their owner's own copy.
