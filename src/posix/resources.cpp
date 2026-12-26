// The launcher's embedded files on POSIX systems (resources.h's numbers; res/launcher.rc is the list on Windows): its
// fonts and the game's art, put into the program by the assembler. LAUNCHER_FONTS_DIR and LAUNCHER_ART_DIR are
// RecompLauncher.cmake's.

#include "posix/resources_posix.h"

#include <iterator>

#include "resources.h"

#define EMBED(name, path)                                                    \
  __asm__(".pushsection .rodata\n.balign 16\n.global gxnova_" #name "\n"     \
          "gxnova_" #name ":\n.incbin \"" path "\"\n"                        \
          ".global gxnova_" #name "_end\ngxnova_" #name "_end:\n.popsection\n"); \
  extern "C" const char gxnova_##name[], gxnova_##name##_end[]

EMBED(regular, LAUNCHER_FONTS_DIR "/SourceSans3-Regular.ttf");
EMBED(medium, LAUNCHER_FONTS_DIR "/SourceSans3-Medium.ttf");
EMBED(semibold, LAUNCHER_FONTS_DIR "/SourceSans3-SemiBold.ttf");
EMBED(bold, LAUNCHER_FONTS_DIR "/SourceSans3-Bold.ttf");
EMBED(display_medium, LAUNCHER_FONTS_DIR "/Oswald-Medium.ttf");
EMBED(display_semibold, LAUNCHER_FONTS_DIR "/Oswald-SemiBold.ttf");
EMBED(display_bold, LAUNCHER_FONTS_DIR "/Oswald-Bold.ttf");
EMBED(ui_regular, LAUNCHER_FONTS_DIR "/Manrope-Regular.ttf");
EMBED(ui_medium, LAUNCHER_FONTS_DIR "/Manrope-Medium.ttf");
EMBED(ui_semibold, LAUNCHER_FONTS_DIR "/Manrope-SemiBold.ttf");
EMBED(ui_bold, LAUNCHER_FONTS_DIR "/Manrope-Bold.ttf");
EMBED(ui_extrabold, LAUNCHER_FONTS_DIR "/Manrope-ExtraBold.ttf");
EMBED(mono, LAUNCHER_FONTS_DIR "/JetBrainsMono-Regular.ttf");
EMBED(mono_medium, LAUNCHER_FONTS_DIR "/JetBrainsMono-Medium.ttf");
EMBED(mono_bold, LAUNCHER_FONTS_DIR "/JetBrainsMono-Bold.ttf");
EMBED(title, LAUNCHER_FONTS_DIR "/Unbounded-ExtraBold.ttf");
EMBED(background, LAUNCHER_ART_DIR "/background.svg");
#ifdef LAUNCHER_HAS_PICTURE
EMBED(picture, LAUNCHER_ART_DIR "/background.jpg");
#endif

namespace ui {

std::string_view EmbeddedFile(int id) {
#define FILE_OF(number, name) \
  case number:                \
    return {gxnova_##name, size_t(gxnova_##name##_end - gxnova_##name)}
  switch (id) {
    FILE_OF(IDR_FONT_REGULAR, regular);
    FILE_OF(IDR_FONT_MEDIUM, medium);
    FILE_OF(IDR_FONT_SEMIBOLD, semibold);
    FILE_OF(IDR_FONT_BOLD, bold);
    FILE_OF(IDR_FONT_DISPLAY_MEDIUM, display_medium);
    FILE_OF(IDR_FONT_DISPLAY_SEMIBOLD, display_semibold);
    FILE_OF(IDR_FONT_DISPLAY_BOLD, display_bold);
    FILE_OF(IDR_FONT_UI_REGULAR, ui_regular);
    FILE_OF(IDR_FONT_UI_MEDIUM, ui_medium);
    FILE_OF(IDR_FONT_UI_SEMIBOLD, ui_semibold);
    FILE_OF(IDR_FONT_UI_BOLD, ui_bold);
    FILE_OF(IDR_FONT_UI_EXTRABOLD, ui_extrabold);
    FILE_OF(IDR_FONT_MONO, mono);
    FILE_OF(IDR_FONT_MONO_MEDIUM, mono_medium);
    FILE_OF(IDR_FONT_MONO_BOLD, mono_bold);
    FILE_OF(IDR_FONT_TITLE, title);
    FILE_OF(IDR_ART_BACKGROUND, background);
#ifdef LAUNCHER_HAS_PICTURE
    FILE_OF(IDR_ART_PICTURE, picture);
#endif
    default:
      return {};
  }
}

}  // namespace ui
