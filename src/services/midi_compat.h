#pragma once
#include <filesystem>
#include <string_view>

namespace launcher {
enum class MidiProtocol { kMissing, kSupported, kNewer };
MidiProtocol ParseMidiProtocol(std::string_view capabilities, bool rock_band = false);
MidiProtocol RuntimeMidiProtocol(const std::filesystem::path& runtime, bool rock_band = false);
// Only schema 1 may be edited. Replaces only the two owned flat keys, atomically.
bool SaveMidiSettings(const std::filesystem::path& base_config, std::string_view kits, int schema);
}
