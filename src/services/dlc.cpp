// Downloadable content: see dlc.h.

#include "dlc.h"

#include "platform.h"
#ifdef _WIN32
#include <shlobj.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <string_view>
#include <utility>

#include "game.h"
#include "game_process.h"

namespace launcher {

namespace {

// An STFS header's fields (Free60's layout; the SDK's StfsHeader): big-endian unless noted.
constexpr size_t kHeaderSizeOffset = 0x340;
constexpr size_t kContentTypeOffset = 0x344;
constexpr size_t kContentSizeOffset = 0x34C;
constexpr size_t kTitleIdOffset = 0x360;
constexpr size_t kVolumeDescriptorOffset = 0x379;  // flags at +2; table block count (LE 16) +3, first block (LE 24) +5
constexpr size_t kVolumeTypeOffset = 0x3A9;        // 0: STFS, 1: SVOD
constexpr size_t kDisplayNameOffset = 0x411;  // 18 languages of 0x80 bytes, UTF-16, English first
constexpr size_t kTitleNameOffset = 0x1691;   // 0x80 bytes, UTF-16
constexpr size_t kNameBytes = 0x80;
constexpr size_t kHeaderBytes = kTitleNameOffset + kNameBytes;
// The thumbnails' sizes, then the thumbnail and the title thumbnail (PNG, at most 0x4000 bytes each).
constexpr size_t kThumbnailSizesOffset = 0x1712;
constexpr size_t kThumbnailOffset = 0x171A;
constexpr size_t kTitleThumbnailOffset = 0x571A;
constexpr size_t kThumbnailBytes = 0x4000;
constexpr size_t kLanguages = 18;
// STFS: 4 KB blocks; a level-0 hash table (170 entries of 24 bytes: a SHA-1, then the status and the next block in
// the chain) after every 170 data blocks; a directory entry of 64 bytes.
constexpr uint32_t kBlockSize = 0x1000;
constexpr uint32_t kDirectoryEntryBytes = 0x40;
// A folder is searched this deep, and this many entries at most (a drive chosen by mistake).
constexpr int kMaxDepth = 6;
constexpr int kMaxEntries = 20000;
// songs\songs.dta read for game::DlcRule::song_origin: at most this much (a pack of a thousand songs has about 2 MB).
constexpr size_t kMaxSongsDtaBytes = size_t(16) << 20;

uint32_t ReadU32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

uint64_t ReadU64(const uint8_t* p) { return uint64_t(ReadU32(p)) << 32 | ReadU32(p + 4); }

std::string Utf8(const std::wstring& wide) {
  if (wide.empty()) return {};
  int length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), nullptr, 0, nullptr, nullptr);
  std::string text(size_t(std::max(length, 0)), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), text.data(), length, nullptr, nullptr);
  return text;
}

// A big-endian UTF-16 string of at most `bytes`, up to its terminator.
std::string Utf16BeToUtf8(const uint8_t* p, size_t bytes) {
  std::wstring wide;
  for (size_t i = 0; i + 1 < bytes; i += 2) {
    wchar_t c = wchar_t(p[i] << 8 | p[i + 1]);
    if (!c) break;
    wide.push_back(c);
  }
  // Names padded with spaces.
  while (!wide.empty() && wide.back() == L' ') wide.pop_back();
  return Utf8(wide);
}

bool IsPackage(const uint8_t* magic) {
  return !std::memcmp(magic, "LIVE", 4) || !std::memcmp(magic, "PIRS", 4) || !std::memcmp(magic, "CON ", 4);
}

// kInstall: a package's header, for FindDlcPackages.
bool ReadPackage(const std::filesystem::path& path, DlcPackage& out) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec) || std::filesystem::file_size(path, ec) < kHeaderBytes) {
    return false;
  }
  std::array<uint8_t, kHeaderBytes> header{};
  {
    std::ifstream file(path, std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(header.data()), header.size())) {
      return false;
    }
  }
  if (!IsPackage(header.data())) {
    return false;
  }
  out.path = path;
  out.file_name = Utf8(path.filename().wstring());
  out.content_type = ReadU32(&header[kContentTypeOffset]);
  out.content_size = ReadU64(&header[kContentSizeOffset]);
  out.title_id = ReadU32(&header[kTitleIdOffset]);
  for (size_t i = 0; i < kLanguages && out.display_name.empty(); ++i) {
    out.display_name = Utf16BeToUtf8(&header[kDisplayNameOffset + i * kNameBytes], kNameBytes);
  }
  if (out.display_name.empty()) {
    out.display_name = out.file_name;
  }
  out.title_name = Utf16BeToUtf8(&header[kTitleNameOffset], kNameBytes);
  return true;
}

// What the DLC folder's scan reads of a package file.
struct PackageInfo {
  std::string format;           // "LIVE", "PIRS" or "CON"
  uint32_t content_type = 0;
  uint64_t content_size = 0;    // the header's: its files' blocks (an extracted copy holds up to 1 % less)
  uint32_t title_id = 0;
  std::string title_name;       // UTF-8
  std::string display_name;     // UTF-8: the first language's name the header has, else the file's name
  std::wstring game_name;       // the name the game gets: the header's English one as is (the SDK's), else the file's
  std::vector<std::wstring> root_files;    // the files at its root, in lower case
  std::vector<std::wstring> root_folders;  // the folders at its root, in lower case (launcher 3.40)
  std::string songs_dta;  // songs\songs.dta's text, read only for game::DlcRule::song_origin (launcher 3.43)
};

// An STFS block's offset in the package: the hash tables before it skipped (the SDK's BlockToOffsetSTFS).
uint64_t BlockOffset(uint32_t header_size, uint64_t block, uint32_t tables_per_level) {
  uint64_t base = 170;
  uint64_t physical = block;
  for (int level = 0; level < 3; ++level) {
    physical += ((block + base) / base) * tables_per_level;
    if (block < base) break;
    base *= 170;
  }
  return ((uint64_t(header_size) + kBlockSize - 1) & ~uint64_t(kBlockSize - 1)) + (physical << 12);
}

// The block after `block` in its chain: its entry in the level-0 hash table that covers it (the SDK's
// BlockToHashBlockNumberSTFS, level 0; the primary table, as every read-only package has only that one).
uint32_t NextBlock(std::ifstream& file, uint32_t header_size, uint32_t block, uint32_t tables_per_level) {
  uint64_t table = 0;
  if (block >= 170) {
    table = (block / 170) * (170 + tables_per_level) + ((block / 28900) + 1) * tables_per_level;
    if (block >= 28900) table += tables_per_level;
  }
  uint64_t offset = ((uint64_t(header_size) + kBlockSize - 1) & ~uint64_t(kBlockSize - 1)) + (table << 12) +
                    (block % 170) * 24 + 20;
  uint8_t info[4] = {};
  file.seekg(std::streamoff(offset));
  file.read(reinterpret_cast<char*>(info), 4);
  return file ? ReadU32(info) & 0xFFFFFF : 0xFFFFFF;
}

