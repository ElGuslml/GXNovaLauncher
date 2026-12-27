// The launcher outside Windows (platform.h): what POSIX has. What needs macOS' own frameworks is platform_mac.mm.

#include "install_folder.h"
#include "platform.h"

#ifndef _WIN32

#include <CoreFoundation/CoreFoundation.h>
#include <crt_externs.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <climits>
#include <cstring>
#include <thread>

extern char** environ;

namespace {

// Windows-1252's 0x80 to 0x9F; the rest is Latin-1. 0: no character.
constexpr uint16_t kCp1252[32] = {0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                                  0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                                  0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};

// The next character of a UTF-8 text; false for a byte that is not one's (skipped alone).
bool NextUtf8(const uint8_t* text, size_t size, size_t& at, uint32_t& c) {
  const uint8_t b = text[at];
  if (b < 0x80) {
    c = b;
    ++at;
    return true;
  }
  const size_t n = b >= 0xC2 && b < 0xE0 ? 2 : b >= 0xE0 && b < 0xF0 ? 3 : b >= 0xF0 && b < 0xF5 ? 4 : 0;
  if (n == 0 || at + n > size) {
    ++at;
    return false;
  }
  c = b & (0x7F >> n);
  for (size_t k = 1; k < n; ++k) {
    if ((text[at + k] & 0xC0) != 0x80) {
      ++at;
      return false;
    }
    c = (c << 6) | (text[at + k] & 0x3F);
  }
  if ((n == 3 && (c < 0x800 || (c >= 0xD800 && c < 0xE000))) || (n == 4 && (c < 0x10000 || c > 0x10FFFF))) {
    ++at;
    return false;
  }
  at += n;
  return true;
}

void AppendUtf8(std::string& out, uint32_t c) {
  if (c < 0x80) {
    out += char(c);
  } else if (c < 0x800) {
    out += char(0xC0 | (c >> 6));
    out += char(0x80 | (c & 0x3F));
  } else if (c < 0x10000) {
    out += char(0xE0 | (c >> 12));
    out += char(0x80 | ((c >> 6) & 0x3F));
    out += char(0x80 | (c & 0x3F));
  } else {
    out += char(0xF0 | (c >> 18));
    out += char(0x80 | ((c >> 12) & 0x3F));
    out += char(0x80 | ((c >> 6) & 0x3F));
    out += char(0x80 | (c & 0x3F));
  }
}

// A result put in the caller's buffer, or its length asked for.
template <typename Text, typename Char>
int Give(const Text& result, Char* out, int out_size) {
  if (!out || out_size == 0) return int(result.size());
  if (result.size() > size_t(out_size)) return 0;
  std::copy(result.begin(), result.end(), out);
  return int(result.size());
}

}  // namespace

int MultiByteToWideChar(UINT code_page, DWORD flags, const char* text, int size, wchar_t* out, int out_size) {
  const size_t length = size < 0 ? std::strlen(text) + 1 : size_t(size);
  const auto* bytes = reinterpret_cast<const uint8_t*>(text);
  std::wstring wide;
  wide.reserve(length);
  if (code_page == CP_UTF8) {
    for (size_t i = 0; i < length;) {
      uint32_t c = 0;
      if (NextUtf8(bytes, length, i, c)) {
        wide += wchar_t(c);
      } else if (flags & MB_ERR_INVALID_CHARS) {
        return 0;
      } else {
        wide += wchar_t(0xFFFD);
      }
    }
  } else {
    for (size_t i = 0; i < length; ++i) {
      const uint8_t b = bytes[i];
      const uint16_t special = b >= 0x80 && b < 0xA0 ? kCp1252[b - 0x80] : 0;
      wide += wchar_t(special ? special : b);
    }
  }
  return Give(wide, out, out_size);
}

int WideCharToMultiByte(UINT code_page, DWORD, const wchar_t* text, int size, char* out, int out_size, const char*,
                        BOOL* used_fallback) {
  const size_t length = size < 0 ? std::wcslen(text) + 1 : size_t(size);
  std::string narrow;
  narrow.reserve(length);
  if (used_fallback) *used_fallback = FALSE;
  for (size_t i = 0; i < length; ++i) {
    uint32_t c = uint32_t(text[i]);
    if (code_page == CP_UTF8) {
      // A pair of UTF-16 halves, from the games' texts read 16 bits at a time.
      if (c >= 0xD800 && c < 0xDC00 && i + 1 < length && uint32_t(text[i + 1]) >= 0xDC00 && uint32_t(text[i + 1]) < 0xE000) {
        c = 0x10000 + ((c - 0xD800) << 10) + (uint32_t(text[++i]) - 0xDC00);
      } else if ((c >= 0xD800 && c < 0xE000) || c > 0x10FFFF) {
        c = 0xFFFD;
      }
      AppendUtf8(narrow, c);
      continue;
    }
    if (c < 0x80 || (c >= 0xA0 && c < 0x100)) {
      narrow += char(c);
      continue;
    }
    const auto* at = std::find(std::begin(kCp1252), std::end(kCp1252), uint16_t(c));
    if (c < 0x10000 && at != std::end(kCp1252)) {
      narrow += char(0x80 + (at - std::begin(kCp1252)));
    } else if (c >= 0x80 && c < 0xA0 && !kCp1252[c - 0x80]) {
      narrow += char(c);  // the five bytes without a character
    } else {
      narrow += '?';
      if (used_fallback) *used_fallback = TRUE;
    }
  }
  return Give(narrow, out, out_size);
}

