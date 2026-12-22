// sng_file.h.

#include "sng_file.h"

#include <cctype>
#include <cstring>
#include <fstream>

namespace launcher {
namespace {

std::string Lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// Reads the head in order; `ok` false past the end or at a size that cannot be.
struct Reader {
  std::ifstream in;
  uint64_t size = 0, at = 0;
  bool ok = true;

  bool Bytes(void* out, uint64_t n) {
    if (!ok || n > size - at) return ok = false;
    in.read(static_cast<char*>(out), std::streamsize(n));
    at += n;
    return ok = bool(in);
  }
  uint64_t Le(int n) {
    uint8_t b[8] = {};
    Bytes(b, uint64_t(n));
    uint64_t v = 0;
    for (int i = n; i-- > 0;) v = v << 8 | b[i];
    return v;
  }
  std::string Text(uint64_t n) {
    if (!ok || n > (1u << 20) || n > size - at) {
      ok = false;
      return {};
    }
    std::string s(size_t(n), '\0');
    Bytes(s.data(), n);
    return s;
  }
};

}  // namespace

std::optional<SngFile> ReadSng(const std::filesystem::path& path) {
  std::error_code ec;
  Reader r;
  r.size = std::filesystem::file_size(path, ec);
  if (ec) return std::nullopt;
  r.in.open(path, std::ios::binary);
  char id[6] = {};
  if (!r.Bytes(id, 6) || std::memcmp(id, "SNGPKG", 6) != 0) return std::nullopt;
  r.Le(4);  // the version
  std::vector<uint8_t> mask(16);
  r.Bytes(mask.data(), mask.size());
  SngFile out;
  r.Le(8);  // the metadata's size
  const uint64_t pairs = r.Le(8);
  for (uint64_t i = 0; i < pairs && r.ok; ++i) {
    std::string key = Lower(r.Text(r.Le(4)));
    std::string value = r.Text(r.Le(4));
    if (r.ok) out.metadata[std::move(key)] = std::move(value);
  }
  r.Le(8);  // the index's size
  const uint64_t count = r.Le(8);
  for (uint64_t i = 0; i < count && r.ok; ++i) {
    const std::string name = Lower(r.Text(r.Le(1)));
    FileSpan span;
    span.path = path;
    span.mask = mask;
    const uint64_t size = r.Le(8), offset = r.Le(8);
    if (!r.ok || offset > r.size || size > r.size - offset) return std::nullopt;
    span.parts.push_back({offset, size});
    out.files.emplace(name, std::move(span));
  }
  if (!r.ok) return std::nullopt;
  return out;
}

}  // namespace launcher
