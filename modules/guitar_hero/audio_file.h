// A song's audio file, decoded as it is read: Ogg Vorbis, Opus, MP3 or WAV, told by its contents. The launcher measures
// the songs of the player's own with it (clonehero_import.cpp), and a game plays them (GHWoRRecomp's
// src/clonehero_audio.cpp).

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "span_file.h"

namespace launcher {

class AudioFile {
 public:
  // Null when it is none of them.
  static std::unique_ptr<AudioFile> Open(const FileSpan& span);
  virtual ~AudioFile() = default;

  uint32_t rate() const { return rate_; }
  int channels() const { return channels_; }
  // Its length; the first call may read the whole file.
  virtual uint64_t Frames() = 0;
  // The next frames, every channel (interleaved, 1.0 the loudest); fewer at the end.
  virtual size_t Read(float* out, size_t frames) = 0;
  // The next Read's first frame. False when it cannot be reached.
  virtual bool Seek(uint64_t frame) = 0;
  // The same as Read, in two channels.
  size_t ReadStereo(float* out, size_t frames);

 protected:
  uint32_t rate_ = 0;
  int channels_ = 0;

 private:
  std::vector<float> all_;
};

}  // namespace launcher
