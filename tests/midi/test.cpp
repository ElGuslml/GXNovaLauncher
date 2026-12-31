#include "midi_compat.h"
#include <windows.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

void Check(bool condition, const char* why) { if (!condition) throw std::runtime_error(why); }
std::string Read(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(file), {});
}
int main(int argc, char** argv) {
  using namespace launcher;
  try {
    Check(ParseMidiProtocol("rex-input-capabilities\nmidi_drums=1\n") == MidiProtocol::kSupported, "protocol 1 supported");
    Check(ParseMidiProtocol("rex-input-capabilities\nmidi_drums=2\n") == MidiProtocol::kNewer, "future protocol detected");
    Check(ParseMidiProtocol("other\nmidi_drums=1\n") == MidiProtocol::kMissing, "wrong magic rejected");
    Check(ParseMidiProtocol("rex-input-capabilities\nmidi_drums=1x\n") == MidiProtocol::kMissing, "malformed protocol rejected");
    Check(ParseMidiProtocol("rex-input-capabilities\r\nmidi_drums=1\r\nlayouts=rock_band\r\n", true) == MidiProtocol::kSupported, "CRLF metadata accepted");
    Check(ParseMidiProtocol("rex-input-capabilities\nmidi_drums=1\nlayouts=guitar_hero\n", true) == MidiProtocol::kMissing, "unsupported layout rejected");
    Check(ParseMidiProtocol("rex-input-capabilities\nmidi_drums=1\nmidi_drums=2\n") == MidiProtocol::kMissing, "ambiguous metadata rejected");
    Check(argc == 4, "three runtime fixtures expected");
    Check(RuntimeMidiProtocol(argv[1]) == MidiProtocol::kMissing, "new launcher with old runtime stays unavailable");
    Check(RuntimeMidiProtocol(argv[2]) == MidiProtocol::kSupported, "matching runtime is supported");
    Check(RuntimeMidiProtocol(argv[3]) == MidiProtocol::kNewer, "newer runtime stays read-only");
    const auto root = std::filesystem::temp_directory_path() / ("gxnova-midi-test-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(root);
    const auto path = root / "base.toml";
    { std::ofstream file(path, std::ios::binary); file << "keep=5\nmidi_drums=\"old\"\n# preserved\n[other]\nmidi_drums=\"other\"\n"; }
    Check(SaveMidiSettings(path, "Kit:layout=rock_band,48=blue", 1), "schema 1 saved");
    const auto saved = Read(path);
    Check(saved.find("keep=5") != std::string::npos, "other settings preserved");
    Check(saved.find("# preserved") != std::string::npos, "comments preserved");
    Check(saved.find("[other]\nmidi_drums=\"other\"") != std::string::npos, "table-scoped setting preserved");
    Check(saved.find("\"old\"") == std::string::npos, "old owned key replaced");
    // An old launcher rewrites options.toml only; the MIDI base payload survives.
    { std::ofstream options(root / "options.toml"); options << "fullscreen=true\n"; }
    Check(Read(path) == saved, "old launcher saving known options retains MIDI payload");
    Check(!SaveMidiSettings(path, "unsupported", 2), "future schema cannot be rewritten");
    Check(Read(path) == saved, "future schema leaves the file byte-for-byte intact");
    Check(!SaveMidiSettings(path, "bad\nvalue", 1), "embedded newlines rejected");
    Check(Read(path) == saved, "invalid value leaves file intact");
    { std::ofstream file(path, std::ios::binary); file << "midi_drums_config_version=2\r\nnewer=7\r\n"; }
    const auto newer = Read(path);
    Check(!SaveMidiSettings(path, "stale edit", 1), "newer on-disk schema rejected despite stale UI state");
    Check(Read(path) == newer, "newer on-disk payload preserved");
    { std::ofstream file(path, std::ios::binary); file << "\xEF\xBB\xBF" << "\"midi_drums\"=\"old\"\r\nkeep=9\r\n"; }
    Check(SaveMidiSettings(path, "Kit:off", 1), "quoted key and BOM supported");
    const auto windows_file = Read(path);
    Check(windows_file.starts_with("\xEF\xBB\xBFmidi_drums_config_version = 1\r\n"), "BOM and Windows newline preserved");
    Check(windows_file.find("\"old\"") == std::string::npos, "quoted owned key replaced");
    Check(windows_file.find("keep=9\r\n") != std::string::npos, "unrelated Windows line preserved");
    std::filesystem::remove_all(root);
    std::cout << "MIDI compatibility and persistence tests passed\n";
  } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