// A package's file, from its first block: the next ones in a row (a file marked contiguous) or along the hash tables'
// chain; at most `max_bytes`, less if the package ends first.
std::string ReadPackageFile(std::ifstream& file, uint32_t header_size, uint32_t tables_per_level, uint32_t block,
                            uint32_t size, bool contiguous, size_t max_bytes) {
  std::string data;
  size_t remaining = std::min<size_t>(size, max_bytes);
  std::array<char, kBlockSize> buffer{};
  while (remaining && block != 0xFFFFFF) {
    size_t n = std::min<size_t>(kBlockSize, remaining);
    file.seekg(std::streamoff(BlockOffset(header_size, block, tables_per_level)));
    if (!file.read(buffer.data(), std::streamsize(n))) {
      break;
    }
    data.append(buffer.data(), n);
    remaining -= n;
    block = contiguous ? block + 1 : NextBlock(file, header_size, block, tables_per_level);
  }
  return data;
}

// A song of this DTA text gives `origin` as its game_origin: "(game_origin beatles)", the value quoted or not, in any
// case. A key after a ';' on its line is a comment's.
bool HasSongOrigin(std::string_view dta, std::string_view origin) {
  constexpr std::string_view kKey = "game_origin";
  auto space = [](char c) { return std::isspace(uint8_t(c)) != 0; };
  for (size_t at = dta.find(kKey); at != std::string_view::npos; at = dta.find(kKey, at + 1)) {
    size_t before = at;
    while (before > 0 && space(dta[before - 1])) --before;
    if (before == 0 || dta[before - 1] != '(') continue;  // a key opens its array
    size_t line = dta.rfind('\n', at);
    line = line == std::string_view::npos ? 0 : line + 1;
    if (dta.substr(line, at - line).find(';') != std::string_view::npos) continue;
    size_t p = at + kKey.size();
    if (p >= dta.size() || !space(dta[p])) continue;  // another key (game_origins)
    while (p < dta.size() && space(dta[p])) ++p;
    if (p < dta.size() && (dta[p] == '\'' || dta[p] == '"')) ++p;
    if (dta.size() - p < origin.size()) continue;
    bool same = true;
    for (size_t k = 0; k < origin.size() && same; ++k) {
      same = std::tolower(uint8_t(dta[p + k])) == std::tolower(uint8_t(origin[k]));
    }
    size_t end = p + origin.size();
    if (same && (end == dta.size() || dta[end] == ')' || dta[end] == '\'' || dta[end] == '"' || space(dta[end]))) {
      return true;
    }
  }
  return false;
}

// A file on disk (an extracted package's songs\songs.dta), at most `max_bytes`; empty if it is not there.
std::string ReadTextFile(const std::filesystem::path& path, size_t max_bytes) {
  std::error_code ec;
  uintmax_t size = std::filesystem::file_size(path, ec);
  if (ec) {
    return {};
  }
  std::string data(size_t(std::min<uintmax_t>(size, max_bytes)), '\0');
  std::ifstream in(path, std::ios::binary);
  in.read(data.data(), std::streamsize(data.size()));
  data.resize(size_t(in.gcount()));
  return data;
}

// A package file's header and the names at its root (its file table, along the hash tables' chain): a few KB.
bool ReadPackageInfo(const std::filesystem::path& path, PackageInfo& out) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec) || std::filesystem::file_size(path, ec) < kHeaderBytes) {
    return false;
  }
  std::ifstream file(path, std::ios::binary);
  std::array<uint8_t, kHeaderBytes> header{};
  if (!file.read(reinterpret_cast<char*>(header.data()), header.size()) || !IsPackage(header.data())) {
    return false;
  }
  out.format = !std::memcmp(header.data(), "CON ", 4) ? "CON" : std::string(reinterpret_cast<const char*>(header.data()), 4);
  out.content_type = ReadU32(&header[kContentTypeOffset]);
  out.content_size = uint64_t(ReadU32(&header[kContentSizeOffset])) << 32 | ReadU32(&header[kContentSizeOffset + 4]);
  out.title_id = ReadU32(&header[kTitleIdOffset]);
  out.title_name = Utf16BeToUtf8(&header[kTitleNameOffset], kNameBytes);
  for (size_t i = 0; i < kLanguages && out.display_name.empty(); ++i) {
    out.display_name = Utf16BeToUtf8(&header[kDisplayNameOffset + i * kNameBytes], kNameBytes);
  }
  if (out.display_name.empty()) {
    out.display_name = Utf8(path.filename().wstring());
  }
  for (size_t i = 0; i + 1 < kNameBytes; i += 2) {
    wchar_t c = wchar_t(header[kDisplayNameOffset + i] << 8 | header[kDisplayNameOffset + i + 1]);
    if (!c) break;
    out.game_name.push_back(c);
  }
  if (out.game_name.empty()) {
    out.game_name = path.filename().wstring();
  }
  if (ReadU32(&header[kVolumeTypeOffset]) != 0) {
    return true;  // SVOD: no file table to read here
  }
  uint32_t header_size = ReadU32(&header[kHeaderSizeOffset]);
  const uint8_t* descriptor = &header[kVolumeDescriptorOffset];
  uint32_t tables_per_level = (descriptor[2] & 1) ? 1 : 2;  // read-only packages keep one copy of each table
  uint32_t table_blocks = uint32_t(descriptor[3] | descriptor[4] << 8);
  uint32_t block = uint32_t(descriptor[5] | descriptor[6] << 8 | descriptor[7] << 16);
  // songs\songs.dta, for game::DlcRule::song_origin: the files of that name and the root's songs folder, matched by the
  // folder's index in the file table (a file's parent) once the table is read.
  const bool want_songs = game::kDlcRule.song_origin != nullptr;
  struct DtaFile {
    uint16_t parent;
    uint32_t block, size;
    bool contiguous;
  };
  std::vector<DtaFile> dta_files;
  uint32_t songs_folder = 0xFFFF;
  std::array<uint8_t, kBlockSize> directory{};
  for (uint32_t n = 0; n < table_blocks && n < 1024 && block != 0xFFFFFF; ++n) {
    file.seekg(std::streamoff(BlockOffset(header_size, block, tables_per_level)));
    if (!file.read(reinterpret_cast<char*>(directory.data()), directory.size())) {
      break;
    }
    for (size_t i = 0; i < kBlockSize / kDirectoryEntryBytes; ++i) {
      const uint8_t* entry = &directory[i * kDirectoryEntryBytes];
      if (!entry[0]) break;
      uint8_t flags = entry[40];
      bool is_directory = flags & 0x80;
      uint16_t parent = uint16_t(entry[50] << 8 | entry[51]);
      if (parent != 0xFFFF && !want_songs) {
        continue;
      }
      std::wstring name;
      for (size_t c = 0; c < size_t(flags & 0x3F); ++c) {
        name.push_back(wchar_t(std::towlower(entry[c])));
      }
      if (parent == 0xFFFF) {
        if (is_directory && name == L"songs") {
          songs_folder = uint32_t(n * (kBlockSize / kDirectoryEntryBytes) + i);
        }
        (is_directory ? out.root_folders : out.root_files).push_back(std::move(name));
      } else if (!is_directory && name == L"songs.dta") {
        dta_files.push_back({parent, uint32_t(entry[47] | entry[48] << 8 | entry[49] << 16), ReadU32(&entry[52]),
                             (flags & 0x40) != 0});
      }
    }
    block = n + 1 < table_blocks ? NextBlock(file, header_size, block, tables_per_level) : 0xFFFFFF;
  }
  for (const DtaFile& dta : dta_files) {
    if (dta.parent == songs_folder) {
      file.clear();
      out.songs_dta = ReadPackageFile(file, header_size, tables_per_level, dta.block, dta.size, dta.contiguous,
                                      kMaxSongsDtaBytes);
      break;
    }
  }
  return true;
}

