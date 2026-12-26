// audio_file.h and span_file.h. stb_vorbis is compiled in vorbis.cpp; libopus's decoder (thirdparty/opus) on its own;
// dr_mp3 and dr_wav (thirdparty/dr_libs) here.

#include "audio_file.h"

#include <opus_multistream.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>

#define STB_VORBIS_HEADER_ONLY
#include "thirdparty/stb/stb_vorbis.c"

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#endif
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "thirdparty/dr_libs/dr_mp3.h"
#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#include "thirdparty/dr_libs/dr_wav.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace launcher {
namespace {

// Files over 2 GB, by the system's own names.
#ifdef _WIN32
std::FILE* OpenFile(const std::filesystem::path& path) { return _wfopen(path.c_str(), L"rb"); }
int SeekFile(std::FILE* file, int64_t offset, int whence) { return _fseeki64(file, offset, whence); }
int64_t TellFile(std::FILE* file) { return _ftelli64(file); }
#else
std::FILE* OpenFile(const std::filesystem::path& path) { return std::fopen(path.c_str(), "rb"); }
int SeekFile(std::FILE* file, int64_t offset, int whence) { return fseeko(file, off_t(offset), whence); }
int64_t TellFile(std::FILE* file) { return ftello(file); }
#endif

}  // namespace

// vorbis.cpp: its decoder of a file (which it closes); null when it is not one.
stb_vorbis* OpenVorbis(std::unique_ptr<SpanFile> file);

// --- SpanFile ------------------------------------------------------------------------------------------------------------

std::unique_ptr<SpanFile> SpanFile::Open(const FileSpan& span) {
  std::FILE* file = OpenFile(span.path);
  if (!file) return nullptr;
  setvbuf(file, nullptr, _IONBF, 0);
  return std::unique_ptr<SpanFile>(new SpanFile(file, span));
}

SpanFile::SpanFile(std::FILE* file, const FileSpan& span) : file_(file), parts_(span.parts), mask_(span.mask) {
  if (parts_.empty() && SeekFile(file_, 0, SEEK_END) == 0) {
    parts_.push_back({0, uint64_t(std::max<int64_t>(TellFile(file_), 0))});
  }
  for (const FilePart& p : parts_) {
    starts_.push_back(size_);
    size_ += p.size;
  }
}

SpanFile::~SpanFile() { std::fclose(file_); }

// The bytes at at_ into the buffer, of one part.
bool SpanFile::Fill() {
  if (at_ >= size_) return false;
  const size_t i = size_t(std::upper_bound(starts_.begin(), starts_.end(), at_) - starts_.begin()) - 1;
  const uint64_t in = at_ - starts_[i];
  const size_t want = size_t(std::min<uint64_t>(sizeof buffer_, parts_[i].size - in));
  if (SeekFile(file_, int64_t(parts_[i].offset + in), SEEK_SET) != 0) return false;
  const size_t got = std::fread(buffer_, 1, want, file_);
  buffer_start_ = at_;
  buffer_end_ = at_ + got;
  if (!mask_.empty()) {
    for (size_t k = 0; k < got; ++k) {
      const uint64_t at = buffer_start_ + k;
      buffer_[k] ^= uint8_t(mask_[size_t(at % mask_.size())] ^ uint8_t(at));
    }
  }
  return got > 0;
}

size_t SpanFile::Read(void* out, size_t n) {
  uint8_t* to = static_cast<uint8_t*>(out);
  size_t done = 0;
  while (done < n) {
    if (at_ >= buffer_end_ || at_ < buffer_start_) {
      if (!Fill()) break;
    }
    const size_t part = size_t(std::min<uint64_t>(n - done, buffer_end_ - at_));
    std::memcpy(to + done, buffer_ + size_t(at_ - buffer_start_), part);
    done += part;
    at_ += part;
  }
  return done;
}

int SpanFile::Seek(int64_t offset, int whence) {
  const int64_t to = (whence == SEEK_SET ? 0 : whence == SEEK_CUR ? int64_t(at_) : int64_t(size_)) + offset;
  if (to < 0) return -1;
  at_ = uint64_t(to);
  return 0;
}

std::vector<uint8_t> ReadSpan(const FileSpan& span, size_t max) {
  const std::unique_ptr<SpanFile> file = SpanFile::Open(span);
  if (!file) throw std::runtime_error("could not be opened");
  std::vector<uint8_t> out(size_t(std::min<uint64_t>(file->size(), max)));
  out.resize(file->Read(out.data(), out.size()));
  return out;
}

