// The game's setup step for RecompLauncher (prepare.h).

#include "prepare.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <toml.hpp>

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "game.h"
#include "gxnova_mode.h"
#include "install.h"
#include "iso.h"
#include "launcher_log.h"
#include "pipelines.h"
#include "settings.h"
#include "texts.h"

namespace launcher {

namespace fs = std::filesystem;

namespace {

constexpr wchar_t kMarker[] = L"gxnova_prepared.toml";

// A line on the standard output (RecompLauncher reads it, UTF-8) and in the log.
#if defined(__clang__) || defined(__GNUC__)
__attribute__((format(printf, 1, 2)))
#endif
void Say(const char* format, ...) {
  char text[2048];
  va_list args;
  va_start(args, format);
  std::vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  Log("prepare: %s", text);
  std::string line = std::string(text) + "\n";
  if (HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE); out && out != INVALID_HANDLE_VALUE) {
    DWORD written = 0;
    WriteFile(out, line.data(), DWORD(line.size()), &written, nullptr);
  }
}

std::string Utf8(const fs::path& path) {
  const std::u8string text = path.u8string();
  return std::string(text.begin(), text.end());
}

std::string Formatted(const char* format, const std::string& a, const std::string& b = {}) {
  char text[1024];
  std::snprintf(text, sizeof(text), format, a.c_str(), b.c_str());
  return text;
}

std::string Gigabytes(uint64_t bytes) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.1f", double(bytes) / (1024.0 * 1024.0 * 1024.0));
  return text;
}

// --game=<path> or --game <path>.
fs::path GameArgument() {
  int count = 0;
  LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &count);
  fs::path game;
  for (int i = 1; arguments && i < count; ++i) {
    std::wstring_view argument(arguments[i]);
    constexpr std::wstring_view kName = L"--game";
    if (argument.rfind(kName, 0) != 0) continue;
    if (argument.size() > kName.size() && argument[kName.size()] == L'=') {
      game = std::wstring(argument.substr(kName.size() + 1));
    } else if (argument.size() == kName.size() && i + 1 < count) {
      game = arguments[i + 1];
    }
  }
  LocalFree(arguments);
  return game;
}

std::string MarkerVersion(const fs::path& marker) {
  try {
    return toml::parse_file(Utf8(marker))["version"].value_or<std::string>("");
  } catch (...) {
    return {};
  }
}

// The executable's title ID and CRC-32 as the first run checks them (install.h's CheckIso).
bool XexMatches(const fs::path& xex, uint32_t* title_id) {
  std::ifstream file(xex, std::ios::binary);
  std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (data.empty()) return false;
  *title_id = iso::XexTitleId(data);
  return *title_id == game::kTitleId && iso::Crc32(data.data(), data.size()) == game::kExecutableCrc32;
}

bool SameFolder(const fs::path& a, const fs::path& b) {
  std::error_code ec;
  return fs::equivalent(a, b, ec);
}

// The game's files there: default.xex, written last, is this version's.
bool FilesInPlace(const fs::path& assets) {
  uint32_t title_id = 0;
  std::error_code ec;
  return fs::is_regular_file(assets / game::kDiscExecutable, ec) && XexMatches(assets / game::kDiscExecutable, &title_id);
}

bool NeedsPipelines(const Settings& settings, const fs::path& exe_dir) {
  return game::kHasNativeXRenderer && settings.o.native && PipelinesNeedPreparing(exe_dir);
}

// Progress from `from` to `to` (0..1) every second at most.
class Reporter {
 public:
  Reporter(float from, float to) : from_(from), to_(to) {}
  void Report(uint64_t done, uint64_t total, const char* what) {
    const auto now = std::chrono::steady_clock::now();
    if (now - last_ < std::chrono::seconds(1)) return;
    last_ = now;
    const float fraction = total ? float(double(done) / double(total)) : 0.0f;
    Say("progress %.3f %s (%s / %s GB)", from_ + (to_ - from_) * std::clamp(fraction, 0.0f, 1.0f), what,
        Gigabytes(done).c_str(), Gigabytes(total).c_str());
  }

 private:
  float from_, to_;
  std::chrono::steady_clock::time_point last_{};
};