uint64_t FolderBytes(const std::filesystem::path& folder) {
  uint64_t bytes = 0;
  std::error_code ec;
  for (auto it = std::filesystem::recursive_directory_iterator(
           folder, std::filesystem::directory_options::skip_permission_denied, ec);
       !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    std::error_code size_ec;
    if (it->is_regular_file(size_ec)) {
      bytes += it->file_size(size_ec);
    }
  }
  return bytes;
}

// The header the game writes next to an installed package, last (ContentManager::WriteContentHeaderFile):
// <title folder>\Headers\00000002\<package>.header, an XCONTENT_AGGREGATE_DATA.
std::filesystem::path HeaderPath(const std::filesystem::path& exe_dir, const std::wstring& folder) {
  return DlcFolder(exe_dir).parent_path() / L"Headers" / L"00000002" / (folder + L".header");
}

std::wstring WideFromUtf8(const std::string& utf8) {
  int length = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
  std::wstring wide(size_t(std::max(length, 1)), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, wide.data(), length);
  wide.resize(wcslen(wide.c_str()));
  return wide;
}

// A folder name the page passes back: only a folder directly in the DLC folders.
bool IsPlainName(const std::wstring& name) {
  return !name.empty() && name != L"." && name != L".." && name.find_first_of(L"\\/:") == std::wstring::npos;
}

// The packages the player turned on although the game does not read them (DisabledDlcFolder's list), UTF-8.
std::filesystem::path TurnedOnListPath(const std::filesystem::path& exe_dir) {
  return DisabledDlcFolder(exe_dir) / L"turned on by the player.txt";
}

