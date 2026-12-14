// The singer's part of a song of the player's own (clonehero_import.h), as the game's vocal sections. The rules are the
// game's own songs' (read from the disc: GHWoRRecomp's local_docs/152 and docs/custom-song-vocals.md):
//   vocals          time (ms), length (16 bits), pitch: 36 to 90 sung, 26 a talkie (any voice in rhythm), 2 a slide (a
//                   note without a lyric that fills the whole gap between two sung notes)
//   vocallyrics     time, 31 UTF-16 characters: one a syllable, at its note. '=' at the start joins the syllable before;
//                   '-' at the end is a hyphen shown
//   vocalphrase     time: each phrase ends where the next starts; empty ones fill the start, the gaps and the end
//   vocalsmarkers   time, 127 UTF-16 characters: the whole line of each sung phrase
//   vocalstarpower  time, length: only when the chart says where (else the writer makes it, song_import.cpp)
//
// The chart's words are Rock Band's and Clone Hero's: a syllable ending in '-' goes on in the next one; '=' is a hyphen
// shown; '#', '^' and '*' are spoken; '+' carries the syllable to a new pitch; '$' and '%' are harmonies' marks; '§' and
// '_' are a space. A chart with lyrics and no sung notes (a .chart, a .mid without PART VOCALS notes) gives talkies.
// Every character has to be in the game's lyric font: what is not is written as one that is (a quote, an accent left
// out), and a lyric of another alphabet leaves the song without vocals.

#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "song_import.h"

namespace launcher {

// What a chart says of its singer, in ms, each list in order.
struct VocalSource {
  struct Note {
    double t = 0, end = 0;
    int pitch = 0;  // 36 to 84
  };
  struct Text {
    double t = 0;
    std::string text;  // a lyric event's, as written, UTF-8
  };
  struct Span {
    double t = 0, end = 0;
  };
  std::vector<Note> notes;      // PART VOCALS's (else HARM1's)
  std::vector<Text> texts;      // its lyrics, or a .chart's lyric events
  std::vector<Span> phrases;    // 105 / 106, or phrase_start and phrase_end
  std::vector<Span> star;       // overdrive (116)
  std::vector<uint32_t> beats;  // the song's fretbar
};

struct VocalChart {
  // The .note's vocal sections by name. Empty: the song has no vocals, and `why` says why ("lyrics": it has none;
  // "alphabet": they are of an alphabet the game cannot write).
  std::map<std::string, CustomSection> sections;
  std::string why;
  bool talkies = false;
  int syllables = 0, notes = 0, slides = 0, phrases = 0;  // the sung ones
  int dropped = 0;                                       // lyrics with no note to go on
  double rate = 0;                                       // the sung notes a second of singing
};

VocalChart MakeVocalChart(const VocalSource& source);

// The lyric font's characters (fontgrid_lyric_a1, ui_shared.pak), the space too.
bool InLyricFont(uint32_t c);

}  // namespace launcher
