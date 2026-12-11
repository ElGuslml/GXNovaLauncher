// stb_vorbis (thirdparty/stb/stb_vorbis.c, v1.25: public domain or MIT), audio_file.cpp's Ogg Vorbis decoder, compiled
// here on its own. Its FILE is ours (span_file.h): the parts of a file as one.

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

#include "span_file.h"

namespace {

using launcher::SpanFile;

int VorbisGet(SpanFile* f) { return f->Get(); }
size_t VorbisRead(void* out, size_t size, size_t count, SpanFile* f) { return size ? f->Read(out, size * count) / size : 0; }
int VorbisSeek(SpanFile* f, int64_t offset, int whence) { return f->Seek(offset, whence); }
long VorbisTell(SpanFile* f) { return long(f->Tell()); }
int VorbisClose(SpanFile* f) {
  delete f;
  return 0;
}
// stb_vorbis_open_filename is not used.
SpanFile* VorbisOpenName(const char*, const char*) { return nullptr; }
int VorbisOpen(SpanFile** f, const char*, const char*) {
  *f = nullptr;
  return 1;
}

}  // namespace

#define FILE SpanFile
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

stb_vorbis* OpenVorbis(std::unique_ptr<SpanFile> file) {
  int error = 0;
  return stb_vorbis_open_file(file.release(), 1, &error, nullptr);  // not one: closed by it
}

}  // namespace launcher