std::set<std::string> ReadTurnedOn(const std::filesystem::path& exe_dir) {
  std::set<std::string> names;
  std::ifstream file(TurnedOnListPath(exe_dir), std::ios::binary);
  std::string line;
  while (std::getline(file, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (!line.empty()) names.insert(line);
  }
  return names;
}

void WriteTurnedOn(const std::filesystem::path& exe_dir, const std::set<std::string>& names) {
  std::error_code ec;
  if (names.empty()) {
    std::filesystem::remove(TurnedOnListPath(exe_dir), ec);
    return;
  }
  std::filesystem::create_directories(DisabledDlcFolder(exe_dir), ec);
  std::ofstream file(TurnedOnListPath(exe_dir), std::ios::binary | std::ios::trunc);
  for (const std::string& name : names) {
    file << name << "\r\n";
  }
}

// Neversoft's QBKey: CRC-32 (0xEDB88320) from 0xFFFFFFFF without the final inversion, of the name in lower case with '/'
// as '\'.
uint32_t QbKey(const std::string& text) {
  static const std::array<uint32_t, 256> table = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  uint32_t crc = 0xFFFFFFFFu;
  for (char ch : text) {
    uint8_t c = uint8_t(ch);
    if (c >= 'A' && c <= 'Z') c = uint8_t(c + 32);
    if (c == '/') c = char(std::filesystem::path::preferred_separator);
    crc = table[(crc ^ c) & 0xFF] ^ (crc >> 8);
  }
  return crc;
}

// The key the game knows a package by (game::DlcRule): its display name's first `length` characters, a letter or digit
// in lower case, anything else an underscore (Guitar Hero 5's sub_823C0608, GH Warriors of Rock's sub_823B0A48).
uint32_t PackageKey(const std::wstring& display_name, size_t length) {
  std::string name;
  for (size_t i = 0; i < display_name.size() && i < length; ++i) {
    wchar_t c = display_name[i];
    bool alnum = (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
    name.push_back(alnum ? char(c >= L'A' && c <= L'Z' ? c + 32 : c) : '_');
  }
  return QbKey(name);
}

// The display name the game gets for an installed package (the SDK's ContentManager::ListContent): the header's, up to
// its terminator, else the folder's name.
std::wstring GameDisplayName(const std::filesystem::path& exe_dir, const std::wstring& folder) {
  std::array<uint8_t, 8 + 256> header{};
  std::ifstream file(HeaderPath(exe_dir, folder), std::ios::binary);
  if (!file.read(reinterpret_cast<char*>(header.data()), header.size())) {
    return folder;
  }
  std::wstring name;
  for (size_t i = 8; i + 1 < header.size(); i += 2) {
    wchar_t c = wchar_t(header[i] << 8 | header[i + 1]);
    if (!c) break;
    name.push_back(c);
  }
  return name.empty() ? folder : name;
}

bool ContainsKey(const std::vector<uint8_t>& data, uint32_t key) {
  const uint8_t bytes[4] = {uint8_t(key >> 24), uint8_t(key >> 16), uint8_t(key >> 8), uint8_t(key)};
  return std::search(data.begin(), data.end(), std::begin(bytes), std::end(bytes)) != data.end();
}

// One installed package, as the check sees it.
struct Checked {
  std::filesystem::path path;
  uint32_t key = 0;
  bool fits = false;
  std::vector<std::vector<uint8_t>> manifests;  // its files of the rule's manifest prefix
};

// Which of the packages the game reads (game::kDlcRule; see game_types.h): one holding one of the rule's files, or whose
// key is in the game's own list, its own manifest, or a manifest of a package on that the game reads (the game sees no
// package off).
std::vector<bool> CheckPackages(const std::vector<std::filesystem::path>& packages,
                                const std::vector<std::wstring>& names, const std::vector<bool>& on) {
  const game::DlcRule& rule = game::kDlcRule;
  std::vector<bool> result(packages.size(), true);
  if (rule.files.empty() && !rule.manifest_prefix && !rule.song_origin) {
    return result;
  }
  std::vector<Checked> checked(packages.size());
  std::wstring prefix;
  if (rule.manifest_prefix) {
    prefix = WideFromUtf8(rule.manifest_prefix);
    std::transform(prefix.begin(), prefix.end(), prefix.begin(), ::towlower);
  }
  for (size_t i = 0; i < packages.size(); ++i) {
    Checked& c = checked[i];
    c.path = packages[i];
    std::error_code ec;
    for (const char* file : rule.files) {
      if (std::filesystem::is_regular_file(c.path / WideFromUtf8(file), ec)) {
        c.fits = true;
      }
    }
    if (rule.song_origin &&
        HasSongOrigin(ReadTextFile(c.path / L"songs" / L"songs.dta", kMaxSongsDtaBytes), rule.song_origin)) {
      c.fits = true;
    }
    if (!rule.manifest_prefix) {
      continue;
    }
    c.key = PackageKey(names[i], rule.name_length);
    if (std::find(rule.known_names.begin(), rule.known_names.end(), c.key) != rule.known_names.end()) {
      c.fits = true;
    }
    wchar_t own[64];
    std::swprintf(own, std::size(own), L"%ls%x.pak.xen", prefix.c_str(), c.key);
    for (const auto& entry : std::filesystem::directory_iterator(c.path, ec)) {
      std::error_code file_ec;
      if (!entry.is_regular_file(file_ec)) continue;
      std::wstring file = entry.path().filename().wstring();
      std::transform(file.begin(), file.end(), file.begin(), ::towlower);
      if (file.compare(0, prefix.size(), prefix) != 0 || file.size() < 8 ||
          file.compare(file.size() - 8, 8, L".pak.xen") != 0) {
        continue;
      }
      if (file == own) {
        c.fits = true;
      }
      std::ifstream in(entry.path(), std::ios::binary);
      c.manifests.emplace_back(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
  }
  // A package the game reads loads its manifests, which may name others (a later pack's manifest lists the earlier ones).
  for (bool changed = true; changed;) {
    changed = false;
    for (Checked& c : checked) {
      if (c.fits || !rule.manifest_prefix) continue;
      for (size_t j = 0; j < checked.size(); ++j) {
        const Checked& other = checked[j];
        if (!other.fits || !on[j]) continue;
        for (const auto& manifest : other.manifests) {
          if (ContainsKey(manifest, c.key)) {
            c.fits = true;
            changed = true;
            break;
          }
        }
        if (c.fits) break;
      }
    }
  }
  for (size_t i = 0; i < checked.size(); ++i) {
    result[i] = checked[i].fits;
  }
  return result;
}

// The rule by the names of a package file (the DLC folder's): one of its files at the root, or the key of the name the
// game gets in the game's own list or as the package's own manifest at its root. A package named only in another
// package's manifest is not seen here (every official pack carries its own). root_files: lower case.
bool FitsByNames(const std::vector<std::wstring>& root_files, const std::wstring& game_name) {
  const game::DlcRule& rule = game::kDlcRule;
  if (rule.files.empty() && !rule.manifest_prefix && !rule.song_origin) {
    return true;
  }
  auto has = [&root_files](const std::wstring& name) {
    return std::find(root_files.begin(), root_files.end(), name) != root_files.end();
  };
  for (const char* file : rule.files) {
    std::wstring name = WideFromUtf8(file);
    std::transform(name.begin(), name.end(), name.begin(), ::towlower);
    if (has(name)) return true;
  }
  if (!rule.manifest_prefix) {
    return false;
  }
  uint32_t key = PackageKey(game_name, rule.name_length);
  if (std::find(rule.known_names.begin(), rule.known_names.end(), key) != rule.known_names.end()) {
    return true;
  }
  std::wstring own = WideFromUtf8(rule.manifest_prefix);
  std::transform(own.begin(), own.end(), own.begin(), ::towlower);
  wchar_t hex[16];
  std::swprintf(hex, std::size(hex), L"%x", key);
  return has(own + hex + L".pak.xen");
}

// The rule for a package file of the DLC folder: its songs (game::DlcRule::song_origin), or its names.
bool FitsPackage(const PackageInfo& info) {
  const game::DlcRule& rule = game::kDlcRule;
  if (rule.song_origin && HasSongOrigin(info.songs_dta, rule.song_origin)) {
    return true;
  }
  return FitsByNames(info.root_files, info.game_name);
}

// A package the DLC folder's scan takes: downloadable content (type 2), or a saved game (type 1) the game reads as such
// (game::kDlcSavedGames, launcher 3.40: one of its title IDs, with its root folder). Avatar items, themes and the
// other saves are passed by.
bool TakenAsDlc(const PackageInfo& info) {
  if (info.content_type == 2) {
    return true;
  }
  const game::DlcSavedGames& saved = game::kDlcSavedGames;
  if (info.content_type != 1 ||
      std::find(saved.title_ids.begin(), saved.title_ids.end(), info.title_id) == saved.title_ids.end()) {
    return false;
  }
  if (!saved.root_folder) {
    return true;
  }
  std::wstring folder = WideFromUtf8(saved.root_folder);
  std::transform(folder.begin(), folder.end(), folder.begin(), ::towlower);
  return std::find(info.root_folders.begin(), info.root_folders.end(), folder) != info.root_folders.end();
}

// The DLC folder and the player's choices (dlc_library.txt): "folder=", then "on=" / "off=" lines, paths in the
// folder, UTF-8.
struct LibrarySettings {
  std::filesystem::path folder;
  std::set<std::string> on;   // turned on although the game does not read them
  std::set<std::string> off;  // turned off although it does
};

std::filesystem::path LibrarySettingsPath(const std::filesystem::path& exe_dir) {
  return DlcFolder(exe_dir).parent_path() / L"dlc_library.txt";
}

// The game's list of package files to read in place (the SDK's ContentManager::kContentPackagesFileName).
std::filesystem::path ContentPackagesPath(const std::filesystem::path& exe_dir) {
  return DlcFolder(exe_dir).parent_path() / L"content_packages.txt";
}

LibrarySettings ReadLibrarySettings(const std::filesystem::path& exe_dir) {
  LibrarySettings settings;
  std::ifstream file(LibrarySettingsPath(exe_dir), std::ios::binary);
  std::string line;
  while (std::getline(file, line)) {
    while (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("folder=", 0) == 0) {
      settings.folder = WideFromUtf8(line.substr(7));
    } else if (line.rfind("on=", 0) == 0) {
      settings.on.insert(line.substr(3));
    } else if (line.rfind("off=", 0) == 0) {
      settings.off.insert(line.substr(4));
    }
  }
  return settings;
}

void WriteLibrarySettings(const std::filesystem::path& exe_dir, const LibrarySettings& settings) {
  std::error_code ec;
  std::filesystem::create_directories(LibrarySettingsPath(exe_dir).parent_path(), ec);
  std::ofstream file(LibrarySettingsPath(exe_dir), std::ios::binary | std::ios::trunc);
  file << "# The DLC page's folder and the player's choices (paths in the folder).\r\n";
  file << "folder=" << Utf8(settings.folder.wstring()) << "\r\n";
  for (const std::string& name : settings.on) file << "on=" << name << "\r\n";
  for (const std::string& name : settings.off) file << "off=" << name << "\r\n";
}

// The game's list: the folder's packages turned on, by their full paths. No folder: no list.
void WriteContentPackages(const std::filesystem::path& exe_dir, const DlcLibrary& library) {
  std::error_code ec;
  if (library.folder.empty()) {
    std::filesystem::remove(ContentPackagesPath(exe_dir), ec);
    return;
  }
  std::filesystem::create_directories(ContentPackagesPath(exe_dir).parent_path(), ec);
  std::ofstream file(ContentPackagesPath(exe_dir), std::ios::binary | std::ios::trunc);
  file << "# Written by the launcher's DLC page: the packages of " << Utf8(library.folder.wstring())
       << " turned on for this game, read where they are.\r\n";
  for (const LibraryDlc& package : library.packages) {
    // A package with an extracted copy installed: the game reads the copy (and the copy's switch decides).
    if (package.on && package.copy_folder.empty()) file << Utf8(package.path.wstring()) << "\r\n";
  }
}

std::string Lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](char c) { return char(std::tolower(uint8_t(c))); });
  return text;
}

// A package's song paks among its root files (lower case): "b<song>_song.pak.xen", the file the game asks of a
// downloaded song (is_song_downloaded, $dlc_songpak_spec).
std::vector<std::wstring> SongPaks(const std::vector<std::wstring>& root_files) {
  static const std::wstring kSuffix = L"_song.pak.xen";
  std::vector<std::wstring> paks;
  for (const std::wstring& name : root_files) {
    if (name.size() > kSuffix.size() + 1 && name[0] == L'b' &&
        name.compare(name.size() - kSuffix.size(), kSuffix.size(), kSuffix) == 0) {
      paks.push_back(name);
    }
  }
  return paks;
}

// Every song of the package among the imported songs (a package without songs is never covered).
bool Covered(const std::vector<std::wstring>& song_paks, const std::set<std::wstring>& imported) {
  return !song_paks.empty() && std::all_of(song_paks.begin(), song_paks.end(),
                                           [&imported](const std::wstring& p) { return imported.count(p) != 0; });
}

// The files at a folder's root, in lower case.
std::vector<std::wstring> FolderRootFiles(const std::filesystem::path& folder) {
  std::vector<std::wstring> files;
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
    std::error_code file_ec;
    if (entry.is_regular_file(file_ec)) {
      std::wstring name = entry.path().filename().wstring();
      std::transform(name.begin(), name.end(), name.begin(), ::towlower);
      files.push_back(std::move(name));
    }
  }
  return files;
}

