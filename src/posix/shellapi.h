// The desktop's functions (windows.h in this folder).

#pragma once

#include "windows.h"

#define SW_SHOWNORMAL 1
// Opens a folder or an address with the desktop's program for it (xdg-open).
void* ShellExecuteW(void*, const wchar_t* verb, const std::filesystem::path& what, const wchar_t*, const wchar_t*, int);

#define FO_DELETE 3
#define FOF_SILENT 0x4
#define FOF_NOCONFIRMATION 0x10
#define FOF_ALLOWUNDO 0x40
#define FOF_NOERRORUI 0x400
struct SHFILEOPSTRUCTW {
  UINT wFunc;
  const wchar_t* pFrom;
  WORD fFlags;
  BOOL fAnyOperationsAborted;
};
// FO_DELETE with FOF_ALLOWUNDO only: one path to the user's trash (the freedesktop.org specification). 0 when done.
int SHFileOperationW(SHFILEOPSTRUCTW* operation);
