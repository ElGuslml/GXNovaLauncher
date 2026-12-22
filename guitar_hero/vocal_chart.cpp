// vocal_chart.h.

#include "vocal_chart.h"

#include "platform.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <string_view>

#include "gh_formats.h"

#pragma clang fp contract(off)

namespace launcher {
namespace {

// The characters of the game's lyric font (fontgrid_lyric_a1's map): first and last of each run.
constexpr std::pair<uint32_t, uint32_t> kFont[] = {
    {0x21, 0x21},     {0x23, 0x5A},     {0x5C, 0x5C},     {0x5E, 0x7B},     {0x7D, 0x7D},     {0xA1, 0xAC},
    {0xAE, 0xAE},     {0xBA, 0xBB},     {0xBF, 0xC2},     {0xC4, 0xC4},     {0xC6, 0xCA},     {0xCC, 0xCF},
    {0xD1, 0xD4},     {0xD6, 0xD6},     {0xD8, 0xDC},     {0xDF, 0xE2},     {0xE4, 0xEF},     {0xF1, 0xF4},
    {0xF6, 0xF6},     {0xF8, 0xFC},     {0xFF, 0xFF},     {0x152, 0x153},   {0x178, 0x178},   {0x20AC, 0x20AC},
    {0x2120, 0x2120}, {0x2122, 0x2122}};

constexpr int kTalkie = 26, kSlide = 2;
constexpr size_t kSyllableMax = 31, kLineMax = 127;  // UTF-16 characters, the ending zero not counted

std::wstring Wide(std::string_view utf8) {
  std::wstring w(utf8.size(), L'\0');
  w.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), w.data(), int(w.size()))));
  return w;
}

// A text read as Windows-1252 that was UTF-8 ("Ã³" for "ó"), as some charts have it, read as it was written.
std::wstring Mended(const std::wstring& w) {
  if (w.find(wchar_t(0xC3)) == std::wstring::npos && w.find(wchar_t(0xC2)) == std::wstring::npos) return w;
  std::string bytes(w.size() * 2, '\0');
  BOOL lost = FALSE;
  const int n = WideCharToMultiByte(1252, WC_NO_BEST_FIT_CHARS, w.data(), int(w.size()), bytes.data(), int(bytes.size()),
                                    nullptr, &lost);
  if (n <= 0 || lost) return w;
  std::wstring out(size_t(n), L'\0');
  const int m = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), n, out.data(), n);
  if (m <= 0) return w;
  out.resize(size_t(m));
  return out;
}

// The mark-up Clone Hero draws with (<i>, <color=#...>) taken out: only a '<' followed by a letter or '/' opens one.
std::wstring Untagged(const std::wstring& w) {
  std::wstring out;
  for (size_t i = 0; i < w.size(); ++i) {
    if (w[i] == L'<' && i + 1 < w.size() && (w[i + 1] == L'/' || (w[i + 1] < 128 && iswalpha(w[i + 1])))) {
      const size_t end = w.find(L'>', i);
      if (end != std::wstring::npos) {
        i = end;
        continue;
      }
    }
    out += w[i];
  }
  return out;
}