// The extracted copies of the folder's packages (installed by launchers before 3.16): a folder named as the package's
// file (as those launchers named it), else one whose header has the package's name, the only one of that name on both
// sides, holding 95-100 % of the package's content size (two packs of one name told apart).
void FindCopies(const std::filesystem::path& exe_dir, std::vector<LibraryDlc>& packages,
                const std::vector<uint64_t>& content_sizes) {
  struct Extracted {
    std::filesystem::path path;
    std::string folder;  // UTF-8
    std::string name;    // its header's, lower case
    bool taken = false;
  };
  std::vector<Extracted> extracted;
  for (const std::filesystem::path& parent : {DlcFolder(exe_dir), DisabledDlcFolder(exe_dir)}) {
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(parent, ec)) {
      std::error_code dir_ec;
      if (!entry.is_directory(dir_ec) || IsLauncherFolder(Utf8(entry.path().filename().wstring()))) continue;
      Extracted e;
      e.path = entry.path();
      e.folder = Utf8(entry.path().filename().wstring());
      std::array<uint8_t, 8 + 256> header{};
      std::ifstream file(HeaderPath(exe_dir, entry.path().filename().wstring()), std::ios::binary);
      if (file.read(reinterpret_cast<char*>(header.data()), header.size())) {
        e.name = Lower(Utf16BeToUtf8(&header[8], 256));
      }
      extracted.push_back(std::move(e));
    }
  }
  if (extracted.empty()) {
    return;
  }
  // By the file's name first.
  for (LibraryDlc& package : packages) {
    std::string file = Lower(Utf8(package.path.filename().wstring()));
    for (Extracted& e : extracted) {
      if (!e.taken && Lower(e.folder) == file) {
        e.taken = true;
        package.copy_folder = e.folder;
        package.copy_bytes = FolderBytes(e.path);
        break;
      }
    }
  }
  // Then by the name and the size, where the name is the only one of its kind on both sides.
  auto count_packages = [&packages](const std::string& name) {
    return std::count_if(packages.begin(), packages.end(),
                         [&name](const LibraryDlc& p) { return Lower(p.display_name) == name; });
  };
  for (size_t i = 0; i < packages.size(); ++i) {
    LibraryDlc& package = packages[i];
    std::string name = Lower(package.display_name);
    if (!package.copy_folder.empty() || name.empty() || count_packages(name) != 1) continue;
    Extracted* match = nullptr;
    int same_name = 0;
    for (Extracted& e : extracted) {
      if (e.name == name) {
        ++same_name;
        match = &e;
      }
    }
    if (same_name != 1 || match->taken) continue;
    uint64_t bytes = FolderBytes(match->path);
    if (bytes <= content_sizes[i] && bytes >= content_sizes[i] / 100 * 95) {
      match->taken = true;
      package.copy_folder = match->folder;
      package.copy_bytes = bytes;
    }
  }
}

}  // namespace

size_t DlcLibrary::Fitting() const {
  return size_t(std::count_if(packages.begin(), packages.end(), [](const LibraryDlc& p) { return p.fits; }));
}

size_t DlcLibrary::Copies() const {
  return size_t(std::count_if(packages.begin(), packages.end(), [](const LibraryDlc& p) { return !p.copy_folder.empty(); }));
}

uint64_t DlcLibrary::CopyBytes() const {
  uint64_t bytes = 0;
  for (const LibraryDlc& p : packages) bytes += p.copy_bytes;
  return bytes;
}

std::vector<uint8_t> PackageTitleThumbnail(const std::filesystem::path& path) {
  std::vector<uint8_t> header(kTitleThumbnailOffset + kThumbnailBytes);
  {
    std::ifstream file(path, std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(header.data()), std::streamsize(header.size())) ||
        !IsPackage(header.data())) {
      return {};
    }
  }
  static constexpr uint8_t kPng[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  uint32_t thumbnail = ReadU32(&header[kThumbnailSizesOffset]);
  uint32_t title_thumbnail = ReadU32(&header[kThumbnailSizesOffset + 4]);
  for (auto [offset, size] : {std::pair<size_t, uint32_t>{kTitleThumbnailOffset, title_thumbnail},
                              std::pair<size_t, uint32_t>{kThumbnailOffset, thumbnail}}) {
    if (size > sizeof(kPng) && size <= kThumbnailBytes && !std::memcmp(&header[offset], kPng, sizeof(kPng))) {
      return std::vector<uint8_t>(header.begin() + ptrdiff_t(offset), header.begin() + ptrdiff_t(offset + size));
    }
  }
  return {};
}

