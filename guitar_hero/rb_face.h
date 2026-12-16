// Rock Band's own face animation of a song (GHWoRRecomp's local_docs/163): its .milo_xbox holds a CharLipSync, the
// shapes of the singer's mouth, the brows and the lids with a weight each, thirty times a second; The Beatles' songs one
// for each of them. Made here into the game's own face animations.

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "lip_sync.h"

namespace launcher {

// A CharLipSync: the shapes' names, and each frame's changes (a shape, its weight from then on, 0 to 255).
struct RockBandFace {
  std::string name;  // whose: "song", or a Beatle's: "paul"
  std::vector<std::string> shapes;
  std::vector<std::vector<std::pair<uint8_t, uint8_t>>> frames;
};

// The animations in a .milo_xbox; none for anything else.
std::vector<RockBandFace> ReadRockBandFaces(std::span<const uint8_t> milo);

// The singer's animations from them, as MakeFaceClips makes them from the lyrics. `sung`: when the song's singer sings
// (ms), which says whose of several faces is the singer's. None when they do not follow the singing. `others`: The Beatles
// who are not singing it, the guitarist's, the bassist's and the drummer's, while they sing.
std::vector<FaceClip> MakeRockBandFaceClips(const std::vector<RockBandFace>& faces,
                                            const std::vector<std::pair<double, double>>& sung,
                                            std::array<std::vector<FaceClip>, 3>* others = nullptr);

// What another of the band sings: the face that sings it, from when to when (ms).
struct BackingPart {
  const RockBandFace* face = nullptr;
  double from = 0, to = 0;
};
// The animations of one of them: `place` 0 the guitarist's, 1 the bassist's, 2 the drummer's.
std::vector<FaceClip> MakeBackingFaceClips(const std::vector<BackingPart>& parts, size_t place);

}  // namespace launcher
