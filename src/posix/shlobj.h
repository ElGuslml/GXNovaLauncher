// The user's folders (windows.h in this folder).

#pragma once

#include "windows.h"

enum KnownFolder { FOLDERID_RoamingAppData, FOLDERID_Documents };
#define KF_FLAG_DEFAULT 0
// $XDG_DATA_HOME (~/.local/share), also for the documents: a game keeps its data there on these systems.
HRESULT SHGetKnownFolderPath(KnownFolder folder, DWORD flags, HANDLE, wchar_t** path);
inline void CoTaskMemFree(void* memory) { std::free(memory); }