namespace {

// --- Ogg Vorbis ----------------------------------------------------------------------------------------------------------

class VorbisAudio final : public AudioFile {
 public:
  explicit VorbisAudio(stb_vorbis* v) : v_(v) {
    const stb_vorbis_info info = stb_vorbis_get_info(v_);
    rate_ = info.sample_rate;
    channels_ = info.channels;
  }
  ~VorbisAudio() override { stb_vorbis_close(v_); }
  uint64_t Frames() override { return stb_vorbis_stream_length_in_samples(v_); }
  size_t Read(float* out, size_t frames) override {
    size_t done = 0;
    while (done < frames) {
      const int n = int(std::min<size_t>(frames - done, 65536)) * channels_;
      const int got = stb_vorbis_get_samples_float_interleaved(v_, channels_, out + done * size_t(channels_), n);
      if (got <= 0) break;
      done += size_t(got);
    }
    return done;
  }
  bool Seek(uint64_t frame) override { return frame <= 0xFFFFFFFFu && stb_vorbis_seek(v_, unsigned(frame)); }

 private:
  stb_vorbis* v_;
};

// --- Opus ----------------------------------------------------------------------------------------------------------------

// An Ogg file's Opus (RFC 7845), at 48 kHz.
class OpusAudio final : public AudioFile {
 public:
  explicit OpusAudio(std::unique_ptr<SpanFile> file) : file_(std::move(file)) {}
  ~OpusAudio() override {
    if (decoder_) opus_multistream_decoder_destroy(decoder_);
  }

  bool Start() {
    std::vector<uint8_t> head;
    if (!NextPacket(head) || head.size() < 19 || std::memcmp(head.data(), "OpusHead", 8) != 0 || head[8] > 15) return false;
    channels_ = head[9];
    rate_ = kRate;
    pre_skip_ = uint32_t(head[10] | head[11] << 8);
    const int gain = int16_t(uint16_t(head[16] | head[17] << 8));
    int streams = 1, coupled = channels_ - 1;
    uint8_t map[256] = {0, 1};
    if (head[18] == 0) {
      if (channels_ < 1 || channels_ > 2) return false;
    } else {
      if (channels_ < 1 || channels_ > 16 || head.size() < 21u + size_t(channels_)) return false;
      streams = head[19];
      coupled = head[20];
      std::copy_n(head.data() + 21, channels_, map);
    }
    int error = 0;
    decoder_ = opus_multistream_decoder_create(kRate, channels_, streams, coupled, map, &error);
    if (!decoder_) return false;
    opus_multistream_decoder_ctl(decoder_, OPUS_SET_GAIN(gain));
    std::vector<uint8_t> tags;
    if (!NextPacket(tags)) return false;
    data_start_ = file_->Tell();  // the sound starts on a page of its own
    segment_ = segments_.size();
    pcm_.resize(size_t(kMaxPacket) * size_t(channels_));
    skip_ = pre_skip_;
    ReadLength();
    return true;
  }

  uint64_t Frames() override { return frames_; }

  size_t Read(float* out, size_t frames) override {
    size_t done = 0;
    frames = size_t(std::min<uint64_t>(frames, frames_ > at_ ? frames_ - at_ : 0));
    while (done < frames) {
      if (pcm_at_ >= pcm_count_ && !Decode()) break;
      const size_t n = std::min(frames - done, pcm_count_ - pcm_at_);
      std::memcpy(out + done * size_t(channels_), pcm_.data() + pcm_at_ * size_t(channels_), n * size_t(channels_) * sizeof(float));
      pcm_at_ += n;
      done += n;
    }
    at_ += done;
    return done;
  }

  bool Seek(uint64_t frame) override {
    Index();
    // From the last page whose sound ends 80 ms before it (the decoder settles in that), the next one beginning with a
    // packet of its own.
    const uint64_t to = frame + pre_skip_, from = to > kSettle ? to - kSettle : 0;
    int64_t offset = data_start_;
    uint64_t base = 0;
    for (size_t i = 0; i + 1 < pages_.size(); ++i) {
      if (pages_[i].samples > from) break;
      if (!pages_[i + 1].continued) offset = pages_[i + 1].offset, base = pages_[i].samples;
    }
    if (file_->Seek(offset, SEEK_SET) != 0) return false;
    segments_.clear();
    segment_ = 0;
    body_.clear();
    opus_multistream_decoder_ctl(decoder_, OPUS_RESET_STATE);
    pcm_at_ = pcm_count_ = 0;
    skip_ = to - base;
    at_ = frame;
    return true;
  }

