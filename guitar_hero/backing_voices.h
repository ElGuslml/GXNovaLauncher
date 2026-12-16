// The others of the band who sing in a song of the player's own (clonehero_import.h): who and when, and their face
// animations (rb_face.h). Rock Band's songs say it, by marks of who sings along and by the harmonies' own parts, and The
// Beatles' by each one's face; a chart by its lyrics in parentheses; else the guitarist and the bassist join in the
// choruses, as they do in most of the game's own songs (GHWoRRecomp's local_docs/163, phase 4).

#pragma once

#include <array>
#include <utility>
#include <vector>

#include "lip_sync.h"
#include "rb_face.h"

namespace launcher {

// Times in milliseconds, in order.
struct BackingSource {
  const RockBandFace* singer = nullptr;  // the singer's own animation, when the song has one
  std::vector<Lyric> lyrics;
  std::array<std::vector<Lyric>, 2> harmonies;                 // the second and the third voice
  std::array<std::vector<std::pair<double, double>>, 3> along;  // the guitarist, the bassist, the drummer sing along
  bool told = false;                                           // without any of the two nobody else sings
  std::vector<std::pair<double, double>> choruses;
  std::vector<std::pair<double, float>> force;  // MakeFaceClips'
};

// The guitarist's, the bassist's and the drummer's.
std::array<std::vector<FaceClip>, 3> BackingFaces(const BackingSource& source);

}  // namespace launcher
