#include "loudness.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <string>

namespace launcher::loudness {

namespace {

// BS.1770-4's K-weighting, its two stages derived for any rate (the 48 kHz coefficients of the standard come back
// from these to the eighth decimal).
void KWeighting(uint32_t rate, double out_shelf[5], double out_high_pass[5]) {
  const double pi = std::numbers::pi;
  {
    const double f0 = 1681.974450955533, gain_db = 3.999843853973347, q = 0.7071752369554196;
    const double k = std::tan(pi * f0 / rate);
    const double vh = std::pow(10.0, gain_db / 20.0);
    const double vb = std::pow(vh, 0.4996667741545416);
    const double a0 = 1.0 + k / q + k * k;
    out_shelf[0] = (vh + vb * k / q + k * k) / a0;
    out_shelf[1] = 2.0 * (k * k - vh) / a0;
    out_shelf[2] = (vh - vb * k / q + k * k) / a0;
    out_shelf[3] = 2.0 * (k * k - 1.0) / a0;
    out_shelf[4] = (1.0 - k / q + k * k) / a0;
  }
  {
    const double f0 = 38.13547087602444, q = 0.5003270373238773;
    const double k = std::tan(pi * f0 / rate);
    const double a0 = 1.0 + k / q + k * k;
    out_high_pass[0] = 1.0;
    out_high_pass[1] = -2.0;
    out_high_pass[2] = 1.0;
    out_high_pass[3] = 2.0 * (k * k - 1.0) / a0;
    out_high_pass[4] = (1.0 - k / q + k * k) / a0;
  }
}

// The true peak's 4x interpolation: a 48-tap low-pass FIR (a windowed sinc cut at the original Nyquist), 4 phases of
// 12 taps, each phase normalized to unity gain.
constexpr int kPhases = 4;
constexpr int kTaps = 12;

const std::array<std::array<float, kTaps>, kPhases>& Interpolator() {
  static const auto table = [] {
    std::array<std::array<float, kTaps>, kPhases> t{};
    const int n = kPhases * kTaps;
    const double center = (n - 1) / 2.0;
    for (int p = 0; p < kPhases; ++p) {
      double sum = 0;
      for (int k = 0; k < kTaps; ++k) {
        const int i = k * kPhases + p;
        const double x = (i - center) / kPhases;
        const double sinc = x == 0 ? 1.0 : std::sin(std::numbers::pi * x) / (std::numbers::pi * x);
        const double w = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * (i + 0.5) / n);  // Hann
        t[p][k] = float(sinc * w);
        sum += sinc * w;
      }
      for (int k = 0; k < kTaps; ++k) t[p][k] = float(t[p][k] / sum);
    }
    return t;
  }();
  return table;
}

// The highest absolute value among the 4 interpolated points of the newest sample, history[pos] being the newest
// and the older ones before it (a ring of kTaps).
double InterpolatedPeak(const std::vector<float>& history, size_t newest) {
  const auto& table = Interpolator();
  double peak = 0;
  for (int p = 0; p < kPhases; ++p) {
    double y = 0;
    for (int k = 0; k < kTaps; ++k) y += history[(newest + kTaps - size_t(k)) % kTaps] * table[size_t(p)][size_t(k)];
    peak = std::max(peak, std::abs(y));
  }
  return peak;
}

double ToDb(double linear) { return linear > 0 ? 20.0 * std::log10(linear) : Meter::kSilence; }

}  // namespace

Meter::Meter(uint32_t rate, uint32_t channels) : rate_(rate ? rate : 48000), channels_(channels ? channels : 1) {
  double shelf[5], hp[5];
  KWeighting(rate_, shelf, hp);
  for (int c = 0; c < 2; ++c) {
    shelf_[c] = {shelf[0], shelf[1], shelf[2], shelf[3], shelf[4]};
    high_pass_[c] = {hp[0], hp[1], hp[2], hp[3], hp[4]};
    history_[c].assign(kTaps, 0.0f);
  }
  quarter_length_ = std::max<uint32_t>(1, rate_ / 10);
  step_length_ = std::max<uint32_t>(1, rate_ * kEnvelopeStepMs / 1000);
}

void Meter::Sample(const float* frame) {
  const uint32_t used = std::min<uint32_t>(channels_, 2);
  double sum = 0;
  history_pos_ = (history_pos_ + 1) % kTaps;
  for (uint32_t c = 0; c < used; ++c) {
    const double x = frame[c];
    const double y = high_pass_[c].Run(shelf_[c].Run(x));
    sum += y * y;
    history_[c][history_pos_] = frame[c];
    step_peak_ = std::max(step_peak_, float(InterpolatedPeak(history_[c], history_pos_)));
  }
  if (++step_done_ == step_length_) {
    peak_ = std::max(peak_, double(step_peak_));
    step_peaks_.push_back(step_peak_);
    step_peak_ = 0;
    step_done_ = 0;
  }
  quarter_sum_ += sum;
  if (++quarter_done_ == quarter_length_) {
    quarters_.push_back(quarter_sum_ / quarter_length_);
    quarter_sum_ = 0;
    quarter_done_ = 0;
  }
}

void Meter::Add(const float* samples, size_t frames) {
  for (size_t i = 0; i < frames; ++i) Sample(samples + i * channels_);
  frames_ += frames;
}