BOOL MoveFileExW(const char* from, const char* to, DWORD flags) {
  std::error_code ec;
  if (!(flags & MOVEFILE_REPLACE_EXISTING) && std::filesystem::exists(to, ec)) {
    errno = EEXIST;
    return FALSE;
  }
  if (std::rename(from, to) == 0) return TRUE;
  if (errno == EXDEV && (flags & MOVEFILE_COPY_ALLOWED)) {
    std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, ec);
    if (!ec) {
      std::filesystem::remove(from, ec);
      return TRUE;
    }
    errno = ec.value();
  }
  return FALSE;
}

const wchar_t* GetCommandLineW() {
  static const std::wstring line = [] {
    std::wstring all;
    const int count = *_NSGetArgc();
    char** arguments = *_NSGetArgv();
    for (int i = 0; i < count; ++i) {
      std::wstring argument = launcher::platform::Wide(arguments[i]);
      if (i) all += L' ';
      if (i && !argument.empty() && argument.find_first_of(L" \t\"") == std::wstring::npos) {
        all += argument;
        continue;
      }
      // In quotes; one inside, and the backslashes before it, after a backslash.
      all += L'"';
      size_t slashes = 0;
      for (wchar_t c : argument) {
        if (c == L'\\') {
          ++slashes;
        } else {
          if (c == L'"') all.append(slashes + 1, L'\\');
          slashes = 0;
        }
        all += c;
      }
      all.append(slashes, L'\\');
      all += L'"';
    }
    return all;
  }();
  return line.c_str();
}

BOOL QueryUnbiasedInterruptTime(ULONGLONG* time) {
  *time = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 100;  // stops while the Mac sleeps
  return TRUE;
}

BOOL SetThreadPriority(int, int priority) {
  const qos_class_t qos = priority == THREAD_MODE_BACKGROUND_BEGIN ? QOS_CLASS_BACKGROUND
                          : priority == THREAD_MODE_BACKGROUND_END ? QOS_CLASS_DEFAULT
                          : priority < 0                           ? QOS_CLASS_UTILITY
                                                                   : QOS_CLASS_DEFAULT;
  return pthread_set_qos_class_self_np(qos, 0) == 0;
}

namespace launcher::platform {

std::string Utf8(const std::wstring& text) {
  std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr)), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), int(out.size()), nullptr, nullptr);
  return out;
}

std::wstring Wide(const std::string& text) {
  std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0)), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), out.data(), int(out.size()));
  return out;
}

std::filesystem::path ExecutableFolder() { return ExecutablePath().parent_path(); }

std::filesystem::path AppBundle() {
  const std::filesystem::path folder = ExecutableFolder();
  if (folder.filename() != "MacOS" || folder.parent_path().filename() != "Contents") return {};
  return folder.parent_path().parent_path();
}

namespace {

// The .app where the player has it. macOS may run a downloaded one from a read-only copy under another path (App
// Translocation), and only the Security framework knows the first one: functions without a header, looked up by name.
std::filesystem::path OriginalBundle(const std::filesystem::path& bundle) {
  using IsTranslocated = bool (*)(CFURLRef, bool*, CFErrorRef*);
  using OriginalPath = CFURLRef (*)(CFURLRef, CFErrorRef*);
  void* security = dlopen("/System/Library/Frameworks/Security.framework/Security", RTLD_LAZY);
  if (!security) return bundle;
  const auto is_translocated = reinterpret_cast<IsTranslocated>(dlsym(security, "SecTranslocateIsTranslocatedURL"));
  const auto original_path =
      reinterpret_cast<OriginalPath>(dlsym(security, "SecTranslocateCreateOriginalPathForURL"));
  if (!is_translocated || !original_path) return bundle;
  std::filesystem::path result = bundle;
  const std::string text = bundle.string();
  CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(text.data()),
                                                         CFIndex(text.size()), true);
  if (!url) return bundle;
  if (bool translocated = false; is_translocated(url, &translocated, nullptr) && translocated) {
    if (CFURLRef original = original_path(url, nullptr)) {
      UInt8 path[PATH_MAX];
      if (CFURLGetFileSystemRepresentation(original, true, path, sizeof(path))) {
        result = std::filesystem::path(reinterpret_cast<const char*>(path));
      }
      CFRelease(original);
    }
  }
  CFRelease(url);
  return result;
}