 private:
  static constexpr uint32_t kRate = 48000;
  static constexpr int kMaxPacket = 5760;       // 120 ms
  static constexpr uint64_t kSettle = 3840;     // 80 ms

  struct Page {
    int64_t offset = 0;
    uint64_t samples = 0;    // of every packet that ends in it or before it
    bool continued = false;  // it begins with the rest of a packet
  };

  static uint64_t Le(const uint8_t* p, int n) {
    uint64_t v = 0;
    for (int i = n; i-- > 0;) v = v << 8 | p[i];
    return v;
  }

  // A page's head at the file's place: its segments' sizes too. False at the end or for anything else.
  bool PageHead(Page& page, uint32_t& serial, std::vector<uint8_t>& sizes) {
    page.offset = file_->Tell();
    uint8_t h[27];
    if (file_->Read(h, sizeof h) != sizeof h || std::memcmp(h, "OggS", 4) != 0) return false;
    page.continued = h[5] & 1;
    serial = uint32_t(Le(h + 14, 4));
    sizes.resize(h[26]);
    return file_->Read(sizes.data(), sizes.size()) == sizes.size();
  }

  // False at the end, with no segment left.
  bool NextPage() {
    segments_.clear();
    segment_ = 0;
    std::vector<uint8_t> sizes;
    for (;;) {
      Page page;
      uint32_t serial = 0;
      if (!PageHead(page, serial, sizes)) return false;
      size_t size = 0;
      for (uint8_t s : sizes) size += s;
      if (!have_serial_) {
        have_serial_ = true;
        serial_ = serial;
      }
      if (serial != serial_) {
        file_->Seek(int64_t(size), SEEK_CUR);
        continue;
      }
      body_.resize(size);
      if (file_->Read(body_.data(), size) != size) return false;
      segments_ = std::move(sizes);
      body_at_ = 0;
      continued_ = page.continued;
      return true;
    }
  }

  bool NextPacket(std::vector<uint8_t>& packet) {
    packet.clear();
    bool open = false;  // the packet goes on in the next page
    for (;;) {
      while (segment_ >= segments_.size()) {
        if (!NextPage()) return false;
        if (continued_ && !open) {
          // The rest of a packet whose start was not read.
          while (segment_ < segments_.size()) {
            const uint8_t s = segments_[segment_++];
            body_at_ += s;
            if (s < 255) break;
          }
        } else if (!continued_ && open) {
          packet.clear();
        }
      }
      const uint8_t s = segments_[segment_++];
      packet.insert(packet.end(), body_.begin() + std::ptrdiff_t(body_at_), body_.begin() + std::ptrdiff_t(body_at_ + s));
      body_at_ += s;
      if (s < 255) return true;
      if (packet.size() > 1u << 20) return false;
      open = true;
    }
  }

  // The next packet's sound that is not skipped.
  bool Decode() {
    for (;;) {
      if (!NextPacket(packet_)) return false;
      if (packet_.empty()) continue;
      int got = opus_multistream_decode_float(decoder_, packet_.data(), opus_int32(packet_.size()), pcm_.data(), kMaxPacket, 0);
      if (got < 0) {
        got = opus_packet_get_nb_samples(packet_.data(), opus_int32(packet_.size()), kRate);
        if (got <= 0 || got > kMaxPacket) continue;
        std::fill(pcm_.begin(), pcm_.end(), 0.0f);
      }
      pcm_count_ = size_t(got);
      pcm_at_ = size_t(std::min<uint64_t>(skip_, pcm_count_));
      skip_ -= pcm_at_;
      if (pcm_at_ < pcm_count_) return true;
    }
  }

