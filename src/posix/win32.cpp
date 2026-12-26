// The part of Win32 the launcher uses, on POSIX systems (windows.h in this folder says what it is for).

#include "windows.h"

#include "bcrypt.h"
#include "shellapi.h"
#include "shlobj.h"

#include <dirent.h>
#include <fcntl.h>
#include <locale.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wctype.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

extern char** environ;

namespace fs = std::filesystem;

namespace {

BOOL Fail(int code) {
  errno = code;
  return FALSE;
}

// The characters' kinds and cases whatever the program's locale is ("C" by default, ASCII alone).
locale_t Unicode() {
  static const locale_t locale = [] {
    locale_t made = newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr);
    return made ? made : newlocale(LC_CTYPE_MASK, "en_US.UTF-8", nullptr);
  }();
  return locale;
}
wchar_t Lower(wchar_t c) { return Unicode() ? wchar_t(towlower_l(wint_t(c), Unicode())) : wchar_t(towlower(wint_t(c))); }
wchar_t Upper(wchar_t c) { return Unicode() ? wchar_t(towupper_l(wint_t(c), Unicode())) : wchar_t(towupper(wint_t(c))); }

// Windows-1252's 0x80-0x9F; the others are Unicode's own.
constexpr std::array<uint16_t, 32> k1252 = {0x20AC, 0x81,   0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
                                            0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D,   0x017D, 0x8F,
                                            0x90,   0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
                                            0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D,   0x017E, 0x0178};

// What a call that fills `size` characters returns: how many there are, or 0 when they do not fit; `size` 0 only asks.
template <typename Char>
int Give(const std::basic_string<Char>& text, Char* out, int size) {
  if (size == 0) return int(text.size());
  if (size_t(size) < text.size()) return Fail(ENOBUFS);
  std::copy(text.begin(), text.end(), out);
  return int(text.size());
}

std::wstring Wide(std::string_view utf8) {
  const int length = utf8.empty() ? 0 : MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
  std::wstring wide(size_t(length), L'\0');
  if (length) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), wide.data(), length);
  return wide;
}

std::string Narrow(std::wstring_view wide) {
  const int length =
      wide.empty() ? 0 : WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), nullptr, 0, nullptr, nullptr);
  std::string utf8(size_t(length), '\0');
  if (length) WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), utf8.data(), length, nullptr, nullptr);
  return utf8;
}

}  // namespace

// --- Errors ---

DWORD FormatMessageW(DWORD, const void*, DWORD code, DWORD, wchar_t* buffer, DWORD, void*) {
  const std::wstring text = Wide(std::strerror(int(code)));
  auto* copy = static_cast<wchar_t*>(std::malloc((text.size() + 1) * sizeof(wchar_t)));
  if (!copy) return 0;
  std::copy_n(text.c_str(), text.size() + 1, copy);
  *reinterpret_cast<wchar_t**>(buffer) = copy;
  return DWORD(text.size());
}

// --- Text ---

int MultiByteToWideChar(UINT code_page, DWORD flags, const char* text, int length, wchar_t* out, int size) {
  const size_t count = length < 0 ? std::strlen(text) + 1 : size_t(length);
  const auto* bytes = reinterpret_cast<const unsigned char*>(text);
  std::wstring wide;
  wide.reserve(count);
  for (size_t i = 0; i < count;) {
    const unsigned char c = bytes[i];
    if (code_page != CP_UTF8) {
      wide += wchar_t(c >= 0x80 && c < 0xA0 ? k1252[c - 0x80] : c);
      ++i;
      continue;
    }
    const int more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
    uint32_t code = more <= 0 ? c : c & (0x3Fu >> more);
    bool valid = more >= 0 && i + size_t(more) < count;
    for (int k = 1; valid && k <= more; ++k) {
      valid = (bytes[i + size_t(k)] & 0xC0) == 0x80;
      code = (code << 6) | (bytes[i + size_t(k)] & 0x3F);
    }
    // Longer than needed, half a pair, past the last character.
    valid = valid && !(more == 2 && code < 0x800) && !(more == 3 && (code < 0x10000 || code > 0x10FFFF)) &&
            !(code >= 0xD800 && code < 0xE000);
    if (!valid) {
      if (flags & MB_ERR_INVALID_CHARS) return Fail(EILSEQ);
      wide += wchar_t(0xFFFD);
      ++i;
      continue;
    }
    wide += wchar_t(code);
    i += size_t(more) + 1;
  }
  return Give(wide, out, size);
}

