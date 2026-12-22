// backing_voices.h.

#include "backing_voices.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace launcher {
namespace {

using Spans = std::vector<std::pair<double, double>>;

bool Letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || uint8_t(c) >= 0x80; }
bool HasLetter(std::string_view s) { return std::any_of(s.begin(), s.end(), Letter); }

// When a lyric ends: where it says, else by the next one.
double EndOf(const std::vector<Lyric>& lyrics, size_t i) {
  const Lyric& l = lyrics[i];
  double next = l.start + 4000;
  for (size_t k = i + 1; k < lyrics.size(); ++k) {
    if (lyrics[k].start > l.start) {
      next = std::min(next, lyrics[k].start);
      break;
    }
  }
  if (l.end > l.start) return l.exact ? l.end : std::min(l.end, std::max(next, l.start + 300));
  // As long as its letters take to be sung, at the most.
  const double letters = double(std::count_if(l.text.begin(), l.text.end(), Letter));
  return std::min(next, l.start + 400 + 160 * letters);
}

// The lyrics in parentheses, which may go from one lyric to others; a line with some in it, its part of the line's
// time. None when they are most of the song's: then they are not another's voice.
std::vector<Lyric> InParentheses(const std::vector<Lyric>& lyrics) {
  constexpr size_t kLongest = 60;  // lyrics; one never closed is its own lyric's
  std::vector<Lyric> out;
  size_t all = 0, inside = 0;
  auto closes = [&](size_t i, size_t from) {
    for (size_t k = i; k < lyrics.size() && k < i + kLongest && lyrics[k].start < lyrics[i].start + 20000; ++k) {
      const size_t at = lyrics[k].text.find_first_of("()", k == i ? from : 0);
      if (at != std::string::npos) return lyrics[k].text[at] == ')';
    }
    return false;
  };
  bool open = false;
  for (size_t i = 0; i < lyrics.size(); ++i) {
    const std::string& text = lyrics[i].text;
    all += size_t(std::count_if(text.begin(), text.end(), Letter));
    // A title in a medley's lyrics: "Sickening | None (1994)".
    if (text.find('|') != std::string::npos) continue;
    const double start = lyrics[i].start, length = EndOf(lyrics, i) - start;
    for (size_t at = 0; at < text.size();) {
      size_t from = at;
      if (!open) {
        from = text.find('(', at);
        if (from == std::string::npos) break;
        ++from;
        open = true;
      }
      size_t to = text.find(')', from);
      const bool closed = to != std::string::npos;
      if (!closed) to = text.size();
      const std::string_view words = std::string_view(text).substr(from, to - from);
      if (HasLetter(words)) {
        Lyric l;
        const double n = double(text.size());
        const bool whole = HasLetter(std::string_view(text).substr(0, from)) || HasLetter(std::string_view(text).substr(to));
        l.start = whole ? start + length * double(from) / n : start;
        l.end = whole ? start + length * double(to) / n : start + length;
        l.text = words;
        l.exact = lyrics[i].exact;
        inside += size_t(std::count_if(words.begin(), words.end(), Letter));
        out.push_back(std::move(l));
      }
      if (closed) {
        open = false;
        at = to + 1;
      } else {
        open = closes(i, from);
        break;
      }
    }
  }
  if (inside * 5 > all * 2) out.clear();
  return out;
}

// The stretches of some lyrics, a breath of `breath` ms inside them.
Spans Phrases(const std::vector<Lyric>& lyrics, double breath) {
  Spans out;
  for (size_t i = 0; i < lyrics.size(); ++i) {
    const double a = lyrics[i].start, b = std::max(a + 60, EndOf(lyrics, i));
    if (!out.empty() && a - out.back().second < breath) {
      out.back().second = std::max(out.back().second, b);
    } else {
      out.emplace_back(a, b);
    }
  }
  return out;
}

// How much of `span` the stretches are in.
double Shared(const Spans& stretches, const std::pair<double, double>& span) {
  double sum = 0;
  for (const auto& [a, b] : stretches) sum += std::max(0.0, std::min(b, span.second) - std::max(a, span.first));
  return sum;
}

}  // namespace

