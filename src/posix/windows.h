// The part of Win32 the launcher's services and pages use, on POSIX systems (win32.cpp). Only builds outside Windows
// have this folder among their include directories, so that `#include <windows.h>` finds it there and the files that
// need no more than text conversions, file moves, hashes or child processes stay the same on every system.
//
// It is not a general Win32: a function does what its callers here ask of it. What a system does in its own way (the
// window, Direct3D, HTTP, pictures) is behind `#ifdef _WIN32` in the file that does it.
//
// Paths are std::filesystem::path, which takes the narrow text c_str() gives here and the callers' wide literals.
// wchar_t holds a whole character (UTF-32). GetLastError gives errno.

#pragma once

#include <strings.h>
#include <wchar.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>

using BOOL = int;
using BYTE = uint8_t;
using WORD = uint16_t;
using DWORD = uint32_t;
using UINT = uint32_t;
using INT = int32_t;
using LONG = int32_t;
using ULONG = uint32_t;
using LONGLONG = long long;
using ULONGLONG = unsigned long long;
using HANDLE = void*;
using HWND = void*;
using LPWSTR = wchar_t*;
using PWSTR = wchar_t*;
using LPCWSTR = const wchar_t*;
using PUCHAR = unsigned char*;
using HRESULT = int32_t;
using LANGID = uint16_t;

#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#define WINAPI
#define MAX_PATH 4096
#define INFINITE 0xFFFFFFFFu
#define SUCCEEDED(result) ((result) >= 0)
#define FAILED(result) ((result) < 0)
inline const HANDLE INVALID_HANDLE_VALUE = reinterpret_cast<HANDLE>(intptr_t(-1));

union LARGE_INTEGER {
  LONGLONG QuadPart;
};
union ULARGE_INTEGER {
  ULONGLONG QuadPart;
};
struct SYSTEMTIME {
  WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
};

// --- Errors: errno's values under the names the callers compare with ---

inline constexpr DWORD ERROR_SUCCESS = 0;
inline constexpr DWORD ERROR_FILE_NOT_FOUND = ENOENT;
inline constexpr DWORD ERROR_PATH_NOT_FOUND = ENOTDIR;
inline constexpr DWORD ERROR_ACCESS_DENIED = EACCES;
inline constexpr DWORD ERROR_SHARING_VIOLATION = EBUSY;
inline constexpr DWORD ERROR_LOCK_VIOLATION = ETXTBSY;
inline constexpr DWORD ERROR_HANDLE_EOF = ENODATA;
inline DWORD GetLastError() { return DWORD(errno); }

#define FORMAT_MESSAGE_ALLOCATE_BUFFER 0x100
#define FORMAT_MESSAGE_IGNORE_INSERTS 0x200
#define FORMAT_MESSAGE_FROM_SYSTEM 0x1000
// The error's text in a buffer of its own (FORMAT_MESSAGE_ALLOCATE_BUFFER), freed with LocalFree.
DWORD FormatMessageW(DWORD flags, const void* source, DWORD code, DWORD language, wchar_t* buffer, DWORD size, void*);
inline void* LocalFree(void* memory) {
  std::free(memory);
  return nullptr;
}

// --- Text ---

#define CP_UTF8 65001
#define MB_ERR_INVALID_CHARS 0x8
#define WC_NO_BEST_FIT_CHARS 0x400
// CP_UTF8 and 1252.
int MultiByteToWideChar(UINT code_page, DWORD flags, const char* text, int length, wchar_t* out, int size);
int WideCharToMultiByte(UINT code_page, DWORD flags, const wchar_t* text, int length, char* out, int size,
                        const char* unknown, BOOL* lost);
DWORD CharUpperBuffW(wchar_t* text, DWORD length);
DWORD CharLowerBuffW(wchar_t* text, DWORD length);
#define CT_CTYPE1 1
#define C1_ALPHA 0x100
BOOL GetStringTypeW(DWORD kind, const wchar_t* text, int length, WORD* types);
enum NORM_FORM { NormalizationD = 2, NormalizationKD = 6 };
// The Latin, Greek and Cyrillic letters and the compatibility forms of letters and digits; the others stay as they are.
int NormalizeString(NORM_FORM form, const wchar_t* text, int length, wchar_t* out, int size);
#define LOCALE_NAME_USER_DEFAULT nullptr
#define LOCALE_NAME_MAX_LENGTH 85
#define LINGUISTIC_IGNORECASE 0x10
#define SORT_DIGITSASNUMBERS 0x8
#define CSTR_LESS_THAN 1
#define CSTR_EQUAL 2
#define CSTR_GREATER_THAN 3
int CompareStringEx(const wchar_t* locale, DWORD flags, const wchar_t* a, int a_length, const wchar_t* b, int b_length,
                    void*, void*, intptr_t);
// "es-MX", from the environment (LC_ALL, LC_MESSAGES, LANG).
int GetUserDefaultLocaleName(wchar_t* name, int size);
LANGID GetUserDefaultUILanguage();
#define PRIMARYLANGID(id) ((id) & 0x3FF)
#define SUBLANGID(id) ((id) >> 10)
#define LANG_CHINESE 0x04
#define LANG_GERMAN 0x07
#define LANG_ENGLISH 0x09
#define LANG_SPANISH 0x0A
#define LANG_FRENCH 0x0C
#define LANG_ITALIAN 0x10
#define LANG_JAPANESE 0x11
#define LANG_KOREAN 0x12
#define LANG_POLISH 0x15
#define LANG_PORTUGUESE 0x16
#define LANG_RUSSIAN 0x19
#define SUBLANG_CHINESE_SIMPLIFIED 0x02
// The long dates the profile's page asks for, in the launcher's languages.
int GetDateFormatEx(const wchar_t* locale, DWORD flags, const SYSTEMTIME* date, const wchar_t* format, wchar_t* out,
                    int size, const wchar_t* calendar);