// Decided once per folder, under a lock, with a test file of the launcher's own (launcher 3.21.3). Each call used to
// write and delete userdata\.write_test: two threads at once (the DLC page's listing and its folder scan, after the
// extracted copies were deleted and when the launcher opens) now and then found it being deleted by the other, took
// the folder for read-only and went to the Documents folder, where there is no DLC folder setting. The DLC tab then
// listed nothing and the game's list of packages was deleted (a player's tab emptied after "Remove copies"; measured
// with two threads: 13 failures in 2,000 calls each, none with one). The game's own test uses .write_test too.
std::filesystem::path GameUserDataFolder(const std::filesystem::path& exe_dir) {
  static std::mutex mutex;
  static std::map<std::filesystem::path, std::filesystem::path> decided;
  std::lock_guard lock(mutex);
  if (auto it = decided.find(exe_dir); it != decided.end()) {
    return it->second;
  }
  // Started by RecompLauncher with the game's recomplauncher.json: its data folder's userdata\ (gxnova_mode.h), as the
  // game's app.user_root (src/startup.cpp).
  if (const std::filesystem::path data = gxnova::DataUserFolder(); !data.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(data, ec);
    decided.emplace(exe_dir, data);
    return data;
  }
  std::filesystem::path portable = exe_dir / L"userdata";
  std::error_code ec;
  std::filesystem::create_directories(portable, ec);
  wchar_t name[64];
  std::swprintf(name, std::size(name), L".launcher_write_test_%lu", static_cast<unsigned long>(GetCurrentProcessId()));
  std::filesystem::path probe = portable / name;
  bool writable = false;
  {
    std::ofstream file(probe, std::ios::binary);
    writable = bool(file);
  }
  std::filesystem::remove(probe, ec);
  std::filesystem::path result = portable;
  if (!writable) {
#ifdef _WIN32
    PWSTR documents = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &documents))) {
      result = std::filesystem::path(documents) / game::kDocumentsFolder;
    }
    CoTaskMemFree(documents);
#else
    result = platform::ApplicationSupportFolder() / game::kDocumentsFolder / "userdata";
#endif
  }
  decided.emplace(exe_dir, result);
  return result;
}

std::filesystem::path DlcFolder(const std::filesystem::path& exe_dir) {
  wchar_t title[16];
  std::swprintf(title, std::size(title), L"%08X", game::kTitleId);
  return GameUserDataFolder(exe_dir) / L"0000000000000000" / title / L"00000002";
}

std::filesystem::path DisabledDlcFolder(const std::filesystem::path& exe_dir) {
  return DlcFolder(exe_dir).parent_path() / L"Disabled DLC";
}

bool IsImportedSongsFolder(const std::string& folder) {
  return Lower(folder).rfind(kImportedSongsPrefix, 0) == 0;
}

bool IsLauncherFolder(const std::string& folder) {
  return Lower(folder).rfind(kLauncherFolderPrefix, 0) == 0;
}

std::vector<std::filesystem::path> GameContentSources(const std::filesystem::path& exe_dir) {
  std::vector<std::filesystem::path> sources;
  std::ifstream list(ContentPackagesPath(exe_dir), std::ios::binary);
  std::string line;
  while (std::getline(list, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.size() >= 3 && static_cast<uint8_t>(line[0]) == 0xEF && static_cast<uint8_t>(line[1]) == 0xBB &&
        static_cast<uint8_t>(line[2]) == 0xBF) {
      line.erase(0, 3);
    }
    if (line.empty() || line[0] == '#') continue;
    sources.emplace_back(WideFromUtf8(line));
  }
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(DlcFolder(exe_dir), ec)) {
    std::error_code dir_ec;
    if (entry.is_directory(dir_ec) && !IsLauncherFolder(Utf8(entry.path().filename().wstring()))) {
      sources.push_back(entry.path());
    }
  }
  return sources;
}

bool ReadRootFiles(const std::filesystem::path& source, const std::function<bool(const std::string&)>& want,
                   size_t max_bytes, std::vector<RootFile>& out, std::string* name) {
  std::error_code ec;
  if (std::filesystem::is_directory(source, ec)) {
    if (name) *name = Utf8(source.filename().wstring());
    for (const auto& entry : std::filesystem::directory_iterator(source, ec)) {
      std::error_code file_ec;
      if (!entry.is_regular_file(file_ec)) continue;
      RootFile f;
      f.name = Lower(Utf8(entry.path().filename().wstring()));
      if (!want(f.name)) continue;
      std::ifstream in(entry.path(), std::ios::binary);
      f.data.resize(size_t(std::min<uintmax_t>(entry.file_size(file_ec), max_bytes)));
      in.read(reinterpret_cast<char*>(f.data.data()), std::streamsize(f.data.size()));
      f.data.resize(size_t(in.gcount()));
      out.push_back(std::move(f));
    }
    return true;
  }
  if (!std::filesystem::is_regular_file(source, ec) || std::filesystem::file_size(source, ec) < kHeaderBytes) {
    return false;
  }
  std::ifstream file(source, std::ios::binary);
  std::array<uint8_t, kHeaderBytes> header{};
  if (!file.read(reinterpret_cast<char*>(header.data()), header.size()) || !IsPackage(header.data())) {
    return false;
  }
  if (name) {
    name->clear();
    for (size_t i = 0; i < kLanguages && name->empty(); ++i) {
      *name = Utf16BeToUtf8(&header[kDisplayNameOffset + i * kNameBytes], kNameBytes);
    }
    if (name->empty()) *name = Utf8(source.filename().wstring());
  }
  if (ReadU32(&header[kVolumeTypeOffset]) != 0) {
    return false;  // SVOD: no file table
  }
  const uint32_t header_size = ReadU32(&header[kHeaderSizeOffset]);
  const uint8_t* descriptor = &header[kVolumeDescriptorOffset];
  const uint32_t tables_per_level = (descriptor[2] & 1) ? 1 : 2;
  const uint32_t table_blocks = uint32_t(descriptor[3] | descriptor[4] << 8);
  uint32_t block = uint32_t(descriptor[5] | descriptor[6] << 8 | descriptor[7] << 16);
  struct Found {
    std::string name;
    uint32_t block, size;
    bool contiguous;
  };
  std::vector<Found> found;
  std::array<uint8_t, kBlockSize> directory{};
  for (uint32_t n = 0; n < table_blocks && n < 1024 && block != 0xFFFFFF; ++n) {
    file.seekg(std::streamoff(BlockOffset(header_size, block, tables_per_level)));
    if (!file.read(reinterpret_cast<char*>(directory.data()), directory.size())) break;
    for (size_t i = 0; i < kBlockSize / kDirectoryEntryBytes; ++i) {
      const uint8_t* entry = &directory[i * kDirectoryEntryBytes];
      if (!entry[0]) break;
      const uint8_t flags = entry[40];
      const uint16_t parent = uint16_t(entry[50] << 8 | entry[51]);
      if ((flags & 0x80) || parent != 0xFFFF) continue;
      std::string file_name;
      for (size_t c = 0; c < size_t(flags & 0x3F); ++c) file_name.push_back(char(std::tolower(entry[c])));
      if (!want(file_name)) continue;
      found.push_back({std::move(file_name), uint32_t(entry[47] | entry[48] << 8 | entry[49] << 16),
                       ReadU32(&entry[52]), (flags & 0x40) != 0});
    }
    block = n + 1 < table_blocks ? NextBlock(file, header_size, block, tables_per_level) : 0xFFFFFF;
  }
  for (Found& f : found) {
    file.clear();
    const std::string data = ReadPackageFile(file, header_size, tables_per_level, f.block, f.size, f.contiguous, max_bytes);
    out.push_back({std::move(f.name), std::vector<uint8_t>(data.begin(), data.end())});
  }
  return true;
}

