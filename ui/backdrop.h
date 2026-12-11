// GXNova's background: the game's picture (art/background.jpg, IDR_ART_PICTURE), wider than 16:9, covering the window
// and fitted to its pixels.

#pragma once

#include <imgui_internal.h>

namespace ui {

// Draws it over `window`, opaque, its alpha times `alpha`. It is read and scaled on a thread, so the first frames (and
// those after the window's size changed) have what there is: nothing, or the last picture stretched. A window wider than
// 2.6:1 shows the picture whole at its right, fading out to its left. False when the game has no picture.
bool DrawBackdrop(const ImRect& window, float alpha = 1.0f);
// It is being read, or fading in: keep drawing.
bool BackdropBusy();
void ReleaseBackdrop();

}  // namespace ui
