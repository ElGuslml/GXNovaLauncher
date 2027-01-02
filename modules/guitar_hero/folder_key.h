// The Guitar Hero module: a folder's key (a path in lower case, PathKey's) asked whether it lies under another, and
// without its last separators. One place for the separator: a bare test for a backslash is true only on Windows, and on
// Linux left every folder "not under" any other, so the songs of a folder that was absent were dropped from the library
// at a scan instead of kept.

#pragma once

#include <string>

namespace launcher {

#ifdef _WIN32
// std::filesystem's own there: lexically_normal() leaves no other.
inline constexpr wchar_t kFolderSeparator = L'\\';
// "c:\": the drive's root keeps its separator.
inline constexpr size_t kFolderRootLength = 3;
#else
inline constexpr wchar_t kFolderSeparator = L'/';
// "/".
inline constexpr size_t kFolderRootLength = 1;
#endif

// `folder` is `root` or lies inside it: "songs\a" under "songs", "songs2" not. Both are keys.
inline bool FolderUnder(const std::wstring& folder, const std::wstring& root, wchar_t separator = kFolderSeparator) {
  return folder.size() >= root.size() && folder.compare(0, root.size(), root) == 0 &&
         (folder.size() == root.size() || (!root.empty() && root.back() == separator) ||
          folder[root.size()] == separator);
}

// A key without the separators at its end; a root keeps its own.
inline std::wstring TrimmedFolderKey(std::wstring key, wchar_t separator = kFolderSeparator,
                                     size_t root_length = kFolderRootLength) {
  while (key.size() > root_length && key.back() == separator) key.pop_back();
  return key;
}

}  // namespace launcher
