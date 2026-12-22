// The launcher's first run (install.h).

#include "install.h"

#include "platform.h"
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif
#ifdef _WIN32
#include <shellapi.h>
#endif

#include <algorithm>
#include <cwctype>
#include <memory>
#include <string_view>
#include <vector>

#include "game.h"

namespace launcher {
namespace {

// Whether `folder` is inside the repository the build was made from (the parent of its assets\ folder): a
// development build run from out\build\. A copy anywhere else (a release package, an installation) is not, even
// on the machine that built it.
bool InsideRepository(const std::filesystem::path& folder, const std::filesystem::path& repository_assets) {
  std::error_code ec;
  auto normal = [&ec](const std::filesystem::path& p) {
    std::wstring s = std::filesystem::weakly_canonical(p, ec).generic_wstring();
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
    if (!s.empty() && s.back() != L'/') s += L'/';
    return s;
  };
  std::wstring root = normal(repository_assets.parent_path());
  std::wstring inside = normal(folder);
  return root.size() > 1 && inside.compare(0, root.size(), root) == 0;
}

std::string Utf8(const std::wstring& text) {
  if (text.empty()) return {};
  int length = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), nullptr, 0, nullptr, nullptr);
  std::string out(size_t(length), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), out.data(), length, nullptr, nullptr);
  return out;
}

std::string SystemMessage(unsigned long code) {
#ifndef _WIN32
  return code == ERROR_HANDLE_EOF ? "Unexpected end of file" : platform::ErrorMessage(int(code));
#else
  wchar_t* buffer = nullptr;
  DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                nullptr, DWORD(code), 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
  std::wstring text = length ? std::wstring(buffer, length) : L"Error " + std::to_wstring(code);
  LocalFree(buffer);
  while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r' || text.back() == L'.')) text.pop_back();
  return Utf8(text);
#endif
}

std::filesystem::path FromUtf8(const std::string& path) {
  return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
}

#ifdef _WIN32
// A file read or written in order, whole.
class SourceFile {
 public:
  explicit SourceFile(const std::filesystem::path& path)
      : h_(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN,
                       nullptr)) {}
  ~SourceFile() {
    if (ok()) CloseHandle(h_);
  }
  bool ok() const { return h_ != INVALID_HANDLE_VALUE; }
  bool Seek(uint64_t offset) {
    LARGE_INTEGER position;
    position.QuadPart = LONGLONG(offset);
    return SetFilePointerEx(h_, position, nullptr, FILE_BEGIN) != FALSE;
  }
  // The error's code, 0 when all of it was read.
  DWORD Read(void* out, DWORD size) {
    DWORD read = 0;
    if (::ReadFile(h_, out, size, &read, nullptr) && read == size) return ERROR_SUCCESS;
    const DWORD error = GetLastError();
    return read != size && error == ERROR_SUCCESS ? DWORD(ERROR_HANDLE_EOF) : error;
  }

 private:
  HANDLE h_;
};
class TargetFile {
 public:
  explicit TargetFile(const std::filesystem::path& path)
      : h_(CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_SEQUENTIAL_SCAN, nullptr)) {}
  ~TargetFile() { Close(); }
  bool ok() const { return h_ != INVALID_HANDLE_VALUE; }
  bool Write(const void* data, DWORD size) {
    DWORD wrote = 0;
    return WriteFile(h_, data, size, &wrote, nullptr) && wrote == size;
  }
  bool Close() {
    const bool closed = !ok() || CloseHandle(h_);
    h_ = INVALID_HANDLE_VALUE;
    return closed;
  }

 private:
  HANDLE h_;
};
#else
class SourceFile {
 public:
  explicit SourceFile(const std::filesystem::path& path) : file_(open(path.c_str(), O_RDONLY | O_CLOEXEC)) {
    if (ok()) fcntl(file_, F_NOCACHE, 1);  // a disc image of several GB would push everything else out of memory
  }
  ~SourceFile() {
    if (ok()) close(file_);
  }
  bool ok() const { return file_ >= 0; }
  bool Seek(uint64_t offset) { return lseek(file_, off_t(offset), SEEK_SET) == off_t(offset); }
  DWORD Read(void* out, DWORD size) {
    auto* bytes = static_cast<uint8_t*>(out);
    while (size) {
      const ssize_t read = ::read(file_, bytes, size);
      if (read < 0 && errno == EINTR) continue;
      if (read <= 0) return read == 0 ? ERROR_HANDLE_EOF : GetLastError();
      bytes += read;
      size -= DWORD(read);
    }
    return ERROR_SUCCESS;
  }

