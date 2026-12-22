#include "drum_hits.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <cstdint>
#include <memory>
#include <numbers>

#include "audio_file.h"
#include "drum_ai.h"
#include "drum_classify.h"

// The same numbers on every machine: no fused multiply-add.
#pragma clang fp contract(off)

namespace launcher {
namespace {

constexpr int kSize = 4096;     // samples of a spectrum
constexpr int kHop = 1024;      // from one spectrum to the next
constexpr int kBins = 1024;     // of a spectrum, the lower half of its frequencies
constexpr int kAcross = 31;     // bins of the median across frequency
constexpr int kAlong = 17;      // spectra of the median across time
constexpr size_t kRead = 4096;  // frames read from a file at a time

using Column = std::array<float, kBins>;

// The song's files read together as two channels.
class Mix {
 public:
  bool Open(const std::vector<SongFile>& song, std::string& error) {
    for (const SongFile& file : song) {
      std::unique_ptr<AudioFile> audio = AudioFile::Open(file.span);
      if (!audio) {
        const std::u8string name = file.span.path.filename().u8string();
        error = std::string(name.begin(), name.end()) + " could not be read";
        return false;
      }
      if (!rate_) rate_ = audio->rate();
      if (audio->rate() != rate_) {
        error = "its audio files have different sample rates";
        return false;
      }
      files_.push_back({std::move(audio), &file.mix, false});
    }
    if (!rate_) error = "its audio is empty";
    return rate_ != 0;
  }

  uint32_t rate() const { return rate_; }

  // The next frames into `out` (two channels, `kRead` frames of room); 0 at the end of every file.
  size_t Read(float* out) {
    std::fill(out, out + kRead * 2, 0.0f);
    size_t most = 0;
    for (File& file : files_) {
      const size_t channels = size_t(file.audio->channels());
      size_t done = 0;
      while (!file.ended && done < kRead) {
        const bool plain = file.mix->empty();
        data_.resize((kRead - done) * (plain ? 2 : channels));
        const size_t got = plain ? file.audio->ReadStereo(data_.data(), kRead - done)
                                 : file.audio->Read(data_.data(), kRead - done);
        if (!got) {
          file.ended = true;
          break;
        }
        float* at = out + done * 2;
        if (plain) {
          for (size_t i = 0; i < got * 2; ++i) at[i] += data_[i];
        } else {
          for (const RockBandChannel& m : *file.mix) {
            if (size_t(m.channel) >= channels) continue;
            for (size_t i = 0; i < got; ++i) {
              const float x = data_[i * channels + size_t(m.channel)];
              at[i * 2] += x * m.left;
              at[i * 2 + 1] += x * m.right;
            }
          }
        }
        done += got;
      }
      most = std::max(most, done);
    }
    return most;
  }

 private:
  struct File {
    std::unique_ptr<AudioFile> audio;
    const std::vector<RockBandChannel>* mix;
    bool ended;
  };
  std::vector<File> files_;
  std::vector<float> data_;
  uint32_t rate_ = 0;
};

// The song's Hann-windowed spectra, starting with half a window of padding.
class Spectra {
 public:
  explicit Spectra(Mix& mix) : mix_(mix), read_(kRead * 2), samples_((kSize / 2) * 2, 0.0f), work_(kSize) {
    for (int i = 0; i < kSize; ++i) {
      window_[size_t(i)] = float(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / kSize));
    }
    for (int i = 0; i < kSize / 2; ++i) {
      const double a = -2.0 * std::numbers::pi * i / kSize;
      twiddles_[size_t(i)] = {float(std::cos(a)), float(std::sin(a))};
    }
    for (int i = 0; i < kSize; ++i) {
      int r = 0;
      for (int b = 0; b < 12; ++b) r |= ((i >> b) & 1) << (11 - b);
      reversed_[size_t(i)] = uint16_t(r);
    }
  }