int WideCharToMultiByte(UINT code_page, DWORD, const wchar_t* text, int length, char* out, int size, const char*,
                        BOOL* lost) {
  const size_t count = length < 0 ? wcslen(text) + 1 : size_t(length);
  std::string bytes;
  bytes.reserve(count);
  if (lost) *lost = FALSE;
  for (size_t i = 0; i < count; ++i) {
    uint32_t c = uint32_t(text[i]);
    // UTF-16's pairs, from text read as it is in a file.
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < count && uint32_t(text[i + 1]) >= 0xDC00 && uint32_t(text[i + 1]) < 0xE000) {
      c = 0x10000 + ((c - 0xD800) << 10) + (uint32_t(text[++i]) - 0xDC00);
    }
    if (code_page != CP_UTF8) {
      if (c < 0x80 || (c >= 0xA0 && c < 0x100)) {
        bytes += char(c);
      } else if (const auto at = std::find(k1252.begin(), k1252.end(), c); at != k1252.end()) {
        bytes += char(0x80 + (at - k1252.begin()));
      } else {
        bytes += '?';
        if (lost) *lost = TRUE;
      }
      continue;
    }
    if ((c >= 0xD800 && c < 0xE000) || c > 0x10FFFF) c = 0xFFFD;
    if (c < 0x80) {
      bytes += char(c);
    } else if (c < 0x800) {
      bytes += {char(0xC0 | (c >> 6)), char(0x80 | (c & 0x3F))};
    } else if (c < 0x10000) {
      bytes += {char(0xE0 | (c >> 12)), char(0x80 | ((c >> 6) & 0x3F)), char(0x80 | (c & 0x3F))};
    } else {
      bytes += {char(0xF0 | (c >> 18)), char(0x80 | ((c >> 12) & 0x3F)), char(0x80 | ((c >> 6) & 0x3F)),
                char(0x80 | (c & 0x3F))};
    }
  }
  return Give(bytes, out, size);
}

DWORD CharUpperBuffW(wchar_t* text, DWORD length) {
  std::transform(text, text + length, text, Upper);
  return length;
}

DWORD CharLowerBuffW(wchar_t* text, DWORD length) {
  std::transform(text, text + length, text, Lower);
  return length;
}

BOOL GetStringTypeW(DWORD, const wchar_t* text, int length, WORD* types) {
  for (int i = 0; i < length; ++i) {
    types[i] = (Unicode() ? iswalpha_l(wint_t(text[i]), Unicode()) : iswalpha(wint_t(text[i]))) ? C1_ALPHA : 0;
  }
  return TRUE;
}

namespace {

struct Decomposition {
  uint32_t character;
  const wchar_t* canonical;
  const wchar_t* compatible;
};
constexpr Decomposition kDecompositions[] = {
#include "unicode_decompositions.inc"
};

std::wstring Decomposed(std::wstring_view text, bool compatible) {
  std::wstring out;
  for (wchar_t c : text) {
    if (c >= 0xAC00 && c < 0xD7A4) {  // a Hangul syllable, in its letters
      const int s = int(c) - 0xAC00;
      out += wchar_t(0x1100 + s / 588);
      out += wchar_t(0x1161 + s % 588 / 28);
      if (s % 28) out += wchar_t(0x11A7 + s % 28);
      continue;
    }
    const auto* at = std::lower_bound(std::begin(kDecompositions), std::end(kDecompositions), uint32_t(c),
                                      [](const Decomposition& d, uint32_t value) { return d.character < value; });
    const bool found = at != std::end(kDecompositions) && at->character == uint32_t(c);
    const wchar_t* to = !found ? nullptr : compatible && at->compatible ? at->compatible : at->canonical;
    if (to) {
      out += to;
    } else {
      out += c;
    }
  }
  return out;
}

}  // namespace

int NormalizeString(NORM_FORM form, const wchar_t* text, int length, wchar_t* out, int size) {
  return Give(Decomposed({text, length < 0 ? wcslen(text) : size_t(length)}, form == NormalizationKD), out, size);
}

int CompareStringEx(const wchar_t*, DWORD, const wchar_t* a, int a_length, const wchar_t* b, int b_length, void*, void*,
                    intptr_t) {
  // As a file manager sorts names: without case and accents, a run of digits by its number; the accents decide last.
  const auto letters = [](const wchar_t* text, int length) {
    std::wstring all = Decomposed({text, size_t(length)}, false);
    CharLowerBuffW(all.data(), DWORD(all.size()));
    return all;
  };
  const std::wstring whole_x = letters(a, a_length), whole_y = letters(b, b_length);
  std::wstring x = whole_x, y = whole_y;
  const auto accent = [](wchar_t c) { return c >= 0x0300 && c <= 0x036F; };
  std::erase_if(x, accent);
  std::erase_if(y, accent);
  const auto digit = [](wchar_t c) { return c >= L'0' && c <= L'9'; };
  size_t i = 0, j = 0;
  while (i < x.size() && j < y.size()) {
    if (digit(x[i]) && digit(y[j])) {
      while (i < x.size() && x[i] == L'0') ++i;
      while (j < y.size() && y[j] == L'0') ++j;
      size_t i_end = i, j_end = j;
      while (i_end < x.size() && digit(x[i_end])) ++i_end;
      while (j_end < y.size() && digit(y[j_end])) ++j_end;
      if (i_end - i != j_end - j) return i_end - i < j_end - j ? CSTR_LESS_THAN : CSTR_GREATER_THAN;
      if (const int order = x.compare(i, i_end - i, y, j, j_end - j)) return order < 0 ? CSTR_LESS_THAN : CSTR_GREATER_THAN;
      i = i_end;
      j = j_end;
      continue;
    }
    if (x[i] != y[j]) return x[i] < y[j] ? CSTR_LESS_THAN : CSTR_GREATER_THAN;
    ++i;
    ++j;
  }
  if (i < x.size() || j < y.size()) return i < x.size() ? CSTR_GREATER_THAN : CSTR_LESS_THAN;
  return whole_x == whole_y ? CSTR_EQUAL : whole_x < whole_y ? CSTR_LESS_THAN : CSTR_GREATER_THAN;
}

