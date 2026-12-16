// The singer's mouth of a song of the player's own (clonehero_import.h), made from its lyrics: each syllable's letters
// as the mouth's shapes (English, or read as they are written: Spanish, Portuguese, Italian...), and the shapes' keys
// as the game's own face animations (.ska, version 0x1F4: the thirty bones under the head). The shapes are those the
// game's singers' captured faces make over the same sounds (lip_poses.inc: GHWoRRecomp's
// local_docs/evidence/134_lip_sync).

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace launcher {

// A lyric: when it is sung (ms) and when it ends (0: not known, the next one or a moment later), as the chart writes
// it, UTF-8 ("Hel-", "lo").
struct Lyric {
  double start = 0, end = 0;
  std::string text;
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
// shows in between. `lyrics` in order.
std::vector<FaceClip> MakeFaceClips(const std::vector<Lyric>& lyrics);

// Whether the lyrics are English's (else they are read as they are written).
bool EnglishLyrics(const std::vector<Lyric>& lyrics);
// A lyric's sounds, one letter each: A E I O U (a a small a), M (m b p), F (f v), S (s z ch sh j), L (the tongue's).
// For the tools that learn and check the shapes.
std::string MouthSounds(const std::string& text, bool english);

}  // namespace launcher