  // The next spectrum; false after the last.
  bool Next(Column& out, Column* right = nullptr) {
    while (!ended_ && samples_.size() - start_ < size_t(kSize) * 2) {
      const size_t got = mix_.Read(read_.data());
      if (!got) {
        ended_ = true;
        samples_.resize(samples_.size() + size_t(kSize) * 2, 0.0f);
        break;
      }
      has_audio_ = true;
      for (size_t i = 0; i < got * 2; ++i) samples_.push_back(std::isfinite(read_[i]) ? read_[i] : 0.0f);
    }
    if (samples_.size() - start_ < size_t(kSize) * 2) return false;
    // Both channels in one transform: the left as the real part, the right as the imaginary one.
    const float* in = samples_.data() + start_;
    for (int i = 0; i < kSize; ++i) {
      work_[reversed_[size_t(i)]] = {in[i * 2] * window_[size_t(i)], in[i * 2 + 1] * window_[size_t(i)]};
    }
    Transform();
    for (int k = 0; k < kBins; ++k) {
      const std::complex<float> a = work_[size_t(k)], b = std::conj(work_[size_t((kSize - k) % kSize)]);
      const float left = std::abs(a + b), other = std::abs(a - b);
      if (right) {
        out[size_t(k)] = left * 0.5f;
        (*right)[size_t(k)] = other * 0.5f;
      } else {
        out[size_t(k)] = (left + other) * 0.25f;
      }
    }
    start_ += size_t(kHop) * 2;
    if (start_ >= size_t(1) << 18) {
      samples_.erase(samples_.begin(), samples_.begin() + std::ptrdiff_t(start_));
      start_ = 0;
    }
    return true;
  }

  bool has_audio() const { return has_audio_; }

 private:
  void Transform() {
    for (int half = 1; half < kSize; half *= 2) {
      const int step = kSize / 2 / half;
      for (int first = 0; first < kSize; first += half * 2) {
        for (int i = 0; i < half; ++i) {
          const std::complex<float> w = twiddles_[size_t(i * step)];
          std::complex<float>& low = work_[size_t(first + i)];
          std::complex<float>& high = work_[size_t(first + i + half)];
          const std::complex<float> t(w.real() * high.real() - w.imag() * high.imag(),
                                      w.real() * high.imag() + w.imag() * high.real());
          high = low - t;
          low += t;
        }
      }
    }
  }

  Mix& mix_;
  std::vector<float> read_, samples_;
  size_t start_ = 0;  // of the next spectrum in `samples_`
  bool ended_ = false, has_audio_ = false;
  std::vector<std::complex<float>> work_;
  std::array<float, kSize> window_;
  std::array<std::complex<float>, kSize / 2> twiddles_;
  std::array<uint16_t, kSize> reversed_;
};

// A sorted window of `n` values with `old`, one of them, taken out and `in` put in.
void Replace(float* sorted, int n, float old, float in) {
  int i = 0;
  while (i < n - 1 && sorted[i] != old) ++i;
  if (in > old) {
    for (; i + 1 < n && sorted[i + 1] < in; ++i) sorted[i] = sorted[i + 1];
  } else {
    for (; i > 0 && sorted[i - 1] > in; --i) sorted[i] = sorted[i - 1];
  }
  sorted[i] = in;
}

// An index past either end of `n` values, mirrored back into them (scipy's "reflect": c b a | a b c | c b a).
ptrdiff_t Mirror(ptrdiff_t i, ptrdiff_t n) {
  const ptrdiff_t period = n * 2;
  i %= period;
  if (i < 0) i += period;
  return i < n ? i : period - 1 - i;
}

// The percentile of values in order, between the two nearest ones (numpy's).
template <class T>
T Percentile(std::vector<T> values, double percent) {
  if (values.empty()) return 0;
  const double at = percent / 100.0 * double(values.size() - 1);
  const size_t first = size_t(at);
  std::nth_element(values.begin(), values.begin() + std::ptrdiff_t(first), values.end());
  const T low = values[first];
  if (first + 1 >= values.size()) return low;
  const T high = *std::min_element(values.begin() + std::ptrdiff_t(first) + 1, values.end());
  return T(double(low) + (double(high) - double(low)) * (at - double(first)));
}

// The kept bins of every spectrum, in blocks of one size: a long song's are not moved as it grows.
class Kept {
 public:
  explicit Kept(int width) : width_(size_t(width)) {}
  uint16_t* Add() {
    if (count_ % kBlock == 0) blocks_.emplace_back(new uint16_t[kBlock * width_]);
    return At(ptrdiff_t(count_++));
  }
  uint16_t* At(ptrdiff_t spectrum) {
    return blocks_[size_t(spectrum) / kBlock].get() + (size_t(spectrum) % kBlock) * width_;
  }

