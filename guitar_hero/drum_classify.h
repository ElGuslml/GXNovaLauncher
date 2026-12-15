// The drummer's hits told apart in the drums Spleeter separated from a song: a kick, a snare, a hi-hat, a ride, a crash and
// a tom (with its pitch). Candidates are the onsets of five bands; each is described by 36 numbers (how its bands rose,
// how fast they fell, how long the highs rang) and a small model per piece, trained on 48 songs with real drum charts
// (drum_model.inc, GHWoRRecomp's local_docs/161), says which pieces it is. For the animation only.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace launcher {

enum class DrumVoice { kKick, kSnare, kHat, kRide, kCrash, kTomHigh, kTomMid, kTomLow };

constexpr int kDrumBandCount = 7;  // low, body, mid, snap, hi, top, ping

// The bins [from, to) of band `index` for a spectrum of 1024 bins at `rate` (a band stops at the kept bins' end).
void DrumBandBins(int index, int rate, int end, int& from, int& to);

// The bands' energy per spectrum: the square root of the sum of the squared magnitudes of its bins.
struct DrumBands {
  std::vector<float> band[kDrumBandCount];
};

// The pieces heard, as the spectrum each began in (in order). `codes(j)` is spectrum j's kept bins `first` to
// `first + width` as two-byte codes of the magnitudes; `level` is the loudness the codes were measured against.
std::vector<std::pair<ptrdiff_t, DrumVoice>> ClassifyDrums(const DrumBands& bands,
                                                           const std::function<const uint16_t*(ptrdiff_t)>& codes,
                                                           int first, int width, int rate, float level);

}  // namespace launcher