int GetUserDefaultLocaleName(wchar_t* name, int size) {
  std::string locale = "en-US";
  for (const char* variable : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
    const char* value = std::getenv(variable);
    if (!value || !*value) continue;
    const std::string text(value, std::strcspn(value, ".@"));
    if (text != "C" && text != "POSIX") locale = text;
    break;
  }
  std::replace(locale.begin(), locale.end(), '_', '-');
  return Give(Wide(locale) + L'\0', name, size);
}

LANGID GetUserDefaultUILanguage() {
  wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
  GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH);
  constexpr struct {
    std::wstring_view language;
    LANGID id;
  } kLanguages[] = {{L"zh", LANG_CHINESE}, {L"de", LANG_GERMAN},     {L"es", LANG_SPANISH},
                    {L"fr", LANG_FRENCH},  {L"it", LANG_ITALIAN},    {L"ja", LANG_JAPANESE},
                    {L"ko", LANG_KOREAN},  {L"pl", LANG_POLISH},     {L"pt", LANG_PORTUGUESE},
                    {L"ru", LANG_RUSSIAN}};
  const std::wstring_view locale(name);
  for (const auto& [language, id] : kLanguages) {
    if (locale.substr(0, 2) != language) continue;
    const bool traditional = locale == L"zh-TW" || locale == L"zh-HK" || locale == L"zh-MO";
    return id == LANG_CHINESE && !traditional ? LANGID(id | (SUBLANG_CHINESE_SIMPLIFIED << 10)) : id;
  }
  return LANG_ENGLISH;
}

int GetDateFormatEx(const wchar_t* locale, DWORD, const SYSTEMTIME* date, const wchar_t* format, wchar_t* out, int size,
                    const wchar_t*) {
  constexpr struct {
    std::wstring_view language;
    const wchar_t* months[12];
  } kMonths[] = {
      {L"en", {L"January", L"February", L"March", L"April", L"May", L"June", L"July", L"August", L"September", L"October",
               L"November", L"December"}},
      {L"de", {L"Januar", L"Februar", L"März", L"April", L"Mai", L"Juni", L"Juli", L"August", L"September", L"Oktober",
               L"November", L"Dezember"}},
      {L"es", {L"enero", L"febrero", L"marzo", L"abril", L"mayo", L"junio", L"julio", L"agosto", L"septiembre",
               L"octubre", L"noviembre", L"diciembre"}},
      {L"fr", {L"janvier", L"février", L"mars", L"avril", L"mai", L"juin", L"juillet", L"août", L"septembre", L"octobre",
               L"novembre", L"décembre"}},
      {L"it", {L"gennaio", L"febbraio", L"marzo", L"aprile", L"maggio", L"giugno", L"luglio", L"agosto", L"settembre",
               L"ottobre", L"novembre", L"dicembre"}}};
  if (date->wMonth < 1 || date->wMonth > 12) return Fail(EINVAL);
  const auto* names = &kMonths[0];
  for (const auto& of : kMonths) {
    if (locale && std::wstring_view(locale).substr(0, 2) == of.language) names = &of;
  }
  std::wstring text;
  for (std::wstring_view f(format); !f.empty();) {
    if (f.front() == L'\'') {
      const size_t end = std::min(f.find(L'\'', 1), f.size());
      text += f.substr(1, end - 1);
      f.remove_prefix(std::min(end + 1, f.size()));
      continue;
    }
    const size_t run = std::min(f.find_first_not_of(f.front()), f.size());
    if (f.front() == L'd') {
      text += std::to_wstring(date->wDay);
    } else if (f.front() == L'M') {
      text += names->months[date->wMonth - 1];
    } else if (f.front() == L'y') {
      text += std::to_wstring(date->wYear);
    } else {
      text += f.substr(0, run);
    }
    f.remove_prefix(run);
  }
  return Give(text + L'\0', out, size);
}

// --- Time ---

void GetLocalTime(SYSTEMTIME* time) {
  timespec now{};
  clock_gettime(CLOCK_REALTIME, &now);
  std::tm local{};
  localtime_r(&now.tv_sec, &local);
  *time = {WORD(local.tm_year + 1900), WORD(local.tm_mon + 1), WORD(local.tm_wday), WORD(local.tm_mday),
           WORD(local.tm_hour),        WORD(local.tm_min),     WORD(local.tm_sec),  WORD(now.tv_nsec / 1'000'000)};
}