int Extract(const IsoCheck& check, const fs::path& assets, const Texts& t) {
  Extraction extraction;
  extraction.Start(check.path, check.image, assets);
  Reporter reporter(0.05f, 0.8f);
  for (;;) {
    const Extraction::Progress progress = extraction.Get();
    if (progress.state == Extraction::State::kDone) return 0;
    if (progress.state == Extraction::State::kFailed || progress.state == Extraction::State::kCancelled) {
      Say("%s", Formatted(t.extract_failed_text, progress.error_path, progress.error).c_str());
      return 5;
    }
    reporter.Report(progress.done, progress.total, "Extracting the game's files");
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }
}

// A folder with the game's files copied into assets\, default.xex last.
int CopyFolder(const fs::path& from, const fs::path& assets) {
  std::vector<fs::path> files;
  uint64_t total = 0;
  std::error_code ec;
  for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code file;
    if (!it->is_regular_file(file)) continue;
    files.push_back(it->path());
    total += it->file_size(file);
  }
  if (ec) {
    Say("%s: %s", Utf8(from).c_str(), ec.message().c_str());
    return 5;
  }
  const std::wstring xex = fs::path(game::kDiscExecutable).wstring();
  std::stable_partition(files.begin(), files.end(), [&from, &xex](const fs::path& f) {
    return !SameFolder(f.parent_path(), from) || _wcsicmp(f.filename().wstring().c_str(), xex.c_str()) != 0;
  });
  Reporter reporter(0.05f, 0.8f);
  uint64_t done = 0;
  for (const fs::path& file : files) {
    const fs::path target = assets / fs::relative(file, from, ec);
    std::error_code copied;
    fs::create_directories(target.parent_path(), copied);
    fs::copy_file(file, target, fs::copy_options::overwrite_existing, copied);
    if (copied) {
      Say("%s: %s", Utf8(target).c_str(), copied.message().c_str());
      return 5;
    }
    std::error_code size;
    done += fs::file_size(file, size);
    reporter.Report(done, total, "Copying the game's files");
  }
  return 0;
}

int CompilePipelines(const fs::path& exe_dir) {
  PipelinePreparation preparation;
  preparation.Start(exe_dir, L"");
  const auto start = std::chrono::steady_clock::now();
  auto last = start;
  for (;;) {
    const PipelinePreparation::Progress progress = preparation.Get();
    if (progress.state != PipelinePreparation::State::kRunning && progress.state != PipelinePreparation::State::kIdle) {
      if (progress.state == PipelinePreparation::State::kDone) {
        Say("progress 0.990 Shaders compiled");
      } else {
        // The game compiles what is missing as it draws: not a failed setup.
        Say("The shaders were not all compiled (%s): the game compiles the rest as it plays.",
            progress.note.empty() ? "stopped" : progress.note.c_str());
      }
      return 0;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - last >= std::chrono::seconds(1)) {
      last = now;
      const float fraction = progress.total ? float(double(progress.done) / double(progress.total)) : 0.0f;
      Say("progress %.3f Compiling shaders (%llu / %llu)", 0.8f + 0.19f * std::clamp(fraction, 0.0f, 1.0f),
          static_cast<unsigned long long>(progress.done), static_cast<unsigned long long>(progress.total));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }
}

}  // namespace

fs::path PreparedMarker(const fs::path& exe_dir) {
  const fs::path& data = gxnova::DataFolder();
  return (data.empty() ? exe_dir : data) / kMarker;
}