inline int _wcsicmp(const wchar_t* a, const wchar_t* b) { return wcscasecmp(a, b); }
inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
#define sscanf_s std::sscanf

// --- Time ---

inline int localtime_s(std::tm* out, const std::time_t* time) { return localtime_r(time, out) ? 0 : errno; }
inline std::time_t _mkgmtime(std::tm* time) { return timegm(time); }
void GetLocalTime(SYSTEMTIME* time);
ULONGLONG GetTickCount64();
// 100 ns units, without the computer's sleep.
BOOL QueryUnbiasedInterruptTime(ULONGLONG* time);

// --- Files ---

#define MOVEFILE_REPLACE_EXISTING 0x1
#define MOVEFILE_COPY_ALLOWED 0x2
#define MOVEFILE_WRITE_THROUGH 0x8
BOOL MoveFileExW(const std::filesystem::path& from, const std::filesystem::path& to, DWORD flags);
BOOL DeleteFileW(const std::filesystem::path& path);
BOOL RemoveDirectoryW(const std::filesystem::path& path);
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
#define FILE_ATTRIBUTE_READONLY 0x1
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_NORMAL 0x80
#define FILE_ATTRIBUTE_REPARSE_POINT 0x400  // a symbolic link
DWORD GetFileAttributesW(const std::filesystem::path& path);
BOOL SetFileAttributesW(const std::filesystem::path& path, DWORD attributes);
BOOL GetDiskFreeSpaceExW(const std::filesystem::path& folder, ULARGE_INTEGER* available, void*, void*);

#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define FILE_SHARE_READ 0x1
#define FILE_SHARE_WRITE 0x2
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define FILE_FLAG_SEQUENTIAL_SCAN 0x08000000
#define FILE_BEGIN 0
#define STD_OUTPUT_HANDLE DWORD(-11)
HANDLE CreateFileW(const std::filesystem::path& path, DWORD access, DWORD share, void*, DWORD disposition, DWORD flags,
                   HANDLE);
HANDLE GetStdHandle(DWORD which);
BOOL ReadFile(HANDLE file, void* data, DWORD size, DWORD* read, void*);
BOOL WriteFile(HANDLE file, const void* data, DWORD size, DWORD* written, void*);
BOOL SetFilePointerEx(HANDLE file, LARGE_INTEGER position, LARGE_INTEGER*, DWORD from);
BOOL CloseHandle(HANDLE handle);

// --- Processes ---

#define CREATE_SUSPENDED 0x4
#define CREATE_NO_WINDOW 0x08000000
#define CREATE_BREAKAWAY_FROM_JOB 0x01000000
#define WAIT_OBJECT_0 0u
#define WAIT_TIMEOUT 258u
#define WAIT_FAILED 0xFFFFFFFFu
struct STARTUPINFOW {
  DWORD cb;
};
struct PROCESS_INFORMATION {
  HANDLE hProcess, hThread;
  DWORD dwProcessId, dwThreadId;
};
// `command_line` in Windows' form: quotes around an argument with spaces (GetCommandLineW gives it so).
BOOL CreateProcessW(const std::filesystem::path& program, wchar_t* command_line, void*, void*, BOOL, DWORD flags, void*,
                    const std::filesystem::path& folder, STARTUPINFOW*, PROCESS_INFORMATION* process);
DWORD ResumeThread(HANDLE thread);
DWORD WaitForSingleObject(HANDLE process, DWORD milliseconds);
// A process ended by a signal gives 0xC0000000 | the signal, as Windows' codes for a crash have those bits set.
BOOL GetExitCodeProcess(HANDLE process, DWORD* code);
BOOL TerminateProcess(HANDLE process, UINT code);
// A job: the process in it ends when the launcher does (PR_SET_PDEATHSIG).
#define JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE 0x2000
#define JobObjectExtendedLimitInformation 9
struct JOBOBJECT_EXTENDED_LIMIT_INFORMATION {
  struct {
    DWORD LimitFlags;
  } BasicLimitInformation;
};
HANDLE CreateJobObjectW(void*, void*);
inline BOOL SetInformationJobObject(HANDLE, int, void*, DWORD) { return TRUE; }
BOOL AssignProcessToJobObject(HANDLE job, HANDLE process);
BOOL TerminateJobObject(HANDLE job, UINT code);
#define ASFW_ANY DWORD(-1)
inline BOOL AllowSetForegroundWindow(DWORD) { return TRUE; }

// This program's command line and path.
const wchar_t* GetCommandLineW();
wchar_t** CommandLineToArgvW(const wchar_t* command_line, int* count);  // freed with LocalFree
DWORD GetModuleFileNameW(void*, wchar_t* path, DWORD size);
DWORD GetEnvironmentVariableA(const char* name, char* value, DWORD size);
DWORD GetEnvironmentVariableW(const wchar_t* name, wchar_t* value, DWORD size);
BOOL SetEnvironmentVariableW(const wchar_t* name, const wchar_t* value);
DWORD GetCurrentProcessId();
DWORD GetCurrentThreadId();
inline HANDLE GetCurrentThread() { return nullptr; }
#define THREAD_PRIORITY_BELOW_NORMAL -1
#define THREAD_MODE_BACKGROUND_BEGIN 0x10000
#define THREAD_MODE_BACKGROUND_END 0x20000
BOOL SetThreadPriority(HANDLE thread, int priority);  // the calling thread's

inline int MulDiv(int a, int b, int c) {
  return c ? int((int64_t(a) * b + (int64_t(a) * b >= 0 ? c / 2 : -c / 2)) / c) : -1;
}