  // The length: the last page's count of samples.
  void ReadLength() {
    const int64_t back = file_->Tell();
    const int64_t size = int64_t(file_->size());
    for (int64_t window = 65536;; window *= 4) {
      const int64_t start = std::max<int64_t>(data_start_, size - window);
      std::vector<uint8_t> tail(size_t(std::max<int64_t>(size - start, 0)));
      file_->Seek(start, SEEK_SET);
      tail.resize(file_->Read(tail.data(), tail.size()));
      for (size_t i = tail.size() >= 27 ? tail.size() - 26 : 0; i-- > 0;) {
        if (std::memcmp(&tail[i], "OggS", 4) != 0 || Le(&tail[i + 14], 4) != serial_) continue;
        const int64_t granule = int64_t(Le(&tail[i + 6], 8));
        if (granule < 0) continue;
        frames_ = uint64_t(granule) > pre_skip_ ? uint64_t(granule) - pre_skip_ : 0;
        file_->Seek(back, SEEK_SET);
        return;
      }
      if (start <= data_start_) break;
    }
    file_->Seek(back, SEEK_SET);
  }

  // Every page of the sound, read once. The samples up to each page's end are counted from its packets: the count the
  // page itself gives is wrong in some encoders' files.
  void Index() {
    if (!pages_.empty()) return;
    file_->Seek(data_start_, SEEK_SET);
    std::vector<uint8_t> sizes;
    uint64_t samples = 0;
    uint8_t start[2] = {};  // the packet's first bytes, which say how long it lasts
    size_t length = 0;      // and how much of it there has been
    for (;;) {
      Page page;
      uint32_t serial = 0;
      if (!PageHead(page, serial, sizes)) break;
      if (serial != serial_) {
        int64_t size = 0;
        for (uint8_t s : sizes) size += s;
        file_->Seek(size, SEEK_CUR);
        continue;
      }
      if (!page.continued) length = 0;
      for (uint8_t s : sizes) {
        const size_t want = length < 2 ? std::min<size_t>(2 - length, s) : 0;
        if (want && file_->Read(start + length, want) != want) break;
        file_->Seek(int64_t(s - want), SEEK_CUR);
        length += s;
        if (s == 255) continue;
        if (length) {
          const int n = opus_packet_get_nb_samples(start, opus_int32(std::min<size_t>(length, 2)), kRate);
          if (n > 0) samples += uint64_t(n);
        }
        length = 0;
      }
      page.samples = samples;
      pages_.push_back(page);
    }
  }

  std::unique_ptr<SpanFile> file_;
  OpusMSDecoder* decoder_ = nullptr;
  bool have_serial_ = false, continued_ = false;
  uint32_t serial_ = 0, pre_skip_ = 0;
  int64_t data_start_ = 0;
  uint64_t frames_ = 0, at_ = 0, skip_ = 0;
  std::vector<uint8_t> segments_, body_, packet_;  // the page's
  size_t segment_ = 0, body_at_ = 0;
  std::vector<float> pcm_;  // the packet's
  size_t pcm_at_ = 0, pcm_count_ = 0;
  std::vector<Page> pages_;
};

// --- MP3 -----------------------------------------------------------------------------------------------------------------

class Mp3Audio final : public AudioFile {
 public:
  explicit Mp3Audio(std::unique_ptr<SpanFile> file) : file_(std::move(file)) {}
  ~Mp3Audio() override {
    if (open_) drmp3_uninit(&mp3_);
  }
  bool Start() {
    open_ = drmp3_init(
        &mp3_, [](void* self, void* out, size_t n) { return File(self).Read(out, n); },
        [](void* self, int offset, drmp3_seek_origin from) -> drmp3_bool32 {
          return File(self).Seek(offset, from == DRMP3_SEEK_SET ? SEEK_SET : from == DRMP3_SEEK_CUR ? SEEK_CUR : SEEK_END) == 0;
        },
        [](void* self, drmp3_int64* at) -> drmp3_bool32 {
          *at = File(self).Tell();
          return 1;
        },
        nullptr, this, nullptr);
    rate_ = open_ ? mp3_.sampleRate : 0;
    channels_ = open_ ? int(mp3_.channels) : 0;
    return open_ && rate_ && channels_;
  }
  uint64_t Frames() override { return drmp3_get_pcm_frame_count(&mp3_); }
  size_t Read(float* out, size_t frames) override { return size_t(drmp3_read_pcm_frames_f32(&mp3_, frames, out)); }
  bool Seek(uint64_t frame) override {
    if (points_.empty()) {
      points_.resize(256);
      drmp3_uint32 count = drmp3_uint32(points_.size());
      if (drmp3_calculate_seek_points(&mp3_, &count, points_.data())) {
        points_.resize(std::max<size_t>(count, 1));
        if (count) drmp3_bind_seek_table(&mp3_, count, points_.data());
      }
    }
    return drmp3_seek_to_pcm_frame(&mp3_, frame);
  }