ULONGLONG GetTickCount64() {
  timespec now{};
  clock_gettime(CLOCK_MONOTONIC, &now);
  return ULONGLONG(now.tv_sec) * 1000 + ULONGLONG(now.tv_nsec) / 1'000'000;
}

BOOL QueryUnbiasedInterruptTime(ULONGLONG* time) {
  timespec now{};
  clock_gettime(CLOCK_MONOTONIC, &now);  // it stops while the computer sleeps
  *time = ULONGLONG(now.tv_sec) * 10'000'000 + ULONGLONG(now.tv_nsec) / 100;
  return TRUE;
}

// --- Files ---

BOOL MoveFileExW(const fs::path& from, const fs::path& to, DWORD flags) {
  if (flags & MOVEFILE_WRITE_THROUGH) {
    // On the disk before it has its name: a power cut leaves the old file or the new one, whole.
    if (const int file = open(from.c_str(), O_RDONLY | O_CLOEXEC); file >= 0) {
      fsync(file);
      close(file);
    }
  }
  if (flags & MOVEFILE_REPLACE_EXISTING) {
    if (rename(from.c_str(), to.c_str()) == 0) return TRUE;
  } else {
    if (syscall(SYS_renameat2, AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), 1 /* RENAME_NOREPLACE */) == 0) return TRUE;
    if (errno == EINVAL || errno == ENOSYS) {  // a file system without it
      struct stat there{};
      if (lstat(to.c_str(), &there) == 0) return Fail(EEXIST);
      if (rename(from.c_str(), to.c_str()) == 0) return TRUE;
    }
  }
  if (errno != EXDEV || !(flags & MOVEFILE_COPY_ALLOWED)) return FALSE;
  std::error_code ec;
  fs::copy_file(from, to, flags & MOVEFILE_REPLACE_EXISTING ? fs::copy_options::overwrite_existing : fs::copy_options::none,
                ec);
  if (ec) return Fail(ec.value());
  fs::remove(from, ec);
  return TRUE;
}

BOOL DeleteFileW(const fs::path& path) { return unlink(path.c_str()) == 0; }

BOOL RemoveDirectoryW(const fs::path& path) {
  // A link to a folder is removed itself, as there.
  struct stat info{};
  if (lstat(path.c_str(), &info) == 0 && S_ISLNK(info.st_mode)) return unlink(path.c_str()) == 0;
  return rmdir(path.c_str()) == 0;
}

DWORD GetFileAttributesW(const fs::path& path) {
  struct stat info{};
  if (lstat(path.c_str(), &info) != 0) return INVALID_FILE_ATTRIBUTES;
  DWORD attributes = 0;
  if (S_ISLNK(info.st_mode)) {
    attributes |= FILE_ATTRIBUTE_REPARSE_POINT;
    struct stat target{};
    if (stat(path.c_str(), &target) == 0 && S_ISDIR(target.st_mode)) attributes |= FILE_ATTRIBUTE_DIRECTORY;
    return attributes;
  }
  if (S_ISDIR(info.st_mode)) attributes |= FILE_ATTRIBUTE_DIRECTORY;
  if (!(info.st_mode & S_IWUSR)) attributes |= FILE_ATTRIBUTE_READONLY;
  return attributes ? attributes : FILE_ATTRIBUTE_NORMAL;
}

BOOL SetFileAttributesW(const fs::path& path, DWORD attributes) {
  struct stat info{};
  if (stat(path.c_str(), &info) != 0) return FALSE;
  const mode_t mode = attributes & FILE_ATTRIBUTE_READONLY ? info.st_mode & ~mode_t(0222) : info.st_mode | S_IWUSR;
  return chmod(path.c_str(), mode & 07777) == 0;
}

BOOL GetDiskFreeSpaceExW(const fs::path& folder, ULARGE_INTEGER* available, void*, void*) {
  struct statvfs info{};
  if (statvfs(folder.c_str(), &info) != 0) return FALSE;
  available->QuadPart = ULONGLONG(info.f_bavail) * info.f_frsize;
  return TRUE;
}

namespace {

// What a HANDLE points at.
struct Object {
  enum class Kind { kFile, kProcess, kThread, kJob } kind;
  int file = -1;    // kFile: its descriptor; kThread: the pipe a suspended process waits on
  pid_t pid = 0;    // kProcess, kJob
  bool keep = false;  // kFile: not this handle's to close (the standard output)
  // kProcess: waited for once, its status kept.
  bool ended = false;
  int status = 0;
  bool tied = false;  // kThread: the process ends with the launcher
  Object* process = nullptr;
  std::mutex mutex;
};

Object* Of(HANDLE handle) { return static_cast<Object*>(handle); }

}  // namespace