bool IsSpaceMark(wchar_t c) {
  return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == L'_' || c == 0x00A7 || c == 0x00A0 ||
         (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x205F || c == 0x3000;
}

// A character as the font can write it, appended to `out`. False: a letter of an alphabet it has not.
bool Put(std::wstring& out, uint32_t c) {
  if (c == ' ' || InLyricFont(c)) {
    out += wchar_t(c);
    return true;
  }
  switch (c) {
    case 0x2018: case 0x2019: case 0x201A: case 0x201B: case 0x00B4: case 0x02BC: case 0x2032: out += L'\''; return true;
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015: case 0x2212: out += L'-'; return true;
    case 0x2026: out += L"..."; return true;
    case 0x0111: case 0x00F0: out += L'd'; return true;
    case 0x0110: case 0x00D0: out += L'D'; return true;
    case 0x00FE: out += L"th"; return true;
    case 0x00DE: out += L"Th"; return true;
    case 0x0142: out += L'l'; return true;
    case 0x0141: out += L'L'; return true;
    case 0x0127: out += L'h'; return true;
    case 0x0167: out += L't'; return true;
    case 0x014B: out += L'n'; return true;
    case 0x0131: out += L'i'; return true;
    default: break;
  }
  // A letter with a mark the font lacks, without it (ã, õ, č), and a shape of another (³, ﬁ).
  const wchar_t one = wchar_t(c);
  wchar_t apart[8] = {};
  const int n = c < 0x10000 ? NormalizeString(NormalizationKD, &one, 1, apart, 8) : 0;
  bool wrote = false;
  for (int i = 0; i < n; ++i) {
    if (apart[i] >= 0x0300 && apart[i] <= 0x036F) continue;
    if (InLyricFont(apart[i])) {
      out += apart[i];
      wrote = true;
    }
  }
  if (wrote) return true;
  // What is left: a letter is of another alphabet; a sign (♪, a quote, an emoji) is left out.
  if (c >= 0x20000 && c < 0x40000) return false;  // Chinese characters past the first 65,536
  if (c >= 0x10000) return true;
#ifdef _WIN32
  WORD type = 0;
  return !(GetStringTypeW(CT_CTYPE1, &one, 1, &type) && (type & C1_ALPHA));
#else
  return !platform::IsLetter(uint32_t(one));
#endif
}

struct Syllable {
  double t = 0;
  std::wstring text;
  bool join = false;    // the next one goes on it
  bool hyphen = false;  // shown with a '-' after it
  bool talkie = false;  // spoken
  bool slide = false;   // no word of its own: the one before carried to a new pitch
  bool used = false;
};

// A lyric event's marks and characters. False: it has a letter of another alphabet.
bool Read(const std::string& raw, Syllable& s) {
  const std::wstring w = Untagged(Mended(Wide(raw)));
  std::wstring rest;
  for (const wchar_t c : w) {
    if (c == L'$' || c == L'|' || c == L'"' || c == 0x00AD || c == 0xFEFF || (c >= 0x200B && c <= 0x200F)) continue;
    rest += IsSpaceMark(c) ? L' ' : c;
  }
  auto trim = [&] {
    while (!rest.empty() && rest.front() == L' ') rest.erase(rest.begin());
    while (!rest.empty() && rest.back() == L' ') rest.pop_back();
  };
  // The marks at its end, in whatever order: spoken, carried on, and the word going on. Inside a word they are its own
  // ("f**k", "100%").
  bool plus = false;
  for (trim(); !rest.empty(); trim()) {
    const wchar_t c = rest.back();
    const wchar_t before = rest.size() > 1 ? rest[rest.size() - 2] : 0;
    if (c == L'#' || c == L'^' || (c == L'*' && before != L'*')) {
      s.talkie = true;
    } else if (c == L'+') {
      plus = true;
    } else if (c == L'%' && !(before >= L'0' && before <= L'9')) {
    } else if (c == L'-' && rest.size() > 1 && !s.join) {
      s.join = true;
    } else if (c == L'=' && rest.size() > 1 && !s.join) {
      s.join = s.hyphen = true;
    } else {
      break;
    }
    rest.pop_back();
  }
  for (wchar_t& c : rest) {
    if (c == L'=') c = L'-';
  }
  std::wstring text;
  for (size_t i = 0; i < rest.size(); ++i) {
    uint32_t c = rest[i];
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < rest.size()) {
      c = 0x10000 + ((c - 0xD800) << 10) + (rest[++i] - 0xDC00);
    }
    if (!Put(text, c)) return false;
  }
  while (!text.empty() && text.front() == L' ') text.erase(text.begin());
  while (!text.empty() && text.back() == L' ') text.pop_back();
  s.text = std::move(text);
  s.slide = plus && s.text.empty();
  return true;
}

// Whether there is something to sing: a letter or a number.
bool Sings(const std::wstring& text) {
  return std::any_of(text.begin(), text.end(), [](wchar_t c) { return iswalnum(c) != 0; });
}