 private:
  static SpanFile& File(void* self) { return *static_cast<Mp3Audio*>(self)->file_; }
  std::unique_ptr<SpanFile> file_;
  drmp3 mp3_{};
  bool open_ = false;
  std::vector<drmp3_seek_point> points_;
};

// --- WAV -----------------------------------------------------------------------------------------------------------------

class WavAudio final : public AudioFile {
 public:
  explicit WavAudio(std::unique_ptr<SpanFile> file) : file_(std::move(file)) {}
  ~WavAudio() override {
    if (open_) drwav_uninit(&wav_);
  }
  bool Start() {
    open_ = drwav_init(
        &wav_, [](void* self, void* out, size_t n) { return File(self).Read(out, n); },
        [](void* self, int offset, drwav_seek_origin from) -> drwav_bool32 {
          return File(self).Seek(offset, from == DRWAV_SEEK_SET ? SEEK_SET : from == DRWAV_SEEK_CUR ? SEEK_CUR : SEEK_END) == 0;
        },
        [](void* self, drwav_int64* at) -> drwav_bool32 {
          *at = File(self).Tell();
          return 1;
        },
        this, nullptr);
    rate_ = open_ ? wav_.sampleRate : 0;
    channels_ = open_ ? int(wav_.channels) : 0;
    return open_ && rate_ && channels_ > 0 && channels_ <= 16;
  }
  uint64_t Frames() override { return wav_.totalPCMFrameCount; }
  size_t Read(float* out, size_t frames) override { return size_t(drwav_read_pcm_frames_f32(&wav_, frames, out)); }
  bool Seek(uint64_t frame) override { return drwav_seek_to_pcm_frame(&wav_, frame); }

 private:
  static SpanFile& File(void* self) { return *static_cast<WavAudio*>(self)->file_; }
  std::unique_ptr<SpanFile> file_;
  drwav wav_{};
  bool open_ = false;
};

template <typename T>
std::unique_ptr<AudioFile> Started(std::unique_ptr<SpanFile> file) {
  auto audio = std::make_unique<T>(std::move(file));
  return audio->Start() ? std::move(audio) : nullptr;
}

}  // namespace

std::unique_ptr<AudioFile> AudioFile::Open(const FileSpan& span) {
  std::unique_ptr<SpanFile> file = SpanFile::Open(span);
  if (!file) return nullptr;
  std::array<uint8_t, 512> head{};
  const size_t n = file->Read(head.data(), head.size());
  file->Seek(0, SEEK_SET);
  if (n >= 36 && std::memcmp(head.data(), "OggS", 4) == 0) {
    const size_t first = 27u + head[26];
    if (first + 8 <= n && std::memcmp(&head[first], "OpusHead", 8) == 0) return Started<OpusAudio>(std::move(file));
    stb_vorbis* v = OpenVorbis(std::move(file));
    return v ? std::make_unique<VorbisAudio>(v) : nullptr;
  }
  if (n >= 12 && std::memcmp(head.data(), "RIFF", 4) == 0 && std::memcmp(&head[8], "WAVE", 4) == 0) {
    return Started<WavAudio>(std::move(file));
  }
  return n >= 4 ? Started<Mp3Audio>(std::move(file)) : nullptr;
}

size_t AudioFile::ReadStereo(float* out, size_t frames) {
  if (channels_ == 2) return Read(out, frames);
  all_.resize(frames * size_t(channels_));
  const size_t got = Read(all_.data(), frames);
  for (size_t f = 0; f < got; ++f) {
    const float* in = &all_[f * size_t(channels_)];
    float left = in[0], right = in[0];
    if (channels_ == 3 || channels_ >= 5) {  // left, center, right, then the back's pairs
      left = in[0] + in[1] * 0.7071f;
      right = in[2] + in[1] * 0.7071f;
      for (int c = 3; c + 1 < channels_; c += 2) left += in[c] * 0.7071f, right += in[c + 1] * 0.7071f;
    } else if (channels_ == 4) {
      left = in[0] + in[2] * 0.7071f;
      right = in[1] + in[3] * 0.7071f;
    }
    out[f * 2] = left;
    out[f * 2 + 1] = right;
  }
  return got;
}

}  // namespace launcher