// A folder of the player's or of the Mac's, where an .app may be on its own.
bool SharedFolder(const std::filesystem::path& folder) {
  if (folder == folder.root_path() || folder.parent_path() == "/Volumes") return true;
  const std::filesystem::path home = HomeFolder();
  for (const std::filesystem::path& shared : {std::filesystem::path("/Applications"), home, home / "Applications",
                                              home / "Desktop", home / "Downloads", home / "Documents"}) {
    std::error_code ec;
    if (std::filesystem::equivalent(folder, shared, ec)) return true;
  }
  return false;
}

}  // namespace

std::filesystem::path InstallFolder() {
  static const std::filesystem::path folder = [] {
    const std::filesystem::path running = AppBundle();
    if (running.empty()) return ExecutableFolder();
    const std::filesystem::path bundle = OriginalBundle(running);
    const std::filesystem::path beside = bundle.parent_path();
    return SharedFolder(beside) ? beside / bundle.stem() : beside;
  }();
  return folder;
}

bool FolderWritable(const std::filesystem::path& folder) {
  std::error_code ec;
  std::filesystem::create_directories(folder, ec);
  std::string probe = (folder / ".write_test_XXXXXX").string();
  const int file = mkstemp(probe.data());
  if (file < 0) return false;
  close(file);
  unlink(probe.c_str());
  return true;
}

std::filesystem::path HomeFolder() {
  const char* home = std::getenv("HOME");
  return home && *home ? std::filesystem::path(home) : std::filesystem::path("/tmp");
}

std::string ErrorMessage(int error_number) { return std::strerror(error_number); }

std::optional<std::string> Environment(const char* name) {
  const char* value = std::getenv(name);
  if (!value) return std::nullopt;
  return std::string(value);
}

std::vector<std::string> SplitCommandLine(const std::wstring& line) {
  std::vector<std::string> out;
  size_t i = 0;
  const auto space = [](wchar_t c) { return c == L' ' || c == L'\t'; };
  while (true) {
    while (i < line.size() && space(line[i])) ++i;
    if (i >= line.size()) return out;
    std::wstring argument;
    bool quoted = false;
    while (i < line.size() && (quoted || !space(line[i]))) {
      size_t slashes = 0;
      while (i < line.size() && line[i] == L'\\') ++slashes, ++i;
      if (i < line.size() && line[i] == L'"') {
        argument.append(slashes / 2, L'\\');
        if (slashes % 2) {
          argument += L'"';
        } else {
          quoted = !quoted;
        }
        ++i;
      } else {
        argument.append(slashes, L'\\');
        if (i < line.size() && (quoted || !space(line[i]))) argument += line[i++];
      }
    }
    out.push_back(Utf8(argument));
  }
}

bool Process::Start(const std::filesystem::path& exe, const std::wstring& command_line,
                    const std::filesystem::path& folder, bool quiet) {
  Kill();
  exited_ = false;
  exit_code_ = 0;
  error_ = 0;
  std::vector<std::string> storage = SplitCommandLine(command_line);
  if (storage.empty()) storage.push_back(exe.string());
  storage[0] = exe.string();
  std::vector<char*> arguments;
  for (std::string& s : storage) arguments.push_back(s.data());
  arguments.push_back(nullptr);
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  if (!folder.empty()) posix_spawn_file_actions_addchdir_np(&actions, folder.c_str());
  if (quiet) {
    posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
  }
  pid_t pid = 0;
  error_ = posix_spawn(&pid, exe.c_str(), &actions, nullptr, arguments.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  if (error_ != 0) {
    exited_ = true;
    return false;
  }
  pid_ = pid;
  return true;
}

bool Process::Exited() {
  if (pid_ <= 0 || exited_) return true;
  int status = 0;
  const pid_t result = waitpid(pid_, &status, WNOHANG);
  if (result == pid_ || (result < 0 && errno == ECHILD)) {
    exited_ = true;
    exit_code_ = result != pid_       ? 0
                 : WIFSIGNALED(status) ? uint32_t(128 + WTERMSIG(status))
                                       : uint32_t(WEXITSTATUS(status));
  }
  return exited_;
}

bool Process::Wait(std::chrono::milliseconds timeout) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (!Exited()) {
    if (timeout.count() >= 0 && std::chrono::steady_clock::now() >= deadline) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  return true;
}

void Process::Kill() {
  if (pid_ > 0 && !Exited()) {
    kill(pid_, SIGKILL);
    Wait(std::chrono::seconds(5));
  }
  pid_ = 0;
}

}  // namespace launcher::platform

#endif  // !_WIN32
