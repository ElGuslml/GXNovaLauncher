// GXNova Launcher in a game's program: the one file a game needs (no library to link; gxnova.dll beside the executable).
//
// The launcher is gxnova.dll. A game ships it in one of two ways:
//   - a launcher of its own: gxnova_host.cpp's small program beside the game's, which opens it;
//   - inside the game's own program, one executable for both: the game's main asks first, before anything else starts,
//
//       int wmain() {
//         if (int code = 0; gxnova::OpenLauncher(&code)) return code;
//         ...the game, as always
//       }
//
// Then the program opens the launcher, and Play starts the same program again with --gxnova_play, which makes
// OpenLauncher return false at once. The launcher stays while the game runs and is back when it ends. --gxnova_play also
// starts the game directly from a shortcut. Without gxnova.dll the program is the game alone.
//
// macOS: the same, with libgxnova.dylib beside the executable and the game's own program only (no launcher apart).

#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#define GXNOVA_CALL __cdecl
#else
#include <crt_externs.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>

#include <cstdint>
#include <cstring>
#define GXNOVA_CALL
#endif

#include <cwchar>
#include <string>

// What the DLL's only function takes. `size` is the caller's sizeof: a later version adds its fields at the end.
struct GXNovaStart {
  unsigned size;
  int in_game;  // 1: called by the game's own program; 0: by the launcher's
};
extern "C" typedef int(GXNOVA_CALL* GXNovaRunFunction)(const GXNovaStart*);

namespace gxnova {

// The program starts the game, not the launcher.
inline constexpr const wchar_t* kPlayArgument = L"--gxnova_play";

#ifdef _WIN32

// Whether the command line has `argument` whole (in quotes or not).
inline bool HasArgument(const wchar_t* argument) {
  const size_t length = std::wcslen(argument);
  for (const wchar_t* at = std::wcsstr(GetCommandLineW(), argument); at; at = std::wcsstr(at + 1, argument)) {
    const wchar_t before = at == GetCommandLineW() ? L' ' : at[-1];
    const wchar_t after = at[length];
    const auto edge = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'"' || c == L'\0'; };
    if (edge(before) && edge(after)) return true;
  }
  return false;
}

// Opens gxnova.dll's launcher and waits for it to close; its exit code. False when the DLL is missing or is not one
// this header knows.
inline bool RunLauncher(int in_game, int* exit_code) {
  std::wstring path(MAX_PATH, L'\0');
  for (;;) {
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    if (length == 0) return false;
    if (length < path.size()) {
      path.resize(length);
      break;
    }
    path.resize(path.size() * 2);
  }
  path.resize(path.find_last_of(L"\\/") + 1);
  path += L"gxnova.dll";
  // By its whole path, never a DLL of that name elsewhere; what it needs, from its own folder.
  const HMODULE module =
      LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (!module) return false;
  const auto run = reinterpret_cast<GXNovaRunFunction>(reinterpret_cast<void*>(GetProcAddress(module, "GXNovaRun")));
  if (!run) return false;
  const GXNovaStart start{sizeof(GXNovaStart), in_game};
  *exit_code = run(&start);
  return true;
}

#else  // macOS: libgxnova.dylib, beside the executable (in an .app, Contents/MacOS)

// Whether the program was given `argument`.
inline bool HasArgument(const wchar_t* argument) {
  const std::string wanted(argument, argument + std::wcslen(argument));  // ASCII
  char** arguments = *_NSGetArgv();
  for (int i = 1, count = *_NSGetArgc(); i < count; ++i) {
    if (wanted == arguments[i]) return true;
  }
  return false;
}

// Opens libgxnova.dylib's launcher and waits for it to close; its exit code. False when the library is missing or is
// not one this header knows.
inline bool RunLauncher(int in_game, int* exit_code) {
  uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string path(size, '\0');
  if (_NSGetExecutablePath(path.data(), &size) != 0) return false;
  path.resize(std::strlen(path.c_str()));
  path.resize(path.find_last_of('/') + 1);
  path += "libgxnova.dylib";
  void* const library = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!library) return false;
  const auto run = reinterpret_cast<GXNovaRunFunction>(dlsym(library, "GXNovaRun"));
  if (!run) return false;
  const GXNovaStart start{sizeof(GXNovaStart), in_game};
  *exit_code = run(&start);
  return true;
}

#endif

// For a game's own program: true when the launcher was opened and closed, the program's exit code in `exit_code`; false
// when the game has to start.
inline bool OpenLauncher(int* exit_code) { return !HasArgument(kPlayArgument) && RunLauncher(1, exit_code); }

}  // namespace gxnova
