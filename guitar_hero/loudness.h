// Loudness by ITU-R BS.1770-4 (EBU R128): the integrated loudness of a song in LUFS and its true peak, and the gain
// envelope of a peak limiter computed from the whole song beforehand. The launcher measures the player's own songs
// with it when it scans them (clonehero_import.cpp), and the game measures a song its library gives nothing for
// (GHWoRRecomp's src/clonehero_audio.cpp), so both reach the same gain.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace launcher::loudness {

// The integrated loudness and the true peak of a signal fed in pieces, in order. One or two channels (left and right
// weigh 1, as BS.1770 gives them); more than two: only the first two are read.
class Meter {
 public:
  Meter(uint32_t rate, uint32_t channels);

  // Interleaved samples, frames * channels of them, full scale 1.0.
  void Add(const float* samples, size_t frames);

  // The integrated loudness in LUFS (gated: -70 LUFS absolute, -10 LU relative); kSilence when nothing passes.
  double Integrated() const;
  // The true peak in dBTP (4x oversampled); kSilence for a silent signal.
  double TruePeak() const;
  // The frames fed so far.
  uint64_t frames() const { return frames_; }
  // The true peak (linear) of each kEnvelopeStepMs step (the last one partial), for LimiterEnvelope.
  std::vector<float> StepPeaks() const;

  static constexpr double kSilence = -200.0;

 private:
  struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;
    double Run(double x) {
      const double y = b0 * x + z1;
      z1 = b1 * x - a1 * y + z2;
      z2 = b2 * x - a2 * y;
      return y;
    }
  };
  void Sample(const float* frame);

  uint32_t rate_;
  uint32_t channels_;
  uint64_t frames_ = 0;
  Biquad shelf_[2];
  Biquad high_pass_[2];
  // The mean squares of the 100 ms quarters of the 400 ms blocks (blocks overlap by 75 %).
  uint32_t quarter_length_;
  uint32_t quarter_done_ = 0;
  double quarter_sum_ = 0;
  std::vector<double> quarters_;
  // The true peak's polyphase interpolation: the last taps of each channel.
  std::vector<float> history_[2];
  size_t history_pos_ = 0;
  double peak_ = 0;
  uint32_t step_length_;
  uint32_t step_done_ = 0;
  float step_peak_ = 0;
  std::vector<float> step_peaks_;
};

// The loudness the player's songs are brought to, as their files measure with StemWeightDb: WoR's disc songs play at
// -24.2 LUFS in the game's mix (the median of 16, Party Play; local_docs/155), and a song whose audio is all in its band
// track measures 12.55 dB above what the game then plays (The Call of Ktulu), so -24.19 + 12.55.
constexpr double kTargetLufs = -11.64;
// What the game adds to a Clone Hero stem's track against the band's ("song"): songaudioplayerpanningconfigurations
// (guitar 0.7 dB, bass 6, drums 2, vocals 1.5 with one instrument), so a song with its instruments apart sums them as
// loud as the game plays them. Checked on Atreyu - Ravenous (guitar, rhythm and three drum stems): its offset then
// 0.55 dB from Ktulu's. The crowd is left out (the game sets its level itself; a Clone Hero crowd.ogg measures some 25 LU
// under the song).
double StemWeightDb(std::string_view stem);  // a Clone Hero stem's name; -inf (none) for the crowd and the preview
// The gain a song gets: to kTargetLufs, from -30 to +12 dB (the limiter keeps the loud ones under the ceiling).
constexpr double kMinGainDb = -30.0;
constexpr double kMaxGainDb = 12.0;
double GainFor(double integrated_lufs);

// A peak limiter's gain, decided from the whole song: one value per step (kEnvelopeStepMs), the reduction in tenths
// of a dB (0 = none, 255 = 25.5 dB). Between two steps a reader interpolates linearly, and each step holds the most
// reduction its neighbours need, so no sample goes over the ceiling.
constexpr uint32_t kEnvelopeStepMs = 10;

// The envelope that keeps a song under ceiling_dbtp once gain_db is applied, from the meter's true peak per step, with
// a release of release_ms. Empty when no step goes over (the song needs no limiter).
std::vector<uint8_t> LimiterEnvelope(const std::vector<float>& step_peaks, double gain_db, double ceiling_dbtp = -1.0,
                                     double release_ms = 120.0);

// The envelope as linear gains, one per step (what a reader keeps).
std::vector<float> EnvelopeGains(const std::vector<uint8_t>& envelope);
// The gain (linear, 0..1) at a frame of the song: linear between the steps' centres (each step's gain is at most what
// its neighbours allow, so the line between two never lets a peak over). Empty: 1.
float EnvelopeGain(const std::vector<float>& gains, uint32_t rate, uint64_t frame);

// The text form a library line keeps it in (run lengths: "<count>x<value>,..." in steps), and back.
std::string EnvelopeToText(const std::vector<uint8_t>& envelope);
std::vector<uint8_t> EnvelopeFromText(const std::string& text);

}  // namespace launcher::loudness