int RunPrepare(const fs::path& exe_dir) {
  const Settings settings = LoadSettings(exe_dir);
  const Texts& t = TextsFor(TextsLanguage(settings.o.launcher_language));
  const fs::path assets = exe_dir / L"assets";
  const fs::path marker = PreparedMarker(exe_dir);
  const fs::path copy = GameArgument();
  Log("prepare: %s, the copy %s, the mode %s", LogText(exe_dir.wstring()).c_str(),
      copy.empty() ? "not given" : LogText(copy.wstring()).c_str(), gxnova::ModeName(gxnova::CurrentMode()));
  Say("progress 0 Checking the game's files");

  // assets\, or the repository's for a development build (install.h's GameFilesFolder, as the game finds them).
  MissingFiles missing;
  bool executable = false;
  auto files_in_place = [&] {
    const fs::path found = GameFilesFolder(exe_dir);
    const fs::path& root = found.empty() ? assets : found;
    executable = FilesInPlace(root);
    missing = FindMissingFiles(root);
    if (executable && missing.missing) {
      Log("prepare: %d of the game's %d files are missing from %s (%s)", missing.missing, missing.total,
          LogText(root.wstring()).c_str(), missing.folders.c_str());
    }
    return executable && !missing.missing;
  };
  bool in_place = files_in_place();
  // Already set up for this version: nothing to do (RecompLauncher runs the step after every release).
  if (in_place && MarkerVersion(marker) == game::kVersion && !NeedsPipelines(settings, exe_dir)) {
    std::error_code ec;
    if (copy.empty() || fs::exists(copy, ec)) {
      Say("progress 1 Already built");
      return 0;
    }
  }
  // Removed before anything is written: a step cut short never looks finished.
  std::error_code removed;
  const bool was_set_up = fs::remove(marker, removed);

  if (!copy.empty()) {
    std::error_code ec;
    if (fs::is_directory(copy, ec)) {
      uint32_t title_id = 0;
      if (!fs::is_regular_file(copy / game::kDiscExecutable, ec)) {
        Say("wrong-input game %s", Formatted(t.wrong_game_text, game::kName).c_str());
        return 2;
      }
      if (!XexMatches(copy / game::kDiscExecutable, &title_id)) {
        Say("wrong-input game %s", title_id != game::kTitleId
                                       ? Formatted(t.wrong_game_text, game::kName).c_str()
                                       : Formatted(t.wrong_version_text, game::kName, game::kRegion).c_str());
        return 2;
      }
      if (!in_place) {
        if (const MissingFiles files = FindMissingFiles(copy); files.missing) {
          char text[1024];
          std::snprintf(text, sizeof(text), t.files_missing_folder, files.missing, files.total, files.folders.c_str());
          Say("wrong-input game %s", text);
          return 2;
        }
        if (!SameFolder(copy, assets)) {
          Say("progress 0.05 Copying the game's files");
          if (int code = CopyFolder(copy, assets); code != 0) return code;
        }
      }
    } else {
      Say("progress 0.02 Reading the disc image");
      const IsoCheck check = CheckIso(copy);
      if (check.result != IsoCheck::Result::kValid) {
        const std::string why = check.result == IsoCheck::Result::kOtherGame || check.result == IsoCheck::Result::kNoExecutable
                                    ? Formatted(t.wrong_game_text, game::kName)
                                : check.result == IsoCheck::Result::kOtherVersion
                                    ? Formatted(t.wrong_version_text, game::kName, game::kRegion)
                                    : std::string(t.unreadable_text);
        Say("wrong-input game %s", why.c_str());
        return 2;
      }
      if (!in_place) {
        const uint64_t free = FreeSpace(exe_dir);
        const uint64_t needed = ExtractionSpace(check.image, assets);
        if (free && free < needed) {
          Say("%s", Formatted(t.no_space, Gigabytes(needed), Gigabytes(free)).c_str());
          return 4;
        }
        Say("progress 0.05 Extracting the game's files");
        if (int code = Extract(check, assets, t); code != 0) return code;
      }
    }
    in_place = files_in_place();
  }
  if (!in_place && executable && copy.empty() && was_set_up) {
    // An update of a game that was played like this: Play says it, and offers the way out.
    Say("%d of the game's %d files are missing (%s): the game may not start.", missing.missing, missing.total,
        missing.folders.c_str());
  } else if (!in_place) {
    Say("The game's files are not %s: choose your copy of %s again.", executable ? "all there" : "there", game::kName);
    return 3;
  }

  if (NeedsPipelines(settings, exe_dir)) {
    Say("progress 0.8 Compiling shaders");
    CompilePipelines(exe_dir);
  }

  std::error_code ec;
  fs::create_directories(marker.parent_path(), ec);
  {
    std::ofstream out(marker, std::ios::trunc);
    out << "# GXNova Launcher's setup step (--prepare): the game's files and its shaders are ready for this version.\n";
    out << "version = \"" << game::kVersion << "\"\n";
  }
  if (!fs::is_regular_file(marker, ec)) {
    Say("%s: could not be written", Utf8(marker).c_str());
    return 5;
  }
  Say("progress 1 Ready to play");
  return 0;
}

}  // namespace launcher
