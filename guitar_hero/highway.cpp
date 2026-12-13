// The Mods tab's Highway section: the game's textures, the player's pictures and the preview (highway.h).
//
// The game's files (launcher 3.30, local_docs/52 of GH Warriors of Rock): a .pak.xen is a list of CHNK chunks, each a
// 0x80-byte header (big-endian: "CHNK", the header's size, the compressed size, the chunk's size on disk, the next
// one's, the inflated size and its place) and raw deflate. The pak inflated is a list of 32-byte entries (the type's
// key, the data's offset from the entry, its size, 0, the full name's key, the name's key, 0, 0). A .tex dictionary is
// FACECAA7, a version and a count (16 bits each), the table's offset; 40-byte entries (the key at +4; the D3D header's
// offset at +28, the data's size at +32 and offset at +36); the Xenos fetch constant 28 bytes into that header (tiled
// and pitch in dword 0, the format and the endianness in dword 1, the size in dword 2, the swizzle in dword 3). Mip 0
// only: untiled as Xenia's texture_util::GetTiledOffset2D does, DXT1/3/5, 8888 and 8_8 decoded, then swizzled
// (gh::DecodeTexture, gh_formats.h, since Mods > Import's highways decode them too).

#include "highway.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <optional>
#include <stb_image.h>

#include "gh_formats.h"
#include "picture.h"
#include "ui/gfx.h"
#include "ui/ui.h"

namespace launcher::highway {

using namespace ui;

namespace {

uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

// The pak inflated: its CHNK chunks one after the other, each in its place; or (launcher 3.34, Guitar Hero III's
// engine) the whole file one raw deflate stream; empty if it is neither.
std::vector<uint8_t> Inflate(const std::vector<uint8_t>& file) {
  std::vector<uint8_t> out;
  if (file.size() >= 4 && std::memcmp(file.data(), "CHNK", 4) != 0) {
    int length = 0;
    char* data = stbi_zlib_decode_noheader_malloc(reinterpret_cast<const char*>(file.data()), int(file.size()), &length);
    if (!data) return {};
    out.assign(data, data + length);
    std::free(data);
    return out;
  }
  size_t at = 0;
  while (at + 0x80 <= file.size() && std::memcmp(file.data() + at, "CHNK", 4) == 0) {
    const uint8_t* h = file.data() + at;
    const uint32_t header = Be32(h + 4), compressed = Be32(h + 8), on_disk = Be32(h + 12);
    const uint32_t size = Be32(h + 20), place = Be32(h + 24);
    if (header + size_t(compressed) > file.size() - at || size > (64u << 20) || place > (256u << 20)) return {};
    if (out.size() < size_t(place) + size) out.resize(size_t(place) + size);
    const int written = stbi_zlib_decode_noheader_buffer(reinterpret_cast<char*>(out.data() + place), int(size),
                                                         reinterpret_cast<const char*>(h + header), int(compressed));
    if (written < 0) return {};
    if (on_disk == 0) break;
    at += on_disk;
  }
  return out;
}

// The pak entry whose full name's key is `key`: its data.
std::pair<const uint8_t*, size_t> PakEntry(const std::vector<uint8_t>& pak, uint32_t key) {
  for (size_t at = 0; at + 32 <= pak.size(); at += 32) {
    const uint8_t* e = pak.data() + at;
    const uint32_t offset = Be32(e + 4), size = Be32(e + 8);
    if (offset == 0 && size == 0) break;
    if (Be32(e + 16) == key && at + uint64_t(offset) + size <= pak.size()) return {e + offset, size};
  }
  return {nullptr, 0};
}

// A texture from any .tex dictionary of the pak (its entries whose data starts with FACECAA7), or empty (launcher 3.39).
gh::Image DecodeFromAnyDictionary(const std::vector<uint8_t>& pak, uint32_t key) {
  for (size_t at = 0; at + 32 <= pak.size(); at += 32) {
    const uint8_t* e = pak.data() + at;
    const uint32_t offset = Be32(e + 4), size = Be32(e + 8);
    if (offset == 0 && size == 0) break;
    if (size < 16 || at + uint64_t(offset) + size > pak.size() || Be32(e + offset) != 0xFACECAA7) continue;
    gh::Image image = gh::DecodeTexture({e + offset, size}, key);
    if (!image.rgba.empty()) return image;
  }
  return {};
}

Texture MakeTexture(const uint8_t* rgba, int width, int height) {
  Texture t;
  t.id = gfx::CreateTexture(rgba, width, height);
  if (t.id) {
    t.width = width;
    t.height = height;
  }
  return t;
}

void Free(Texture& t) {
  if (t.id) gfx::DestroyTexture(t.id);
  t = Texture{};
}

bool SameName(std::string_view a, std::string_view b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
         });
}