 private:
  int file_;
};
class TargetFile {
 public:
  explicit TargetFile(const std::filesystem::path& path)
      : file_(open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644)) {}
  ~TargetFile() { Close(); }
  bool ok() const { return file_ >= 0; }
  bool Write(const void* data, DWORD size) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    while (size) {
      const ssize_t wrote = ::write(file_, bytes, size);
      if (wrote < 0 && errno == EINTR) continue;
      if (wrote <= 0) return false;
      bytes += wrote;
      size -= DWORD(wrote);
    }
    return true;
  }
  bool Close() {
    const bool closed = !ok() || close(file_) == 0;
    file_ = -1;
    return closed;
  }

 private:
  int file_;
};
#endif

}  // namespace

std::filesystem::path AssetsFolder([[maybe_unused]] const std::filesystem::path& exe_dir) {
#ifdef _WIN32
  return exe_dir / "assets";
#else
  return platform::GameFiles(game::kDocumentsFolder, game::kDiscExecutable);
#endif
}

std::filesystem::path GameFilesFolder(const std::filesystem::path& exe_dir) {
  std::error_code ec;
  if (const std::filesystem::path assets = AssetsFolder(exe_dir); std::filesystem::exists(assets / game::kDiscExecutable, ec)) {
    return assets;
  }
#ifdef LAUNCHER_DEFAULT_GAME_ROOT
  // A development build run from the repository: the game falls back to the repository's assets\ (src/startup.cpp,
  // DefaultGameRoot). A package or an installation asks for the ISO, even on the machine that built it.
  std::filesystem::path repository(LAUNCHER_DEFAULT_GAME_ROOT);
  if (InsideRepository(exe_dir, repository) && std::filesystem::exists(repository / game::kDiscExecutable, ec)) {
    return repository;
  }
#endif
  return {};
}

std::filesystem::path GameDataRoot(const std::filesystem::path& exe_dir) {
  // The SDK's forms: --game_data_root=<folder> and --game_data_root <folder>.
  const std::vector<std::wstring> arguments = ProgramArguments();
  const int count = int(arguments.size());
  std::filesystem::path root;
  for (int i = 0; i < count; ++i) {
    std::wstring_view argument(arguments[size_t(i)]);
    constexpr std::wstring_view kName = L"--game_data_root";
    if (argument.rfind(kName, 0) != 0) continue;
    if (argument.size() > kName.size() && argument[kName.size()] == L'=') {
      root = std::wstring(argument.substr(kName.size() + 1));
    } else if (argument.size() == kName.size() && i + 1 < count) {
      root = arguments[size_t(i) + 1];
    }
  }
  if (root.empty()) return GameFilesFolder(exe_dir);
  return root.is_absolute() ? root : exe_dir / root;
}

bool GameInstalled(const std::filesystem::path& exe_dir) {
  return !GameFilesFolder(exe_dir).empty() ||
         std::wstring(GetCommandLineW()).find(L"--game_data_root") != std::wstring::npos;
}

std::vector<std::wstring> ProgramArguments() {
  std::vector<std::wstring> out;
#ifdef _WIN32
  int count = 0;
  LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &count);
  for (int i = 1; arguments && i < count; ++i) out.emplace_back(arguments[i]);
  LocalFree(arguments);
#else
  const std::vector<std::string> all = platform::SplitCommandLine(GetCommandLineW());
  for (size_t i = 1; i < all.size(); ++i) out.push_back(platform::Wide(all[i]));
#endif
  return out;
}

IsoCheck CheckIso(const std::filesystem::path& path) {
  IsoCheck check;
  check.path = path;
  std::error_code ec;
  check.file_size = std::filesystem::file_size(path, ec);
  switch (iso::Read(path, check.image)) {
    case iso::Status::kOk:
      break;
    case iso::Status::kNotXdvdfs:
      check.result = IsoCheck::Result::kNotXbox;
      return check;
    default:
      check.result = IsoCheck::Result::kUnreadable;
      return check;
  }
  auto xex = std::find_if(check.image.files.begin(), check.image.files.end(), [](const iso::File& f) {
    return _stricmp(f.path.c_str(), game::kDiscExecutable) == 0;
  });
  if (xex == check.image.files.end()) {
    check.result = IsoCheck::Result::kNoExecutable;
    return check;
  }
  std::vector<uint8_t> data;
  if (!iso::ReadFile(path, *xex, data)) {
    check.result = IsoCheck::Result::kUnreadable;
    return check;
  }
  check.title_id = iso::XexTitleId(data);
  check.crc = iso::Crc32(data.data(), data.size());
  check.result = check.title_id != game::kTitleId        ? IsoCheck::Result::kOtherGame
                 : check.crc != game::kExecutableCrc32 ? IsoCheck::Result::kOtherVersion
                                                       : IsoCheck::Result::kValid;
  return check;
}

