// Moving a standalone game's data into RecompLauncher's data folder (data_import.h).

#include "data_import.h"

#include <toml.hpp>

#include <cstdlib>
#include <fstream>
#include <set>
#include <string_view>
#include <system_error>

#include "game.h"
#include "gxnova_mode.h"
#include "launcher_log.h"
#include "profile_store.h"

namespace launcher::data_import {

namespace fs = std::filesystem;

namespace {

constexpr wchar_t kAnswerFile[] = L"gxnova_data_import.toml";

fs::path AnswerFile() {
  const fs::path& data = gxnova::DataFolder();
  return data.empty() ? fs::path() : data / kAnswerFile;
}

std::string Utf8(const fs::path& path) {
  const std::u8string text = path.u8string();
  return std::string(text.begin(), text.end());
}

// A test store (ELGUSLML_RECOMPS_DIR) is used in every mode: nothing to bring then.
bool TestStore() {
#ifdef _WIN32
  wchar_t* value = nullptr;
  size_t length = 0;
  const bool set = _wdupenv_s(&value, &length, L"ELGUSLML_RECOMPS_DIR") == 0 && value && *value;
  std::free(value);
  return set;
#else
  const char* value = std::getenv("ELGUSLML_RECOMPS_DIR");
  return value && *value;
#endif
}

// The launchers' own write tests leave nothing worth moving.
bool Worth(const fs::path& name) {
  const std::wstring text = name.wstring();
  return text != L".write_test" && text.rfind(L".launcher_write_test", 0) != 0;
}

bool HasEntries(const fs::path& folder) {
  std::error_code ec;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    if (Worth(it->path().filename())) return true;
  }
  return false;
}

// The ids of a store's profiles (profiles\<id>\profile.toml).
std::set<std::wstring> ProfileIds(const fs::path& store) {
  std::set<std::wstring> ids;
  std::error_code ec;
  for (fs::directory_iterator it(store / L"profiles", ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code exists;
    if (fs::is_regular_file(it->path() / L"profile.toml", exists)) ids.insert(it->path().filename().wstring());
  }
  return ids;
}

int CountFiles(const fs::path& folder) {
  int count = 0;
  std::error_code ec;
  for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code file;
    if (it->is_regular_file(file)) ++count;
  }
  return count;
}

// Every entry of `from` into `to`: an entry `to` lacks is renamed into it (copied and removed when a rename cannot: a
// junction to another drive); a folder both have is merged the same way; a file both have stays in `from`. Folders of
// `from` left empty are removed.
void Merge(const fs::path& from, const fs::path& to, Result& result) {
  std::error_code ec;
  fs::create_directories(to, ec);
  std::vector<fs::path> entries;
  for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
    if (Worth(it->path().filename())) entries.push_back(it->path());
  }
  for (const fs::path& entry : entries) {
    const fs::path target = to / entry.filename();
    std::error_code exists;
    if (!fs::exists(target, exists)) {
      std::error_code renamed;
      fs::rename(entry, target, renamed);
      if (renamed) {
        std::error_code copied;
        fs::copy(entry, target, fs::copy_options::recursive, copied);
        if (copied) {
          if (result.error.empty()) result.error = Utf8(entry) + ": " + copied.message();
          continue;
        }
        std::error_code removed;
        fs::remove_all(entry, removed);
      }
      ++result.moved;
      continue;
    }
    std::error_code kind;
    if (fs::is_directory(entry, kind) && fs::is_directory(target, kind)) {
      Merge(entry, target, result);
    } else {
      ++result.left;
    }
  }
  std::error_code removed;
  if (!HasEntries(from)) fs::remove_all(from, removed);
}

void WriteAnswer(std::string_view answer, bool notice) {
  const fs::path file = AnswerFile();
  if (file.empty()) return;
  std::error_code ec;
  fs::create_directories(file.parent_path(), ec);
  std::ofstream out(file, std::ios::trunc);
  out << "# GXNova Launcher: whether this game's data from before RecompLauncher (userdata\\ next to the program, the\n"
         "# shared profiles) was brought into this folder (data_import.h).\n";
  out << "answer = \"" << answer << "\"\n";
  out << "notice = " << (notice ? "true" : "false") << "\n";
}

}  // namespace

