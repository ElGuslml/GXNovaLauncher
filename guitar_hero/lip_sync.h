// The singer's face of a song of the player's own (clonehero_import.h), made from its lyrics: each word's sounds
// (English's by the CMU Pronouncing Dictionary, the others' as they are written: Spanish, Portuguese, Italian...), the
// mouth's shapes over them and their timing as Rock Band's own singers have them (lip_model.inc, learned from 170 songs:
// GHWoRRecomp's local_docs/163), and the shapes as the game's face animations (rb_face.h; .ska, version 0x1F4: the
// thirty bones under the head).

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace launcher {

struct RockBandFace;  // rb_face.h

// A lyric: when it is sung (ms) and when it ends (0: not known, the next one or a moment later), as the chart writes
// it, UTF-8 ("Hel-", "lo").
struct Lyric {
  double start = 0, end = 0;
  std::string text;
  bool exact = true;  // the end is the sung note's; false: its phrase's, some time after
};

// A face animation: when it starts in the song, its length, the .ska.
struct FaceClip {
  uint32_t start_ms = 0, length_ms = 0;
  std::vector<uint8_t> ska;
};

// A face at a moment: the thirty bones under the head (63 to 92), each its turn (the quaternion's x, y, z) and its place
// (meters) past the bind's.
struct FaceFrame {
  float v[30][6] = {};
};
// An animation of them, thirty a second. The eyes, which they leave alone, wander.
FaceClip FaceClipOf(uint32_t start_ms, std::span<const FaceFrame> frames);

// The animations of a song's lyrics, in order: one for each stretch that is sung, so that the game's own idle face
// shows in between. `lyrics` in order. `force`: how hard the song is sung from a time (ms) on, 0 softly, 1 at its loudest.
std::vector<FaceClip> MakeFaceClips(const std::vector<Lyric>& lyrics, const std::vector<std::pair<double, float>>& force = {});

// The whole song's face they are made from; without frames when nothing is sung.
RockBandFace MakeLyricFace(const std::vector<Lyric>& lyrics, const std::vector<std::pair<double, float>>& force = {});

// Whether the lyrics are English's (else they are read as they are written).
bool EnglishLyrics(const std::vector<Lyric>& lyrics);

}  // namespace launcher