uint64_t FreeSpace(const std::filesystem::path& path) {
#ifndef _WIN32
  std::error_code ec;
  const std::filesystem::space_info space = std::filesystem::space(path, ec);
  return ec ? 0 : uint64_t(space.available);
#else
  ULARGE_INTEGER available;
  return GetDiskFreeSpaceExW(path.c_str(), &available, nullptr, nullptr) ? available.QuadPart : 0;
#endif
}

Extraction::~Extraction() { Cancel(); }

void Extraction::Start(const std::filesystem::path& iso_path, const iso::Image& image,
                       const std::filesystem::path& destination) {
  Cancel();
  cancel_ = false;
  {
    std::lock_guard lock(mutex_);
    progress_ = {};
    progress_.state = State::kRunning;
    progress_.total = image.total_bytes;
  }
  worker_ = std::thread(&Extraction::Run, this, iso_path, image, destination);
}

void Extraction::Cancel() {
  cancel_ = true;
  if (worker_.joinable()) worker_.join();
}

Extraction::Progress Extraction::Get() const {
  std::lock_guard lock(mutex_);
  return progress_;
}

void Extraction::Fail(const std::string& path, unsigned long code) {
  std::lock_guard lock(mutex_);
  progress_.state = State::kFailed;
  progress_.error_path = path;
  progress_.error = SystemMessage(code);
}

void Extraction::Run(std::filesystem::path iso_path, iso::Image image, std::filesystem::path destination) {
  // The disc executable last: assets\default.xex appears only when everything else is there.
  std::stable_sort(image.files.begin(), image.files.end(), [](const iso::File& a, const iso::File& b) {
    bool a_last = _stricmp(a.path.c_str(), game::kDiscExecutable) == 0;
    bool b_last = _stricmp(b.path.c_str(), game::kDiscExecutable) == 0;
    return a_last != b_last ? b_last : a.offset < b.offset;  // otherwise in disc order, for sequential reads
  });

  std::vector<std::filesystem::path> written;
  std::filesystem::path partial;
  auto undo = [&] {
    std::error_code ec;
    if (!partial.empty()) std::filesystem::remove(partial, ec);
    for (const auto& file : written) std::filesystem::remove(file, ec);
    // The directories this extraction made, deepest first; remove() leaves one that is not empty (assets\ with its
    // README).
    for (auto it = image.directories.rbegin(); it != image.directories.rend(); ++it) {
      std::filesystem::remove(destination / FromUtf8(*it), ec);
    }
  };

  SourceFile source(iso_path);
  if (!source.ok()) {
    Fail(Utf8(iso_path.wstring()), GetLastError());
    return;
  }
  std::error_code ec;
  std::filesystem::create_directories(destination, ec);
  for (const std::string& directory : image.directories) {
    std::filesystem::create_directories(destination / FromUtf8(directory), ec);
  }

  constexpr DWORD kChunk = 8 * 1024 * 1024;
  std::unique_ptr<uint8_t[]> buffer(new uint8_t[kChunk]);
  uint64_t done = 0;
  for (const iso::File& file : image.files) {
    std::filesystem::path target = destination / FromUtf8(file.path);
    partial = target;
    partial += L".part";
    {
      std::lock_guard lock(mutex_);
      progress_.current = file.path;
    }
    std::filesystem::create_directories(target.parent_path(), ec);
    TargetFile out(partial);
    if (!out.ok()) {
      Fail(Utf8(target.wstring()), GetLastError());
      partial.clear();
      undo();
      return;
    }
    if (!source.Seek(file.offset)) {
      Fail(Utf8(iso_path.wstring()), GetLastError());
      out.Close();
      undo();
      return;
    }
    uint64_t left = file.size;
    while (left) {
      if (cancel_) {
        out.Close();
        undo();
        std::lock_guard lock(mutex_);
        progress_.state = State::kCancelled;
        return;
      }
      DWORD chunk = DWORD(std::min<uint64_t>(left, kChunk));
      if (const DWORD error = source.Read(buffer.get(), chunk); error != ERROR_SUCCESS) {
        Fail(Utf8(iso_path.wstring()), error);
        out.Close();
        undo();
        return;
      }
      if (!out.Write(buffer.get(), chunk)) {
        Fail(Utf8(target.wstring()), GetLastError());
        out.Close();
        undo();
        return;
      }
      left -= chunk;
      done += chunk;
      std::lock_guard lock(mutex_);
      progress_.done = done;
    }
    out.Close();
    if (!MoveFileExW(partial.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
      Fail(Utf8(target.wstring()), GetLastError());
      undo();
      return;
    }
    partial.clear();
    written.push_back(target);
  }
  std::lock_guard lock(mutex_);
  progress_.current.clear();
  progress_.state = State::kDone;
}

}  // namespace launcher