std::set<std::wstring> ImportedSongPaks(const std::filesystem::path& exe_dir) {
  std::set<std::wstring> paks;
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(DlcFolder(exe_dir), ec)) {
    std::error_code dir_ec;
    if (entry.is_directory(dir_ec) && IsImportedSongsFolder(Utf8(entry.path().filename().wstring()))) {
      for (std::wstring& pak : SongPaks(FolderRootFiles(entry.path()))) paks.insert(std::move(pak));
    }
  }
  return paks;
}

std::vector<InstalledDlc> ListInstalledDlc(const std::filesystem::path& exe_dir) {
  std::vector<InstalledDlc> result;
  std::vector<std::filesystem::path> paths;
  std::vector<std::wstring> names;
  std::vector<bool> on;
  for (bool folder_on : {true, false}) {
    std::error_code ec;
    for (const auto& entry :
         std::filesystem::directory_iterator(folder_on ? DlcFolder(exe_dir) : DisabledDlcFolder(exe_dir), ec)) {
      std::error_code dir_ec;
      if (!entry.is_directory(dir_ec)) {
        continue;
      }
      InstalledDlc dlc;
      std::wstring folder = entry.path().filename().wstring();
      if (IsImportedSongsFolder(Utf8(folder))) {
        continue;  // the songs imported from the player's discs: the Import page's
      }
      if (IsLauncherFolder(Utf8(folder))) {
        continue;  // the launcher's own (the merged content index)
      }
      dlc.folder = Utf8(folder);
      dlc.display_name = dlc.folder;
      dlc.on = folder_on;
      // The header: an XCONTENT_DATA (device ID, content type, then the display name, 128 UTF-16 characters).
      std::array<uint8_t, 8 + 256> header{};
      std::ifstream file(HeaderPath(exe_dir, folder), std::ios::binary);
      if (file.read(reinterpret_cast<char*>(header.data()), header.size())) {
        std::string name = Utf16BeToUtf8(&header[8], 256);
        if (!name.empty()) {
          dlc.display_name = name;
        }
      }
      result.push_back(std::move(dlc));
      paths.push_back(entry.path());
      names.push_back(GameDisplayName(exe_dir, folder));
      on.push_back(folder_on);
    }
  }
  // A package on that the game does not read goes off, unless the player turned it on. Only the manifests of packages
  // the game reads count, so turning one it does not read off changes no other's answer. The sizes after: a big
  // collection's take seconds, and the game may be started meanwhile.
  std::vector<bool> fits = CheckPackages(paths, names, on);
  std::set<std::string> turned_on = ReadTurnedOn(exe_dir);
  // A copy whose songs the imported songs all have goes off as well (the imported ones take its place).
  std::set<std::wstring> imported = ImportedSongPaks(exe_dir);
  for (size_t i = 0; i < result.size(); ++i) {
    InstalledDlc& dlc = result[i];
    dlc.fits = fits[i];
    dlc.covered = !imported.empty() && Covered(SongPaks(FolderRootFiles(paths[i])), imported);
    if (dlc.on && (!dlc.fits || dlc.covered) && !turned_on.count(dlc.folder) && SetDlcOn(exe_dir, dlc.folder, false)) {
      dlc.on = false;
      dlc.turned_off_now = true;
    }
  }
  for (size_t i = 0; i < result.size(); ++i) {
    InstalledDlc& dlc = result[i];
    dlc.bytes = FolderBytes((dlc.on ? DlcFolder(exe_dir) : DisabledDlcFolder(exe_dir)) / paths[i].filename());
  }
  std::sort(result.begin(), result.end(),
            [](const InstalledDlc& a, const InstalledDlc& b) { return a.display_name < b.display_name; });
  return result;
}

bool SetDlcOn(const std::filesystem::path& exe_dir, const std::string& folder, bool on) {
  std::wstring name = WideFromUtf8(folder);
  if (!IsPlainName(name)) {
    return false;
  }
  std::filesystem::path from = (on ? DisabledDlcFolder(exe_dir) : DlcFolder(exe_dir)) / name;
  std::filesystem::path to = (on ? DlcFolder(exe_dir) : DisabledDlcFolder(exe_dir)) / name;
  std::error_code ec;
  std::filesystem::create_directories(to.parent_path(), ec);
  // On the same volume: a rename, at once. It fails while a file of it is open (the game running).
  std::filesystem::rename(from, to, ec);
  if (ec) {
    return false;
  }
  std::set<std::string> turned_on = ReadTurnedOn(exe_dir);
  if (on ? turned_on.insert(folder).second : turned_on.erase(folder) != 0) {
    WriteTurnedOn(exe_dir, turned_on);
  }
  return true;
}

bool RemoveDlc(const std::filesystem::path& exe_dir, const std::string& folder) {
  std::wstring name = WideFromUtf8(folder);
  // Only a folder directly in the DLC folders.
  if (!IsPlainName(name)) {
    return false;
  }
  std::error_code ec;
  bool removed = false;
  for (const std::filesystem::path& parent : {DlcFolder(exe_dir), DisabledDlcFolder(exe_dir)}) {
    if (std::filesystem::is_directory(parent / name, ec)) {
      std::filesystem::remove_all(parent / name, ec);
      removed = !ec;
    }
  }
  std::filesystem::remove(HeaderPath(exe_dir, name), ec);
  std::set<std::string> turned_on = ReadTurnedOn(exe_dir);
  if (turned_on.erase(folder)) {
    WriteTurnedOn(exe_dir, turned_on);
  }
  return removed;
}

std::filesystem::path DlcLibraryFolder(const std::filesystem::path& exe_dir) {
  return ReadLibrarySettings(exe_dir).folder;
}

void SetDlcLibraryFolder(const std::filesystem::path& exe_dir, const std::filesystem::path& folder) {
  LibrarySettings settings = ReadLibrarySettings(exe_dir);
  settings.folder = folder;
  WriteLibrarySettings(exe_dir, settings);
}

DlcLibrary ScanDlcLibrary(const std::filesystem::path& exe_dir) {
  DlcLibrary library;
  LibrarySettings settings = ReadLibrarySettings(exe_dir);
  library.folder = settings.folder;
  if (library.folder.empty()) {
    WriteContentPackages(exe_dir, library);
    return library;
  }
  std::error_code ec;
  library.available = std::filesystem::is_directory(library.folder, ec);
  if (!library.available) {
    return library;  // its drive not connected: the game's list stays (the game passes missing files by)
  }
  int entries = 0;
  std::vector<uint64_t> content_sizes;
  std::set<std::wstring> imported = ImportedSongPaks(exe_dir);
  for (auto it = std::filesystem::recursive_directory_iterator(
           library.folder, std::filesystem::directory_options::skip_permission_denied, ec);
       !ec && it != std::filesystem::recursive_directory_iterator() && entries < kMaxEntries; it.increment(ec)) {
    ++entries;
    if (it.depth() >= kMaxDepth) {
      it.disable_recursion_pending();
    }
    PackageInfo info;
    std::error_code file_ec;
    if (!it->is_regular_file(file_ec) || !ReadPackageInfo(it->path(), info) || !TakenAsDlc(info)) {
      continue;  // not a package, or not downloadable content (an avatar item, a save the game does not read as one)
    }
    LibraryDlc package;
    package.path = it->path();
    package.relative = Utf8(it->path().lexically_relative(library.folder).wstring());
    package.display_name = info.display_name;
    package.title_id = info.title_id;
    package.title_name = info.title_name;
    package.format = info.format;
    package.bytes = it->file_size(file_ec);
    package.fits = FitsPackage(info);
    package.covered = Covered(SongPaks(info.root_files), imported);
    package.on = package.fits && !package.covered ? !settings.off.count(package.relative)
                                                  : settings.on.count(package.relative) != 0;
    library.packages.push_back(std::move(package));
    content_sizes.push_back(info.content_size);
  }
  FindCopies(exe_dir, library.packages, content_sizes);
  std::sort(library.packages.begin(), library.packages.end(),
            [](const LibraryDlc& a, const LibraryDlc& b) { return a.display_name < b.display_name; });
  WriteContentPackages(exe_dir, library);
  return library;
}