HANDLE CreateFileW(const fs::path& path, DWORD access, DWORD, void*, DWORD disposition, DWORD flags, HANDLE) {
  int mode = O_CLOEXEC | (access & GENERIC_WRITE ? (access & GENERIC_READ ? O_RDWR : O_WRONLY) : O_RDONLY);
  if (disposition == CREATE_ALWAYS) mode |= O_CREAT | O_TRUNC;
  const int file = open(path.c_str(), mode, 0666);
  if (file < 0) return INVALID_HANDLE_VALUE;
  if (flags & FILE_FLAG_SEQUENTIAL_SCAN) posix_fadvise(file, 0, 0, POSIX_FADV_SEQUENTIAL);
  auto* object = new Object{Object::Kind::kFile};
  object->file = file;
  return object;
}

HANDLE GetStdHandle(DWORD) {
  static Object* output = [] {
    auto* object = new Object{Object::Kind::kFile};
    object->file = STDOUT_FILENO;
    object->keep = true;
    return object;
  }();
  return output;
}

BOOL ReadFile(HANDLE file, void* data, DWORD size, DWORD* read_out, void*) {
  *read_out = 0;
  errno = 0;
  while (*read_out < size) {
    const ssize_t got = read(Of(file)->file, static_cast<char*>(data) + *read_out, size - *read_out);
    if (got < 0 && errno == EINTR) continue;
    if (got < 0) return FALSE;
    if (got == 0) break;
    *read_out += DWORD(got);
  }
  return TRUE;
}

BOOL WriteFile(HANDLE file, const void* data, DWORD size, DWORD* written, void*) {
  *written = 0;
  while (*written < size) {
    const ssize_t wrote = write(Of(file)->file, static_cast<const char*>(data) + *written, size - *written);
    if (wrote < 0 && errno == EINTR) continue;
    if (wrote < 0) return FALSE;
    *written += DWORD(wrote);
  }
  return TRUE;
}

BOOL SetFilePointerEx(HANDLE file, LARGE_INTEGER position, LARGE_INTEGER*, DWORD) {
  return lseek(Of(file)->file, off_t(position.QuadPart), SEEK_SET) >= 0;
}

BOOL CloseHandle(HANDLE handle) {
  Object* object = Of(handle);
  if (!object || handle == INVALID_HANDLE_VALUE) return FALSE;
  if (object->keep) return TRUE;
  if (object->kind == Object::Kind::kThread && object->file >= 0) ResumeThread(handle);  // never left waiting
  if (object->kind == Object::Kind::kFile && object->file >= 0) close(object->file);
  if (object->kind == Object::Kind::kProcess && !object->ended && waitpid(object->pid, nullptr, WNOHANG) == 0) {
    // It outlives its handle: waited for apart, so that it does not stay as a zombie.
    std::thread([pid = object->pid] { waitpid(pid, nullptr, 0); }).detach();
  }
  delete object;
  return TRUE;
}

// --- Processes ---

namespace {

// Windows' rules for the quotes and the backslashes before them.
std::vector<std::wstring> Split(std::wstring_view line) {
  std::vector<std::wstring> arguments;
  size_t i = 0;
  while (true) {
    while (i < line.size() && (line[i] == L' ' || line[i] == L'\t')) ++i;
    if (i >= line.size()) return arguments;
    std::wstring argument;
    bool quoted = false;
    for (; i < line.size() && (quoted || (line[i] != L' ' && line[i] != L'\t')); ++i) {
      size_t slashes = 0;
      while (i < line.size() && line[i] == L'\\') ++slashes, ++i;
      if (i < line.size() && line[i] == L'"') {
        argument.append(slashes / 2, L'\\');
        if (slashes % 2) {
          argument += L'"';
        } else {
          quoted = !quoted;
        }
        continue;
      }
      argument.append(slashes, L'\\');
      if (i >= line.size() || (!quoted && (line[i] == L' ' || line[i] == L'\t'))) break;
      argument += line[i];
    }
    arguments.push_back(std::move(argument));
  }
}

std::wstring Quoted(const std::wstring& argument) {
  if (!argument.empty() && argument.find_first_of(L" \t\"") == std::wstring::npos) return argument;
  std::wstring out = L"\"";
  size_t slashes = 0;
  for (wchar_t c : argument) {
    if (c == L'"') out.append(slashes + 1, L'\\');
    slashes = c == L'\\' ? slashes + 1 : 0;
    out += c;
  }
  out.append(slashes, L'\\');
  return out + L'"';
}

// Starts `arguments[0]`'s program; with `gate`, it waits there for a byte (1: tied to this process) before it begins.
pid_t Start(const std::string& program, const std::vector<std::string>& arguments, const std::string& folder, int* gate) {
  std::vector<char*> list;
  for (const std::string& argument : arguments) list.push_back(const_cast<char*>(argument.c_str()));
  list.push_back(nullptr);
  int wait[2] = {-1, -1};
  int failure[2] = {-1, -1};
  if (pipe2(failure, O_CLOEXEC) != 0) return -1;
  if (gate && pipe2(wait, O_CLOEXEC) != 0) {
    const int code = errno;
    close(failure[0]);
    close(failure[1]);
    errno = code;
    return -1;
  }
  const pid_t parent = getpid();
  const pid_t pid = fork();
  if (pid == 0) {
    // Only calls that are safe after a fork in a program with threads.
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);
    if (gate) {
      close(wait[1]);
      char tied = 0;
      while (read(wait[0], &tied, 1) < 0 && errno == EINTR) {
      }
      if (tied) {
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (getppid() != parent) _exit(127);
      }
    }
    if (folder.empty() || chdir(folder.c_str()) == 0) {
      if (program.find('/') == std::string::npos) {
        execvp(program.c_str(), list.data());
      } else {
        execv(program.c_str(), list.data());
      }
    }
    const int code = errno;
    [[maybe_unused]] const ssize_t told = write(failure[1], &code, sizeof(code));
    _exit(127);
  }
  const int fork_error = errno;
  close(failure[1]);
  if (gate) close(wait[0]);
  if (pid < 0) {
    close(failure[0]);
    if (gate) close(wait[1]);
    errno = fork_error;
    return -1;
  }
  if (gate) {
    *gate = wait[1];
    close(failure[0]);  // its failure shows as exit code 127
    return pid;
  }
  int code = 0;
  ssize_t got;
  while ((got = read(failure[0], &code, sizeof(code))) < 0 && errno == EINTR) {
  }
  close(failure[0]);
  if (got == sizeof(code)) {
    waitpid(pid, nullptr, 0);
    errno = code;
    return -1;
  }
  return pid;
}

}  // namespace

