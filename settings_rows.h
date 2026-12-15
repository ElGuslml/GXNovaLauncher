// The rows of a Settings category or a Mods section (page_settings.cpp draws them), for a module that adds its own
// (module.h, Module::PageRows).

#pragma once

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "game.h"
#include "ui/ui.h"

namespace launcher {

// One option of a category: its values, the one chosen, and what choosing another does.
struct OptionRow {
  std::string id;
  std::string title;
  std::string sub;   // the short line under the title (one per value when `subs` is given)
  std::vector<std::string> subs;
  // The help panel's text. A row with several values may give each its own part after a common one, separated by '|':
  // "what the row is|the first value|the second|..." (a part may be empty): the panel shows the common part and the
  // chosen value's only (Help(); GHWoRRecomp 2026-12-15, Gustavo: the panel explained every value at once and left the
  // values no room). `help_parts`: each value's part where the parts' order is not the values'; `help_part`: the part of
  // a locked row, whose value is not its index's (-1: the index's).
  std::string help;
  std::vector<int> help_parts;
  int help_part = -1;
  std::vector<std::string> values;
  std::vector<std::string> tags;  // per value: "" or a badge ("RECOMMENDED", "EXPERIMENTAL")
  std::vector<bool> tag_accent;   // the badge on accent (recommended), else on the warning yellow
  int index = 0;
  bool locked = false;            // shown with a lock: `locked_value`, no arrows
  std::string locked_value;
  std::string group;              // a group's title above the row (launcher 3.28: "Screen", "Upscaling", ...)
  std::string group_note;         // GXNova: a few words after it ("NativeXRenderer only")
  bool child = false;             // it depends on the row above: indented under it, a line at its left (3.28)
  std::string notice;             // a line in a dashed box under the row (3.28: what Xenos lacks)
  bool is_switch = false;         // on (index 0) or off (index 1): drawn as a switch
  std::function<void(int)> apply;
  // A row that does something when chosen (A, a click) instead of stepping its value (launcher 3.20: a sheet to type the
  // value in, a copy to the clipboard); its icon before the value.
  std::function<void()> activate;
  ui::Icon icon = ui::Icon::kNone;
  std::vector<std::string> bullets;  // the help panel's list under its text
  // A group that folds (GHWoRRecomp 2026-12-02, Gustavo: Mods > Stage's and Instruments' games as Mods > Characters'
  // list): a chevron before its title and its count ("13 of 13 on") before its switch; its rows (pushed after it,
  // `child`) only while it is open. A (or a click on the row) opens or closes it; its switch (a click on it, or X while
  // it is in focus) sets all its rows, mixed while some are on.
  std::function<void()> fold;
  bool open = false;
  bool mixed = false;
  std::string count;
  // GXNova's Settings (the detail panel at the right): the value a reset gives (-1: the one the defaults' rows show, or
  // none), a row that only tells (locked, "Info only"; Graphics' internal resolution with an upscaler), a value drawn
  // as a bar (Audio's volume), the few words beside a locked value ("Uses the monitor's"), and the panel's notes: what
  // the row changes elsewhere (`affects`) and a warning (`warn`).
  int default_index = -1;
  bool info = false;
  bool slider = false;
  std::string lock_note;
  std::string affects;
  std::string warn;

  std::string Value() const {
    if (locked) return locked_value;
    return values.empty() ? std::string() : values[size_t(std::clamp(index, 0, int(values.size()) - 1))];
  }
  std::string Help() const {
    const std::string text = help.empty() ? Sub() : help;
    const size_t common_end = text.find('|');
    if (common_end == std::string::npos) return text;
    const std::string common = text.substr(0, common_end);
    int part = help_part >= 0                                     ? help_part
               : index >= 0 && size_t(index) < help_parts.size() ? help_parts[size_t(index)]
                                                                 : index;
    size_t start = common_end;
    for (; part > 0 && start != std::string::npos; --part) start = text.find('|', start + 1);
    if (start == std::string::npos) return common;
    const std::string own = text.substr(start + 1, text.find('|', start + 1) - start - 1);
    return common.empty() || own.empty() ? common + own : common + " " + own;
  }
  std::string Sub() const { return subs.empty() ? sub : subs[size_t(std::clamp(index, 0, int(subs.size()) - 1))]; }
  std::string Tag() const {
    return locked || tags.empty() ? std::string() : tags[size_t(std::clamp(index, 0, int(tags.size()) - 1))];
  }
};

// One item of a group that folds (SettingsRows::Fold): its id, as the list of those switched off has it.
struct FoldItem {
  std::string id, title, sub;
};

// The rows being listed, top first.
class SettingsRows {
 public:
  virtual ~SettingsRows() = default;
  // The next row goes under this title (a group with no rows shows nothing).
  virtual void Group(const char* title) = 0;
  virtual void Push(OptionRow&& row) = 0;
  // The game's own switches and rows of a group (game.h's kToggles and kChoices); whether it has a switch there.
  virtual void Toggles(game::ToggleGroup group) = 0;
  virtual bool HasToggles(game::ToggleGroup group) const = 0;
  // A group that folds: its row (folded at first; its switch sets all its items, mixed while some are on), then a row
  // per item while it is open. `off`: the ids switched off. `first`: rows pushed first while it is open.
  virtual void Fold(const std::string& key, const char* name, const char* help, std::vector<std::string>& off,
                    const std::vector<FoldItem>& items, const std::function<void()>& first = nullptr) = 0;
};

}  // namespace launcher
