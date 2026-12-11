// stb_vorbis (thirdparty/stb/stb_vorbis.c, v1.25: public domain or MIT), the Ogg Vorbis decoder clonehero_import.cpp
// measures the songs' audio with, compiled here on its own. Its FILE is ours (vorbis_file.h): the parts of a file as
// one.

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_MSC_VER)
#include <malloc.h>
#endif

#include <algorithm>

#include "vorbis_file.h"

namespace {

// What stb_vorbis reads: fgetc, fread, fseek, ftell and fclose of it.
class VorbisFile {
 public:
  VorbisFile(FILE* file, std::vector<launcher::FilePart> parts) : file_(file), parts_(std::move(parts)) {
    for (const launcher::FilePart& p : parts_) {
      starts_.push_back(size_);
      size_ += p.size;
    }
  }
  ~VorbisFile() { fclose(file_); }

  int Get() {
    if (at_ >= buffer_end_ || at_ < buffer_start_) {
      if (!Fill()) return EOF;
    }
    return buffer_[size_t(at_++ - buffer_start_)];
  }
  size_t Read(uint8_t* out, size_t n) {
    size_t done = 0;
    while (done < n) {
      if (at_ >= buffer_end_ || at_ < buffer_start_) {
        if (!Fill()) break;
      }
      const size_t part = size_t(std::min<uint64_t>(n - done, buffer_end_ - at_));
      memcpy(out + done, buffer_ + size_t(at_ - buffer_start_), part);
      done += part;
      at_ += part;
    }
    return done;
  }
  int Seek(int64_t offset, int whence) {
    const int64_t to = (whence == SEEK_SET ? 0 : whence == SEEK_CUR ? int64_t(at_) : int64_t(size_)) + offset;
    if (to < 0) return -1;
    at_ = uint64_t(to);
    return 0;
  }
  long Tell() const { return long(at_); }

 private:
  // The bytes at at_ into the buffer, of one part.
  bool Fill() {
    if (at_ >= size_) return false;
    const size_t i = size_t(std::upper_bound(starts_.begin(), starts_.end(), at_) - starts_.begin()) - 1;
    const uint64_t in = at_ - starts_[i];
    const size_t want = size_t(std::min<uint64_t>(sizeof buffer_, parts_[i].size - in));
    if (_fseeki64(file_, int64_t(parts_[i].offset + in), SEEK_SET) != 0) return false;
    const size_t got = fread(buffer_, 1, want, file_);
    buffer_start_ = at_;
    buffer_end_ = at_ + got;
    return got > 0;
  }

  FILE* file_;
  std::vector<launcher::FilePart> parts_;
  std::vector<uint64_t> starts_;  // each part's start in the whole
  uint64_t size_ = 0, at_ = 0, buffer_start_ = 0, buffer_end_ = 0;
  uint8_t buffer_[32768];
};

VorbisFile* OpenParts(const std::filesystem::path& path, std::vector<launcher::FilePart> parts) {
  FILE* file = _wfopen(path.c_str(), L"rb");
  if (!file) return nullptr;
  setvbuf(file, nullptr, _IONBF, 0);  // VorbisFile has its own buffer
  if (parts.empty()) {
    if (_fseeki64(file, 0, SEEK_END) == 0) parts.push_back({0, uint64_t(std::max<int64_t>(_ftelli64(file), 0))});
  }
  return new VorbisFile(file, std::move(parts));
}

int VorbisGet(VorbisFile* f) { return f->Get(); }
size_t VorbisRead(void* out, size_t size, size_t count, VorbisFile* f) {
  return size ? f->Read(static_cast<uint8_t*>(out), size * count) / size : 0;
}
int VorbisSeek(VorbisFile* f, int64_t offset, int whence) { return f->Seek(offset, whence); }
long VorbisTell(VorbisFile* f) { return f->Tell(); }
int VorbisClose(VorbisFile* f) {
  delete f;
  return 0;
}
// stb_vorbis_open_filename is not used.
VorbisFile* VorbisOpenName(const char*, const char*) { return nullptr; }
int VorbisOpen(VorbisFile** f, const char*, const char*) {
  *f = nullptr;
  return 1;
}

}  // namespace

#define FILE VorbisFile
#define fgetc VorbisGet
#define fread VorbisRead
#define fseek VorbisSeek
#define _fseeki64 VorbisSeek
#define ftell VorbisTell
#define fclose VorbisClose
#define fopen_s VorbisOpen
#define fopen VorbisOpenName

#if defined(__clang__)
#pragma clang diagnostic ignored "-Weverything"
#endif
#include "thirdparty/stb/stb_vorbis.c"

namespace launcher {

stb_vorbis* OpenVorbis(const std::filesystem::path& path, const std::vector<FilePart>& parts) {
  VorbisFile* file = OpenParts(path, parts);
  if (!file) return nullptr;
  int error = 0;
  return stb_vorbis_open_file(file, 1, &error, nullptr);  // not one: closed by it
}

}  // namespace launcher
