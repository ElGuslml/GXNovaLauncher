// GXNova Launcher's own program (gxnova.h): a small one that opens gxnova.dll, for a game whose launcher is apart from
// its executable. A game with both in one executable ships it too when its players had a launcher apart before: their
// shortcuts and Steam entries start it, and the launchers they have look for it in an update.

#include "gxnova.h"

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  int exit_code = 0;
  if (gxnova::RunLauncher(0, &exit_code)) return exit_code;
  MessageBoxW(nullptr,
              L"gxnova.dll is missing or damaged.\n\nExtract every file of the download again, all in the same folder.",
              GXNOVA_HOST_NAME, MB_OK | MB_ICONERROR);
  return 1;
}