// The lyrics of three words or more, or longer than a syllable's field, as their words: from the lyric's time to the
// next one's, its phrase's end, or 600 ms a word, whichever comes first, each word's time by its length. A shorter one
// stays whole (two words sung as one: "sé en").
void SplitLines(std::vector<Syllable>& syllables, const std::vector<VocalSource::Span>& phrases) {
  std::vector<Syllable> out;
  for (size_t i = 0; i < syllables.size(); ++i) {
    Syllable& s = syllables[i];
    std::vector<std::wstring> words;
    for (size_t at = 0; at < s.text.size();) {
      const size_t end = std::min(s.text.find(L' ', at), s.text.size());
      if (end > at && Sings(s.text.substr(at, end - at))) words.push_back(s.text.substr(at, end - at));
      at = end + 1;
    }
    if (s.slide || (words.size() < 3 && s.text.size() <= kSyllableMax) || words.size() < 2) {
      out.push_back(std::move(s));
      continue;
    }
    double to = s.t + 600.0 * double(words.size());
    for (size_t k = i + 1; k < syllables.size(); ++k) {
      if (syllables[k].t > s.t) {
        to = std::min(to, syllables[k].t);
        break;
      }
    }
    for (const VocalSource::Span& p : phrases) {
      if (p.t <= s.t + 1 && p.end > s.t) to = std::min(to, p.end);
    }
    size_t letters = 0;
    for (const std::wstring& w : words) letters += w.size() + 1;
    size_t before = 0;
    for (size_t w = 0; w < words.size(); ++w) {
      Syllable one;
      one.t = s.t + (to - s.t) * double(before) / double(letters);
      one.text = words[w];
      one.talkie = s.talkie;
      if (w + 1 == words.size()) one.join = s.join, one.hyphen = s.hyphen;
      before += words[w].size() + 1;
      out.push_back(std::move(one));
    }
  }
  syllables = std::move(out);
}

// The fretbar as a ruler: a time as beats and fractions of one, and back.
class Beats {
 public:
  explicit Beats(const std::vector<uint32_t>& beats) : b_(beats) {}
  double Length(double t) const {
    if (b_.size() < 2) return 500.0;
    const size_t i = std::min(Index(t), b_.size() - 2);
    return std::max(1.0, double(b_[i + 1]) - b_[i]);
  }
  double After(double t, double beats) const { return t + beats * Length(t); }

 private:
  size_t Index(double t) const {
    const auto it = std::upper_bound(b_.begin(), b_.end(), t, [](double v, uint32_t x) { return v < x; });
    return it == b_.begin() ? 0 : size_t(it - b_.begin()) - 1;
  }
  const std::vector<uint32_t>& b_;
};

uint32_t Ms(double t) { return uint32_t(std::max(0.0, std::nearbyint(t))); }

void Text(std::vector<uint8_t>& out, const std::wstring& s, size_t max) {
  for (size_t i = 0; i <= max; ++i) {
    size_t n = std::min(s.size(), max);
    if (n && n < s.size() && s[n - 1] >= 0xD800 && s[n - 1] < 0xDC00) --n;  // no half of a pair
    const uint16_t c = i < n ? uint16_t(s[i]) : 0;
    out.push_back(uint8_t(c >> 8));
    out.push_back(uint8_t(c));
  }
}

void U16(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back(uint8_t(v >> 8));
  out.push_back(uint8_t(v));
}

}  // namespace

bool InLyricFont(uint32_t c) {
  if (c == ' ') return true;
  for (const auto& [from, to] : kFont) {
    if (c >= from && c <= to) return true;
  }
  return false;
}

