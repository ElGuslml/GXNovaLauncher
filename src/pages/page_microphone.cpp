// Singing (game::kHasMicrophones), in the Controls tab: the microphone among its devices, whose rows choose the PC's
// recording device the game hears as its USB microphone and the channel of it, with a level meter; and each
// controller's part, the game's instrument or the vocals. The SDK's usb_microphone_1 and usb_microphone_1_channel
// (recomp change 55) and gamepad_device_subtypes (change 56). The game takes a second microphone too
// (usb_microphone_2), which only the options file sets: Guitar Hero: Metallica's band has one singer.

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_guid.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "app.h"
#include "controllers.h"
#include "pages.h"

namespace launcher {

using namespace ui;

namespace {

// The recording devices SDL sees, with their channels.
struct Recorder {
  std::string name;
  int channels = 1;
};

int ChannelsOf(SDL_AudioDeviceID id) {
  SDL_AudioSpec spec{};
  int frames = 0;
  return SDL_GetAudioDeviceFormat(id, &spec, &frames) ? std::clamp(spec.channels, 1, 8) : 1;
}

std::vector<Recorder> Recorders() {
  std::vector<Recorder> list;
  int count = 0;
  SDL_AudioDeviceID* ids = SDL_GetAudioRecordingDevices(&count);
  for (int i = 0; ids && i < count; ++i) {
    const char* name = SDL_GetAudioDeviceName(ids[i]);
    if (name && *name) list.push_back({name, ChannelsOf(ids[i])});
  }
  SDL_free(ids);
  return list;
}

// The device a usb_microphone_1 value names: its id (the system's default for kSystemMicrophone), 0 if none is.
SDL_AudioDeviceID FindRecorder(const std::string& device) {
  int count = 0;
  SDL_AudioDeviceID* ids = SDL_GetAudioRecordingDevices(&count);
  SDL_AudioDeviceID found = 0;
  if (device == kSystemMicrophone) {
    found = count > 0 ? SDL_AUDIO_DEVICE_DEFAULT_RECORDING : 0;
  } else {
    for (int i = 0; ids && i < count && !found; ++i) {
      const char* name = SDL_GetAudioDeviceName(ids[i]);
      if (name && device == name) found = ids[i];
    }
  }
  SDL_free(ids);
  return found;
}

bool EnsureAudio() {
  return SDL_WasInit(SDL_INIT_AUDIO) || SDL_InitSubSystem(SDL_INIT_AUDIO);
}

}  // namespace

const std::string& App::PadKey(SDL_JoystickID id) {
  auto it = pad_keys_.find(id);
  if (it != pad_keys_.end()) {
    return it->second;
  }
  // Two controllers of one model share a GUID; a serial number (SDL's HIDAPI controllers have one) tells them apart.
  std::string key;
  if (SDL_Gamepad* gamepad = SDL_OpenGamepad(id)) {
    const char* serial = SDL_GetGamepadSerial(gamepad);
    if (serial && *serial) key = serial;
    SDL_CloseGamepad(gamepad);
  }
  if (key.empty()) {
    char guid[33] = {};
    SDL_GUIDToString(SDL_GetGamepadGUIDForID(id), guid, int(sizeof(guid)));
    key = guid;
  }
  return pad_keys_[id] = key;
}

bool App::Sings(const std::string& key) const {
  return PartOf(settings_.o.device_subtypes, key) == kPartVocals;
}

bool App::PlaysDrums(const std::string& key) const {
  return game::kHasDrums && PartOf(settings_.o.device_subtypes, key) == kPartDrums;
}

std::string App::SingersText() {
  std::string names;
  int count = 0;
  SDL_JoystickID* ids = Gamepads(&count);
  for (int i = 0; ids && i < count; ++i) {
    SDL_JoystickType kind = SDL_GetJoystickTypeForID(ids[i]);
    if (kind == SDL_JOYSTICK_TYPE_GUITAR || kind == SDL_JOYSTICK_TYPE_DRUM_KIT || !Sings(PadKey(ids[i]))) continue;
    const char* name = SDL_GetGamepadNameForID(ids[i]);
    if (!names.empty()) names += ", ";
    names += name && *name ? name : t_.controller;
  }
  SDL_free(ids);
  if (settings_.o.mnk && Sings(kKeyboardKey)) {
    if (!names.empty()) names += ", ";
    names += t_.device_keyboard;
  }
  if (names.empty()) {
    return t_.microphone_no_singer;
  }
  char text[512];
  std::snprintf(text, sizeof(text), t_.microphone_singers, names.c_str());
  return text;
}

std::string App::MicStatus(ImU32* dot) {
  const std::string& device = settings_.o.microphones[0];
  if (device.empty() || !EnsureAudio()) {
    *dot = col::kTextDim;
    return t_.microphone_off;
  }
  bool connected = FindRecorder(device) != 0;
  *dot = connected ? col::kSuccess : col::kError;
  std::string name = device == kSystemMicrophone ? std::string(t_.microphone_system) : device;
  if (connected) {
    return name;
  }
  char text[512];
  std::snprintf(text, sizeof(text), t_.microphone_missing, name.c_str());
  return text;
}

int App::SelectorRow(const char* id, ImVec2 origin, float width, const char* label,
                     const std::vector<std::string>& values, int current) {
  // A selector (launcher 3.18; a list since 3.23, Gustavo: "deberían desplegar una lista y poder seleccionar una
  // opción"): the row is its item, its value a chip with a chevron. A or a click opens the list of its values under the
  // chip (ChoiceList), the current one checked and focused; a value picked there is this row's answer at its next frame.
  ImRect r(origin, ImVec2(origin.x + width, origin.y + Px(kMappingRow)));
  // Wider than a control's chip: "4 carriles · Rock Band".
  ImRect chip = MappingChipRect(r, 224.0f);
  ImGui::PushID(id);
  ItemState state = Item("##row", r);
  ImGuiID item = ImGui::GetItemID();
  ImGui::PopID();
  if (!mapping_first_) mapping_first_ = item;
  mapping_rows_.push_back({item, item});
  int picked = -1;
  if (choice_.row == item && choice_.picked >= 0) {
    picked = choice_.picked != current ? choice_.picked : -1;
    choice_ = Choice{};
  }
  const bool open = choice_.row == item;
  if (open) choice_.chip = chip;  // the list follows the rows as they scroll
  if (state.pressed && !open && !values.empty()) {
    StopListening();
    choice_ = Choice{item, values, std::clamp(current, 0, int(values.size()) - 1), chip};
  }
  MappingRow(r, 0, label, chip.Min.x - Px(16.0f), false, state.focused);
  if (state.hovered && !state.focused) FillRect(r, Fade(col::kFocus, 0.03f), 12.0f);
  // Drawn only: the row is the item.
  FillRect(chip, state.hovered ? Brighten(col::kField) : col::kField, 8.0f);
  StrokeRect(chip, open ? col::kAccent : col::kFieldBorder, 8.0f, open ? 2.0f : 1.0f);
  constexpr Type kChip{Font::kSemiBold, 15};
  const std::string value = current >= 0 && current < int(values.size()) ? values[size_t(current)] : std::string();
  std::string shown = Ellipsize(kChip, value, chip.GetWidth() - Px(28.0f) - Px(22.0f));
  float text_width = MeasureText(kChip, shown).x;
  float x = chip.GetCenter().x - (text_width + Px(6.0f) + Px(16.0f)) * 0.5f;
  DrawLabel(kChip, ImVec2(x, chip.Min.y), col::kText, shown, chip.GetHeight());
  DrawIcon(Icon::kChevronDown, ImVec2(x + text_width + Px(6.0f), chip.GetCenter().y - Px(8.0f)), 16.0f, col::kTextSoft,
           2.0f);
  return picked;
}

void App::ChoiceList() {
  // The open selector's list (SelectorRow): a card under its chip (over it when the page ends first), as wide as the
  // chip, a row for each value, the current one checked; the controller's focus on it as the list opens, up and down
  // move, A or a click picks, B, Escape or a click outside closes it unchanged.
  constexpr const char* kPopup = "##choice_list";
  if (!choice_.row || choice_.picked >= 0) return;
  if (!choice_.opened) ImGui::OpenPopup(kPopup);
  const int count = int(choice_.values.size());
  const float row_height = Px(44.0f);
  const float padding = Px(6.0f);
  const ImVec2 size(choice_.chip.GetWidth(), padding * 2.0f + row_height * float(count));
  ImGuiViewport* viewport = ImGui::GetMainViewport();
  const float bottom = viewport->Pos.y + viewport->Size.y - Snap(Px(52.0f));  // above the footer
  ImVec2 pos(choice_.chip.Min.x, choice_.chip.Max.y + Px(6.0f));
  if (pos.y + size.y > bottom) pos.y = choice_.chip.Min.y - Px(6.0f) - size.y;
  ImGui::SetNextWindowPos(Snap(pos));
  ImGui::SetNextWindowSize(size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
  if (ImGui::BeginPopup(kPopup, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                    ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
    const ImVec2 origin = ImGui::GetWindowPos();
    ImRect card(origin, ImVec2(origin.x + size.x, origin.y + size.y));
    FillRect(card, col::kCardRaised, 12.0f);
    StrokeRect(card, col::kHairline, 12.0f);
    constexpr Type kValue{Font::kSemiBold, 15};
    for (int i = 0; i < count; ++i) {
      ImRect r(ImVec2(card.Min.x + padding, card.Min.y + padding + row_height * float(i)),
               ImVec2(card.Max.x - padding, card.Min.y + padding + row_height * float(i + 1)));
      if (!choice_.opened && i == choice_.current) ImGui::SetKeyboardFocusHere();
      ImGui::PushID(i);
      ItemState state = Item("##value", r);
      ImGui::PopID();
      const bool checked = i == choice_.current;
      if (state.focused || state.hovered) {
        FillRect(r, state.focused ? Fade(col::kAccent, 0.16f) : Fade(col::kFocus, 0.06f), 8.0f);
      }
      DrawLabel(kValue, ImVec2(r.Min.x + Px(14.0f), r.Min.y), checked || state.focused ? col::kText : col::kTextSoft,
                Ellipsize(kValue, choice_.values[size_t(i)], r.GetWidth() - Px(14.0f) - Px(40.0f)), r.GetHeight());
      if (checked) {
        DrawIcon(Icon::kCheck, ImVec2(r.Max.x - Px(14.0f) - Px(16.0f), r.GetCenter().y - Px(8.0f)), 16.0f, col::kAccent,
                 2.0f);
      }
      if (state.pressed) {
        choice_.picked = i;
        ImGui::CloseCurrentPopup();
      }
    }
    if (choice_.picked < 0 &&
        (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))) {
      choice_ = Choice{};
      ImGui::CloseCurrentPopup();
    } else {
      choice_.opened = true;
    }
    ImGui::EndPopup();
  } else if (choice_.opened && choice_.picked < 0) {
    choice_ = Choice{};  // closed by a click outside it
  }
  ImGui::PopStyleVar(4);
}

float App::PartRow(ImVec2 origin, float width, const std::string& key) {
  // What it plays: the game's instrument (game.cpp's word, the guitar), drums (game::kHasDrums), the vocals
  // (game::kHasMicrophones), in that order.
  const game::GameTexts& own = game::GameTextsFor(language_);
  std::vector<Part> parts = {kPartInstrument};
  if (game::kHasDrums) parts.push_back(kPartDrums);
  if (game::kHasMicrophones) parts.push_back(kPartVocals);
  const Part part = PartOf(settings_.o.device_subtypes, key);
  auto name = [&](Part p) -> std::string {
    return p == kPartVocals  ? (own.part_vocals ? own.part_vocals : t_.part_vocals)
           : p == kPartDrums ? t_.part_drums
                             : (own.part_instrument ? own.part_instrument : t_.part_instrument);
  };
  std::vector<std::string> names;
  for (Part p : parts) names.push_back(name(p));
  const int current = int(std::find(parts.begin(), parts.end(), part) - parts.begin());
  if (int index = SelectorRow("part", origin, width, t_.part, names, current); index >= 0) {
    const bool four = FourLanes(settings_.o.device_subtypes, key);
    settings_.o.device_subtypes = WithPart(settings_.o.device_subtypes, key, parts[size_t(index)], four);
    // The keyboard back on drums: its keys the kit's while they are the other kit's defaults.
    FitDrumKeys(settings_.o);
    Changed();
  }
  return Px(kMappingRow);
}

float App::KitRow(ImVec2 origin, float width, const std::string& key, bool real_kit) {
  // Five lanes (a Guitar Hero kit) or four (a Rock Band kit, the game's four-lane highway: the SDK's change 87). A game
  // without a four-lane highway has no row (game::kHasFourLaneDrums).
  if (!game::kHasFourLaneDrums) return 0.0f;
  const bool four = FourLanes(settings_.o.device_subtypes, key);
  if (SelectorRow("kit", origin, width, t_.drum_kit, {t_.drum_kit_five, t_.drum_kit_four}, four ? 1 : 0) >= 0) {
    Options& o = settings_.o;
    // A real kit is a drum kit already: only four lanes needs naming it.
    o.device_subtypes = real_kit && four ? WithPart(o.device_subtypes, key, kPartInstrument, false)
                                         : WithPart(o.device_subtypes, key, kPartDrums, !four);
    // The keyboard's drum keys follow its kit while they are the defaults (green on L, or on K with four lanes).
    if (key == kKeyboardKey && DrumKeysAreDefault(o, four)) ResetDrumKeys(o, !four);
    Changed();
  }
  return Px(kMappingRow);
}

std::array<std::string, int(Bind::kCount)>& App::KeyBinds() {
  return KeyboardDrums(settings_.o)   ? settings_.o.drum_binds
         : KeyboardSings(settings_.o) ? settings_.o.pad_binds
                                      : settings_.o.binds;
}

void App::UpdateMicMeter() {
  mic_meter_frame_ = ImGui::GetFrameCount();
  const std::string& device = settings_.o.microphones[0];
  auto now = std::chrono::steady_clock::now();
  if (mic_meter_.stream && mic_meter_.device != device) {
    CloseMicMeter();
  }
  if (!mic_meter_.stream && !device.empty() && now >= mic_meter_.retry_at && EnsureAudio()) {
    if (SDL_AudioDeviceID id = FindRecorder(device)) {
      mic_meter_.channels = ChannelsOf(id);
      SDL_AudioSpec spec{};
      spec.format = SDL_AUDIO_S16;
      spec.channels = mic_meter_.channels;
      spec.freq = 48000;
      mic_meter_.stream = SDL_OpenAudioDeviceStream(id, &spec, nullptr, nullptr);
      if (mic_meter_.stream) {
        SDL_ResumeAudioStreamDevice(mic_meter_.stream);
        mic_meter_.device = device;
        mic_meter_.read_at = now;
      }
    }
    if (!mic_meter_.stream) mic_meter_.retry_at = now + std::chrono::seconds(1);
  }
  // The level falls by half every quarter of a second, and the loudest sample read since takes it up.
  float seconds = std::chrono::duration<float>(now - mic_meter_.read_at).count();
  mic_meter_.read_at = now;
  mic_meter_.peak *= std::pow(0.5f, seconds / 0.25f);
  if (!mic_meter_.stream) {
    return;
  }
  // What the game hears: the chosen channel, or the channels' mean, at the gain.
  float gain = std::pow(10.0f, float(settings_.o.microphone_gains[0]) / 20.0f);
  int channels = mic_meter_.channels;
  int only = std::min(settings_.o.microphone_channels[0], channels);
  int16_t samples[4096];
  int frame_bytes = 2 * channels;
  for (;;) {
    int got = SDL_GetAudioStreamData(mic_meter_.stream, samples, int(sizeof(samples)) / frame_bytes * frame_bytes);
    if (got <= 0) break;
    for (int f = 0; f < got / frame_bytes; ++f) {
      const int16_t* frame = samples + size_t(f) * size_t(channels);
      int sample = 0;
      if (only > 0) {
        sample = frame[only - 1];
      } else {
        for (int c = 0; c < channels; ++c) sample += frame[c];
        sample /= channels;
      }
      mic_meter_.peak = std::max(mic_meter_.peak, std::min(std::abs(sample) * gain / 32768.0f, 1.0f));
    }
  }
}

void App::CloseMicMeter() {
  if (mic_meter_.stream) {
    SDL_DestroyAudioStream(mic_meter_.stream);
  }
  mic_meter_ = {};
}

namespace {

// A row whose value steps (launcher 3.18, the mockup's board 10, as Settings' rows): 56 dp, the row its item; A starts
// changing it, then left and right step the value until A or B (ui::RowEditing); the arrows of the focused row or a
// click step it too. Returns -1 or 1 for a step, 2 for X (clear), 0 for none.
int ValueRow(const char* id, const ImRect& r, std::string_view label, std::string_view value, bool enabled) {
  ImGuiContext& g = *GImGui;
  ImGui::PushID(id);
  ImGui::SetNextItemAllowOverlap();
  ItemState state = Item("##row", r, enabled);
  ImGuiID item = ImGui::GetItemID();
  const bool editing = enabled && RowEditing(item);
  int step = enabled ? EditingStep(item) : 0;
  if (state.pressed) {
    if (PressedByNav()) {
      SetRowEditing(editing ? 0 : item);
    } else {
      step = 1;
    }
  }
  if (enabled && ClearPressed(state)) step = 2;
  if (state.focused) {
    FocusRow(r, 12.0f);
  } else {
    if (state.hovered) FillRect(r, Fade(col::kFocus, 0.03f), 12.0f);
    FillRect(ImRect(ImVec2(r.Min.x, r.Max.y - Snap(Px(1.0f))), r.Max), col::kHairline);
  }
  const float pad = Px(20.0f);
  const Type value_type{Font::kSemiBold, state.focused ? 20.0f : 18.0f};
  float value_left;
  if (state.focused && enabled) {
    // The value centred between its arrows, in a block 150 dp wide at least.
    float max_text = (r.GetWidth() - pad * 2.0f) * 0.5f;
    std::string shown = Ellipsize(value_type, value, max_text);
    float text_width = MeasureText(value_type, shown).x;
    float block = std::max(Px(150.0f), text_width);
    float right_arrow = r.Max.x - pad - Px(28.0f);
    float block_right = right_arrow - Px(4.0f);
    float block_left = block_right - block;
    float left_arrow = block_left - Px(4.0f) - Px(28.0f);
    DrawLabel(value_type, ImVec2((block_left + block_right - text_width) * 0.5f, r.GetCenter().y - LineHeight(value_type) * 0.5f),
              col::kText, shown);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    for (int side = 0; side < 2; ++side) {
      ImRect arrow(ImVec2(side == 0 ? left_arrow : right_arrow, r.GetCenter().y - Px(14.0f)),
                   ImVec2((side == 0 ? left_arrow : right_arrow) + Px(28.0f), r.GetCenter().y + Px(14.0f)));
      ItemState a = Item(side == 0 ? "##prev" : "##next", arrow);
      if (a.hovered) FillRect(arrow, Fade(col::kFocus, 0.08f), 14.0f);
      DrawIcon(side == 0 ? Icon::kChevronLeft : Icon::kChevronRight, ImVec2(arrow.Min.x + Px(2.0f), arrow.Min.y + Px(2.0f)),
               24.0f, editing ? col::kAccent : a.hovered ? col::kText : col::kTextSoft, editing ? 2.4f : 1.9f);
      if (a.pressed) step = side == 0 ? -1 : 1;
    }
    ImGui::PopItemFlag();
    value_left = left_arrow;
  } else {
    std::string shown = Ellipsize(value_type, value, (r.GetWidth() - pad * 2.0f) * 0.55f);
    float text_width = MeasureText(value_type, shown).x;
    value_left = r.Max.x - pad - text_width;
    DrawLabel(value_type, ImVec2(value_left, r.GetCenter().y - LineHeight(value_type) * 0.5f),
              enabled ? col::kText : col::kTextDim, shown);
  }
  const Type label_type{state.focused ? Font::kSemiBold : Font::kMedium, 18};
  DrawLabel(label_type, ImVec2(r.Min.x + pad, r.GetCenter().y - LineHeight(label_type) * 0.5f),
            !enabled ? col::kTextDim : state.focused ? col::kText : col::kTextSoft,
            Ellipsize(label_type, label, value_left - Px(24.0f) - r.Min.x - pad));
  ImGui::PopID();
  return step;
}

}  // namespace

float App::MicRows(ImVec2 origin, float width) {
  Options& o = settings_.o;
  if (!EnsureAudio()) {
    return 0.0f;
  }
  UpdateMicMeter();
  std::vector<Recorder> recorders = Recorders();
  // Rows 56 dp high: there are few (the mockup's board 10).
  constexpr float kRow = 56.0f;
  float y = origin.y;
  auto row_rect = [&]() { return ImRect(ImVec2(origin.x, y), ImVec2(origin.x + width, y + Px(kRow))); };
  auto navigable = [&]() {
    if (!mapping_first_) mapping_first_ = ImGui::GetItemID();
    mapping_rows_.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
  };

  // The device: none, the system's default, each device the system has; X back to none. A device chosen before and
  // not connected now stays chosen, marked.
  std::string& device = o.microphones[0];
  std::vector<std::string> values = {"", kSystemMicrophone};
  for (const Recorder& recorder : recorders) values.push_back(recorder.name);
  auto current = std::find(values.begin(), values.end(), device);
  bool missing = current == values.end();
  int channels = 0;  // the chosen device's, 0 when there is none
  {
    std::string name;
    if (device.empty()) {
      name = t_.microphone_none;
    } else {
      name = device == kSystemMicrophone ? std::string(t_.microphone_system) : device;
      if (missing) {
        char text[512];
        std::snprintf(text, sizeof(text), t_.microphone_missing, name.c_str());
        name = text;
      }
    }
    int step = ValueRow("mic_device", row_rect(), t_.microphone_device, name, true);
    navigable();
    if (step == 2) {
      if (!device.empty()) {
        device.clear();
        o.microphone_channels[0] = 0;
        Changed();
      }
    } else if (step != 0) {
      int count = int(values.size());
      int index = missing ? 0 : int(current - values.begin());
      device = values[size_t((index + step + count) % count)];
      o.microphone_channels[0] = 0;
      Changed();
    }
    y += Px(kRow);
    current = std::find(values.begin(), values.end(), device);
    missing = current == values.end();
    if (!device.empty() && !missing) {
      channels = device == kSystemMicrophone ? ChannelsOf(SDL_AUDIO_DEVICE_DEFAULT_RECORDING)
                                             : recorders[size_t(current - values.begin()) - 2].channels;
    }
  }

  // The channel: all of them mixed, or one (an interface's input); a mono device has only its own.
  {
    int& channel = o.microphone_channels[0];
    char text[64];
    const char* value = text;
    if (channels <= 1) {
      value = channels == 1 ? t_.microphone_mono : "\xE2\x80\x94";
    } else if (channel == 0 || channel > channels) {
      value = t_.microphone_all_channels;
    } else {
      std::snprintf(text, sizeof(text), t_.microphone_channel_n, channel);
    }
    bool enabled = channels > 1;
    int step = ValueRow("mic_channel", row_rect(), t_.microphone_channel, value, enabled);
    if (enabled) {
      navigable();
      if (step == 2) {
        if (channel != 0) {
          channel = 0;
          Changed();
        }
      } else if (step != 0) {
        channel = (std::min(channel, channels) + step + channels + 1) % (channels + 1);
        Changed();
      }
    }
    y += Px(kRow);
  }

  // The gain: steps of 6 dB; X back to the game's.
  {
    constexpr int kGains[] = {-24, -18, -12, -6, 0, 6};
    int& gain = o.microphone_gains[0];
    char text[32];
    std::snprintf(text, sizeof(text), gain > 0 ? "+%d dB" : gain < 0 ? "\xE2\x88\x92%d dB" : "%d dB", std::abs(gain));
    bool enabled = !device.empty();
    int step = ValueRow("mic_gain", row_rect(), t_.microphone_gain, text, enabled);
    if (enabled) {
      navigable();
      if (step == 2) {
        if (gain != game::kMicrophoneGainDefault) {
          gain = game::kMicrophoneGainDefault;
          Changed();
        }
      } else if (step != 0) {
        int count = int(std::size(kGains));
        int index = int(std::find(std::begin(kGains), std::end(kGains), gain) - std::begin(kGains));
        if (index >= count) index = 2;
        gain = kGains[(index + step + count) % count];
        Changed();
      }
    }
    y += Px(kRow);
  }

  // The level: what the game hears, from -60 dB to full scale, over its three zones (green, yellow from -18 dB, red
  // from -6 dB) drawn faint, so that it shows where the bar should reach.
  {
    ImRect r = row_rect();
    FillRect(ImRect(ImVec2(r.Min.x, r.Max.y - Snap(Px(1.0f))), r.Max), col::kHairline);
    constexpr Type kLabel{Font::kMedium, 18};
    DrawLabel(kLabel, ImVec2(r.Min.x + Px(20.0f), r.GetCenter().y - LineHeight(kLabel) * 0.5f), col::kTextSoft,
              t_.microphone_level);
    float bar_width = std::min(Px(320.0f), r.GetWidth() * 0.45f);
    ImRect track(ImVec2(r.Max.x - Px(20.0f) - bar_width, r.GetCenter().y - Px(4.0f)),
                 ImVec2(r.Max.x - Px(20.0f), r.GetCenter().y + Px(4.0f)));
    auto at = [&](float db) { return track.Min.x + track.GetWidth() * std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f); };
    float db = mic_meter_.peak > 0.0f ? 20.0f * std::log10(mic_meter_.peak) : -100.0f;
    float end = at(db);
    struct Zone {
      float from, to;
      ImU32 color;
    };
    const Zone zones[] = {{-60.0f, -18.0f, col::kSuccess}, {-18.0f, -6.0f, col::kGlyphY}, {-6.0f, 0.0f, col::kError}};
    for (int z = 0; z < 3; ++z) {
      const Zone& zone = zones[z];
      float left = at(zone.from);
      float right = at(zone.to);
      ImDrawFlags corners = z == 0 ? ImDrawFlags_RoundCornersLeft : z == 2 ? ImDrawFlags_RoundCornersRight : ImDrawFlags_RoundCornersNone;
      FillRect(ImRect(ImVec2(left, track.Min.y), ImVec2(right, track.Max.y)), Fade(zone.color, 0.25f), 4.0f, corners);
      float live = std::min(right, end);
      if (live > left) {
        FillRect(ImRect(ImVec2(left, track.Min.y), ImVec2(live, track.Max.y)), zone.color, 4.0f, corners);
      }
    }
    y += Px(kRow);
  }

  // How to set it, under the rows.
  constexpr Type kNote{Font::kRegular, 14};
  y += Px(16.0f);
  y += DrawParagraph(kNote, ImVec2(origin.x, y), width, 1.4f, col::kTextDim, t_.help_mic_tip_level);
  return y - origin.y;
}

void App::MicControlRows(std::vector<ControlRow>& rows) {
  Options& o = settings_.o;
  if (!EnsureAudio()) return;
  UpdateMicMeter();
  std::vector<Recorder> recorders = Recorders();
  // The device: none, the system's default, each device the system has. A device chosen before and not connected now
  // stays chosen, marked.
  std::string& device = o.microphones[0];
  std::vector<std::string> values = {"", kSystemMicrophone};
  for (const Recorder& recorder : recorders) values.push_back(recorder.name);
  auto current = std::find(values.begin(), values.end(), device);
  const bool missing = current == values.end();
  {
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = "mic_device";
    row.label = t_.microphone_device;
    row.desc = t_.help_mic_text;
    for (const std::string& value : values) {
      row.values.push_back(value.empty() ? std::string(t_.microphone_none)
                           : value == kSystemMicrophone ? std::string(t_.microphone_system)
                                                        : value);
    }
    if (missing) {
      char text[512];
      std::snprintf(text, sizeof(text), t_.microphone_missing, device.c_str());
      values.push_back(device);
      row.values.push_back(text);
    }
    row.index = missing ? int(values.size()) - 1 : int(current - values.begin());
    row.default_index = 0;
    row.apply = [this, values](int index) {
      settings_.o.microphones[0] = values[size_t(index)];
      settings_.o.microphone_channels[0] = 0;
      Changed();
    };
    rows.push_back(std::move(row));
  }
  int channels = 0;  // the chosen device's, 0 when there is none
  if (!device.empty() && !missing) {
    channels = device == kSystemMicrophone ? ChannelsOf(SDL_AUDIO_DEVICE_DEFAULT_RECORDING)
                                           : recorders[size_t(current - values.begin()) - 2].channels;
  }
  // The channel: all of them mixed, or one (an interface's input); a mono device has only its own.
  {
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = "mic_channel";
    row.label = t_.microphone_channel;
    row.desc = t_.help_mic_tip_channel;
    if (channels <= 1) {
      row.values = {channels == 1 ? std::string(t_.microphone_mono) : std::string("\xE2\x80\x94")};
      row.locked = true;
    } else {
      row.values.push_back(t_.microphone_all_channels);
      for (int c = 1; c <= channels; ++c) {
        char text[64];
        std::snprintf(text, sizeof(text), t_.microphone_channel_n, c);
        row.values.push_back(text);
      }
      const int channel = o.microphone_channels[0];
      row.index = channel > channels ? 0 : channel;
      row.default_index = 0;
      row.apply = [this](int index) {
        settings_.o.microphone_channels[0] = index;
        Changed();
      };
    }
    rows.push_back(std::move(row));
  }
  // The gain: steps of 6 dB.
  {
    static constexpr int kGains[] = {-24, -18, -12, -6, 0, 6};
    ControlRow row;
    row.kind = ControlRow::Kind::kChoice;
    row.id = "mic_gain";
    row.label = t_.microphone_gain;
    row.desc = t_.help_mic_tip_level;
    row.wrap = false;
    row.locked = device.empty();
    for (int gain : kGains) {
      char text[32];
      std::snprintf(text, sizeof(text), gain > 0 ? "+%d dB" : gain < 0 ? "\xE2\x88\x92%d dB" : "%d dB", std::abs(gain));
      row.values.push_back(text);
    }
    const int* at = std::find(std::begin(kGains), std::end(kGains), o.microphone_gains[0]);
    row.index = at == std::end(kGains) ? 4 : int(at - std::begin(kGains));
    const int* def = std::find(std::begin(kGains), std::end(kGains), game::kMicrophoneGainDefault);
    row.default_index = def == std::end(kGains) ? -1 : int(def - std::begin(kGains));
    row.apply = [this](int index) {
      settings_.o.microphone_gains[0] = kGains[index];
      Changed();
    };
    rows.push_back(std::move(row));
  }
  // The level: what the game hears.
  {
    ControlRow row;
    row.kind = ControlRow::Kind::kLevel;
    row.id = "mic_level";
    row.label = t_.microphone_level;
    row.desc = t_.help_mic_tip_level;
    row.db = mic_meter_.peak > 0.0f ? 20.0f * std::log10(mic_meter_.peak) : -100.0f;
    rows.push_back(std::move(row));
  }
}

}  // namespace launcher
