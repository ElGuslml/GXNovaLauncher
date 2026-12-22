// The launcher's on-screen keyboard, for a text field taken with a controller. It follows the SDK's keyboard (recomp
// change 128, thirdparty/rexglue-sdk/src/ui/keyboard_prompt.{h,cpp}): the same layout, key sets, controls, repeat and
// grace timings and caret, drawn and read with the launcher's own pieces, in its look.
//
// It is over whatever is on screen: while it is open nothing under it gets the controller, the keyboard or the mouse
// (KeyboardBeginFrame). TextField (ui.h) opens it and takes its text, so every field of the launcher has it.

#pragma once

#include <imgui.h>

#include <string>
#include <string_view>

namespace ui {

// The keyboard's words, in the launcher's language.
struct KeyboardTexts {
  const char* select = "";
  const char* erase = "";
  const char* space = "";
  const char* shift = "";
  const char* symbols = "";
  const char* cursor = "";
  const char* done = "";
  const char* cancel = "";
};

// Opens it for the text field `field` (its ImGui id): `text` to edit, at most `max_chars` characters (as the field
// counts them), under `title` and `description`.
void OpenKeyboard(ImGuiID field, std::string_view title, std::string_view description, std::string_view text,
                  size_t max_chars);
bool KeyboardOpen();
// What the keyboard writes into its field this frame (TextField's, each time the field is drawn): the typed text when
// Done was pressed, or what was there before when it is cancelled after a refusal. True when `value` changed.
bool TakeKeyboardText(ImGuiID field, std::string* value);
// Done was pressed for this field in this frame (a sheet saves).
bool KeyboardDone(ImGuiID field);
// What Done typed is refused: the keyboard stays open and shows `error`.
void KeyboardRefuse(std::string_view error);
void CloseKeyboard();

// Around the launcher's frame. Begin reads the keyboard's input and hides it from everything under it; End draws it
// over everything, in a window `size` pixels large, and closes it (Done, cancelled, or its field no longer drawn).
// `triggers`: LT and RT press Shift and Symbols (not with a guitar, whose tilt rests on one).
void KeyboardBeginFrame(bool triggers);
void KeyboardEndFrame(ImVec2 size, const KeyboardTexts& texts);

}  // namespace ui
