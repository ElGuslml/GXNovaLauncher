#include "drum_classify.h"

#include <algorithm>
#include <bit>
#include <cmath>

// The same numbers on every machine: no fused multiply-add.
#pragma clang fp contract(off)

namespace launcher {
namespace {

constexpr int kSize = 4096;  // samples of a spectrum
constexpr int kBins = 1024;
constexpr int kFeatures = 36;
constexpr int kTail = 26;  // spectra at the end the features cannot look past

#include "drum_model.inc"

struct Band {
  double from, to;
};
// low, body, mid, snap, hi, top, ping (Hz)
constexpr Band kBands[kDrumBandCount] = {{35, 110}, {160, 420}, {500, 1200}, {1200, 5000}, {5000, 11000}, {8000, 11000}, {2500, 4500}};
enum BandName { kLow, kBody, kMid, kSnap, kHi, kTop, kPing };
constexpr BandName kCandidateBands[] = {kLow, kBody, kSnap, kHi, kTop};

float Value(uint32_t code) { return std::bit_cast<float>(code << 15); }

ptrdiff_t Mirror(ptrdiff_t i, ptrdiff_t n) {
  const ptrdiff_t period = n * 2;
  i %= period;
  if (i < 0) i += period;
  return i < n ? i : period - 1 - i;
}

// The percentile between the two nearest values (numpy's).
template <class T>
double Percentile(std::vector<T> values, double percent) {
  if (values.empty()) return 0;
  const double at = percent / 100.0 * double(values.size() - 1);
  const size_t first = size_t(at);
  std::nth_element(values.begin(), values.begin() + std::ptrdiff_t(first), values.end());
  const double low = double(values[first]);
  if (first + 1 >= values.size()) return low;
  const double high = double(*std::min_element(values.begin() + std::ptrdiff_t(first) + 1, values.end()));
  return low + (high - low) * (at - double(first));
}

// The peaks of a rise: over their mean around there and a floor.
std::vector<ptrdiff_t> Peaks(const std::vector<double>& flux) {
  constexpr ptrdiff_t kWindow = 64;
  const ptrdiff_t n = ptrdiff_t(flux.size());
  const double floor = 0.06 * Percentile(flux, 99);
  std::vector<double> sums(size_t(n + kWindow) + 1, 0.0);
  for (ptrdiff_t k = 0; k < n + kWindow; ++k) sums[size_t(k) + 1] = sums[size_t(k)] + flux[size_t(Mirror(k - kWindow / 2, n))];
  std::vector<ptrdiff_t> out;
  for (ptrdiff_t j = 2; j < n - 2; ++j) {
    const double d = flux[size_t(j)];
    if (d < flux[size_t(j - 1)] || d < flux[size_t(j + 1)]) continue;
    if (d > (sums[size_t(j + kWindow)] - sums[size_t(j)]) / double(kWindow) * 1.3 + floor) out.push_back(j);
  }
  return out;
}

double Sigmoid(double x) { return 1.0 / (1.0 + std::exp(-x)); }

double Logistic(const float* x, const float* mean, const float* sd, const float* weight, float bias) {
  double sum = bias;
  for (int i = 0; i < kFeatures; ++i) sum += double((x[i] - mean[i]) / sd[i]) * double(weight[i]);
  return Sigmoid(sum);
}

}  // namespace

void DrumBandBins(int index, int rate, int end, int& from, int& to) {
  const double hz = double(rate) / kSize;
  auto bin = [&](double frequency) { return std::min(int(frequency / hz), kBins); };
  from = bin(kBands[index].from);
  to = std::min(bin(kBands[index].to), end);
}

std::vector<std::pair<ptrdiff_t, DrumVoice>> ClassifyDrums(const DrumBands& bands,
                                                           const std::function<const uint16_t*(ptrdiff_t)>& codes,
                                                           int first, int width, int rate, float level) {
  const ptrdiff_t n = ptrdiff_t(bands.band[0].size());
  std::vector<std::pair<ptrdiff_t, DrumVoice>> hits;
  if (n < kTail + 8 || width <= 0) return hits;
  const int end = first + width;

  // How loud each kept magnitude is, and each band's rise from one spectrum to the next.
  std::vector<float> loud(65536);
  for (uint32_t c = 0; c < 65536; ++c) loud[c] = std::log1p(20.0f * Value(c) / (level + 1e-6f));
  std::vector<double> flux[kDrumBandCount];
  std::vector<float> lg[kDrumBandCount];
  for (int b = 0; b < kDrumBandCount; ++b) {
    int from = 0, to = 0;
    DrumBandBins(b, rate, end, from, to);
    flux[b].assign(size_t(n), 0.0);
    from = std::max(from, first);  // a band cannot start below the kept bins
    if (to > from) {
      for (ptrdiff_t j = 1; j < n; ++j) {
        const uint16_t* now = codes(j);
        const uint16_t* before = codes(j - 1);
        float sum = 0;
        for (int k = from - first; k < to - first; ++k) sum += std::max(loud[now[k]] - loud[before[k]], 0.0f);
        flux[b][size_t(j)] = double(sum) / double(to - from);
      }
    }
    // The band's energy on a logarithmic scale against its own loud end.
    const double top = Percentile(bands.band[b], 99);
    lg[b].resize(size_t(n));
    for (ptrdiff_t j = 0; j < n; ++j) lg[b][size_t(j)] = std::log1p(20.0f * bands.band[b][size_t(j)] / float(top + 1e-9));
  }

  // The candidates: the onsets of five bands, one apart merged.
  std::vector<ptrdiff_t> all;
  for (BandName b : kCandidateBands) {
    const std::vector<ptrdiff_t> peaks = Peaks(flux[b]);
    all.insert(all.end(), peaks.begin(), peaks.end());
  }
  std::sort(all.begin(), all.end());
  all.erase(std::unique(all.begin(), all.end()), all.end());
  std::vector<ptrdiff_t> candidates;
  for (ptrdiff_t j : all) {
    if (!candidates.empty() && j - candidates.back() <= 1) continue;
    candidates.push_back(j);
  }

  const double hz = double(rate) / kSize;
  const int tom_from = int(55 / hz), tom_to = std::min(int(350 / hz), kBins);
  for (ptrdiff_t j : candidates) {
    if (j < 4 || j >= n - kTail) continue;
    float x[kFeatures];
    int f = 0;
    for (int b = 0; b < kDrumBandCount; ++b) {
      const std::vector<float>& l = lg[b];
      float rise = -1e30f;
      for (ptrdiff_t i = j - 1; i <= j + 1; ++i) {
        rise = std::max(rise, l[size_t(i)] - std::min(l[size_t(i - 2)], l[size_t(i - 3)]));
      }
      x[f++] = rise;
      x[f++] = float(std::max({flux[b][size_t(j - 1)], flux[b][size_t(j)], flux[b][size_t(j + 1)]}));
      x[f++] = l[size_t(j + 3)] - l[size_t(j)];
      x[f++] = l[size_t(j)];
    }
    for (BandName b : {kHi, kTop}) {
      const std::vector<float>& l = lg[b];
      for (ptrdiff_t ahead : {6, 11, 16, 24}) x[f++] = l[size_t(j + ahead)] - l[size_t(j)];
    }

    if (Logistic(x, kKMean, kKSd, kKWeight, kKBias) > double(kKThreshold)) hits.emplace_back(j, DrumVoice::kKick);
    if (Logistic(x, kSMean, kSSd, kSWeight, kSBias) > double(kSThreshold)) hits.emplace_back(j, DrumVoice::kSnare);
    if (Logistic(x, kTMean, kTSd, kTWeight, kTBias) > double(kTThreshold)) {
      // Which tom: by where its energy sits among the low frequencies.
      double weight = 0, moment = 0;
      for (ptrdiff_t i = j; i < j + 3; ++i) {
        const uint16_t* kept = codes(i);
        for (int k = tom_from; k < tom_to; ++k) {
          const double v = Value(kept[k - first]);
          weight += v * v;
          moment += double(k) * v * v;
        }
      }
      const double centre = weight > 0 ? moment / weight * hz : 0;
      hits.emplace_back(j, centre >= 140 ? DrumVoice::kTomHigh : centre >= 100 ? DrumVoice::kTomMid : DrumVoice::kTomLow);
    }
    if (Logistic(x, kCymMean, kCymSd, kCymWeight, kCymBias) > double(kCymThreshold)) {
      double score[3];
      for (int c = 0; c < 3; ++c) {
        score[c] = kTypeBias[c];
        for (int i = 0; i < kFeatures; ++i) score[c] += double((x[i] - kTypeMean[i]) / kTypeSd[i]) * double(kTypeWeight[i * 3 + c]);
      }
      const int best = int(std::max_element(score, score + 3) - score);  // hat, ride, crash
      hits.emplace_back(j, best == 0 ? DrumVoice::kHat : best == 1 ? DrumVoice::kRide : DrumVoice::kCrash);
    }
  }
  return hits;
}

}  // namespace launcher