void SetLibraryDlcOn(const std::filesystem::path& exe_dir, DlcLibrary& library, size_t index, bool on) {
  if (index >= library.packages.size()) {
    return;
  }
  LibraryDlc& package = library.packages[index];
  package.on = on;
  LibrarySettings settings = ReadLibrarySettings(exe_dir);
  settings.on.erase(package.relative);
  settings.off.erase(package.relative);
  // The player's choice against the default: on when the game reads it and the imported songs do not cover it.
  bool by_default = package.fits && !package.covered;
  if (on && !by_default) settings.on.insert(package.relative);
  if (!on && by_default) settings.off.insert(package.relative);
  WriteLibrarySettings(exe_dir, settings);
  WriteContentPackages(exe_dir, library);
}

FreedDlc RemoveDlcCopies(const std::filesystem::path& exe_dir, const DlcLibrary& library) {
  FreedDlc freed;
  for (const LibraryDlc& package : library.packages) {
    if (!package.copy_folder.empty() && RemoveDlc(exe_dir, package.copy_folder)) {
      ++freed.copies;
      freed.bytes += package.copy_bytes;
    }
  }
  return freed;
}


// kInstall (page_dlc_install.cpp).

std::vector<DlcPackage> FindDlcPackages(const std::filesystem::path& path, const std::filesystem::path& exe_dir) {
  std::vector<DlcPackage> result;
  std::error_code ec;
  DlcPackage package;
  if (std::filesystem::is_regular_file(path, ec)) {
    if (ReadPackage(path, package)) {
      result.push_back(package);
    }
  } else {
    int entries = 0;
    for (auto it = std::filesystem::recursive_directory_iterator(
             path, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator() && entries < kMaxEntries; it.increment(ec)) {
      ++entries;
      if (it.depth() >= kMaxDepth) {
        it.disable_recursion_pending();
      }
      if (ReadPackage(it->path(), package)) {
        result.push_back(package);
        package = {};
      }
    }
  }
  std::filesystem::path installed = DlcFolder(exe_dir);
  std::filesystem::path disabled = DisabledDlcFolder(exe_dir);
  for (DlcPackage& p : result) {
    p.installed = std::filesystem::is_directory(installed / p.path.filename(), ec) ||
                  std::filesystem::is_directory(disabled / p.path.filename(), ec);
  }
  std::sort(result.begin(), result.end(),
            [](const DlcPackage& a, const DlcPackage& b) { return a.display_name < b.display_name; });
  return result;
}

DlcInstall::~DlcInstall() {
  if (worker_.joinable()) {
    worker_.join();
  }
}

void DlcInstall::Start(const std::filesystem::path& exe_dir, std::vector<DlcPackage> packages) {
  if (worker_.joinable()) {
    worker_.join();
  }
  {
    std::lock_guard lock(mutex_);
    progress_ = {};
    progress_.state = State::kRunning;
    progress_.count = packages.size();
    for (const DlcPackage& p : packages) {
      progress_.total += p.content_size;
    }
  }
  worker_ = std::thread(&DlcInstall::Run, this, exe_dir, std::move(packages));
}

DlcInstall::Progress DlcInstall::Get() const {
  std::lock_guard lock(mutex_);
  return progress_;
}

void DlcInstall::Reset() {
  std::lock_guard lock(mutex_);
  if (progress_.state == State::kDone) {
    progress_ = {};
  }
}

void DlcInstall::Run(std::filesystem::path exe_dir, std::vector<DlcPackage> packages) {
  std::filesystem::path game = GameProgram(exe_dir);
  std::filesystem::path dlc_folder = DlcFolder(exe_dir);
  uint64_t base = 0;
  for (size_t i = 0; i < packages.size(); ++i) {
    const DlcPackage& package = packages[i];
    {
      std::lock_guard lock(mutex_);
      progress_.index = i;
      progress_.current = package.display_name;
      progress_.done = base;
    }
    std::wstring folder = package.path.filename().wstring();
    std::filesystem::path header = HeaderPath(exe_dir, folder);
    std::error_code ec;
    std::filesystem::remove(header, ec);  // written last: its presence afterwards is the success
    std::wstring command_line =
        GameCommandLine(game) + L" \"--install_content=" + package.path.wstring() + L"\"";
    bool ok = false;
#ifdef _WIN32
    STARTUPINFOW startup = {sizeof(startup)};
    PROCESS_INFORMATION process = {};
    if (CreateProcessW(game.c_str(), command_line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                       exe_dir.c_str(), &startup, &process)) {
      CloseHandle(process.hThread);
      // The game extracts the package: its folder grows towards the package's content size. A package of a few GB
      // takes a minute or two on a hard disk; one that has not finished in 30 minutes has failed.
      auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(30);
      while (WaitForSingleObject(process.hProcess, 250) == WAIT_TIMEOUT) {
        if (std::chrono::steady_clock::now() > deadline) {
          TerminateProcess(process.hProcess, 1);
          WaitForSingleObject(process.hProcess, 5000);
          break;
        }
        uint64_t bytes = std::min(FolderBytes(dlc_folder / folder), package.content_size);
        std::lock_guard lock(mutex_);
        progress_.done = base + bytes;
      }
      DWORD exit_code = 1;
      GetExitCodeProcess(process.hProcess, &exit_code);
      CloseHandle(process.hProcess);
      ok = exit_code == 0 && std::filesystem::exists(header, ec);
    }
#else
    platform::Process process;
    if (process.Start(game, command_line, exe_dir, true)) {
      // As on Windows: the package's folder grows towards its content size; 30 minutes at most.
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(30);
      while (!process.Wait(std::chrono::milliseconds(250)) && std::chrono::steady_clock::now() < deadline) {
        uint64_t bytes = std::min(FolderBytes(dlc_folder / folder), package.content_size);
        std::lock_guard lock(mutex_);
        progress_.done = base + bytes;
      }
      ok = process.Exited() && process.ExitCode() == 0 && std::filesystem::exists(header, ec);
      process.Kill();
    }
#endif
    base += package.content_size;
    std::lock_guard lock(mutex_);
    progress_.done = base;
    if (ok) {
      ++progress_.installed;
    } else {
      progress_.failed.push_back(package.display_name);
    }
  }
  std::lock_guard lock(mutex_);
  progress_.state = State::kDone;
}

}  // namespace launcher
