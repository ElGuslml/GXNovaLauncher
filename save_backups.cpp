// Backups of a game's saves (save_backups.h).

#include "save_backups.h"

#include "platform.h"
#ifdef _WIN32
#include <bcrypt.h>
#endif

#include <toml.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <optional>
#include <system_error>

#include "profile_store.h"

namespace launcher::saves {
namespace {

namespace fs = std::filesystem;

constexpr wchar_t kUserContent[] = L"B13EBABEBABEBABE";
constexpr wchar_t kBackupsFolder[] = L"save_backups";
constexpr wchar_t kInfoFile[] = L"backup.toml";
constexpr wchar_t kFilesFolder[] = L"files";
// "Before restoring" and "before changing version": their newest one only.
constexpr int kKeepSafety = 1;

std::string ToUtf8(const fs::path& path) {
  std::u8string text = path.generic_u8string();
  return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

fs::path FromUtf8(std::string_view text) {
  return fs::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::wstring TitleName(uint32_t title_id) {
  wchar_t text[16];
  std::swprintf(text, std::size(text), L"%08X", title_id);
  return text;
}

// The folders copied, relative to the root (save_backups.h).
std::vector<fs::path> Sources(const Location& location) {
  const std::wstring title = TitleName(location.title_id);
  std::vector<fs::path> sources = {fs::path(kUserContent) / title};
  sources.push_back(location.profile ? fs::path(title) : fs::path(title) / L"profile");
  return sources;
}

// Every file under `base`'s sources, as paths relative to `base`, in one order (their UTF-8 text).
std::vector<fs::path> FilesOf(const fs::path& base, const std::vector<fs::path>& sources) {
  std::vector<fs::path> files;
  std::error_code ec;
  for (const fs::path& source : sources) {
    const fs::path folder = base / source;
    if (!fs::is_directory(folder, ec)) continue;
    for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
      if (it->is_regular_file(ec)) files.push_back(it->path().lexically_relative(base));
    }
  }
  std::sort(files.begin(), files.end(), [](const fs::path& a, const fs::path& b) { return ToUtf8(a) < ToUtf8(b); });
  return files;
}

// SHA-256 over each file's relative path, size and contents (Windows' CNG), in lower-case hex; empty on an error.
Measure Fingerprint(const fs::path& base, const std::vector<fs::path>& files) {
  Measure measure;
#ifdef _WIN32
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return measure;
  bool ok = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) == 0;
  auto add = [&](const void* data, size_t size) {
    if (ok && size && BCryptHashData(hash, PUCHAR(data), ULONG(size), 0) != 0) ok = false;
  };
#else
  platform::Sha256 hash;
  bool ok = true;
  auto add = [&](const void* data, size_t size) { hash.Add(data, size); };
#endif
  std::vector<char> buffer(1 << 20);
  for (const fs::path& relative : files) {
    const std::string name = ToUtf8(relative);
    add(name.data(), name.size() + 1);  // with its terminating zero
    std::error_code ec;
    const uint64_t size = fs::file_size(base / relative, ec);
    if (ec) {
      ok = false;
      break;
    }
    add(&size, sizeof(size));
    std::ifstream in(base / relative, std::ios::binary);
    if (!in) {
      ok = false;
      break;
    }
    uint64_t read = 0;
    while (in) {
      in.read(buffer.data(), std::streamsize(buffer.size()));
      const std::streamsize got = in.gcount();
      add(buffer.data(), size_t(got));
      read += uint64_t(got);
    }
    if (read != size) ok = false;
    measure.bytes += size;
    ++measure.files;
  }
  unsigned char digest[32];
#ifdef _WIN32
  const bool finished = ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0;
#else
  const bool finished = ok && hash.Finish(digest);
#endif
  if (finished) {
    static const char kHex[] = "0123456789abcdef";
    for (unsigned char b : digest) {
      measure.fingerprint += kHex[b >> 4];
      measure.fingerprint += kHex[b & 15];
    }
  }
#ifdef _WIN32
  if (hash) BCryptDestroyHash(hash);
  BCryptCloseAlgorithmProvider(algorithm, 0);
#endif
  return measure;
}

std::optional<toml::table> ReadToml(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return std::nullopt;
  std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  try {
    return toml::parse(content);
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

std::string Quote(std::string_view text) {
  std::string out = "\"";
  for (char c : text) {
    if (c == '"' || c == '\\') out += '\\';
    if (static_cast<unsigned char>(c) >= 0x20) out += c;
  }
  return out + "\"";
}

// Written to <file>.tmp, then put in place in one step.
bool WriteWhole(const fs::path& path, const std::string& content) {
  fs::path temporary = path;
  temporary += L".tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (!file || !file.write(content.data(), std::streamsize(content.size()))) return false;
  }
  return MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

bool WriteInfo(const Backup& backup) {
  std::string text = "# A backup of a game's saves, made by its launcher (save_backups.h).\n";
  text += "created = " + std::to_string(backup.created) + "\n";
  text += "created_ms = " + std::to_string(backup.created_ms) + "\n";
  text += std::string("kind = ") + Quote(KindName(backup.kind)) + "\n";
  text += std::string("pinned = ") + (backup.pinned ? "true" : "false") + "\n";
  text += "fingerprint = " + Quote(backup.fingerprint) + "\n";
  text += "bytes = " + std::to_string(backup.bytes) + "\n";
  text += "files = " + std::to_string(backup.files) + "\n";
  text += "version = " + Quote(backup.version) + "\n";
  return WriteWhole(backup.folder / kInfoFile, text);
}

Kind KindOf(std::string_view name) {
  if (name == "manual") return Kind::kManual;
  if (name == "before_restore") return Kind::kBeforeRestore;
  if (name == "before_version") return Kind::kBeforeVersion;
  return Kind::kAutomatic;
}

bool IsSafety(Kind kind) { return kind == Kind::kBeforeRestore || kind == Kind::kBeforeVersion; }

// "2026-12-17_013540", in local time; another backup's name gets "_2", "_3".
fs::path NewFolder(const fs::path& backups, int64_t created) {
  std::time_t when = std::time_t(created);
  std::tm local = {};
  localtime_s(&local, &when);
  char text[32];
  std::strftime(text, sizeof(text), "%Y-%m-%d_%H%M%S", &local);
  std::error_code ec;
  fs::path folder = backups / text;
  for (int n = 2; fs::exists(folder, ec) || fs::exists(fs::path(folder) += L".tmp", ec); ++n) {
    folder = backups / (std::string(text) + "_" + std::to_string(n));
  }
  return folder;
}

// Copies `files` (relative to `from`) under `to`, keeping their paths.
bool CopyFiles(const fs::path& from, const std::vector<fs::path>& files, const fs::path& to, std::string* error) {
  std::error_code ec;
  for (const fs::path& relative : files) {
    const fs::path target = to / relative;
    fs::create_directories(target.parent_path(), ec);
    if (!fs::copy_file(from / relative, target, fs::copy_options::overwrite_existing, ec)) {
      *error = "copy " + ToUtf8(from / relative) + ": " + ec.message();
      return false;
    }
  }
  return true;
}

// The oldest unpinned backups of a kind beyond `keep` deleted (`list` newest first).
void Prune(const std::vector<Backup>& list, bool safety, int keep) {
  int seen = 0;
  for (const Backup& backup : list) {
    if (backup.pinned || IsSafety(backup.kind) != safety || backup.kind == Kind::kManual) continue;
    if (++seen > keep) Delete(backup);
  }
}

}  // namespace

const char* KindName(Kind kind) {
  switch (kind) {
    case Kind::kManual: return "manual";
    case Kind::kBeforeRestore: return "before_restore";
    case Kind::kBeforeVersion: return "before_version";
    default: return "automatic";
  }
}

Location Locate(const fs::path& user_data, uint32_t title_id) {
  Location location;
  location.title_id = title_id;
  const std::wstring title = TitleName(title_id);
  if (std::optional<profiles::GameProfile> profile = profiles::ForGame(user_data)) {
    location.root = profile->folder;
    location.profile = true;
    const fs::path store = profiles::StoreFolder();
    location.backups = store / kBackupsFolder / profile->folder.filename() / title;
  } else {
    location.root = user_data;
    location.backups = user_data / kBackupsFolder / title;
  }
  return location;
}

std::vector<Backup> List(const Location& location) {
  std::vector<Backup> list;
  std::error_code ec;
  if (location.backups.empty() || !fs::is_directory(location.backups, ec)) return list;
  for (fs::directory_iterator it(location.backups, ec), end; !ec && it != end; it.increment(ec)) {
    if (!it->is_directory(ec) || it->path().extension() == L".tmp") continue;
    std::optional<toml::table> info = ReadToml(it->path() / kInfoFile);
    if (!info) continue;
    Backup backup;
    backup.folder = it->path();
    backup.created = (*info)["created"].value_or<int64_t>(0);
    backup.created_ms = (*info)["created_ms"].value_or<int64_t>(backup.created * 1000);
    backup.kind = KindOf((*info)["kind"].value_or<std::string>("automatic"));
    backup.pinned = (*info)["pinned"].value_or(false);
    backup.fingerprint = (*info)["fingerprint"].value_or<std::string>("");
    backup.bytes = uint64_t((*info)["bytes"].value_or<int64_t>(0));
    backup.files = int((*info)["files"].value_or<int64_t>(0));
    backup.version = (*info)["version"].value_or<std::string>("");
    list.push_back(std::move(backup));
  }
  std::sort(list.begin(), list.end(), [](const Backup& a, const Backup& b) {
    return a.created_ms > b.created_ms;
  });
  return list;
}

Measure MeasureSaves(const Location& location) {
  return Fingerprint(location.root, FilesOf(location.root, Sources(location)));
}

Made MakeBackup(const Location& location, Kind kind, std::string_view version, int keep_automatic) {
  Made made;
  const std::vector<fs::path> sources = Sources(location);
  const std::vector<fs::path> files = FilesOf(location.root, sources);
  if (files.empty()) {
    made.result = Made::Result::kNothing;
    return made;
  }
  const Measure now = Fingerprint(location.root, files);
  if (now.fingerprint.empty()) {
    made.error = "the saves could not be read";
    return made;
  }
  std::vector<Backup> list = List(location);
  // Already kept? A "before ..." backup counts only for another of its own kind: an automatic or manual backup of
  // saves found only there is made (the "before ..." slot is replaced by the next one).
  for (const Backup& backup : list) {
    if (backup.fingerprint != now.fingerprint) continue;
    if (IsSafety(backup.kind) && !IsSafety(kind) && !backup.pinned) continue;
    made.result = Made::Result::kUnchanged;
    made.backup = backup;
    if (kind == Kind::kManual && !backup.pinned) {
      SetPinned(backup, true);
      made.backup.pinned = true;
    }
    return made;
  }

  Backup backup;
  backup.created_ms = NowMs();
  backup.created = backup.created_ms / 1000;
  backup.kind = kind;
  backup.pinned = kind == Kind::kManual;
  backup.fingerprint = now.fingerprint;
  backup.bytes = now.bytes;
  backup.files = now.files;
  backup.version = std::string(version);
  const fs::path folder = NewFolder(location.backups, backup.created);
  fs::path staging = folder;
  staging += L".tmp";
  std::error_code ec;
  fs::remove_all(staging, ec);
  fs::create_directories(staging / kFilesFolder, ec);
  if (ec) {
    made.error = "cannot write " + ToUtf8(staging) + ": " + ec.message();
    return made;
  }
  // The copy, checked against the saves' fingerprint, then its information, then put in place in one step.
  if (!CopyFiles(location.root, files, staging / kFilesFolder, &made.error)) {
    fs::remove_all(staging, ec);
    return made;
  }
  if (Fingerprint(staging / kFilesFolder, files).fingerprint != now.fingerprint) {
    made.error = "the copy differs from the saves";
    fs::remove_all(staging, ec);
    return made;
  }
  backup.folder = staging;
  if (!WriteInfo(backup) || !MoveFileExW(staging.c_str(), folder.c_str(), 0)) {
    made.error = "cannot write " + ToUtf8(folder);
    fs::remove_all(staging, ec);
    return made;
  }
  backup.folder = folder;
  made.result = Made::Result::kMade;
  made.backup = backup;
  list.insert(list.begin(), backup);
  Prune(list, false, std::max(keep_automatic, 1));
  Prune(list, true, kKeepSafety);
  return made;
}

bool SetPinned(const Backup& backup, bool pinned) {
  Backup changed = backup;
  changed.pinned = pinned;
  return WriteInfo(changed);
}

bool Delete(const Backup& backup) {
  std::error_code ec;
  if (backup.folder.empty() || !fs::exists(backup.folder / kInfoFile, ec)) return false;
  // Renamed first, so that a half-deleted backup is never listed.
  fs::path doomed = backup.folder;
  doomed += L".tmp";
  fs::remove_all(doomed, ec);
  if (MoveFileExW(backup.folder.c_str(), doomed.c_str(), 0)) {
    fs::remove_all(doomed, ec);
    return !ec;
  }
  fs::remove_all(backup.folder, ec);
  return !ec;
}

Restored Restore(const Location& location, const Backup& backup, std::string_view version) {
  Restored restored;
  std::error_code ec;
  const fs::path from = backup.folder / kFilesFolder;
  const std::vector<fs::path> sources = Sources(location);
  const std::vector<fs::path> files = FilesOf(from, sources);
  if (files.empty() || Fingerprint(from, files).fingerprint != backup.fingerprint) {
    restored.error = "the backup is damaged (its files do not match it)";
    return restored;
  }
  // The saves as they are, kept unless a backup already has them.
  Made safety = MakeBackup(location, Kind::kBeforeRestore, version, 1 << 20);
  if (safety.result == Made::Result::kFailed) {
    restored.error = "the current saves could not be backed up first: " + safety.error;
    return restored;
  }
  // The backup's copy next to the saves, checked; then each folder swapped (the old one renamed away first).
  const fs::path staging = location.root / L".restoring";
  fs::remove_all(staging, ec);
  if (!CopyFiles(from, files, staging, &restored.error)) {
    fs::remove_all(staging, ec);
    return restored;
  }
  if (Fingerprint(staging, files).fingerprint != backup.fingerprint) {
    restored.error = "the copy differs from the backup";
    fs::remove_all(staging, ec);
    return restored;
  }
  struct Swap {
    fs::path target, replaced;
    bool moved_old = false, placed = false;
  };
  std::vector<Swap> swaps;
  auto undo = [&] {
    for (auto it = swaps.rbegin(); it != swaps.rend(); ++it) {
      if (it->placed) fs::remove_all(it->target, ec);
      if (it->moved_old) MoveFileExW(it->replaced.c_str(), it->target.c_str(), 0);
    }
    fs::remove_all(staging, ec);
  };
  for (const fs::path& source : sources) {
    Swap swap;
    swap.target = location.root / source;
    swap.replaced = swap.target;
    swap.replaced += L".replaced";
    fs::remove_all(swap.replaced, ec);
    if (fs::exists(swap.target, ec)) {
      if (!MoveFileExW(swap.target.c_str(), swap.replaced.c_str(), 0)) {
        restored.error = "cannot move " + ToUtf8(swap.target) + " (" + std::to_string(GetLastError()) +
                         "): is the game still running?";
        undo();
        return restored;
      }
      swap.moved_old = true;
    }
    swaps.push_back(swap);
    const fs::path placed = staging / source;
    if (fs::exists(placed, ec)) {
      fs::create_directories(swap.target.parent_path(), ec);
      if (!MoveFileExW(placed.c_str(), swap.target.c_str(), 0)) {
        restored.error = "cannot write " + ToUtf8(swap.target) + " (" + std::to_string(GetLastError()) + ")";
        undo();
        return restored;
      }
      swaps.back().placed = true;
    }
  }
  for (const Swap& swap : swaps) {
    if (swap.moved_old) fs::remove_all(swap.replaced, ec);
  }
  fs::remove_all(staging, ec);
  restored.ok = true;
  return restored;
}

}  // namespace launcher::saves