VocalChart MakeVocalChart(const VocalSource& source) {
  VocalChart out;
  std::vector<Syllable> syllables;
  for (const VocalSource::Text& t : source.texts) {
    Syllable s;
    s.t = t.t;
    if (!Read(t.text, s)) {
      out.why = "alphabet";
      return out;
    }
    // Nothing to sing ("-", "..."): no syllable.
    if (!s.slide && !Sings(s.text)) continue;
    syllables.push_back(std::move(s));
  }
  std::stable_sort(syllables.begin(), syllables.end(), [](const Syllable& a, const Syllable& b) { return a.t < b.t; });
  const size_t words = std::count_if(syllables.begin(), syllables.end(), [](const Syllable& s) { return !s.slide; });
  if (!words) {
    out.why = "lyrics";
    return out;
  }
  const Beats beats(source.beats);
  // Without sung notes, a lyric that is a whole line (some charts have one a line) becomes its words, spread to the next
  // lyric or its phrase's end: at most 31 characters each, and a note each to sing them.
  if (source.notes.empty()) SplitLines(syllables, source.phrases);

  // The sung notes, one at a time, and the syllable each carries (-1: none).
  struct Sung {
    double t, end;
    int pitch;
    int syllable = -1;
    bool slide = false;
  };
  std::vector<Sung> notes;
  for (const VocalSource::Note& n : source.notes) {
    if (n.t < 0) continue;
    notes.push_back({n.t, std::max(n.end, n.t + 1), n.pitch});
  }
  std::stable_sort(notes.begin(), notes.end(), [](const Sung& a, const Sung& b) { return a.t < b.t; });
  notes.erase(std::unique(notes.begin(), notes.end(), [](const Sung& a, const Sung& b) { return b.t - a.t < 1; }),
              notes.end());

  if (!notes.empty()) {
    // Each syllable to the nearest note that starts with it.
    constexpr double kNear = 40;
    size_t first = 0;
    size_t matched = 0;
    for (size_t i = 0; i < syllables.size(); ++i) {
      Syllable& s = syllables[i];
      while (first < notes.size() && notes[first].t < s.t - kNear) ++first;
      int best = -1;
      for (size_t k = first; k < notes.size() && notes[k].t <= s.t + kNear; ++k) {
        if (notes[k].syllable >= 0 || notes[k].slide) continue;
        if (best < 0 || std::abs(notes[k].t - s.t) < std::abs(notes[size_t(best)].t - s.t)) best = int(k);
      }
      if (best < 0) continue;
      if (s.slide) {
        notes[size_t(best)].slide = true;
      } else {
        notes[size_t(best)].syllable = int(i);
        ++matched;
        if (s.talkie) notes[size_t(best)].pitch = kTalkie;
      }
      s.used = true;
    }
    // Lyrics and notes that do not meet (one of them from elsewhere): the words as talkies.
    if (matched * 2 < words) notes.clear();
  }
  out.talkies = notes.empty();
  if (out.talkies) {
    for (Syllable& s : syllables) s.used = false;
  } else {
    out.dropped = int(std::count_if(syllables.begin(), syllables.end(),
                                    [](const Syllable& s) { return !s.used && !s.slide; }));
  }

  // The chart's phrases, those that cross made one.
  struct Phrase {
    double t, end;
    std::vector<double> events;  // the starts of what is sung in it
    double last = 0;             // the last of them ends here
  };
  std::vector<VocalSource::Span> spans = source.phrases;
  std::stable_sort(spans.begin(), spans.end(),
                   [](const VocalSource::Span& a, const VocalSource::Span& b) { return a.t < b.t; });
  std::vector<Phrase> phrases;
  for (const VocalSource::Span& s : spans) {
    const double t = std::max(0.0, s.t), end = std::max(s.end, t + 1);
    if (!phrases.empty() && t < phrases.back().end - 1) {
      phrases.back().end = std::max(phrases.back().end, end);
    } else {
      phrases.push_back({t, end, {}, 0});
    }
  }
  // What is sung: the notes, or (talkies) the syllables.
  std::vector<std::pair<double, double>> events;  // start, end
  if (out.talkies) {
    for (const Syllable& s : syllables) {
      if (!s.slide) events.emplace_back(std::max(0.0, s.t), std::max(0.0, s.t) + 1);
    }
  } else {
    for (const Sung& n : notes) events.emplace_back(n.t, n.end);
  }
  std::vector<std::pair<double, double>> outside;
  {
    size_t p = 0;
    for (const auto& [t, end] : events) {
      while (p < phrases.size() && phrases[p].end <= t) ++p;
      if (p < phrases.size() && t >= phrases[p].t - 50) {
        phrases[p].events.push_back(t);
        phrases[p].last = std::max(phrases[p].last, end);
      } else {
        outside.emplace_back(t, end);
      }
    }
  }
  // What no phrase holds gets phrases of its own: a new one after a pause of a beat, or after eight beats.
  if (!outside.empty()) {
    std::vector<Phrase> made;
    for (const auto& [t, end] : outside) {
      const bool apart = made.empty() || t - made.back().last > beats.Length(t) ||
                         t - made.back().t > 8 * beats.Length(t) ||
                         std::any_of(phrases.begin(), phrases.end(), [&](const Phrase& q) {
                           return !q.events.empty() && q.t > made.back().events.back() && q.t <= t;
                         });
      if (apart) made.push_back({t, t, {}, 0});
      made.back().events.push_back(t);
      made.back().last = std::max(made.back().last, end);
      made.back().end = std::max(made.back().end, out.talkies ? beats.After(t, 1) : end);
    }
    phrases.insert(phrases.end(), made.begin(), made.end());
  }
  std::erase_if(phrases, [](const Phrase& p) { return p.events.empty(); });
  std::stable_sort(phrases.begin(), phrases.end(), [](const Phrase& a, const Phrase& b) { return a.t < b.t; });
  if (phrases.empty()) {
    out.why = "lyrics";
    return out;
  }
  // Each from its first note at the latest, none into the next.
  for (Phrase& p : phrases) {
    p.t = std::min(p.t, *std::min_element(p.events.begin(), p.events.end()));
    p.end = std::max(p.end, p.last);
  }
  for (size_t i = 0; i + 1 < phrases.size(); ++i) phrases[i].end = std::min(phrases[i].end, phrases[i + 1].t);
  auto phrase_of = [&](double t) {
    size_t i = 0;
    while (i + 1 < phrases.size() && phrases[i + 1].t <= t) ++i;
    return i;
  };

  if (out.talkies) {
    // A talkie a syllable, to just before the next or its phrase's end, a second at most.
    for (size_t i = 0; i < syllables.size(); ++i) {
      Syllable& s = syllables[i];
      if (s.slide) continue;
      double held = std::max(0.0, s.t);
      size_t k = i + 1;
      for (; k < syllables.size() && syllables[k].slide; ++k) held = syllables[k].t;  // '+': held on
      const double t = std::max(0.0, s.t);
      const Phrase& p = phrases[phrase_of(t)];
      double end = std::min(held + 1000, p.end);
      if (k < syllables.size()) {
        const double next = std::max(0.0, syllables[k].t);
        end = std::min(end, next - std::min(50.0, std::max(0.0, next - t) / 4));
        if (end - t < 30) end = std::min(t + 30, next - 1);
      } else if (end - t < 30) {
        end = t + 200;
      }
      if (end <= t) continue;  // two syllables at one moment: the second takes it
      notes.push_back({t, end, kTalkie, int(i), false});
      s.used = true;
    }
  }
  // One note at a time, none held into the next phrase.
  for (size_t i = 0; i < notes.size(); ++i) {
    Sung& n = notes[i];
    if (i + 1 < notes.size() && n.end >= notes[i + 1].t) n.end = std::max(n.t + 1, notes[i + 1].t - 1);
    const size_t p = phrase_of(n.t);
    if (p + 1 < phrases.size() && n.end > phrases[p + 1].t) n.end = std::max(n.t + 1, phrases[p + 1].t - 1);
    phrases[p].end = std::max(phrases[p].end, n.end);  // a short talkie at its end
  }
  if (!out.talkies) {
    // A syllable carried to a new pitch: a slide over the whole gap, made by cutting the note before when they touch.
    std::vector<Sung> slides;
    for (size_t i = 1; i < notes.size(); ++i) {
      Sung& before = notes[i - 1];
      const Sung& n = notes[i];
      if (!n.slide || n.pitch == kTalkie || before.pitch == kTalkie || phrase_of(before.t) != phrase_of(n.t)) continue;
      if (n.t - before.end < 32) {
        const double cut = std::min(60.0, (before.end - before.t) / 2);
        if (cut < 1) continue;
        before.end = std::max(before.t + 1, n.t - cut);
      }
      const double gap = n.t - before.end;
      if (gap >= 1 && gap <= 1000) slides.push_back({before.end, n.t, kSlide, -1, false});
    }
    out.slides = int(slides.size());
    notes.insert(notes.end(), slides.begin(), slides.end());
    std::stable_sort(notes.begin(), notes.end(), [](const Sung& a, const Sung& b) { return a.t < b.t; });
  }

  // The notes and their words. '=' marks a word that goes on the one before (not at a phrase's start: its line would
  // begin with it).
  CustomSection vocals{"gh5_vocal_note", 7, {}}, lyrics{"gh5_vocal_lyric", 68, {}};
  std::vector<std::wstring> lines(phrases.size());
  size_t at_phrase = SIZE_MAX;
  bool join = false;
  uint32_t last_ms = 0;
  for (size_t i = 0; i < notes.size(); ++i) {
    const Sung& n = notes[i];
    uint32_t t = Ms(n.t), end = Ms(n.end);
    if (i && t <= last_ms) t = last_ms + 1;
    last_ms = t;
    if (n.pitch == kSlide) {
      // From where the note before ends to where the next starts, to the millisecond.
      end = i + 1 < notes.size() ? Ms(notes[i + 1].t) : end;
    }
    gh::AppendBE32(vocals.data, t);
    U16(vocals.data, std::clamp<uint32_t>(end > t ? end - t : 1, 1, 0xFFFF));
    vocals.data.push_back(uint8_t(n.pitch));
    if (n.pitch != kSlide) ++out.notes;
    if (n.syllable < 0) continue;
    const Syllable& s = syllables[size_t(n.syllable)];
    const size_t p = phrase_of(n.t);
    if (p != at_phrase) join = false, at_phrase = p;
    std::wstring text = s.text;
    if (join) text.insert(text.begin(), L'=');
    if (text.size() > kSyllableMax - (s.hyphen ? 1 : 0)) text.resize(kSyllableMax - (s.hyphen ? 1 : 0));
    if (s.hyphen) text += L'-';
    gh::AppendBE32(lyrics.data, t);
    Text(lyrics.data, text, kSyllableMax);
    std::wstring& line = lines[p];
    if (join) line += text.substr(1);
    else line += (line.empty() ? L"" : L" ") + text;
    join = s.join;
    ++out.syllables;
  }

  // The phrases, each ending where the next starts, the empty ones at the start, in the pauses of a beat or more and at
  // the end, eight beats each.
  CustomSection phrase{"gh5_vocal_phrase", 4, {}}, markers{"gh5_vocal_marker_note", 260, {}};
  std::vector<uint32_t> starts;
  uint32_t written = 0;
  bool any = false;
  auto start = [&](double t) {
    const uint32_t ms = Ms(t);
    if (any && ms <= written) return false;
    gh::AppendBE32(phrase.data, ms);
    written = ms;
    any = true;
    return true;
  };
  const double song_end = source.beats.empty() ? phrases.back().end : double(source.beats.back());
  auto pause = [&](double from, double to) {
    for (double t = from; t < to;) {
      if (!start(t)) break;
      if (to - t <= 12 * beats.Length(t)) break;
      t = beats.After(t, 8);
    }
  };
  if (phrases.front().t >= 1) pause(0, phrases.front().t);
  for (size_t i = 0; i < phrases.size(); ++i) {
    const Phrase& p = phrases[i];
    if (start(p.t) && !lines[i].empty()) {
      std::wstring line = lines[i].substr(0, kLineMax);
      gh::AppendBE32(markers.data, written);
      Text(markers.data, line, kLineMax);
    }
    ++out.phrases;
    const bool last = i + 1 == phrases.size();
    const double next = last ? song_end : phrases[i + 1].t;
    if (last) {
      pause(p.end, std::max(next, p.end + 1));
    } else if (next - p.end >= beats.Length(p.end)) {
      pause(p.end, next);
    }
  }

  // Star power where the chart says: each span over its notes, as the game's cover a phrase's.
  if (!source.star.empty()) {
    CustomSection star{"gh5_star_note", 6, {}};
    uint32_t covered = 0;
    for (const VocalSource::Span& s : source.star) {
      double first = -1, last = 0;
      for (const Sung& n : notes) {
        if (n.t < s.t - 50 || n.t >= s.end) continue;
        if (first < 0) first = n.t;
        last = n.end;
      }
      if (first < 0) continue;
      const size_t p = phrase_of(last - 1);
      double end = last + 100;
      if (p + 1 < phrases.size()) end = std::min(end, phrases[p + 1].t - 1);
      const uint32_t a = Ms(first), b = Ms(end);
      if (a < covered || b <= a) continue;
      gh::AppendBE32(star.data, a);
      U16(star.data, std::min<uint32_t>(b - a, 0xFFFF));
      covered = b + 1;
    }
    if (!star.data.empty()) out.sections["vocalstarpower"] = std::move(star);
  }

  double sung_ms = 0;
  for (const Phrase& p : phrases) sung_ms += p.end - p.t;
  out.rate = sung_ms > 1000 ? double(out.notes) / (sung_ms / 1000.0) : 1.0;
  out.sections["vocals"] = std::move(vocals);
  out.sections["vocallyrics"] = std::move(lyrics);
  out.sections["vocalphrase"] = std::move(phrase);
  out.sections["vocalsmarkers"] = std::move(markers);
  return out;
}

}  // namespace launcher
