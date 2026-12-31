#include "midi_compat.h"

#include <windows.h>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iterator>
#include <string>

namespace launcher {

MidiProtocol ParseMidiProtocol(std::string_view capabilities, bool rock_band) {
  const auto take_line = [](std::string_view& text) {
    const auto end = text.find('\n');
    auto line = text.substr(0, end);
    text = end == text.npos ? std::string_view{} : text.substr(end + 1);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    return line;
  };
  if (take_line(capabilities) != "rex-input-capabilities") return MidiProtocol::kMissing;
  int version = 0;
  bool found = false;
  bool has_rock_band = false;
  while (!capabilities.empty()) {
    const auto line = take_line(capabilities);
    if (line.starts_with("midi_drums=")) {
      if (found) return MidiProtocol::kMissing;
      found = true;
      const auto number = line.substr(11);
      const auto parsed = std::from_chars(number.data(), number.data() + number.size(), version);
      if (parsed.ec != std::errc{} || parsed.ptr != number.data() + number.size()) return MidiProtocol::kMissing;
    } else if (line.starts_with("layouts=")) {
      auto layouts = line.substr(8);
      while (!layouts.empty()) {
        const auto comma = layouts.find(',');
        if (layouts.substr(0, comma) == "rock_band") has_rock_band = true;
        layouts = comma == layouts.npos ? std::string_view{} : layouts.substr(comma + 1);
      }
    }
  }
  if (version > 1) return MidiProtocol::kNewer;
  return version == 1 && (!rock_band || has_rock_band) ? MidiProtocol::kSupported : MidiProtocol::kMissing;
}

MidiProtocol RuntimeMidiProtocol(const std::filesystem::path& runtime, bool rock_band) {
  using Clock = std::chrono::steady_clock;
  static std::filesystem::path cached;
  static Clock::time_point next;
  static bool cached_layout = false;
  static MidiProtocol result = MidiProtocol::kMissing;
  if (runtime == cached && rock_band == cached_layout && Clock::now() < next) return result;
  cached = runtime;
  cached_layout = rock_band;
  next = Clock::now() + std::chrono::seconds(1);
  result = MidiProtocol::kMissing;
  // Data-only loading does not execute the game's runtime or its dependencies.
  HMODULE module = LoadLibraryExW(runtime.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
  if (!module) return result;
  if (HRSRC resource = FindResourceW(module, L"REX_INPUT_CAPABILITIES", MAKEINTRESOURCEW(10))) {
    const DWORD size = SizeofResource(module, resource);
    if (size > 0 && size <= 4096) {
      if (const void* data = LockResource(LoadResource(module, resource)))
        result = ParseMidiProtocol(std::string_view(static_cast<const char*>(data), size), rock_band);
    }
  }
  FreeLibrary(module);
  return result;
}

bool SaveMidiSettings(const std::filesystem::path& base_config, std::string_view kits, int schema) {
  if (schema != 1) return false;
  std::string old;
  std::error_code error;
  if (std::filesystem::exists(base_config, error)) {
    std::ifstream input(base_config, std::ios::binary);
    if (!input) return false;
    old.assign(std::istreambuf_iterator<char>(input), {});
  } else if (error) return false;
  const bool bom = old.starts_with("\xEF\xBB\xBF");
  if (bom) old.erase(0, 3);
  std::string quoted;
  for (char c : kits) {
    if (c == '\n' || c == '\r' || static_cast<unsigned char>(c) < 0x20) return false;
    if (c == '\\' || c == '"') quoted += '\\';
    quoted += c;
  }
  // Preserve all non-owned lines and reject a schema that changed on disk since
  // the launcher loaded its options. Never downgrade a newer configuration.
  std::string body;
  bool table = false;
  size_t at = 0;
  while (at < old.size()) {
    const auto end = old.find('\n', at);
    const auto length = end == std::string::npos ? old.size() - at : end - at + 1;
    const std::string_view line(old.data() + at, length);
    auto content = line;
    while (!content.empty() && (content.front() == ' ' || content.front() == '\t')) content.remove_prefix(1);
    if (!content.empty() && content.front() == '[') table = true;
    const auto equal = content.find('=');
    auto key = content.substr(0, equal);
    while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.remove_suffix(1);
    if (key.size() >= 2 && key.front() == '"' && key.back() == '"') key = key.substr(1, key.size() - 2);
    if (!table && key == "midi_drums_config_version") {
      if (equal == content.npos) return false;
      auto value = content.substr(equal + 1);
      while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
      int current = 0;
      const auto parsed = std::from_chars(value.data(), value.data() + value.size(), current);
      if (parsed.ec != std::errc{} || current != 1) return false;
      auto rest = value.substr(static_cast<size_t>(parsed.ptr - value.data()));
      while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t' || rest.front() == '\r' || rest.front() == '\n')) rest.remove_prefix(1);
      if (!rest.empty() && rest.front() != '#') return false;
    }
    if (table || (key != "midi_drums" && key != "midi_drums_config_version")) body.append(line);
    at += length;
  }
  const auto temporary = std::filesystem::path(base_config.wstring() + L".midi." + std::to_wstring(GetCurrentProcessId()) + L".tmp");
  std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
  if (!output) return false;
  const char* newline = old.find("\r\n") != std::string::npos ? "\r\n" : "\n";
  if (bom) output << "\xEF\xBB\xBF";
  output << "midi_drums_config_version = 1" << newline << "midi_drums = \"" << quoted << "\"" << newline;
  output << body;
  output.flush();
  const bool written = bool(output);
  output.close();
  if (written && MoveFileExW(temporary.c_str(), base_config.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
  std::filesystem::remove(temporary, error);
  return false;
}

}  // namespace launcher