 private:
  static constexpr size_t kBlock = 512;  // spectra
  std::vector<std::unique_ptr<uint16_t[]>> blocks_;
  size_t width_, count_ = 0;
};

// A magnitude of the percussive part in two bytes: its float's upper bits, to one part in five hundred.
uint16_t Code(float x) { return uint16_t((std::bit_cast<uint32_t>(x) + 0x4000u) >> 15); }
float Value(uint32_t code) { return std::bit_cast<float>(code << 15); }

}  // namespace

std::optional<std::vector<std::pair<double, DrumPiece>>> HearDrums(const std::vector<SongFile>& audio,
                                                                   const std::atomic<bool>* cancel,
                                                                   std::string& error, DrumAi* ai, int sample_seconds) {
  Mix mix;
  if (!mix.Open(audio, error)) return std::nullopt;
  const double hz = double(mix.rate()) / kSize;  // of a bin
  auto bin = [&](double frequency) { return std::min(int(frequency / hz), kBins); };
  const int first = bin(40), end = std::max(first + 1, bin(10500));
  const int width = std::max(end - first, 0);
  if (first >= kBins || width <= 0) {
    error = "its sample rate is too low";
    return std::nullopt;
  }

  // Keep two bytes per onset bin and calculate the three bands at full precision.
  static_assert(kBins == DrumAi::kBins);
  Kept codes(width);
  std::vector<float> low, body, snap;
  DrumBands drum_bands;  // for the classifier of the AI's drums

  Spectra spectra(mix);
  size_t spectra_read = 0;
  const size_t limit = sample_seconds > 0 ? size_t(sample_seconds) * mix.rate() / kHop : SIZE_MAX;
  auto next = [&](Column& left, Column* right = nullptr) {
    return spectra_read++ < limit && spectra.Next(left, right);
  };
  auto keep = [&](const Column& magnitudes) {
    uint16_t* kept = codes.Add();
    for (int b = first; b < end; ++b) kept[b - first] = Code(magnitudes[size_t(b)]);
    auto energy = [&](double from, double to) {
      float sum = 0;
      for (int b = bin(from), last = bin(to); b < last; ++b) sum += magnitudes[size_t(b)] * magnitudes[size_t(b)];
      return std::sqrt(sum);
    };
    low.push_back(energy(35, 110));
    body.push_back(energy(160, 420));
    snap.push_back(energy(1200, 5000));
    if (ai) {
      for (int b = 0; b < kDrumBandCount; ++b) {
        int from = 0, to = 0;
        DrumBandBins(b, int(mix.rate()), end, from, to);
        float sum = 0;
        for (int k = from; k < to; ++k) sum += magnitudes[size_t(k)] * magnitudes[size_t(k)];
        drum_bands.band[b].push_back(std::sqrt(sum));
      }
    }
  };
  if (ai) {
    // Channels are laid out separately, with zero padding in the final block just like the prototype.
    constexpr size_t kChannel = DrumAi::kFrames * kBins;
    std::vector<float> input(DrumAi::kSamples), output(DrumAi::kSamples);
    Column left, right, separated;
    for (;;) {
      if (cancel && cancel->load()) return std::nullopt;
      size_t frames = 0;
      for (; frames < DrumAi::kFrames && next(left, &right); ++frames) {
        std::copy(left.begin(), left.end(), input.begin() + frames * kBins);
        std::copy(right.begin(), right.end(), input.begin() + kChannel + frames * kBins);
      }
      if (!frames || !spectra.has_audio()) break;
      if (frames < DrumAi::kFrames) {
        std::fill(input.begin() + frames * kBins, input.begin() + kChannel, 0.0f);
        std::fill(input.begin() + kChannel + frames * kBins, input.end(), 0.0f);
      }
      if (!ai->Separate(std::span<const float, DrumAi::kSamples>(input),
                        std::span<float, DrumAi::kSamples>(output), cancel, error)) return std::nullopt;
      for (size_t i = 0; i < frames; ++i) {
        for (int b = 0; b < kBins; ++b) {
          const size_t at = i * kBins + size_t(b);
          const float x = (output[at] + output[kChannel + at]) * 0.5f;
          separated[size_t(b)] = std::isfinite(x) ? std::max(x, 0.0f) : 0.0f;
        }
        keep(separated);
      }
      if (frames < DrumAi::kFrames) break;
    }
  } else {
    constexpr size_t kRing = 32;
    std::vector<Column> columns(kRing);
    ptrdiff_t decoded = 0;
    bool ended = false;
    auto need = [&](ptrdiff_t i) {
      while (!ended && decoded <= i) {
        if (next(columns[size_t(decoded) % kRing])) {
          ++decoded;
        } else {
          ended = true;
        }
      }
    };
    // The spectrum at `i`, the song's ends mirrored.
    auto column = [&](ptrdiff_t i) -> const Column& {
      if (ended) {
        i = Mirror(i, decoded);
      } else if (i < 0) {
        i = -i - 1;
      }
      return columns[size_t(i) % kRing];
    };

    // The median across time is where what holds a pitch stays: each bin's window, kept sorted.
    std::vector<std::array<float, kAlong>> along(kBins);
    need(kAlong / 2);
    if (!decoded) {
      error = "its audio is empty";
      return std::nullopt;
    }
    for (int k = 0; k < kAlong; ++k) {
      const Column& c = column(k - kAlong / 2);
      for (int b = 0; b < kBins; ++b) along[size_t(b)][size_t(k)] = c[size_t(b)];
    }
    for (auto& window : along) std::sort(window.begin(), window.end());

    Column percussive;
    for (ptrdiff_t j = 0;; ++j) {
      need(j);
      if (ended && j >= decoded) break;
      if ((j & 255) == 0 && cancel && cancel->load()) return std::nullopt;
      const Column& now = column(j);
      // The median across frequency is what a drum's hit adds: it sounds in every bin at once.
      std::array<float, kAcross> across;
      for (int k = 0; k < kAcross; ++k) across[size_t(k)] = now[size_t(Mirror(k - kAcross / 2, kBins))];
      std::sort(across.begin(), across.end());
      for (int b = 0; b < kBins; ++b) {
        const float p = across[kAcross / 2], h = along[size_t(b)][kAlong / 2];
        percussive[size_t(b)] = now[size_t(b)] * (p * p / (p * p + h * h + 1e-9f));
        Replace(across.data(), kAcross, now[size_t(Mirror(b - kAcross / 2, kBins))],
                now[size_t(Mirror(b + kAcross / 2 + 1, kBins))]);
      }
      keep(percussive);
      need(j + kAlong / 2 + 1);
      const Column& leaves = column(j - kAlong / 2);
      const Column& comes = column(j + kAlong / 2 + 1);
      for (int b = 0; b < kBins; ++b) {
        Replace(along[size_t(b)].data(), kAlong, leaves[size_t(b)], comes[size_t(b)]);
      }
    }
  }
  if (!spectra.has_audio() || low.empty()) {
    error = "its audio is empty";
    return std::nullopt;
  }

  const ptrdiff_t frames = ptrdiff_t(low.size());
  // The level all but the loudest hundredth of the magnitudes are under.
  float level = 0;
  {
    std::vector<uint64_t> counts(65536);
    for (ptrdiff_t j = 0; j < frames; ++j) {
      const uint16_t* kept = codes.At(j);
      for (int b = 0; b < width; ++b) ++counts[kept[b]];
    }
    const uint64_t total = uint64_t(frames) * uint64_t(width);
    const double at = 0.99 * double(total - 1);
    const uint64_t index = uint64_t(at);
    auto value_at = [&](uint64_t i) {
      uint64_t seen = 0;
      for (uint32_t c = 0; c < 65536; ++c) {
        seen += counts[c];
        if (seen > i) return Value(c);
      }
      return 0.0f;
    };
    const float a = value_at(index), b = value_at(std::min<uint64_t>(index + 1, total - 1));
    level = float(double(a) + (double(b) - double(a)) * (at - double(index)));
  }
  if (ai) {
    // The drums Spleeter separated: each piece told by a model trained on songs with real drum charts (drum_classify.cpp).
    const auto voices = ClassifyDrums(drum_bands, [&](ptrdiff_t j) { return codes.At(j); }, first, width,
                                      int(mix.rate()), level);
    std::vector<std::pair<double, DrumPiece>> heard;
    heard.reserve(voices.size());
    for (const auto& [spectrum, voice] : voices) {
      // To a hundredth, as the record keeps it: heard now or read back, the same number.
      const double ms = std::round(double(spectrum) * kHop / mix.rate() * 100000.0) / 100.0;
      DrumPiece piece = DrumPiece::kKick;
      switch (voice) {
        case DrumVoice::kKick: piece = DrumPiece::kKick; break;
        case DrumVoice::kSnare: piece = DrumPiece::kSnare; break;
        case DrumVoice::kHat: piece = DrumPiece::kHat; break;
        case DrumVoice::kRide: piece = DrumPiece::kRide; break;
        case DrumVoice::kCrash: piece = DrumPiece::kCrash; break;
        case DrumVoice::kTomHigh: piece = DrumPiece::kTom1; break;
        case DrumVoice::kTomMid: piece = DrumPiece::kTom2; break;
        case DrumVoice::kTomLow: piece = DrumPiece::kFloorTom; break;
      }
      heard.emplace_back(ms, piece);
    }
    return heard;
  }
  // How much the spectrum rose from the one before, on a logarithmic scale.
  std::vector<double> flux(size_t(frames), 0.0);
  {
    std::vector<float> loud(65536);
    for (uint32_t c = 0; c < 65536; ++c) loud[c] = std::log1p(20.0f * Value(c) / (level + 1e-6f));
    for (ptrdiff_t j = 1; j < frames; ++j) {
      const uint16_t* now = codes.At(j);
      const uint16_t* before = codes.At(j - 1);
      float sum = 0;
      for (int b = 0; b < width; ++b) sum += std::max(loud[now[b]] - loud[before[b]], 0.0f);
      flux[size_t(j)] = double(sum) / width;
    }
  }
  // An onset: a peak of the rise, over its mean around there and a floor.
  const double floor = 0.06 * Percentile(flux, 99);
  std::vector<double> sums(size_t(frames) + 65, 0.0);
  for (ptrdiff_t k = 0; k < frames + 64; ++k) {
    sums[size_t(k) + 1] = sums[size_t(k)] + flux[size_t(Mirror(k - 32, frames))];
  }
  std::vector<ptrdiff_t> onsets;
  for (ptrdiff_t j = 4; j < frames - 2; ++j) {
    const double d = flux[size_t(j)];
    if (d < flux[size_t(j - 1)] || d < flux[size_t(j + 1)]) continue;
    if (d > (sums[size_t(j) + 64] - sums[size_t(j)]) / 64.0 * 1.6 + floor) onsets.push_back(j);
  }
  // At each, the most a band's energy rose within a spectrum of it, over its level two or three before.
  auto rose = [&](const std::vector<float>& band) {
    std::vector<float> at;
    at.reserve(onsets.size());
    for (ptrdiff_t j : onsets) {
      float most = 0;
      for (ptrdiff_t i = j - 1; i <= j + 1; ++i) {
        most = std::max(most, band[size_t(i)] - std::min(band[size_t(i - 2)], band[size_t(i - 3)]));
      }
      at.push_back(most);
    }
    return at;
  };
  const std::vector<float> kick = rose(low), middle = rose(body), high = rose(snap);
  std::vector<float> snare(onsets.size());
  for (size_t i = 0; i < onsets.size(); ++i) {
    snare[i] = std::sqrt(std::max(middle[i] - 0.35f * kick[i], 0.0f) * high[i]);
  }
  const float kick_from = 0.25f * (Percentile(kick, 95) + 1e-9f);
  const float snare_from = 0.33f * (Percentile(snare, 95) + 1e-9f);
  std::vector<std::pair<double, DrumPiece>> hits;
  for (size_t i = 0; i < onsets.size(); ++i) {
    // To a hundredth, as the record keeps it: heard now or read back, the same number.
    const double ms = std::round(double(onsets[i]) * kHop / mix.rate() * 100000.0) / 100.0;
    const bool k = kick[i] > kick_from, s = snare[i] > snare_from;
    if (k) hits.emplace_back(ms, DrumPiece::kKick);
    if (s) hits.emplace_back(ms, DrumPiece::kSnare);
    if (!k && !s) hits.emplace_back(ms, DrumPiece::kHat);
  }
  return hits;
}

}  // namespace launcher