BOOL CreateProcessW(const fs::path& program, wchar_t* command_line, void*, void*, BOOL, DWORD flags, void*,
                    const fs::path& folder, STARTUPINFOW*, PROCESS_INFORMATION* process) {
  // Asked before, as a suspended one could only say it once resumed.
  if (access(program.c_str(), X_OK) != 0) return FALSE;
  std::vector<std::string> arguments;
  for (const std::wstring& argument : Split(command_line)) arguments.push_back(Narrow(argument));
  int gate = -1;
  const pid_t pid = Start(program.string(), arguments, folder.string(), flags & CREATE_SUSPENDED ? &gate : nullptr);
  if (pid < 0) return FALSE;
  auto* object = new Object{Object::Kind::kProcess};
  object->pid = pid;
  auto* thread = new Object{Object::Kind::kThread};
  thread->file = gate;
  thread->process = object;
  *process = {object, thread, DWORD(pid), 0};
  return TRUE;
}

DWORD ResumeThread(HANDLE handle) {
  Object* thread = Of(handle);
  if (thread->file < 0) return 0;
  const char tied = thread->process && thread->process->tied ? 1 : 0;
  [[maybe_unused]] const ssize_t told = write(thread->file, &tied, 1);
  close(thread->file);
  thread->file = -1;
  return 1;
}

DWORD WaitForSingleObject(HANDLE handle, DWORD milliseconds) {
  Object* object = Of(handle);
  if (!object || object->kind != Object::Kind::kProcess) return WAIT_FAILED;
  const ULONGLONG until = GetTickCount64() + milliseconds;
  for (;;) {
    {
      std::lock_guard lock(object->mutex);
      if (!object->ended) {
        const pid_t got = waitpid(object->pid, &object->status, WNOHANG);
        object->ended = got == object->pid || (got < 0 && errno == ECHILD);
      }
      if (object->ended) return WAIT_OBJECT_0;
    }
    const ULONGLONG now = GetTickCount64();
    if (milliseconds != INFINITE && now >= until) return WAIT_TIMEOUT;
    const ULONGLONG left = milliseconds == INFINITE ? 20 : std::min<ULONGLONG>(until - now, 20);
    std::this_thread::sleep_for(std::chrono::milliseconds(left));
  }
}

BOOL GetExitCodeProcess(HANDLE handle, DWORD* code) {
  Object* object = Of(handle);
  if (!object) return FALSE;
  std::lock_guard lock(object->mutex);
  *code = !object->ended                ? 259  // STILL_ACTIVE
          : WIFSIGNALED(object->status) ? 0xC0000000u | DWORD(WTERMSIG(object->status))
                                        : DWORD(WEXITSTATUS(object->status));
  return TRUE;
}

BOOL TerminateProcess(HANDLE handle, UINT) {
  Object* object = Of(handle);
  std::lock_guard lock(object->mutex);
  return object->ended || kill(object->pid, SIGKILL) == 0;
}

HANDLE CreateJobObjectW(void*, void*) { return new Object{Object::Kind::kJob}; }

BOOL AssignProcessToJobObject(HANDLE job, HANDLE process) {
  Of(job)->process = Of(process);
  Of(process)->tied = true;
  return TRUE;
}

BOOL TerminateJobObject(HANDLE job, UINT code) {
  return Of(job)->process ? TerminateProcess(Of(job)->process, code) : FALSE;
}

