// The game's program as the launcher starts it: Play, and the tools the game runs for it (the achievements' list, a
// package's installation, the shaders' preparation).

#pragma once

#include <filesystem>
#include <string>

#include "game.h"
#include "gxnova.h"

namespace launcher {

// The start of its command line: the program in quotes, and --gxnova_play when the launcher is inside it (gxnova.h;
// recomp_launcher_add's IN_GAME). The arguments follow, each with its leading space.
inline std::wstring GameCommandLine(const std::filesystem::path& exe) {
  std::wstring line = L"\"" + exe.wstring() + L"\"";
#ifdef GXNOVA_IN_GAME
  line += L" ";
  line += gxnova::kPlayArgument;
#endif
  return line;
}

}  // namespace launcher
