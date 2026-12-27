// GXNova's Controls (Gustavo's 2026-12-11 design, WoR-Controles-*): a device's rows as data, built by the pages that
// know each device (page_controls.cpp a controller's, page_keyboard.cpp the keyboard's, page_microphone.cpp the
// microphone's, page_midi.cpp a MIDI drum kit's) and drawn by page_controls_board.cpp: the rows in the middle, the chosen one's panel at the right.

#pragma once

#include <array>
#include <functional>
#include <string>
#include <vector>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_joystick.h>

#include "ui/ui.h"

namespace launcher {

// A button or a key a function is on (a "ficha"): its text, or an icon (PlayStation's symbols, an arrow), in its
// color; none when empty.
struct ControlSlot {
  std::string text;
  ui::Icon icon = ui::Icon::kNone;
  ImU32 color = 0;  // 0: the text's own
  bool empty() const { return text.empty() && icon == ui::Icon::kNone; }
};

struct ControlRow {
  enum class Kind {
    kBind,    // a function and its buttons or keys (one or two slots): A assigns the focused slot, X clears it
    kChoice,  // a value among several: left and right change it, X back to its default
    kFixed,   // a function no button can move to (the D-pad, a stick)
    kSensor,  // a guitar's whammy bar or tilt: its position live, A calibrates it, X back to automatic
    kLevel,   // the microphone's level, live
  };
  Kind kind = Kind::kBind;
  std::string id;
  std::string section;     // set on a section's first row ("In a song", "In the menus"): its title
  std::string group;       // set on a group's first row: its title
  std::string group_note;  // after the group's title
  std::string label;
  std::string desc;     // the panel's text
  std::string affects;  // what it changes elsewhere (the panel's note)
  ImU32 dot = 0;        // a fret's color before the label
  bool child = false;   // under the row above
  bool reveal = false;  // chosen now (its pad was hit), and brought into view
  float flash = 0.0f;   // 1 as its pad is hit, down to 0

  // kBind: its slots (one, or two: primary and secondary), the slot waiting for a button or a key (-1: none), what
  // the defaults are, and what assigning and clearing a slot do.
  std::vector<ControlSlot> slots;
  int listening = -1;
  bool keys = false;  // the keyboard's: "Press a key…"
  std::string listen_text;  // while waiting, in place of "Press a button…" ("Shift + …")
  // A bind whose third slot is an axis (a controller's whammy bar or tilt): the kSensor fields below describe it, A on
  // it calibrates, X takes it off.
  bool axis_slot = false;
  std::string default_text;
  std::function<void(int)> listen;
  std::function<void(int)> clear;

  // kChoice: its values, the current one and the default (-1: none); a value that is the last step of a scale does not
  // wrap round.
  std::vector<std::string> values;
  int index = 0;
  int default_index = -1;
  bool wrap = true;
  bool locked = false;  // shown, not changeable (a mono microphone's channel)
  std::function<void(int)> apply;

  // kFixed: what presses it.
  std::string value;

  // kSensor: its position (0-1), what it is on ("axis RX"), its state at the right of the row, its steps while being
  // calibrated (the one now, -1 when not; the seconds the step has left), the ends of its bar.
  float level = 0.0f;
  std::string axis;
  std::string status;
  bool calibrating = false;
  bool failed = false;
  bool assigned = false;
  std::array<std::string, 3> steps;
  int step_now = -1;
  float seconds_left = 0.0f;
  std::string min_label;
  std::string max_label;
  std::function<void()> calibrate;  // starts it, or cancels it while it runs
  std::function<void()> uncalibrate;

  // kLevel: the level in dB (-60 to 0).
  float db = -100.0f;
};

// A device in the Controls tab's list.
struct ControlDevice {
  enum class Kind { kPad, kMidi, kKeyboard, kMicrophone, kGameInput };
  Kind kind = Kind::kPad;
  SDL_JoystickID id = 0;
  SDL_JoystickType joystick = SDL_JOYSTICK_TYPE_GAMEPAD;
  SDL_GamepadType type = SDL_GAMEPAD_TYPE_UNKNOWN;
  std::string name;
  std::string status;
  ui::Icon icon = ui::Icon::kGamepad;
  ImU32 dot = 0;
  bool chosen = false;
};

}  // namespace launcher