Found Look(const fs::path& exe_dir) {
  Found found;
  if (gxnova::DataFolder().empty()) return found;
  found.userdata = HasEntries(exe_dir / L"userdata");
  std::error_code ec;
  found.settings = fs::is_regular_file(exe_dir / game::kOptionsFile, ec) || fs::is_regular_file(exe_dir / game::kConfigFile, ec);
  if (!TestStore()) {
    const std::set<std::wstring> here = ProfileIds(gxnova::DataProfileStore());
    for (const std::wstring& id : ProfileIds(profiles::SharedStoreFolder())) {
      if (!here.count(id)) ++found.profiles;
    }
  }
  return found;
}

Answer Asked() {
  const fs::path file = AnswerFile();
  if (file.empty()) return Answer::kNone;
  try {
    const toml::table table = toml::parse_file(Utf8(file));
    const std::string answer = table["answer"].value_or<std::string>("");
    return answer == "done" ? Answer::kDone : answer == "declined" ? Answer::kDeclined : Answer::kNone;
  } catch (...) {
    return Answer::kNone;
  }
}

void Decline() {
  Log("data from before: not now");
  WriteAnswer("declined", false);
}

Result MoveAndImport(const fs::path& exe_dir) {
  Result result;
  if (gxnova::DataFolder().empty()) {
    result.error = "not started by RecompLauncher with the game's recomplauncher.json";
    return result;
  }
  // userdata\ into the data folder's.
  const fs::path userdata = exe_dir / L"userdata";
  if (HasEntries(userdata)) {
    Merge(userdata, gxnova::DataUserFolder(), result);
    Log("data from before: userdata moved (%d entries; %d files left, the data folder has them)", result.moved,
        result.left);
  }
  // The settings: the player's choices of before over the defaults written here.
  for (const char* name : {game::kOptionsFile, game::kConfigFile}) {
    const fs::path from = exe_dir / name;
    std::error_code ec;
    if (!fs::is_regular_file(from, ec)) continue;
    fs::copy_file(from, gxnova::DataFolder() / name, fs::copy_options::overwrite_existing, ec);
    if (ec) {
      if (result.error.empty()) result.error = Utf8(from) + ": " + ec.message();
      continue;
    }
    fs::remove(from, ec);
    ++result.moved;
    Log("data from before: %s moved", name);
  }
  // The shared store's profiles the data folder's store lacks, copied; its games' entries too; its store.toml (the
  // current profile) when the data folder has none yet. Not its backups\.
  if (!TestStore()) {
    const fs::path shared = profiles::SharedStoreFolder();
    const fs::path store = gxnova::DataProfileStore();
    const std::set<std::wstring> here = ProfileIds(store);
    for (const std::wstring& id : ProfileIds(shared)) {
      if (here.count(id)) continue;
      std::error_code ec;
      fs::create_directories(store / L"profiles", ec);
      fs::copy(shared / L"profiles" / id, store / L"profiles" / id, fs::copy_options::recursive, ec);
      if (ec) {
        if (result.error.empty()) result.error = Utf8(shared / L"profiles" / id) + ": " + ec.message();
        continue;
      }
      ++result.profiles;
    }
    std::error_code ec;
    for (fs::directory_iterator it(shared / L"games", ec), end; !ec && it != end; it.increment(ec)) {
      const fs::path target = store / L"games" / it->path().filename();
      std::error_code exists;
      if (fs::exists(target, exists)) continue;
      std::error_code copied;
      fs::create_directories(target.parent_path(), copied);
      fs::copy(it->path(), target, fs::copy_options::recursive, copied);
    }
    std::error_code exists;
    if (result.profiles > 0 && !fs::exists(store / L"store.toml", exists)) {
      std::error_code copied;
      fs::copy_file(shared / L"store.toml", store / L"store.toml", copied);
    }
    Log("data from before: %d profiles copied from %s (%d files)", result.profiles,
        LogText(shared.wstring()).c_str(), CountFiles(store / L"profiles"));
  }
  result.ok = result.error.empty();
  if (!result.ok) Log("data from before: %s", result.error.c_str());
  WriteAnswer("done", true);
  return result;
}

bool TakeNotice() {
  const fs::path file = AnswerFile();
  if (file.empty()) return false;
  try {
    const toml::table table = toml::parse_file(Utf8(file));
    if (!table["notice"].value_or(false)) return false;
    WriteAnswer(table["answer"].value_or<std::string>("done"), false);
    return true;
  } catch (...) {
    return false;
  }
}

}  // namespace launcher::data_import