const wchar_t* GetCommandLineW() {
  static const std::wstring line = [] {
    std::ifstream file("/proc/self/cmdline", std::ios::binary);
    const std::string all((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::wstring joined;
    for (size_t at = 0; at < all.size();) {
      const size_t end = std::min(all.find('\0', at), all.size());
      const std::wstring argument = Wide(std::string_view(all).substr(at, end - at));
      // The program in quotes always, as the callers write it.
      joined += joined.empty() ? L"\"" + argument + L"\"" : L" " + Quoted(argument);
      at = end + 1;
    }
    return joined;
  }();
  return line.c_str();
}

wchar_t** CommandLineToArgvW(const wchar_t* command_line, int* count) {
  const std::vector<std::wstring> arguments = Split(command_line);
  size_t bytes = (arguments.size() + 1) * sizeof(wchar_t*);
  for (const std::wstring& argument : arguments) bytes += (argument.size() + 1) * sizeof(wchar_t);
  auto** list = static_cast<wchar_t**>(std::malloc(bytes));
  if (!list) return nullptr;
  auto* text = reinterpret_cast<wchar_t*>(list + arguments.size() + 1);
  for (size_t i = 0; i < arguments.size(); ++i) {
    list[i] = text;
    text = std::copy_n(arguments[i].c_str(), arguments[i].size() + 1, text);
  }
  list[arguments.size()] = nullptr;
  *count = int(arguments.size());
  return list;
}

DWORD GetModuleFileNameW(void*, wchar_t* path, DWORD size) {
  std::error_code ec;
  const std::wstring program = Wide(fs::read_symlink("/proc/self/exe", ec).string());
  if (ec) return 0;
  if (program.size() >= size) return size;  // cut: the caller asks again with more
  std::copy_n(program.c_str(), program.size() + 1, path);
  return DWORD(program.size());
}

DWORD GetEnvironmentVariableA(const char* name, char* value, DWORD size) {
  const char* found = std::getenv(name);
  if (!found) return 0;
  const size_t length = std::strlen(found);
  if (length >= size) return DWORD(length + 1);
  std::memcpy(value, found, length + 1);
  return DWORD(length);
}

DWORD GetEnvironmentVariableW(const wchar_t* name, wchar_t* value, DWORD size) {
  const char* found = std::getenv(Narrow(name).c_str());
  if (!found) return 0;
  const std::wstring wide = Wide(found);
  if (wide.size() >= size) return DWORD(wide.size() + 1);
  std::copy_n(wide.c_str(), wide.size() + 1, value);
  return DWORD(wide.size());
}

BOOL SetEnvironmentVariableW(const wchar_t* name, const wchar_t* value) {
  const std::string key = Narrow(name);
  return (value ? setenv(key.c_str(), Narrow(value).c_str(), 1) : unsetenv(key.c_str())) == 0;
}

DWORD GetCurrentProcessId() { return DWORD(getpid()); }
DWORD GetCurrentThreadId() { return DWORD(syscall(SYS_gettid)); }

BOOL SetThreadPriority(HANDLE, int priority) {
  const auto thread = id_t(GetCurrentThreadId());
  // The disk's idle class with the background mode (ioprio_set: IOPRIO_WHO_PROCESS, IOPRIO_CLASS_IDLE).
  if (priority == THREAD_MODE_BACKGROUND_BEGIN) syscall(SYS_ioprio_set, 1, int(thread), 3 << 13);
  if (priority == THREAD_MODE_BACKGROUND_END) {
    syscall(SYS_ioprio_set, 1, int(thread), 0);
    return TRUE;  // without privileges the niceness does not come back down; these threads end here
  }
  return setpriority(PRIO_PROCESS, thread, priority == THREAD_PRIORITY_BELOW_NORMAL ? 5 : 15) == 0;
}

// --- The desktop ---

void* ShellExecuteW(void*, const wchar_t*, const fs::path& what, const wchar_t*, const wchar_t*, int) {
  const pid_t pid = Start("xdg-open", {"xdg-open", what.string()}, {}, nullptr);
  if (pid < 0) return nullptr;
  std::thread([pid] { waitpid(pid, nullptr, 0); }).detach();
  return reinterpret_cast<void*>(intptr_t(33));  // over 32: done
}

namespace {

fs::path DataHome() {
  if (const char* home = std::getenv("XDG_DATA_HOME"); home && *home == '/') return home;
  if (const char* home = std::getenv("HOME"); home && *home == '/') return fs::path(home) / ".local/share";
  const passwd* user = getpwuid(getuid());
  return user && user->pw_dir ? fs::path(user->pw_dir) / ".local/share" : fs::path();
}

}  // namespace

HRESULT SHGetKnownFolderPath(KnownFolder, DWORD, HANDLE, wchar_t** path) {
  const std::wstring folder = Wide(DataHome().string());
  *path = nullptr;
  if (folder.empty()) return -1;
  *path = static_cast<wchar_t*>(std::malloc((folder.size() + 1) * sizeof(wchar_t)));
  if (!*path) return -1;
  std::copy_n(folder.c_str(), folder.size() + 1, *path);
  return 0;
}

int SHFileOperationW(SHFILEOPSTRUCTW* operation) {
  operation->fAnyOperationsAborted = FALSE;
  const fs::path from = operation->pFrom;
  const fs::path trash = DataHome() / "Trash";
  std::error_code ec;
  fs::create_directories(trash / "files", ec);
  fs::create_directories(trash / "info", ec);
  if (ec || operation->wFunc != FO_DELETE || !(operation->fFlags & FOF_ALLOWUNDO)) return EINVAL;
  std::string escaped;
  for (const char c : fs::absolute(from).string()) {
    const bool plain = std::isalnum(static_cast<unsigned char>(c)) || std::strchr("/-_.~", c);
    char hex[4];
    std::snprintf(hex, sizeof(hex), "%%%02X", static_cast<unsigned char>(c));
    escaped += plain ? std::string(1, c) : std::string(hex);
  }
  for (int n = 1; n < 1000; ++n) {
    const std::string name = from.filename().string() + (n > 1 ? "." + std::to_string(n) : "");
    const fs::path info = trash / "info" / (name + ".trashinfo");
    // Made first and by one only: it is what takes the name.
    const int file = open(info.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    if (file < 0 && errno == EEXIST) continue;
    if (file < 0) return errno;
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    char date[32];
    std::strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%S", &local);
    const std::string text = "[Trash Info]\nPath=" + escaped + "\nDeletionDate=" + date + "\n";
    const bool wrote = write(file, text.data(), text.size()) == ssize_t(text.size());
    close(file);
    if (wrote && MoveFileExW(from, trash / "files" / name, 0)) return 0;
    const int code = errno ? errno : EIO;
    unlink(info.c_str());
    if (code == EEXIST) continue;
    return code;
  }
  return EEXIST;
}

// --- SHA-256 (FIPS 180-4) ---

struct Sha256State {
  std::array<uint32_t, 8> h = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                               0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  std::array<uint8_t, 64> block{};
  size_t used = 0;
  uint64_t bytes = 0;

  void Mix(const uint8_t* data) {
    static constexpr uint32_t kRound[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    const auto turn = [](uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
      w[i] = uint32_t(data[i * 4]) << 24 | uint32_t(data[i * 4 + 1]) << 16 | uint32_t(data[i * 4 + 2]) << 8 | data[i * 4 + 3];
    }
    for (int i = 16; i < 64; ++i) {
      w[i] = w[i - 16] + (turn(w[i - 15], 7) ^ turn(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 7] +
             (turn(w[i - 2], 17) ^ turn(w[i - 2], 19) ^ (w[i - 2] >> 10));
    }
    std::array<uint32_t, 8> s = h;
    for (int i = 0; i < 64; ++i) {
      const uint32_t a = s[7] + (turn(s[4], 6) ^ turn(s[4], 11) ^ turn(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) +
                         kRound[i] + w[i];
      const uint32_t b = (turn(s[0], 2) ^ turn(s[0], 13) ^ turn(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
      s = {a + b, s[0], s[1], s[2], s[3] + a, s[4], s[5], s[6]};
    }
    for (size_t i = 0; i < 8; ++i) h[i] += s[i];
  }

  void Add(const uint8_t* data, size_t size) {
    bytes += size;
    while (size) {
      if (!used && size >= 64) {
        Mix(data);
        data += 64;
        size -= 64;
        continue;
      }
      const size_t part = std::min(size, 64 - used);
      std::memcpy(block.data() + used, data, part);
      used += part;
      data += part;
      size -= part;
      if (used == 64) {
        Mix(block.data());
        used = 0;
      }
    }
  }

  void Finish(uint8_t* digest) {
    const uint64_t bits = bytes * 8;
    const uint8_t one = 0x80, zero = 0;
    Add(&one, 1);
    while (used != 56) Add(&zero, 1);
    uint8_t length[8];
    for (int i = 0; i < 8; ++i) length[i] = uint8_t(bits >> (56 - i * 8));
    Add(length, 8);
    for (int i = 0; i < 32; ++i) digest[i] = uint8_t(h[size_t(i / 4)] >> (24 - i % 4 * 8));
  }
};

int BCryptOpenAlgorithmProvider(BCRYPT_ALG_HANDLE* algorithm, const wchar_t*, const wchar_t*, ULONG) {
  static int one = 1;
  *algorithm = &one;
  return 0;
}
int BCryptCreateHash(BCRYPT_ALG_HANDLE, BCRYPT_HASH_HANDLE* hash, void*, ULONG, void*, ULONG, ULONG) {
  *hash = new Sha256State;
  return 0;
}
int BCryptHashData(BCRYPT_HASH_HANDLE hash, PUCHAR data, ULONG size, ULONG) {
  hash->Add(data, size);
  return 0;
}
int BCryptFinishHash(BCRYPT_HASH_HANDLE hash, PUCHAR digest, ULONG size, ULONG) {
  if (size != 32) return -1;
  hash->Finish(digest);
  return 0;
}
int BCryptDestroyHash(BCRYPT_HASH_HANDLE hash) {
  delete hash;
  return 0;
}
int BCryptCloseAlgorithmProvider(BCRYPT_ALG_HANDLE, ULONG) { return 0; }