std::array<std::vector<FaceClip>, 3> BackingFaces(const BackingSource& source) {
  std::array<std::vector<BackingPart>, 3> parts;
  // The singer's words, for who sings along: their own face, else one from the lyrics.
  RockBandFace lyrics_face;
  auto singer = [&]() -> const RockBandFace* {
    if (source.singer) return source.singer;
    if (lyrics_face.frames.empty()) lyrics_face = MakeLyricFace(source.lyrics, source.force);
    return &lyrics_face;
  };

  std::array<RockBandFace, 2> voices;
  std::array<Spans, 2> sung;
  for (size_t v = 0; v < 2; ++v) {
    voices[v] = MakeLyricFace(source.harmonies[v], source.force);
    if (!voices[v].frames.empty()) sung[v] = Phrases(source.harmonies[v], 700);
  }
  const bool harmonies = !sung[0].empty() || !sung[1].empty();
  // Who sings the most has the second voice, the next one the third.
  std::array<double, 3> marked{};
  for (size_t who = 0; who < 3; ++who) {
    for (const auto& [a, b] : source.along[who]) marked[who] += b - a;
  }
  std::array<size_t, 3> order{0, 1, 2};
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return marked[a] > marked[b]; });
  for (size_t place = 0; place < 3; ++place) {
    const size_t who = order[place], first = place == 1 && !sung[1].empty() ? 1 : 0;
    for (const auto& span : source.along[who]) {
      const RockBandFace* face = nullptr;
      for (const size_t v : {first, 1 - first}) {
        if (!face && Shared(sung[v], span) > 0.25 * (span.second - span.first)) face = &voices[v];
      }
      parts[who].push_back({face ? face : singer(), span.first, span.second});
    }
  }
  // A harmony where nobody is marked.
  for (size_t v = 0; v < 2; ++v) {
    for (const auto& span : sung[v]) {
      double covered = 0;
      for (const Spans& s : source.along) covered = std::max(covered, Shared(s, span));
      if (covered < 0.5 * (span.second - span.first)) parts[order[v]].push_back({&voices[v], span.first, span.second});
    }
  }

  const bool marks = marked[0] + marked[1] + marked[2] > 0;
  RockBandFace backing;
  if (!marks && !harmonies && !source.told) {
    const std::vector<Lyric> inside = InParentheses(source.lyrics);
    backing = MakeLyricFace(inside, source.force);
    Spans taken;
    if (!backing.frames.empty()) taken = Phrases(inside, 700);
    for (const auto& [a, b] : taken) {
      for (const size_t who : {0, 1}) parts[who].push_back({&backing, a, b});
    }
    // A chart that says who answers says it all; else every other line of the choruses, the last one's all of them.
    if (taken.size() < 3 && !source.lyrics.empty()) {
      const Spans lines = Phrases(source.lyrics, 450);
      for (size_t c = 0; c < source.choruses.size(); ++c) {
        size_t n = 0;
        for (const auto& line : lines) {
          if (line.first < source.choruses[c].first - 500 || line.first >= source.choruses[c].second - 500) continue;
          const bool sings = ++n % 2 == 0 || c + 1 == source.choruses.size();
          if (!sings || Shared(taken, {line.first - 300, line.second + 300}) > 0) continue;
          // A line with no breath in it is not sung whole by all.
          const double to = std::min(line.second, line.first + 12000);
          for (const size_t who : {0, 1}) parts[who].push_back({singer(), line.first, to});
        }
      }
    }
  }

  std::array<std::vector<FaceClip>, 3> out;
  for (size_t who = 0; who < 3; ++who) {
    std::stable_sort(parts[who].begin(), parts[who].end(), [](const BackingPart& a, const BackingPart& b) { return a.from < b.from; });
    out[who] = MakeBackingFaceClips(parts[who], who);
  }
  return out;
}

}  // namespace launcher
