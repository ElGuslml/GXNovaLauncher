// Rock Band's own show of a song, from its .mid (GHWoRRecomp's local_docs/163, phase 5): the cameras' cuts, the lights, the
// spots and the pyro of its VENUE track, what each member does, the hands on the necks and the drummer's strokes of the
// parts', as the show (stage_show.h) takes them.

#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "stage_show.h"

namespace launcher {

// A track: its notes and its texts without the brackets ("play_solo"), in order; milliseconds.
struct PerformanceTrack {
  struct Note {
    double from = 0, to = 0;
    int number = 0;
  };
  std::vector<Note> notes;
  std::vector<std::pair<double, std::string>> texts;
};

// `tracks` by their names: VENUE, PART GUITAR, PART BASS, PART DRUMS, PART VOCALS; The Beatles' JOHN, PAUL, GEORGE, RINGO.
Direction RockBandDirection(const std::map<std::string, PerformanceTrack>& tracks);

}  // namespace launcher