std::string Utf8(const std::filesystem::path& path) {
  const std::u8string s = path.u8string();
  return std::string(reinterpret_cast<const char*>(s.data()), s.size());
}

std::filesystem::path FromUtf8(const std::string& s) {
  return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

}  // namespace

std::filesystem::path PathFromUtf8(const std::string& utf8) { return FromUtf8(utf8); }
std::string Utf8Of(const std::filesystem::path& path) { return Utf8(path); }

namespace {

// The pictures' sizes: a thumbnail, and the preview's (the game's highway texture is 512 x 1024).
constexpr int kThumbWidth = 96, kThumbHeight = 192;
constexpr int kLargeWidth = 512, kLargeHeight = 1024;
constexpr size_t kLargeKept = 6;

}  // namespace

// --- The game's textures ---

GameTextures::~GameTextures() {
  if (thread_.joinable()) thread_.join();
  for (Texture& t : textures_) Free(t);
}

void GameTextures::Load(const std::filesystem::path& pak, const std::filesystem::path& highway_pak) {
  if (started_) return;
  started_ = true;
  thread_ = std::thread([this, pak, highway_pak] {
    std::vector<Decoded> decoded(static_cast<size_t>(Part::kCount));
    bool ok = false;
    auto read_one = [](const std::filesystem::path& path) {
      std::ifstream file(path, std::ios::binary);
      if (!file) return std::vector<uint8_t>{};
      std::vector<uint8_t> raw((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
      return Inflate(raw);
    };
    // A pak, and its .pab after it when there is one (launcher 3.34, Guitar Hero III's engine: the pak's entries
    // reach into the .pab as if the two were one file).
    auto read = [&read_one](const std::filesystem::path& path) {
      std::vector<uint8_t> inflated = read_one(path);
      std::wstring name = path.filename().wstring();
      for (wchar_t& c : name) c = wchar_t(std::towlower(c));
      const size_t at = name.rfind(L".pak.xen");
      if (!inflated.empty() && at != std::wstring::npos && at + 8 == name.size()) {
        std::filesystem::path pab = path;
        pab.replace_filename(path.filename().wstring().substr(0, at) + L".pab.xen");
        std::error_code error;
        if (std::filesystem::is_regular_file(pab, error)) {
          std::vector<uint8_t> data = read_one(pab);
          inflated.insert(inflated.end(), data.begin(), data.end());
        }
      }
      return inflated;
    };
    std::vector<uint8_t> inflated = read(pak);
    if (!inflated.empty()) {
      const game::HighwayAssets& a = game::kHighwayAssets;
      auto [tex, tex_size] = PakEntry(inflated, a.dictionary);
      // The highway's texture where the game keeps it in another pak (launcher 3.31.1).
      std::vector<uint8_t> highway_inflated;
      const uint8_t* highway_tex = tex;
      size_t highway_tex_size = tex_size;
      if (!highway_pak.empty() && a.highway_dictionary) {
        highway_inflated = read(highway_pak);
        auto [h, h_size] = PakEntry(highway_inflated, a.highway_dictionary);
        highway_tex = h;
        highway_tex_size = h_size;
      }
      if (tex && highway_tex) {
        uint32_t keys[size_t(Part::kCount)] = {a.highway,  a.sidebar,   a.string,  a.fretbar, a.collar,
                                               a.gem_base, a.gem_color, a.gem_cap, a.sustain};
        for (size_t lane = 0; lane < 5; ++lane) {
          keys[size_t(Part::kLaneGem) + lane] = a.lane_gems ? a.lane_gems[lane] : 0;
          keys[size_t(Part::kLaneCollar) + lane] = a.lane_collars ? a.lane_collars[lane] : 0;
        }
        ok = true;
        for (size_t i = 0; i < std::size(keys); ++i) {
          if (keys[i] == 0) continue;  // a part this game does not have (its lanes' or GH5's layers)
          gh::Image image = Part(i) == Part::kHighway ? gh::DecodeTexture({highway_tex, highway_tex_size}, keys[i])
                                                      : gh::DecodeTexture({tex, tex_size}, keys[i]);
          // Launcher 3.39: a part in another .tex dictionary of the same pak (GH Metallica's string is in
          // z_in_game.tex, its gems in basic_gems.tex).
          if (image.rgba.empty() && Part(i) != Part::kHighway) image = DecodeFromAnyDictionary(inflated, keys[i]);
          if (image.rgba.empty()) {
            ok = false;
            continue;
          }
          // The highway's alpha is a mask of its edges the game does not blend with: drawn opaque.
          if (Part(i) == Part::kHighway) {
            for (size_t p = 3; p < image.rgba.size(); p += 4) image.rgba[p] = 255;
          }
          decoded[i] = {std::move(image.rgba), image.width, image.height};
        }
      }
    }
    std::lock_guard lock(mutex_);
    decoded_ = std::move(decoded);
    ok_ = ok;
    done_ = true;
  });
}

void GameTextures::Update() {
  if (!started_ || ready_ || failed_) return;
  std::lock_guard lock(mutex_);
  if (!done_) return;
  if (!ok_) {
    failed_ = true;
    return;
  }
  // The visible part of each sprite: the pixels with some alpha. The strike line's rings and the notes are placed by
  // it (the rings' centre on the line), the gem's layers by the union of theirs.
  auto content = [](const Decoded& d, ImVec2& lo, ImVec2& hi) {
    int x0 = d.width, y0 = d.height, x1 = -1, y1 = -1;
    for (int y = 0; y < d.height; ++y) {
      for (int x = 0; x < d.width; ++x) {
        if (d.rgba[(size_t(y) * d.width + x) * 4 + 3] > 24) {
          x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
        }
      }
    }
    if (x1 < 0) return;
    lo = ImVec2(std::min(lo.x, float(x0) / d.width), std::min(lo.y, float(y0) / d.height));
    hi = ImVec2(std::max(hi.x, float(x1 + 1) / d.width), std::max(hi.y, float(y1 + 1) / d.height));
  };
  for (size_t i = 0; i < decoded_.size(); ++i) {
    if (decoded_[i].rgba.empty()) continue;
    textures_[i] = MakeTexture(decoded_[i].rgba.data(), decoded_[i].width, decoded_[i].height);
  }
  // The rings, and each lane's gem and ring (launcher 3.34), by their own visible part.
  for (size_t i = 0; i < decoded_.size(); ++i) {
    if (Part(i) != Part::kCollar && i < size_t(Part::kLaneGem)) continue;
    if (decoded_[i].rgba.empty()) continue;
    ImVec2 lo(1.0f, 1.0f), hi(0.0f, 0.0f);
    content(decoded_[i], lo, hi);
    if (hi.x > lo.x) textures_[i].content_min = lo, textures_[i].content_max = hi;
  }
  {
    ImVec2 lo(1.0f, 1.0f), hi(0.0f, 0.0f);
    for (Part part : {Part::kGemBase, Part::kGemColor, Part::kGemCap}) {
      if (!decoded_[size_t(part)].rgba.empty()) content(decoded_[size_t(part)], lo, hi);
    }
    if (hi.x > lo.x) {
      for (Part part : {Part::kGemBase, Part::kGemColor, Part::kGemCap}) {
        textures_[size_t(part)].content_min = lo;
        textures_[size_t(part)].content_max = hi;
      }
    }
  }
  decoded_.clear();
  ready_ = true;
}

// --- The player's pictures ---

Pictures::Pictures() { thread_ = std::thread([this] { Work(); }); }

Pictures::~Pictures() {
  {
    std::lock_guard lock(mutex_);
    quit_ = true;
  }
  wake_.notify_all();
  if (thread_.joinable()) thread_.join();
  FreeTextures();
}

void Pictures::FreeTextures() {
  for (Picture& p : list_) Free(p.thumbnail);
  for (auto& [name, large] : large_) Free(large.texture);
  large_.clear();
  large_order_.clear();
}

int Pictures::Find(std::string_view name) const {
  for (size_t i = 0; i < list_.size(); ++i) {
    if (SameName(list_[i].name, name)) return int(i);
  }
  return -1;
}

void Pictures::Refresh(const std::string& folder) {
  const double now = ImGui::GetTime();
  if (folder == folder_ && now - listed_at_ < 2.0) return;
  listed_at_ = now;
  if (folder != folder_) {
    // Another folder: everything from the start.
    folder_ = folder;
    path_ = FromUtf8(folder);
    FreeTextures();
    list_.clear();
    std::lock_guard lock(mutex_);
    ++generation_;
    work_generation_ = generation_;
    work_folder_ = path_;
    jobs_.clear();
    results_.clear();
  }
  List(path_);
}

void Pictures::List(const std::filesystem::path& folder) {
  std::error_code error;
  exists_ = std::filesystem::is_directory(folder, error);
  std::vector<Picture> found;
  if (exists_) {
    for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
      std::string ext = Utf8(entry.path().extension());
      std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
      if (!entry.is_regular_file(error) ||
          !(ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga")) {
        continue;
      }
      Picture p;
      p.name = Utf8(entry.path().filename());
      p.modified = int64_t(entry.last_write_time(error).time_since_epoch().count());
      found.push_back(std::move(p));
    }
  }
  // By name, as Windows' Explorer sorts letters (any case).
  std::sort(found.begin(), found.end(), [](const Picture& a, const Picture& b) {
    return std::lexicographical_compare(a.name.begin(), a.name.end(), b.name.begin(), b.name.end(), [](char x, char y) {
      return std::tolower(static_cast<unsigned char>(x)) < std::tolower(static_cast<unsigned char>(y));
    });
  });
  // The pictures already there keep their thumbnails (unless the file changed); the new ones are decoded.
  std::vector<Job> jobs;
  for (Picture& p : found) {
    const int old = Find(p.name);
    if (old >= 0 && list_[size_t(old)].modified == p.modified) {
      p = std::move(list_[size_t(old)]);
      list_[size_t(old)].thumbnail = Texture{};
    } else {
      if (old >= 0) {
        if (auto it = large_.find(list_[size_t(old)].name); it != large_.end()) {
          Free(it->second.texture);
          large_.erase(it);
          large_order_.remove(list_[size_t(old)].name);
        }
      }
      jobs.push_back({generation_, p.name, Kind::kThumbnail});
    }
  }
  for (Picture& p : list_) Free(p.thumbnail);  // the ones gone
  list_ = std::move(found);
  if (!jobs.empty()) {
    std::lock_guard lock(mutex_);
    for (Job& job : jobs) jobs_.push_back(std::move(job));
  }
  wake_.notify_all();
}

const Texture* Pictures::Large(std::string_view name) {
  if (name.empty()) return nullptr;
  std::string key(name);
  large_order_.remove(key);
  large_order_.push_front(key);
  LargeEntry& large = large_[key];
  if (!large.asked) {
    large.asked = true;
    {
      std::lock_guard lock(mutex_);
      jobs_.push_front({generation_, key, Kind::kLarge});
    }
    wake_.notify_all();
  }
  // Only the last ones drawn are kept.
  while (large_order_.size() > kLargeKept) {
    auto it = large_.find(large_order_.back());
    if (it != large_.end()) {
      Free(it->second.texture);
      large_.erase(it);
    }
    large_order_.pop_back();
  }
  auto it = large_.find(key);
  return it != large_.end() && it->second.texture.id ? &it->second.texture : nullptr;
}

void Pictures::Update() {
  std::vector<Result> results;
  {
    std::lock_guard lock(mutex_);
    results.swap(results_);
  }
  for (Result& r : results) {
    if (r.generation != generation_) continue;
    if (r.kind == Kind::kThumbnail) {
      const int at = Find(r.name);
      if (at < 0) continue;
      Picture& p = list_[size_t(at)];
      Free(p.thumbnail);
      p.tried = true;
      p.unreadable = !r.ok;
      // A TGA: the game reads it (stb_image), Windows' codecs do not.
      if (!r.ok && p.name.size() > 4 && SameName(std::string_view(p.name).substr(p.name.size() - 4), ".tga")) {
        p.unreadable = false;
        p.no_preview = true;
      }
      if (r.ok) {
        p.width = r.file_width;
        p.height = r.file_height;
        p.luminance = r.luminance;
        p.thumbnail = MakeTexture(r.rgba.data(), r.width, r.height);
      }
    } else if (auto it = large_.find(r.name); it != large_.end()) {
      Free(it->second.texture);
      it->second.failed = !r.ok;
      if (r.ok) it->second.texture = MakeTexture(r.rgba.data(), r.width, r.height);
    }
  }
}

void Pictures::Work() {
  for (;;) {
    Job job;
    std::filesystem::path folder;
    {
      std::unique_lock lock(mutex_);
      wake_.wait(lock, [&] { return quit_ || !jobs_.empty(); });
      if (quit_) return;
      job = std::move(jobs_.front());
      jobs_.pop_front();
      if (job.generation != work_generation_) continue;
      folder = work_folder_;
    }
    Result r{job.generation, job.name, job.kind};
    const bool thumb = job.kind == Kind::kThumbnail;
    const int width = thumb ? kThumbWidth : kLargeWidth, height = thumb ? kThumbHeight : kLargeHeight;
    if (std::optional<Rgba> picture =
            LoadStretchedPicture(folder / FromUtf8(job.name), width, height, &r.file_width, &r.file_height)) {
      r.ok = true;
      r.width = picture->width;
      r.height = picture->height;
      r.rgba = std::move(picture->pixels);
      // NativeXRenderer's D177 measures the luminance (Rec. 709) of the whole picture; the thumbnail is close enough.
      double sum = 0.0;
      for (size_t i = 0; i + 3 < r.rgba.size(); i += 4) {
        sum += 0.2126 * r.rgba[i] + 0.7152 * r.rgba[i + 1] + 0.0722 * r.rgba[i + 2];
        r.rgba[i + 3] = 255;  // drawn opaque, as the game draws it
      }
      r.luminance = float(sum / (double(r.width) * r.height * 255.0));
    }
    std::lock_guard lock(mutex_);
    results_.push_back(std::move(r));
  }
}

// --- The preview ---

float Brightness(std::string_view value, float luminance) {
  if (value == "auto") {
    // NativeXRenderer's kAutoLuminance and kAutoLeast.
    constexpr float kAutoLuminance = 0.20f, kAutoLeast = 0.35f;
    return luminance > kAutoLuminance ? std::max(kAutoLeast, kAutoLuminance / luminance) : 1.0f;
  }
  if (value.empty() || value == "off") return 1.0f;
  return std::clamp(float(std::atoi(std::string(value).c_str())) / 100.0f, 0.1f, 1.0f);
}

namespace {

// The game's projection (its src/mods.cpp): rows linear in time whose heights grow as h[i] = (h[i-1] f)^e, normalised
// over the rows; the perspective times the compression, the length k the same projection continued (e^k).
struct Shape {
  std::vector<double> place;  // place[r]: from the far end (0) to the strike line (1) at row r, rows + 1 of them
  double height = 0.0;
  double top_width = 0.0;
  double length = 1.0;  // the length that fits
  double strike_speed = 1.0;  // the notes' speed at the strike line against the console's (the perspective's)
};

double Exponent(double f, double e) { return e * std::log(f) / (e - 1.0); }

std::vector<double> Places(double f, double e, int rows) {
  std::vector<double> h(size_t(rows) + 1), place(size_t(rows) + 1);
  h[0] = 1.0;
  for (int i = 1; i <= rows; ++i) h[size_t(i)] = std::pow(h[size_t(i) - 1] * f, e);
  double sum = 0.0;
  for (int i = 0; i < rows; ++i) {
    place[size_t(i)] = sum;
    sum += h[size_t(i)];
  }
  place[size_t(rows)] = sum;
  for (double& p : place) p /= sum;
  return place;
}

double PlaceAt(const std::vector<double>& place, double row) {
  const int rows = int(place.size()) - 1;
  row = std::clamp(row, 0.0, double(rows));
  const int whole = std::min(int(row), rows - 1);
  return place[size_t(whole)] + (place[size_t(whole) + 1] - place[size_t(whole)]) * (row - whole);
}

Shape MakeShape(double p, double k) {
  const game::HighwayAssets& a = game::kHighwayAssets;
  Shape s;
  s.length = k;
  const double a0 = Exponent(a.perspective_fact, a.perspective_exp);
  const double ak = a0 * p * std::pow(a.perspective_exp, a.rows * (1.0 - k));
  const double e = std::pow(a.perspective_exp, k);
  const double f = std::exp(ak * (e - 1.0) / e);
  s.place = Places(f, e, a.rows);
  s.height = k == 1.0 ? a.height : a.height / (1.0 - PlaceAt(s.place, a.rows * (1.0 - 1.0 / k)));
  const double sqrt_r = std::exp(a0 * (std::pow(a.perspective_exp, a.rows) - 1.0) / 2.0);
  const double top_at_far = std::min<double>(a.bottom_width, a.top_width * std::pow(sqrt_r, 1.0 - p));
  s.top_width = top_at_far + (a.bottom_width - top_at_far) * (a.height - s.height) / a.height;
  return s;
}

// The shape for a look, cached (1025 powers a change).
const Shape& ShapeFor(const Look& look) {
  static Shape shape;
  static double p = -1.0, k = -1.0, scale = -1.0;
  if (look.perspective != p || look.length != k || look.scale != scale) {
    p = look.perspective;
    k = look.length;
    scale = look.scale;
    // The length that fits, as the game finds it: the far end, with the scale, no higher than highest_top.
    const game::HighwayAssets& a = game::kHighwayAssets;
    const double anchor = a.scale_anchor > 0.0f ? a.scale_anchor : a.playline;
    const double larger = std::max(1.0, scale);
    const double room = (anchor - (anchor - a.playline) * larger - a.highest_top) / larger;
    double length = k;
    shape = MakeShape(p, length);
    while (length > 1.0 + 1e-9 && shape.height > room) {
      length = std::max(1.0, length - 0.05);
      shape = MakeShape(p, length);
    }
    // The last row's share of the highway against the console's: how fast the notes reach the strike line (the same
    // for every length).
    if (p != 1.0) {
      const game::HighwayAssets& g = game::kHighwayAssets;
      const auto last_row = [&](const Shape& s) { return s.place[size_t(g.rows)] - s.place[size_t(g.rows) - 1]; };
      shape.strike_speed = last_row(MakeShape(p, 1.0)) / last_row(MakeShape(1.0, 1.0));
    }
  }
  return shape;
}

// The lanes' colors: green, red, yellow, blue, orange.
constexpr ImU32 kLanes[5] = {IM_COL32(40, 200, 70, 255), IM_COL32(230, 50, 50, 255), IM_COL32(245, 205, 40, 255),
                             IM_COL32(50, 120, 240, 255), IM_COL32(245, 130, 30, 255)};

struct Note {
  float time;     // in the loop, seconds
  int lane;
  float sustain;  // seconds, 0 for none
};
// Eight beats at 120 BPM, then again.
constexpr float kLoop = 4.0f;
constexpr Note kNotes[] = {{0.0f, 0, 0.0f},  {0.5f, 1, 0.0f}, {1.0f, 2, 0.0f},  {1.25f, 3, 0.0f}, {1.5f, 4, 0.0f},
                           {2.0f, 2, 0.75f}, {3.0f, 1, 0.0f}, {3.0f, 3, 0.0f}, {3.5f, 0, 0.0f}};

ImU32 Tint(ImU32 color, float factor, float alpha = 1.0f) {
  const int r = int(float((color >> IM_COL32_R_SHIFT) & 0xFF) * factor);
  const int g = int(float((color >> IM_COL32_G_SHIFT) & 0xFF) * factor);
  const int b = int(float((color >> IM_COL32_B_SHIFT) & 0xFF) * factor);
  const int a = int(float((color >> IM_COL32_A_SHIFT) & 0xFF) * alpha);
  return IM_COL32(std::clamp(r, 0, 255), std::clamp(g, 0, 255), std::clamp(b, 0, 255), std::clamp(a, 0, 255));
}

}  // namespace

void Draw(const ImRect& area, const GameTextures& game, const Texture* picture, const Look& look, double time) {
  const game::HighwayAssets& a = game::kHighwayAssets;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  draw->PushClipRect(area.Min, area.Max, true);
  // The venue behind: a warm light from above fading to the stage's dark.
  draw->AddRectFilledMultiColor(area.Min, area.Max, IM_COL32(52, 30, 18, 255), IM_COL32(52, 30, 18, 255),
                                IM_COL32(12, 10, 11, 255), IM_COL32(12, 10, 11, 255));
  const Shape& shape = ShapeFor(look);
  const double k = shape.length;
  const double s = look.scale;
  // The game's 1280 x 720 region shown: 560 high from y = 140, as wide as the area, centered on the highway.
  const float region_top = 140.0f, region_height = 560.0f;
  const float unit = area.GetHeight() / region_height;
  const ImVec2 center(area.GetCenter().x, area.Min.y);
  auto at = [&](double x, double y) {  // game coordinates (x from the highway's middle) to the area's
    const double anchor = a.scale_anchor > 0.0f ? a.scale_anchor : a.playline;
    const double sy = anchor + (y - anchor) * s;
    return ImVec2(center.x + float(x * s) * unit, center.y + float(sy - region_top) * unit);
  };
  const double top_y = a.playline - shape.height;
  auto side_at = [&](double place) { return shape.top_width + (a.bottom_width - shape.top_width) * place; };
  auto width_at = [&](double place) { return side_at(place) * look.width; };
  auto y_at = [&](double place) { return top_y + shape.height * place; };
  // A place below the strike line continues its lines (the highway goes on to the screen's bottom).
  const double below = 45.0 / shape.height;
  // With the notes' speed kept (launcher 3.32, as the game does), the time on the highway times the perspective's speed.
  const double crossing = a.crossing_time * k * (look.keep_speed ? shape.strike_speed : 1.0);
  const float t = float(std::fmod(time, double(kLoop) * 64.0));

  if (!game.Ready()) {
    draw->PopClipRect();
    return;
  }
  // The highway: strips from the far end to below the strike line, the texture along time (a.tiling repeats over the
  // console's length, k times that over a longer one), moving with the notes.
  {
    const Texture& texture = picture ? *picture : game.Get(Part::kHighway);
    const float tint = look.dark ? 0.0f : (picture ? look.brightness : 1.0f);
    const ImU32 color = Tint(IM_COL32_WHITE, tint, look.opacity);
    constexpr int kStrips = 64;
    const double tiles = double(a.tiling) * k;
    const double scroll = std::fmod(double(t) * tiles / crossing, 1.0);
    // In 16 columns: a trapezoid drawn as two triangles bends the picture along their diagonal (a zigzag strip by
    // strip); narrow pieces keep it straight.
    auto quad = [&](double pa, double pb, double va, double vb) {
      constexpr int kColumns = 16;
      const double wa = width_at(pa), wb = width_at(pb);
      for (int c = 0; c < kColumns; ++c) {
        const double f0 = double(c) / kColumns, f1 = double(c + 1) / kColumns;
        draw->AddImageQuad(texture.id, at(wa * (f0 - 0.5), y_at(pa)), at(wa * (f1 - 0.5), y_at(pa)),
                           at(wb * (f1 - 0.5), y_at(pb)), at(wb * (f0 - 0.5), y_at(pb)), ImVec2(float(f0), float(va)),
                           ImVec2(float(f1), float(va)), ImVec2(float(f1), float(vb)), ImVec2(float(f0), float(vb)),
                           color);
      }
    };
    for (int i = 0; i < kStrips; ++i) {
      const double r0 = double(a.rows) * i / kStrips, r1 = double(a.rows) * (i + 1) / kStrips;
      const double p0 = PlaceAt(shape.place, r0), p1 = PlaceAt(shape.place, r1);
      // v from the far end: the time from the strike line, in textures.
      double v0 = tiles * (r0 / a.rows) - scroll, v1 = tiles * (r1 / a.rows) - scroll;
      // Split where the texture repeats (the sampler clamps).
      const double floor0 = std::floor(v0);
      v0 -= floor0;
      v1 -= floor0;
      if (v1 <= 1.0) {
        quad(p0, p1, v0, v1);
      } else {
        const double cut = p0 + (p1 - p0) * (1.0 - v0) / (v1 - v0);
        quad(p0, cut, v0, 1.0);
        quad(cut, p1, 0.0, v1 - 1.0);
      }
    }
    // Below the strike line, the texture's last rows stretched.
    quad(1.0, 1.0 + below, 0.97, 1.0);
  }
  const double lane_step = 0.18;  // of the width, between lanes' middles
  auto lane_x = [&](int lane, double place) { return (lane - 2) * lane_step * width_at(place); };
  // How far down the highway a place is, as a size: the thickness of what the width leaves alone (rails, beat lines).
  auto factor = [&](double place) { return side_at(place) / a.bottom_width; };
  // A note's place: rows are linear in time, the strike line at the last.
  auto place_of = [&](double ahead) { return PlaceAt(shape.place, a.rows * (1.0 - ahead / crossing)); };

  // The strings: one along each lane.
  {
    const Texture& string = game.Get(Part::kString);
    for (int lane = 0; lane < 5; ++lane) {
      const double w0 = 2.0 * look.width * factor(0.0), w1 = 2.0 * look.width * factor(1.0 + below);
      const double x0 = lane_x(lane, 0.0), x1 = lane_x(lane, 1.0 + below);
      draw->AddImageQuad(string.id, at(x0 - w0, y_at(0.0)), at(x0 + w0, y_at(0.0)), at(x1 + w1, y_at(1.0 + below)),
                         at(x1 - w1, y_at(1.0 + below)), ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 1), ImVec2(0, 1),
                         IM_COL32(255, 255, 255, 110));
    }
  }
  // The beat lines, every half second (120 BPM), moving with the notes.
  {
    const Texture& bar = game.Get(Part::kFretbar);
    const float beat = 0.5f;
    for (float when = std::ceil(t / beat) * beat; when - t <= crossing; when += beat) {
      const double place = place_of(when - t);
      const double half = width_at(place) * 0.5, thick = 7.0 * factor(place);
      draw->AddImage(bar.id, at(-half, y_at(place) - thick), at(half, y_at(place) + thick), ImVec2(0, 0), ImVec2(1, 1),
                     IM_COL32(255, 255, 255, 150));
    }
  }
  // The sidebars along the side lines.
  {
    const Texture& side = game.Get(Part::kSidebar);
    for (int sign = -1; sign <= 1; sign += 2) {
      const double x0 = sign * width_at(0.0) * 0.5, x1 = sign * width_at(1.0 + below) * 0.5;
      const double w0 = 10.0 * factor(0.0), w1 = 10.0 * factor(1.0 + below);
      draw->AddImageQuad(side.id, at(x0 - w0, y_at(0.0)), at(x0 + w0, y_at(0.0)), at(x1 + w1, y_at(1.0 + below)),
                         at(x1 - w1, y_at(1.0 + below)), ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 1), ImVec2(0, 1),
                         IM_COL32(255, 255, 255, 230));
    }
  }
  // A sprite's visible part centred on (x, y), `width` wide (game units), its height by its own shape.
  auto sprite = [&](const Texture& t, double x, double y, double width, ImU32 color) {
    const ImVec2 lo = t.content_min, hi = t.content_max;
    const double aspect = (double(hi.y - lo.y) * t.height) / std::max(1.0, double(hi.x - lo.x) * t.width);
    const double height = width * aspect;
    draw->AddImage(t.id, at(x - width * 0.5, y - height * 0.5), at(x + width * 0.5, y + height * 0.5), lo, hi, color);
  };
  // The strike line: a bar and each lane's ring on it.
  {
    const double place = 1.0;
    const double half = width_at(place) * 0.5;
    draw->AddImage(game.Get(Part::kFretbar).id, at(-half, y_at(place) - 6.0), at(half, y_at(place) + 6.0),
                   ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 220));
    const Texture& collar = game.Get(Part::kCollar);
    for (int lane = 0; lane < 5; ++lane) {
      if (a.lane_collars) {
        sprite(game.Get(Part(int(Part::kLaneCollar) + lane)), lane_x(lane, place), y_at(place),
               lane_step * width_at(place) * 0.9, IM_COL32_WHITE);
      } else {
        sprite(collar, lane_x(lane, place), y_at(place), lane_step * width_at(place) * 0.9, kLanes[lane]);
      }
    }
  }
  // The notes coming down (the far ones first), their sustains under them.
  {
    struct Shown {
      double ahead;
      const Note* note;
    };
    std::vector<Shown> shown;
    for (int loop = -1; loop <= int(crossing / kLoop) + 1; ++loop) {
      const float base = std::floor(t / kLoop) * kLoop + float(loop) * kLoop;
      for (const Note& n : kNotes) {
        const double ahead = double(base + n.time) - t;
        if (ahead + n.sustain >= 0.0 && ahead <= crossing) shown.push_back({ahead, &n});
      }
    }
    std::sort(shown.begin(), shown.end(), [](const Shown& x, const Shown& y) { return x.ahead > y.ahead; });
    const Texture& sustain = game.Get(Part::kSustain);
    for (const Shown& item : shown) {
      if (item.note->sustain <= 0.0f) continue;
      const double start = std::max(0.0, item.ahead), end = std::min(crossing, item.ahead + item.note->sustain);
      if (end <= start) continue;
      // The bar's cross-section (a row of its texture's lower half) along the lane, in parts that follow the projection.
      constexpr int kParts = 12;
      for (int i = 0; i < kParts; ++i) {
        const double pa = place_of(end - (end - start) * i / kParts), pb = place_of(end - (end - start) * (i + 1) / kParts);
        const double xa = lane_x(item.note->lane, pa), xb = lane_x(item.note->lane, pb);
        const double wa = 0.06 * width_at(pa), wb = 0.06 * width_at(pb);
        draw->AddImageQuad(sustain.id, at(xa - wa, y_at(pa)), at(xa + wa, y_at(pa)), at(xb + wb, y_at(pb)),
                           at(xb - wb, y_at(pb)), ImVec2(0, 0.8f), ImVec2(1, 0.8f), ImVec2(1, 0.8f), ImVec2(0, 0.8f),
                           kLanes[item.note->lane]);
      }
    }
    const Texture& body = game.Get(Part::kGemColor);
    const Texture& rim = game.Get(Part::kGemBase);
    const Texture& cap = game.Get(Part::kGemCap);
    for (const Shown& item : shown) {
      if (item.ahead < 0.0) continue;
      const double place = place_of(item.ahead);
      const double width = lane_step * width_at(place) * 0.85;
      const double x = lane_x(item.note->lane, place), y = y_at(place);
      if (a.lane_gems) {
        sprite(game.Get(Part(int(Part::kLaneGem) + item.note->lane)), x, y, width, IM_COL32_WHITE);
        continue;
      }
      sprite(body, x, y, width, kLanes[item.note->lane]);
      sprite(rim, x, y, width, IM_COL32_WHITE);
      sprite(cap, x, y, width * double(a.gem_cap_scale), IM_COL32_WHITE);
    }
  }
  draw->PopClipRect();
}

}  // namespace launcher::highway
