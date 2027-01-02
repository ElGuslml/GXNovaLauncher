// The checks of modules/guitar_hero/folder_key.h. A program of its own, no test library:
//   c++ -std=c++20 -I modules/guitar_hero tests/folder_key_test.cpp -o folder_key_test && ./folder_key_test
// It ends with 0 when every check holds, and prints the ones that do not.
//
// What it guards: on Linux a song's folder was never "under" the folder the player chose (the test looked for a
// backslash), so a scan with a chosen folder absent dropped its songs from the library instead of keeping them.

#include "folder_key.h"

#include <cstdio>

namespace {

int failed = 0;
void Check(bool holds, const char* what, int line) {
  if (holds) return;
  std::printf("FAILED line %d: %s\n", line, what);
  ++failed;
}
#define CHECK(x) Check((x), #x, __LINE__)

using launcher::FolderUnder;
using launcher::TrimmedFolderKey;

}  // namespace

int main() {
  // This system's own separator, as the launcher asks: the absent folder's songs are under it.
  {
    const std::wstring s(1, launcher::kFolderSeparator);
    const std::wstring root = s + L"home" + s + L"player" + s + L"songs";
    CHECK(FolderUnder(root, root));                           // the folder itself
    CHECK(FolderUnder(root + s + L"band - song", root));      // a song in it
    CHECK(FolderUnder(root + s + L"pack" + s + L"song", root));  // a song in a folder of it
    CHECK(!FolderUnder(root + L"2", root));                   // "songs2" beside "songs"
    CHECK(!FolderUnder(root + L"2" + s + L"song", root));
    CHECK(!FolderUnder(s + L"home" + s + L"player", root));   // the folder above
    CHECK(FolderUnder(root + s + L"song", root + s));         // the chosen folder written with its separator
    CHECK(TrimmedFolderKey(root + s) == root);
    CHECK(TrimmedFolderKey(root + s + s) == root);
    CHECK(TrimmedFolderKey(root) == root);
  }
  // What the launcher itself asks, with no separator named: a path as this system writes it.
#ifdef _WIN32
  CHECK(FolderUnder(L"d:\\songs\\a", L"d:\\songs"));
  CHECK(!FolderUnder(L"d:\\songs2", L"d:\\songs"));
  CHECK(TrimmedFolderKey(L"d:\\songs\\") == L"d:\\songs");
  CHECK(TrimmedFolderKey(L"d:\\") == L"d:\\");
#else
  CHECK(FolderUnder(L"/media/disk/songs/a", L"/media/disk/songs"));
  CHECK(FolderUnder(L"/media/disk/songs/pack/a", L"/media/disk/songs"));
  CHECK(!FolderUnder(L"/media/disk/songs2", L"/media/disk/songs"));
  CHECK(TrimmedFolderKey(L"/media/disk/songs/") == L"/media/disk/songs");
  CHECK(TrimmedFolderKey(L"/") == L"/");
#endif
  // Linux: '/', and the root is "/".
  {
    CHECK(FolderUnder(L"/media/disk/songs/a", L"/media/disk/songs", L'/'));
    CHECK(FolderUnder(L"/media/disk/songs", L"/media/disk/songs", L'/'));
    CHECK(!FolderUnder(L"/media/disk/songs2", L"/media/disk/songs", L'/'));
    CHECK(FolderUnder(L"/media/disk", L"/", L'/'));
    CHECK(TrimmedFolderKey(L"/", L'/', 1) == L"/");
    CHECK(TrimmedFolderKey(L"/media/", L'/', 1) == L"/media");
    // A backslash is a letter of a name there, not a separator.
    CHECK(!FolderUnder(L"/media/songs\\a", L"/media/songs", L'/'));
  }
  // Windows: '\', as it was before, and a drive's root keeps its separator.
  {
    CHECK(FolderUnder(L"d:\\songs\\a", L"d:\\songs", L'\\'));
    CHECK(FolderUnder(L"d:\\songs", L"d:\\songs", L'\\'));
    CHECK(!FolderUnder(L"d:\\songs2", L"d:\\songs", L'\\'));
    CHECK(FolderUnder(L"d:\\songs", L"d:\\", L'\\'));
    CHECK(TrimmedFolderKey(L"d:\\", L'\\', 3) == L"d:\\");
    CHECK(TrimmedFolderKey(L"d:\\songs\\", L'\\', 3) == L"d:\\songs");
  }
  if (failed == 0) std::printf("folder_key: all checks hold\n");
  return failed == 0 ? 0 : 1;
}