double Meter::Integrated() const {
  // 400 ms blocks every 100 ms: four quarters each.
  if (quarters_.size() < 4) return kSilence;
  std::vector<double> blocks;
  blocks.reserve(quarters_.size() - 3);
  for (size_t i = 3; i < quarters_.size(); ++i) {
    blocks.push_back((quarters_[i - 3] + quarters_[i - 2] + quarters_[i - 1] + quarters_[i]) / 4.0);
  }
  auto lufs = [](double z) { return -0.691 + 10.0 * std::log10(z); };
  const double absolute = std::pow(10.0, (-70.0 + 0.691) / 10.0);
  double sum = 0;
  size_t count = 0;
  for (double z : blocks) {
    if (z > absolute) sum += z, ++count;
  }
  if (!count) return kSilence;
  const double relative = std::pow(10.0, (lufs(sum / count) - 10.0 + 0.691) / 10.0);
  sum = 0;
  count = 0;
  for (double z : blocks) {
    if (z > absolute && z > relative) sum += z, ++count;
  }
  return count ? lufs(sum / count) : kSilence;
}

std::vector<float> Meter::StepPeaks() const {
  std::vector<float> out = step_peaks_;
  if (step_done_) out.push_back(step_peak_);
  return out;
}

double Meter::TruePeak() const { return ToDb(std::max(peak_, double(step_peak_))); }

double StemWeightDb(std::string_view stem) {
  if (stem == "crowd" || stem == "preview") return -std::numeric_limits<double>::infinity();
  if (stem == "guitar") return 0.7;
  if (stem == "bass" || stem == "rhythm") return 6.0;
  if (stem.starts_with("drums")) return 2.0;
  if (stem.starts_with("vocals")) return 1.5;
  return 0.0;  // song, keys: the band's track
}

double GainFor(double integrated_lufs) {
  if (integrated_lufs <= Meter::kSilence) return 0.0;
  return std::clamp(kTargetLufs - integrated_lufs, kMinGainDb, kMaxGainDb);
}

std::vector<uint8_t> LimiterEnvelope(const std::vector<float>& step_peaks, double gain_db, double ceiling_dbtp,
                                     double release_ms) {
  const size_t n = step_peaks.size();
  const double gain = std::pow(10.0, gain_db / 20.0);
  const double ceiling = std::pow(10.0, ceiling_dbtp / 20.0);
  // The reduction each step needs on its own, in dB.
  std::vector<double> need(n, 0.0);
  bool any = false;
  for (size_t i = 0; i < n; ++i) {
    const double peak = step_peaks[i] * gain;
    if (peak > ceiling) {
      need[i] = 20.0 * std::log10(peak / ceiling);
      any = true;
    }
  }
  if (!any) return {};
  // The release: a reduction falls back exponentially in dB, to 1/e of itself in release_ms.
  const double keep = std::exp(-double(kEnvelopeStepMs) / release_ms);
  std::vector<double> held(n, 0.0);
  double current = 0;
  for (size_t i = 0; i < n; ++i) {
    current = std::max(need[i], current * keep);
    held[i] = current;
  }
  // The attack: one step ahead (the look-ahead), so a reduction is reached before its peak's step.
  std::vector<uint8_t> out(n, 0);
  for (size_t i = 0; i < n; ++i) {
    double r = held[i];
    if (i > 0) r = std::max(r, held[i - 1]);
    if (i + 1 < n) r = std::max(r, held[i + 1]);
    out[i] = uint8_t(std::min(255.0, std::ceil(r * 10.0)));
  }
  return out;
}

std::vector<float> EnvelopeGains(const std::vector<uint8_t>& envelope) {
  std::vector<float> out(envelope.size());
  for (size_t i = 0; i < envelope.size(); ++i) out[i] = float(std::pow(10.0, -envelope[i] / 200.0));
  return out;
}

float EnvelopeGain(const std::vector<float>& gains, uint32_t rate, uint64_t frame) {
  if (gains.empty() || !rate) return 1.0f;
  const double step = double(rate) * kEnvelopeStepMs / 1000.0;
  const double pos = double(frame) / step - 0.5;  // each value stands for its step's centre
  const size_t last = gains.size() - 1;
  if (pos <= 0) return gains[0];
  if (pos >= double(last)) return gains[last];
  const size_t i = size_t(pos);
  const float t = float(pos - double(i));
  return gains[i] * (1.0f - t) + gains[i + 1] * t;
}

std::string EnvelopeToText(const std::vector<uint8_t>& envelope) {
  std::string out;
  for (size_t i = 0; i < envelope.size();) {
    size_t j = i + 1;
    while (j < envelope.size() && envelope[j] == envelope[i]) ++j;
    if (!out.empty()) out += ',';
    if (j - i > 1) out += std::to_string(j - i) + 'x';
    out += std::to_string(envelope[i]);
    i = j;
  }
  return out;
}

std::vector<uint8_t> EnvelopeFromText(const std::string& text) {
  std::vector<uint8_t> out;
  const char* p = text.c_str();
  while (*p) {
    char* end = nullptr;
    unsigned long first = std::strtoul(p, &end, 10);
    if (end == p) break;
    unsigned long count = 1, value = first;
    if (*end == 'x') {
      count = first;
      p = end + 1;
      value = std::strtoul(p, &end, 10);
      if (end == p) break;
    }
    out.insert(out.end(), std::min<unsigned long>(count, 1u << 24), uint8_t(std::min<unsigned long>(value, 255)));
    p = *end == ',' ? end + 1 : end;
  }
  return out;
}

}  // namespace launcher::loudness
