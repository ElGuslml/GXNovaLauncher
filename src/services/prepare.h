// The game's setup step for RecompLauncher (its recomplauncher.json's prepare: GHWoRRecomp.exe --prepare
// --game=<the player's copy>): what GXNova's first run and "Compiling shaders" do, with no window. RecompLauncher runs it
// after its Easy Setup checked the copy, and again after each new release (then without --game: keeps_copy, the game's
// files are already in assets\).
//
//   1. The copy checked as the first run checks it: an Xbox 360 disc image (.iso) or a folder with default.xex, this game
//      in this version. A wrong one: "wrong-input game <why>" (RecompLauncher puts the player back on that row).
//   2. Its files into assets\ next to the program (the image extracted, a folder copied), default.xex last; skipped when
//      assets\ already has them.
//   3. NativeXRenderer's pipelines compiled when they are not (pipelines.h): a failure only leaves the game compiling
//      them as it draws.
//   4. gxnova_prepared.toml written last (RecompLauncher's data folder, or next to the program): this version. With it,
//      the files and the pipelines in place, the step prints "progress 1 Already built" and ends at once.
//
// It prints RecompLauncher's progress lines ("progress 0.4 Extracting…", UTF-8) on its standard output and logs them in
// the launcher's log. Exit codes: 0 done, 2 a wrong copy, 3 no copy and no files, 4 not enough space, 5 the files could
// not be written.

#pragma once

#include <filesystem>

namespace launcher {

// The step's argument (gxnova.h's HasArgument): main.cpp runs RunPrepare instead of the launcher's window.
inline constexpr const wchar_t* kPrepareArgument = L"--prepare";

int RunPrepare(const std::filesystem::path& exe_dir);

// The step's marker (above), for recomplauncher.json's prepare.done.
std::filesystem::path PreparedMarker(const std::filesystem::path& exe_dir);

}  // namespace launcher
