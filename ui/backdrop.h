// GXNova's background: the game's picture (art/background.jpg, IDR_ART_PICTURE), wider than 16:9, covering the window
// and fitted to its pixels.

#pragma once

#include <imgui_internal.h>

namespace ui {

// Draws it over `window`, opaque, its alpha times `alpha`. It is read and scaled on a thread, so the first frames (and
// those after the window's size changed) have what there is: nothing, or the last picture stretched. A window wider than
// 2.6:1 shows the picture whole at its right, fading out to its left. False when the game has no picture.
bool DrawBackdrop(const ImRect& window, float alpha = 1.0f);
// The same blurred and dark, covering the window: under the screens other than Home.
bool DrawBlurredBackdrop(const ImRect& window);
// Reads it, so that it is there when it is drawn.
void PrepareBlurredBackdrop(const ImRect& window);
// The blurred one in `rect` again, over what was drawn there (a glow, under a card that is not opaque).
void FillWithBackdrop(const ImRect& window, const ImRect& rect, float rounding_dp);
// The blurred one over `strip` of the window, from nothing at its top to whole at its bottom: what is under it fades
// out (a list's end).
void FadeIntoBackdrop(const ImRect& window, const ImRect& strip);
// The same over the last 90 dp of a scrolling region (its window, before EndScroll) while there is more below, beside
// its scroll bar.
void FadeScrollEnd(const ImRect& window, const ImRect& area);
// It is being read, or fading in: keep drawing.
bool BackdropBusy();
void ReleaseBackdrop();

}  // namespace ui
