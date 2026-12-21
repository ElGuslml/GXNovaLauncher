// A file, or parts of a bigger one read as one: a song's audio inside a Rock Band package (rockband_import.h), a file of
// a .sng (sng_file.h), whose bytes are masked.

#pragma once

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <vector>

namespace launcher {

// A part of a file: where it starts and its length, in bytes.
struct FilePart {
  uint64_t offset = 0, size = 0;
};

struct FileSpan {
  std::filesystem::path path;
  std::vector<FilePart> parts;  // in their order; none: the whole file
  std::vector<uint8_t> mask;    // a .sng's sixteen bytes; none: the bytes as they are
};

// Reads a span, with a buffer of its own. Not from two threads at once.
class SpanFile {
 public:
  // Null when the file cannot be opened.
  static std::unique_ptr<SpanFile> Open(const FileSpan& span);
  ~SpanFile();
  SpanFile(const SpanFile&) = delete;
  SpanFile& operator=(const SpanFile&) = delete;

  uint64_t size() const { return size_; }
  // The next byte, or -1 at the end.
  int Get() {
    if (at_ >= buffer_end_ || at_ < buffer_start_) {
      if (!Fill()) return -1;
    }
    return buffer_[size_t(at_++ - buffer_start_)];
  }
  size_t Read(void* out, size_t n);
  // `whence` as fseek's; 0, or -1 before the start.
  int Seek(int64_t offset, int whence);
  int64_t Tell() const { return int64_t(at_); }

 private:
  SpanFile(std::FILE* file, const FileSpan& span);
  bool Fill();

  std::FILE* file_;
  std::vector<FilePart> parts_;
  std::vector<uint64_t> starts_;  // each part's start in the whole
  std::vector<uint8_t> mask_;
  uint64_t size_ = 0, at_ = 0, buffer_start_ = 0, buffer_end_ = 0;
  uint8_t buffer_[32768];
};

// A span whole, at most `max` bytes. Throws std::runtime_error.
std::vector<uint8_t> ReadSpan(const FileSpan& span, size_t max);

}  // namespace launcher
