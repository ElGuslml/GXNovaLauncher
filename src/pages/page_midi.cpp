// The Controls tab's MIDI drum kits (game::kHasDrums): an electronic kit's module, whose pads the game plays as an Xbox
// 360 Guitar Hero kit's (the SDK's midi_drums; its midi_input.h reads the inputs and the setting here too). Each MIDI
// input is a device of its own; its rows: whether the game plays it, the color of each of the kit's pieces and the least
// strength that counts. A pad that is hit goes to its row, a number no usual kit sends to a row of its own. The kit has no
// buttons for the menus: the keyboard's are used, which goes on with it.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "app.h"
#include "game.h"
#include "launcher_log.h"
#include "ui/board.h"
#ifdef LAUNCHER_HAS_MIDI
#include "midi_input.h"
#endif

namespace launcher {

using namespace ui;

#ifdef LAUNCHER_HAS_MIDI

namespace midi = rex::hid::sdl3::midi;

namespace {

using Clock = std::chrono::steady_clock;

// The notes of each of a kit's pieces, as the usual modules number them (its head and its rim, a cymbal's bow, bell and
// edge), in the order of the texts' midi_pieces.
constexpr std::array<std::array<int, 5>, 11> kPieces = {{
    {38, 40, 37, -1, -1},  // the snare
    {42, 46, 22, 26, 23},  // the hi-hat
    {44, -1, -1, -1, -1},  // the hi-hat's pedal
    {48, 50, -1, -1, -1},  // tom 1
    {45, 47, -1, -1, -1},  // tom 2
    {43, 58, -1, -1, -1},  // tom 3
    {41, 39, -1, -1, -1},  // tom 4
    {49, 55, -1, -1, -1},  // crash 1
    {57, 52, -1, -1, -1},  // crash 2
    {51, 53, 59, -1, -1},  // the ride
    {36, 35, 33, -1, -1},  // the kick pedal
}};

constexpr int kLeast[] = {1, 5, 10, 15, 20, 25, 30, 40, 50, 60};

// The frets' colors, in midi::Lane's order; the pedal's bar is purple in every Guitar Hero.
constexpr ImU32 kLaneColors[] = {Hex(0xD9443A), Hex(0xE8C547), Hex(0x3E82D6), Hex(0xEB8A35), Hex(0x3FAE5F), Hex(0x9B6BD6)};

int PieceOf(int note) {
  for (size_t p = 0; p < kPieces.size(); ++p) {
    if (std::find(kPieces[p].begin(), kPieces[p].end(), note) != kPieces[p].end()) return int(p);
  }
  return -1;
}

std::string RowId(int note) {
  const int piece = PieceOf(note);
  return piece >= 0 ? "midi_piece_" + std::to_string(piece) : "midi_note_" + std::to_string(note);
}

// The inputs connected, looked at once a second; a change is logged.
const std::vector<std::string>& ConnectedInputs() {
  static std::vector<std::string> inputs;
  static Clock::time_point next{};
  static bool looked = false;
  if (Clock::now() < next) return inputs;
  next = Clock::now() + std::chrono::seconds(1);
  std::vector<std::string> now = midi::Inputs();
  if (!looked || now != inputs) {
    std::string text;
    for (const std::string& name : now) text += (text.empty() ? "\"" : ", \"") + name + "\"";
    Log("MIDI inputs: %s", text.empty() ? "none" : text.c_str());
  }
  looked = true;
  inputs = std::move(now);
  return inputs;
}

// The setting's kit of an input; the defaults, off, when it has none.
midi::Kit KitOf(const std::string& setting, const std::string& input) {
  const std::string name = midi::SettingName(input);
  for (midi::Kit& kit : midi::ParseKits(setting)) {
    if (kit.input == name) return std::move(kit);
  }
  midi::Kit kit;
  kit.input = name;
  kit.on = false;
  return kit;
}

// The setting with that kit changed; one that is off and as it comes is left out.
std::string WithKit(const std::string& setting, const midi::Kit& changed) {
  std::vector<midi::Kit> kits = midi::ParseKits(setting);
  std::erase_if(kits, [&](const midi::Kit& kit) { return kit.input == changed.input; });
  if (changed.on || changed.least != midi::kDefaultLeast || changed.lanes != midi::DefaultNoteLanes()) {
    kits.push_back(changed);
  }
  return midi::KitsText(kits);
}

}  // namespace

// The chosen kit's input, open while its rows are drawn.
struct App::MidiKitInput {
  std::string name;
  midi::Input input;
  Clock::time_point retry_at{};
  std::string why;               // why it is not open, as last logged
  std::array<int, 128> last{};   // each note's last strength, 0 before its first hit
  std::array<Clock::time_point, 128> hit_at{};
  std::set<int> others;          // the notes hit that are of no piece
  int last_note = -1;
  bool fresh = false;            // it was hit since the last frame
};

void App::MidiDevices(std::vector<ControlDevice>& devices) {
  if (!game::kHasDrums || game_running_) return;
  const std::vector<std::string>& inputs = ConnectedInputs();
  if (std::find(inputs.begin(), inputs.end(), midi_selected_) == inputs.end()) midi_selected_.clear();
  for (const std::string& input : inputs) {
    ControlDevice d;
    d.kind = ControlDevice::Kind::kMidi;
    d.name = input;
    d.icon = Icon::kDrum;
    d.chosen = input == midi_selected_;
    const bool on = KitOf(settings_.o.midi_drums, input).on;
    const bool busy = d.chosen && midi_ && midi_->name == input && midi_->input.InUse();
    d.status = busy ? t_.midi_in_use : on ? t_.midi_on : t_.midi_off;
    d.dot = busy ? ink::kYellow : on ? col::kSuccess : 0;
    devices.push_back(std::move(d));
  }
}

void App::MidiControlRows(const ControlDevice& device, std::vector<ControlRow>& rows) {
  if (game_running_) return;
  const Clock::time_point now = Clock::now();
  midi_frame_ = ImGui::GetFrameCount();
  if (!midi_ || midi_->name != device.name) {
    midi_ = std::make_shared<MidiKitInput>();
    midi_->name = device.name;
  }
  MidiKitInput& kit_input = *midi_;
  if (!kit_input.input.IsOpen() && now >= kit_input.retry_at) {
    std::string why;
    const bool open = kit_input.input.Open(device.name, &why);
    kit_input.retry_at = now + std::chrono::seconds(1);
    if (open) {
      Log("MIDI input \"%s\" open", device.name.c_str());
      kit_input.why.clear();
    } else if (why != kit_input.why) {
      Log("MIDI input \"%s\" did not open: %s", device.name.c_str(), why.c_str());
      kit_input.why = why;
    }
  }
  const std::string input = device.name;
  const midi::Kit kit = KitOf(settings_.o.midi_drums, input);
  kit_input.fresh = false;
  midi::Hit hit;
  while (kit_input.input.Take(hit)) {
    if (kit_input.last[hit.note] == 0) Log("MIDI input \"%s\": note %d, strength %d", input.c_str(), hit.note, hit.velocity);
    kit_input.last[hit.note] = hit.velocity;
    kit_input.hit_at[hit.note] = now;
    if (PieceOf(hit.note) < 0) kit_input.others.insert(hit.note);
    if (hit.velocity >= kit.least) {
      kit_input.last_note = hit.note;
      kit_input.fresh = true;
    }
  }
  const auto change = [this, input](auto&& edit) {
    midi::Kit changed = KitOf(settings_.o.midi_drums, input);
    edit(changed);
    settings_.o.midi_drums = WithKit(settings_.o.midi_drums, changed);
    Changed();
  };

  {
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = "midi_play";
    row.label = t_.midi_play;
    row.desc = t_.midi_play_desc;
    row.affects = kit_input.input.InUse() ? t_.midi_help_tip_other_program : t_.midi_play_affects;
    row.values = {t_.off, t_.on};
    row.index = kit.on ? 1 : 0;
    row.default_index = 0;
    row.apply = [this, change](int index) {
      if (index == 1) settings_.o.mnk = true;  // the menus' keys
      change([index](midi::Kit& changed) { changed.on = index == 1; });
    };
    rows.push_back(std::move(row));
  }

  // A pad: a kit's piece, or a note of its own. Its color changes all the piece's notes.
  static const midi::NoteLanes kDefaults = midi::DefaultNoteLanes();
  const auto pad_row = [&](std::string label, const std::vector<int>& notes) {
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = RowId(notes.front());
    row.label = std::move(label);
    row.desc = t_.midi_pad_desc;
    row.values.assign(std::begin(t_.midi_lanes), std::end(t_.midi_lanes));
    row.index = int(kit.lanes[size_t(notes.front())]);
    row.default_index = int(kDefaults[size_t(notes.front())]);
    row.dot = row.index < int(midi::kLanes) ? kLaneColors[row.index] : ink::kWarmOff;
    int latest = -1;
    for (int note : notes) {
      const size_t n = size_t(note);
      if (kit_input.last[n] == 0) continue;
      if (latest < 0 || kit_input.hit_at[n] > kit_input.hit_at[size_t(latest)]) latest = note;
      row.reveal = row.reveal || (kit_input.fresh && kit_input.last_note == note);
    }
    if (latest >= 0) {
      const std::chrono::duration<float> since = now - kit_input.hit_at[size_t(latest)];
      row.flash = std::clamp(1.0f - since.count() / 0.35f, 0.0f, 1.0f);
      char text[256];
      std::snprintf(text, sizeof(text), t_.midi_last_hit, kit_input.last[size_t(latest)], latest);
      row.affects = text;
      if (kit_input.last[size_t(latest)] < kit.least) row.affects += std::string(" ") + t_.midi_last_hit_weak;
    }
    row.apply = [change, notes](int index) {
      change([&](midi::Kit& changed) {
        for (int note : notes) changed.lanes[size_t(note)] = midi::Lane(index);
      });
    };
    return row;
  };
  for (size_t p = 0; p < kPieces.size(); ++p) {
    std::vector<int> notes;
    for (int note : kPieces[p]) {
      if (note >= 0) notes.push_back(note);
    }
    ControlRow row = pad_row(t_.midi_pieces[p], notes);
    if (p == 0) {
      row.group = t_.midi_group_pads;
      row.group_note = t_.midi_group_pads_note;
    }
    rows.push_back(std::move(row));
  }
  // The other notes: hit since the page opened, or given a color before.
  std::set<int> others = kit_input.others;
  for (int note = 0; note < 128; ++note) {
    if (PieceOf(note) < 0 && kit.lanes[size_t(note)] != kDefaults[size_t(note)]) others.insert(note);
  }
  bool first = true;
  for (int note : others) {
    char label[128];
    std::snprintf(label, sizeof(label), t_.midi_note, note);
    ControlRow row = pad_row(label, {note});
    if (first) row.group = t_.midi_group_others;
    first = false;
    rows.push_back(std::move(row));
  }

  {
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = "midi_least";
    row.group = t_.midi_group_strength;
    row.label = t_.midi_least;
    row.desc = t_.midi_least_desc;
    int closest = 0;
    for (int i = 0; i < int(std::size(kLeast)); ++i) {
      row.values.push_back(std::to_string(kLeast[i]));
      if (std::abs(kLeast[i] - kit.least) < std::abs(kLeast[closest] - kit.least)) closest = i;
      if (kLeast[i] == midi::kDefaultLeast) row.default_index = i;
    }
    row.index = closest;
    row.wrap = false;
    row.apply = [change](int index) { change([index](midi::Kit& changed) { changed.least = kLeast[index]; }); };
    rows.push_back(std::move(row));
  }
}

void App::ResetMidiKit(const std::string& input) {
  midi::Kit kit = KitOf(settings_.o.midi_drums, input);
  kit.lanes = midi::DefaultNoteLanes();
  kit.least = midi::kDefaultLeast;
  settings_.o.midi_drums = WithKit(settings_.o.midi_drums, kit);
}

void App::CloseMidi() {
  if (midi_ && midi_->input.IsOpen()) Log("MIDI input \"%s\" closed", midi_->name.c_str());
  midi_.reset();
}

#else  // an SDK without a MIDI reader

struct App::MidiKitInput {};
void App::MidiDevices(std::vector<ControlDevice>&) {}
void App::MidiControlRows(const ControlDevice&, std::vector<ControlRow>&) {}
void App::ResetMidiKit(const std::string&) {}
void App::CloseMidi() { midi_.reset(); }

#endif

}  // namespace launcher
