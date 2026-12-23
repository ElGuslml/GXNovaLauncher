# Contributing to GXNova Launcher

The launcher is shared by every game that uses it, so a change here has to keep working for games you may never run.
For a quick question, or to talk about a larger change before writing it, join the
[Discord server](https://discord.gg/XQtM5TmNs8).

## Reporting a problem

A problem in only one game goes to that game's repository. A problem of the launcher itself, or of integrating it,
goes here, with:

- **the launcher's version** (in the footer) and the game with its version;
- **how the game was started:** by itself, from Steam or from RecompLauncher;
- **the device in use:** controller, guitar, drum kit, keyboard;
- **the launcher's log,** from the `logs` folder beside the game, and a screenshot.

## Sending a change

**Branches.** Pull requests target `main`.

**What a change must keep true.**
- **Every game still builds.** A new field or function a game must provide is a breaking change (see below). Prefer a
  field with a default, or a flag in `game_types.h` that is off where a game does not set it.
- **Nothing of one game in the common code.** It goes in that game's `launcher/` folder, or in a module if several
  games of a series need it.
- **Every new text comes in the five languages.**
- **No game code, assets or keys** in this repository.
- **The layout:** headers a game includes are in `include/`; the rest is under `src/` or `modules/`.

**Changelog.** Add a line under `## Unreleased` in [`CHANGELOG.md`](CHANGELOG.md), and say what a game changes, if
anything. Leave `include/launcher_version.h` as it is: the version is given when the release is made.

**Testing.** Say in the pull request which games you built and ran, and with which devices.

**Style.** English everywhere (code, comments, documents, commit messages). C++23; follow the surrounding code.
Comments say why.

## Versions

`vMAJOR.MINOR.PATCH`:

- **`MAJOR`:** a large change of the launcher, or one that every game has to adapt to.
- **`MINOR`:** new features. A game may have something to add; the changelog says what.
- **`PATCH`:** fixes a game takes as they are.

## Releases (maintainers)

1. Set the version in [`include/launcher_version.h`](include/launcher_version.h) (both lines).
2. In `CHANGELOG.md`, rename `## Unreleased` to `## X.Y.Z (date)`.
3. Commit it as `Version X.Y.Z`.
4. Tag `vX.Y.Z` (annotated: `git tag -a vX.Y.Z -m "GXNova Launcher X.Y.Z (CHANGELOG.md)"`), and push `main` and the
   tag.
5. Create a GitHub release from the tag, with that version's `CHANGELOG.md` section as its notes.
6. Move each game's submodule to the tag, and build and open its launcher.

## License

GXNova Launcher is under [GPL 3.0](LICENSE) with [additional terms](ADDITIONAL-TERMS.md). By sending a pull request you
agree that your contribution is
released under it.
