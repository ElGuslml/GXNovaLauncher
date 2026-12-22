// The system the launcher runs on. Windows: <windows.h>, whose calls the shared code uses as they are. macOS
// (platform_posix.cpp, platform_mac.mm): the few of those calls the shared code needs, with the same names, arguments
// and results, so that a file is one for both; and launcher::platform, what Windows does another way (starting
// programs, the folders, SHA-256). A part that is only one system's has its own file (main.cpp / main_mac.cpp,
// net.cpp / net_curl.cpp, picture.cpp / picture_mac.mm, ui/gfx.cpp / ui/gfx_metal.mm) or an #ifdef.
//
// Paths: std::filesystem's, wide or not, are UTF-8 underneath on macOS; wchar_t is a whole character there (32 bits).

#pragma once

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#else  // macOS

#include <objc/objc.h>  // BOOL: Objective-C's here (a bool), for the .mm files' sake
#include <strings.h>
#include <unistd.h>
#include <wchar.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// --- Windows' names ---

using WORD = uint16_t;
using DWORD = uint32_t;
using UINT = unsigned int;
using ULONGLONG = unsigned long long;
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif

// Text. Code pages: UTF-8 and Windows-1252 (old charts and packages).
constexpr UINT CP_UTF8 = 65001;
constexpr DWORD MB_ERR_INVALID_CHARS = 0x8;   // 0 for a text that is not valid UTF-8
constexpr DWORD WC_NO_BEST_FIT_CHARS = 0x400;
// `size` -1: up to the zero, included. A null `out`, or `out_size` 0: the length it needs. 0 when it does not fit.
int MultiByteToWideChar(UINT code_page, DWORD flags, const char* text, int size, wchar_t* out, int out_size);
int WideCharToMultiByte(UINT code_page, DWORD flags, const wchar_t* text, int size, char* out, int out_size,
                        const char* fallback, BOOL* used_fallback);
// Accented letters too; each character on its own ("ß" stays).
DWORD CharLowerBuffW(wchar_t* text, DWORD size);
DWORD CharUpperBuffW(wchar_t* text, DWORD size);
// Letters and their marks apart (D), a shape of another as that one too (KD). `size` characters (not -1).
constexpr int NormalizationD = 2, NormalizationKD = 6;
int NormalizeString(int form, const wchar_t* text, int size, wchar_t* out, int out_size);

// Errors: errno, under the names the shared code asks for.
constexpr DWORD ERROR_SUCCESS = 0;
constexpr DWORD ERROR_FILE_NOT_FOUND = ENOENT;
constexpr DWORD ERROR_PATH_NOT_FOUND = ENOTDIR;
constexpr DWORD ERROR_ACCESS_DENIED = EACCES;
constexpr DWORD ERROR_SHARING_VIOLATION = EBUSY;
constexpr DWORD ERROR_LOCK_VIOLATION = ETXTBSY;
constexpr DWORD ERROR_HANDLE_EOF = EPIPE;
inline DWORD GetLastError() { return DWORD(errno); }

// A file replaced whole: rename(), or a copy between volumes when MOVEFILE_COPY_ALLOWED says so.
constexpr DWORD MOVEFILE_REPLACE_EXISTING = 0x1;
constexpr DWORD MOVEFILE_COPY_ALLOWED = 0x2;
constexpr DWORD MOVEFILE_WRITE_THROUGH = 0x8;
BOOL MoveFileExW(const char* from, const char* to, DWORD flags);

// The program's command line, each argument in quotes when it has spaces (Windows' rules).
const wchar_t* GetCommandLineW();

// Time without the computer's sleep, in 100 ns units.
BOOL QueryUnbiasedInterruptTime(ULONGLONG* time);
inline ULONGLONG GetTickCount64() { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1'000'000; }
inline DWORD GetCurrentProcessId() { return DWORD(getpid()); }
inline int MulDiv(int number, int numerator, int denominator) {
  if (denominator == 0) return -1;
  const long long product = (long long)number * numerator;
  return int((product + (product >= 0 ? denominator / 2 : -denominator / 2)) / denominator);
}

// This thread behind the others (the scans), or in the background for as long as BEGIN .. END.
constexpr int THREAD_PRIORITY_BELOW_NORMAL = -1;
constexpr int THREAD_MODE_BACKGROUND_BEGIN = 0x10000;
constexpr int THREAD_MODE_BACKGROUND_END = 0x20000;
inline int GetCurrentThread() { return 0; }
BOOL SetThreadPriority(int thread, int priority);

// The user's language (Windows' ids of the languages the launcher and the games have; English for the others).
constexpr WORD LANG_CHINESE = 0x04, LANG_GERMAN = 0x07, LANG_ENGLISH = 0x09, LANG_SPANISH = 0x0A, LANG_FRENCH = 0x0C,
               LANG_ITALIAN = 0x10, LANG_JAPANESE = 0x11, LANG_KOREAN = 0x12, LANG_POLISH = 0x15,
               LANG_PORTUGUESE = 0x16, LANG_RUSSIAN = 0x19;
constexpr WORD SUBLANG_CHINESE_TRADITIONAL = 0x01, SUBLANG_CHINESE_SIMPLIFIED = 0x02;
constexpr WORD PRIMARYLANGID(WORD id) { return WORD(id & 0x3FF); }
constexpr WORD SUBLANGID(WORD id) { return WORD(id >> 10); }
WORD GetUserDefaultUILanguage();

// --- Microsoft's C runtime ---

inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int _wcsicmp(const wchar_t* a, const wchar_t* b) { return wcscasecmp(a, b); }
// A path's own characters are char here.
inline int _wcsicmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int localtime_s(std::tm* out, const std::time_t* time) { return localtime_r(time, out) ? 0 : 1; }
inline std::time_t _mkgmtime(std::tm* time) { return timegm(time); }
#define sscanf_s sscanf

// --- What Windows does another way ---

namespace launcher::platform {

// UTF-8 <-> wide.
std::string Utf8(const std::wstring& text);
std::wstring Wide(const std::string& text);

// The running program, and its folder (inside an app bundle: Contents/MacOS).
std::filesystem::path ExecutablePath();
std::filesystem::path ExecutableFolder();
// The .app the program runs in (GHWoRRecomp.app); empty for a build run from its folder.
std::filesystem::path AppBundle();
// The folder of the launcher's and the game's own files: the options, userdata/, logs/. The program's folder, as on
// Windows; for an app bundle, which is signed and may be read-only, ~/Library/Application Support/<name>, where the SDK
// puts the game's (rex::platform::GetUserConfigFolder; `name`: its app.name, game::kDocumentsFolder).
std::filesystem::path DataFolder(const char* name);
// Where the game's files are, or go when there are none yet: assets/ in the program's folder; for an app bundle,
// assets/ beside the .app when it has the game or can be written, else in DataFolder (an .app opened from its download,
// which macOS runs from a read-only copy elsewhere). The game looks in the same order (src/startup.cpp).
std::filesystem::path GameFiles(const char* name, const char* disc_executable);

std::filesystem::path HomeFolder();
std::filesystem::path DocumentsFolder();
std::filesystem::path ApplicationSupportFolder();
std::optional<std::string> Environment(const char* name);

// The user's language and region ("es-MX", "zh-Hans-CN"); the user's name, or empty.
std::string PreferredLanguage();
std::string UserName();
// "20 de diciembre de 2026" in the language of `locale` ("es_ES"), as `pattern` (Unicode's: "d 'de' MMMM") says.
std::string DateText(std::time_t time, const char* locale, const char* pattern);
// The Finder's order of two names: numbers by their value ("Tier 2" before "Tier 10"). < 0, 0, > 0.
int CompareNames(const std::string& a, const std::string& b);

bool IsLetter(uint32_t character);

// Whether programs should move things (System Settings > Accessibility > Reduce motion is off).
bool MotionWanted();

// "macOS 26.5 (25F71), Mac17,3, Apple M5".
std::string SystemText();
std::string ProcessorName();
uint64_t AvailableMemory();
// The graphics card's name.
std::string GraphicsName();

// The displays, the primary first and then the system's order (SDL's, which the SDK's ui.monitor counts in). `pixels`:
// the panel's own; the work area (without the menu bar and the Dock) and `modes`, the sizes a window can have, in
// points, as SDL's windows and the SDK's window_width take them.
struct Display {
  std::string name;
  bool primary = false;
  int pixels_width = 0, pixels_height = 0;
  int work_left = 0, work_top = 0, work_right = 0, work_bottom = 0;
  std::vector<std::pair<int, int>> modes;
  double refresh = 60.0;
};
std::vector<Display> Displays();
// A stable key of the volume a folder is on (its UUID), or empty; and whether it is a hard disk.
std::string VolumeKey(const std::filesystem::path& folder, bool* spinning);
// A font file of the system's by its PostScript or family name; empty if it is not there.
std::filesystem::path SystemFont(const char* name);

std::string ErrorMessage(int error_number);
// Opens a folder, a file or an address with its program.
bool OpenInSystem(const std::string& path_or_url);
bool MoveToTrash(const std::filesystem::path& path);

// SHA-256, fed in pieces (CommonCrypto).
class Sha256 {
 public:
  Sha256();
  ~Sha256();
  Sha256(const Sha256&) = delete;
  Sha256& operator=(const Sha256&) = delete;
  void Add(const void* data, size_t size);
  bool Finish(uint8_t digest[32]);

 private:
  void* context_;
};

// A command line's arguments (Windows' rules), the program first.
std::vector<std::string> SplitCommandLine(const std::wstring& line);

// A program the launcher starts and waits for: ended when this object goes, as Windows' job objects do. A launcher that
// ends without it (killed) leaves it running.
class Process {
 public:
  Process() = default;
  ~Process() { Kill(); }
  Process(const Process&) = delete;
  Process& operator=(const Process&) = delete;

  // `command_line`: the program in quotes and its arguments. `quiet`: a tool, its output thrown away. False when it
  // could not start (error(), errno's).
  bool Start(const std::filesystem::path& exe, const std::wstring& command_line, const std::filesystem::path& folder,
             bool quiet = false);
  int error() const { return error_; }
  uint32_t id() const { return uint32_t(pid_); }
  bool Exited();
  // Waits that long at most (negative: for ever); whether it has exited.
  bool Wait(std::chrono::milliseconds timeout);
  // Its exit code, or 128 and the signal that ended it.
  uint32_t ExitCode() const { return exit_code_; }
  // Ends it at once.
  void Kill();
  // Lets it go on by itself: no longer ended with this object.
  void Release() { pid_ = 0; }
  // A window of its own is on screen.
  bool WindowShown() const;

 private:
  int pid_ = 0;
  bool exited_ = true;
  uint32_t exit_code_ = 0;
  int error_ = 0;
};

// This program's windows in front; and handing the front to a program it starts: when that one asks for it (its window
// opens), or `now`.
void Activate();
void LetActivate(uint32_t process, bool now = false);
// This program's icon in the Dock: gone while the game, a program of the same .app with an icon of its own, runs.
void ShowInDock(bool shown);
// The program in front, for the log.
std::string FrontProgram();

}  // namespace launcher::platform

#endif  // _WIN32
