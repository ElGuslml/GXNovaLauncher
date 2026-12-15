// The drummer's hits heard in a song's audio, for a song without a drum chart (GHWoRRecomp's local_docs/135 and 145):
// the onsets of its percussive or separated spectrum, classified by where the energy rose. For the animation only.

#pragma once

#include <atomic>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "rockband_import.h"
#include "stage_show.h"

namespace launcher {

class DrumAi;

// The version of HearDrums's method: a song's record of its hits says which made it (clonehero_import.cpp).
constexpr int kDrumHitsVersion = 1;
constexpr int kDrumHitsAiVersion = 2;  // 2: every piece told apart by a classifier (drum_classify.cpp)

// The hits heard in `audio`'s files played together from their start, in milliseconds from it, in order: a kick, a
// snare, both, or (kHat) a cymbal. Nothing when `cancel` was set, or when a file cannot be read (`error` says why).
// The song is read a piece at a time; of its spectrum about 85 KB for each second stays until the end.
std::optional<std::vector<std::pair<double, DrumPiece>>> HearDrums(const std::vector<SongFile>& audio,
                                                                   const std::atomic<bool>* cancel, std::string& error,
                                                                   DrumAi* ai = nullptr, int sample_seconds = 0);

}  // namespace launcher
