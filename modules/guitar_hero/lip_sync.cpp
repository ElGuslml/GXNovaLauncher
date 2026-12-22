// lip_sync.h.

#include "lip_sync.h"

#include "platform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string_view>
#include <unordered_set>

#include "gh_formats.h"
#include "rb_face.h"

namespace launcher {
namespace {

#include "lip_model.inc"

// --- the letters ------------------------------------------------------------------------------------------------------

// A lyric's words in small letters, their apostrophes kept: the accents off, a tag (<i>) and anything else a space.
std::vector<std::string> LyricWords(const std::string& utf8) {
  std::wstring w(utf8.size(), L'\0');
  const int n = utf8.empty() ? 0 : MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), w.data(), int(w.size()));
  w.resize(size_t(std::max(n, 0)));
  std::wstring apart(w.size() * 4 + 16, L'\0');
  const int m = w.empty() ? 0 : NormalizeString(NormalizationD, w.data(), int(w.size()), apart.data(), int(apart.size()));
  apart.resize(size_t(std::max(m, 0)));
  std::vector<std::string> out;
  std::string word;
  bool tag = false;
  auto done = [&] {
    if (word.find_first_not_of('\'') != word.npos) out.push_back(word);
    word.clear();
  };
  for (wchar_t c : apart) {
    if (c == L'<') tag = true;
    if (tag) {
      if (c == L'>') tag = false;
      continue;
    }
    if (c >= 0x0300 && c <= 0x036F) continue;
    if (c == 0x2019) c = L'\'';
    if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a');
    if ((c >= L'a' && c <= L'z') || c == L'\'') {
      word += char(c);
    } else {
      done();
    }
  }
  done();
  return out;
}

std::string NoApostrophe(std::string w) {
  std::erase(w, '\'');
  return w;
}

bool Vowel(char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u'; }

// --- the sounds -------------------------------------------------------------------------------------------------------

using Sounds = std::vector<Sound>;

bool IsVowel(Sound s) {
  switch (s) {
    case kAA: case kAE: case kAH: case kAO: case kAW: case kAY: case kEH: case kER: case kEY: case kIH: case kIY:
    case kOW: case kOY: case kUH: case kUW: return true;
    default: return false;
  }
}

// The CMU Pronouncing Dictionary's words (THIRD_PARTY_NOTICES.md), 129,057: in order, each by the letters it shares with
// the one before and the rest of them, then its sounds; deflated.
constexpr uint8_t kPackedWords[] = {
#embed "lip_words.bin"
};

class Dictionary {
 public:
  Dictionary() {
    const std::vector<uint8_t> b = gh::InflateRaw(kPackedWords);
    if (b.size() < 4) return;
    words_.reserve(size_t(b[0]) | size_t(b[1]) << 8 | size_t(b[2]) << 16);
    std::string word;
    for (size_t at = 4; at + 2 <= b.size();) {
      word.resize(std::min(word.size(), size_t(b[at])));
      const size_t letters = b[at + 1];
      at += 2;
      if (at + letters >= b.size()) break;
      word.append(reinterpret_cast<const char*>(&b[at]), letters);
      at += letters;
      const size_t sounds = b[at++];
      if (at + sounds > b.size()) break;
      words_.push_back({uint32_t(text_.size()), uint8_t(word.size()), uint8_t(sounds)});
      text_ += word;
      text_.append(reinterpret_cast<const char*>(b.data() + at), sounds);
      at += sounds;
    }
  }
  bool Find(std::string_view w, Sounds& out) const {
    const auto it = std::lower_bound(words_.begin(), words_.end(), w,
                                     [&](const Entry& e, std::string_view x) { return Letters(e) < x; });
    if (it == words_.end() || Letters(*it) != w) return false;
    out.clear();
    for (size_t i = 0; i < it->sounds; ++i) {
      const uint8_t s = uint8_t(text_[it->at + it->letters + i]);
      if (s < kSounds) out.push_back(Sound(s));
    }
    return true;
  }

 private:
  struct Entry {
    uint32_t at;
    uint8_t letters, sounds;
  };
  std::string_view Letters(const Entry& e) const { return std::string_view(text_).substr(e.at, e.letters); }
  std::vector<Entry> words_;
  std::string text_;
};

// What the dictionary lacks, or says otherwise, and songs sing.
bool SungWord(const std::string& w, Sounds& out) {
  struct Word {
    std::string_view word;
    std::initializer_list<Sound> sounds;
  };
  static const Word kWords[] = {
      {"woah", {kW, kOW, kAH}}, {"whoah", {kW, kOW, kAH}}, {"oh", {kOW}},       {"ooh", {kUW}},
      {"ahh", {kAA}},           {"aah", {kAA}},            {"mm", {kM}},        {"hm", {kM}},
      {"mmm", {kM}},            {"hmm", {kM}},             {"sh", {kSH}},       {"shh", {kSH}},
      {"nah", {kN, kAA}},       {"doo", {kD, kUW}},        {"ima", {kAY, kM, kAH}}, {"buh", {kB, kAH}},
      {"huah", {kHH, kAA}},     {"fa", {kF, kAA}},         {"ya", {kY, kAA}}};
  for (const Word& k : kWords) {
    if (k.word == w) return out = k.sounds, true;
  }
  return false;
}

void Put(Sounds& out, Sound s) {
  if (out.empty() || out.back() != s) out.push_back(s);
}

// An English word or a piece of one, by its spelling.
Sounds EnglishSpelling(const std::string& w) {
  Sounds out;
  const size_t n = w.size();
  auto long_at = [&](size_t i) {  // "lone", "time": the vowel's own name, the last e not heard
    return i + 3 == n && !Vowel(w[i + 1]) && w[i + 1] != 'w' && w[i + 1] != 'x' && w[i + 2] == 'e';
  };
  struct Rule {
    std::string_view letters;
    std::initializer_list<Sound> sounds;
  };
  static const Rule kRules[] = {
      {"eigh", {kEY}},    {"ough", {kAO}},     {"augh", {kAO}},       {"tion", {kSH, kAH, kN}}, {"sion", {kSH, kAH, kN}},
      {"igh", {kAY}},     {"ould", {kUH, kD}}, {"ind", {kAY, kN, kD}}, {"ild", {kAY, kL, kD}},  {"old", {kOW, kL, kD}},
      {"oll", {kOW, kL}}, {"all", {kAO, kL}},  {"air", {kEH, kR}},    {"are", {kEH, kR}},       {"ear", {kIH, kR}},
      {"eer", {kIH, kR}}, {"ore", {kAO, kR}},  {"ire", {kAY, kER}},   {"ure", {kUH, kR}},       {"ai", {kEY}},
      {"ay", {kEY}},      {"ei", {kEY}},       {"ey", {kIY}},         {"ee", {kIY}},            {"ea", {kIY}},
      {"ie", {kIY}},      {"oa", {kOW}},       {"ow", {kOW}},         {"oe", {kOW}},            {"ou", {kAW}},
      {"oo", {kUW}},      {"au", {kAO}},       {"aw", {kAO}},         {"oi", {kOY}},            {"oy", {kOY}},
      {"ew", {kUW}},      {"ue", {kUW}},       {"ui", {kUW}},         {"er", {kER}},            {"ir", {kER}},
      {"ur", {kER}},      {"ar", {kAA, kR}},   {"or", {kAO, kR}},     {"ph", {kF}},             {"th", {kTH}},
      {"sh", {kSH}},      {"ch", {kCH}},       {"gh", {}},            {"kn", {kN}},             {"wh", {kW}},
      {"wr", {kR}},       {"ck", {kK}},        {"qu", {kK, kW}},      {"ng", {kNG}},            {"x", {kK, kS}}};
  for (size_t i = 0; i < n;) {
    const Rule* rule = nullptr;
    for (const Rule& r : kRules) {
      if (w.compare(i, r.letters.size(), r.letters) != 0) continue;
      // "are", "ore" and the like only at the end; "ind" not before a vowel.
      const size_t end = i + r.letters.size();
      if (r.letters.size() == 3 && r.letters.back() == 'e' && end != n) continue;
      if ((r.letters == "ind" || r.letters == "ild") && end != n) continue;
      rule = &r;
      break;
    }
    if (rule) {
      for (Sound s : rule->sounds) Put(out, s);
      i += rule->letters.size();
      continue;
    }
    const char next = i + 1 < n ? w[i + 1] : 0;
    const bool last = i + 1 == n;
    switch (w[i]) {
      case 'a': Put(out, long_at(i) ? kEY : last && n > 1 ? kAH : kAE); break;
      case 'e':
        if (last && std::any_of(out.begin(), out.end(), IsVowel)) break;
        Put(out, long_at(i) || (last && n > 1) ? kIY : kEH);
        break;
      case 'i': Put(out, long_at(i) ? kAY : last && n > 1 ? kIY : kIH); break;
      case 'o': Put(out, long_at(i) || last ? kOW : kAA); break;
      case 'u': Put(out, long_at(i) || last ? kUW : kAH); break;
      case 'y': Put(out, Vowel(next) ? kY : kIY); break;
      case 'c': Put(out, next == 'e' || next == 'i' || next == 'y' ? kS : kK); break;
      case 'b': Put(out, kB); break;
      case 'd': Put(out, kD); break;
      case 'f': Put(out, kF); break;
      case 'g': Put(out, kG); break;
      case 'h': Put(out, kHH); break;
      case 'j': Put(out, kJH); break;
      case 'k': case 'q': Put(out, kK); break;
      case 'l': Put(out, kL); break;
      case 'm': Put(out, kM); break;
      case 'n': Put(out, kN); break;
      case 'p': Put(out, kP); break;
      case 'r': Put(out, kR); break;
      case 's': Put(out, kS); break;
      case 't': Put(out, kT); break;
      case 'v': Put(out, kV); break;
      case 'w': Put(out, kW); break;
      case 'z': Put(out, kZ); break;
      default: break;
    }
    ++i;
  }
  return out;
}

// A whole English word: the dictionary's, else by its spelling. False: by its spelling.
bool EnglishWord(std::string w, Sounds& out) {
  static const Dictionary dictionary;
  while (!w.empty() && w.front() == '\'') w.erase(w.begin());
  if (SungWord(NoApostrophe(w), out) || dictionary.Find(w, out) || dictionary.Find(NoApostrophe(w), out)) return true;
  w = NoApostrophe(w);
  if (w.size() > 4 && w.ends_with("in") && dictionary.Find(w + "g", out) && !out.empty()) {  // "burnin'"
    out.back() = kN;
    return true;
  }
  // "ohhh", "yeeeah": a letter repeated, twice and then once.
  for (const size_t most : {size_t(2), size_t(1)}) {
    std::string s;
    size_t same = 0;
    for (const char c : w) {
      same = !s.empty() && s.back() == c ? same + 1 : 1;
      if (same <= most) s += c;
    }
    if (s != w && (SungWord(s, out) || dictionary.Find(s, out))) return true;
  }
  out = EnglishSpelling(w);
  return false;
}

// A word as it is written: Spanish's letters, near enough for Portuguese's and Italian's.
Sounds AsWritten(const std::string& w) {
  Sounds out;
  const size_t n = w.size();
  auto vowel = [](char c) { return c == 'a' ? kAA : c == 'e' ? kEH : c == 'i' ? kIY : c == 'o' ? kAO : kUW; };
  for (size_t i = 0; i < n; ++i) {
    const char c = w[i];
    const char next = i + 1 < n ? w[i + 1] : 0, then = i + 2 < n ? w[i + 2] : 0;
    const bool soft = next == 'e' || next == 'i';
    if (Vowel(c)) {
      if (c == 'u' && i > 0 && (w[i - 1] == 'q' || w[i - 1] == 'g') && soft) continue;
      const bool closes = (next == 'i' || next == 'u' || next == 'y') && !Vowel(then);
      if (closes && (c == 'a' || c == 'e' || c == 'o')) {  // the mouth goes from one to the other: "hay", "causa", "rey"
        if (next == 'u') {
          if (c == 'a') {
            Put(out, kAW);
          } else {
            Put(out, vowel(c));
            Put(out, kW);
          }
        } else {
          Put(out, c == 'a' ? kAY : c == 'e' ? kEY : kOY);
        }
        ++i;
      } else if ((c == 'i' || c == 'u') && Vowel(next) && next != c) {  // "tiempo", "fuego"
        Put(out, c == 'i' ? kY : kW);
      } else {
        Put(out, vowel(c));
      }
      continue;
    }
    switch (c) {
      case 'b': case 'v': Put(out, kB); break;
      case 'c':
        if (next == 'h') {
          Put(out, kCH);
          ++i;
        } else {
          Put(out, soft ? kS : kK);
        }
        break;
      case 'd': Put(out, kD); break;
      case 'f': Put(out, kF); break;
      case 'g': Put(out, soft ? kHH : kG); break;
      case 'j': case 'x': Put(out, kHH); break;
      case 'k': case 'q': Put(out, kK); break;
      case 'l':
        if (next == 'l') {
          Put(out, kY);
          ++i;
        } else {
          Put(out, kL);
        }
        break;
      case 'm': Put(out, kM); break;
      case 'n': Put(out, kN); break;
      case 'p': Put(out, kP); break;
      case 'r': Put(out, kL); break;  // the tongue's, not English's round one
      case 's': case 'z': Put(out, kS); break;
      case 't': Put(out, kT); break;
      case 'w': Put(out, kW); break;
      case 'y': Put(out, Vowel(next) ? kY : kIY); break;
      default: break;
    }
  }
  return out;
}

// --- the syllables ----------------------------------------------------------------------------------------------------

// A syllable: its vowel and the consonants round it. A hum has a consonant for its vowel.
struct Syllable {
  Sounds before;
  Sound vowel = kSounds;
  Sounds after;
  double start = 0, end = 0;
};

std::vector<Syllable> Split(const Sounds& sounds) {
  std::vector<Syllable> out;
  Sounds waiting;
  for (const Sound s : sounds) {
    if (!IsVowel(s)) {
      waiting.push_back(s);
      continue;
    }
    out.push_back({waiting, s, {}});
    waiting.clear();
  }
  if (!out.empty()) {
    out.back().after = waiting;
  } else if (!waiting.empty()) {
    out.push_back({{}, waiting.back(), {}});
  }
  return out;
}

// How long a syllable is sung when the next one starts `apart` ms after it: Rock Band's singers' median (53,000).
double SungFor(double apart) {
  static constexpr double kApart[] = {0, 100, 200, 300, 425, 600, 850, 1250, 2000, 3700};
  static constexpr double kLength[] = {50, 83, 122, 186, 280, 389, 480, 526, 706, 816};
  for (size_t i = 1; i < std::size(kApart); ++i) {
    if (apart > kApart[i]) continue;
    const double f = (apart - kApart[i - 1]) / (kApart[i] - kApart[i - 1]);
    return kLength[i - 1] + (kLength[i] - kLength[i - 1]) * f;
  }
  return kLength[std::size(kLength) - 1];
}

// The lyrics' syllables with their times.
std::vector<Syllable> SyllablesOf(const std::vector<Lyric>& lyrics) {
  const bool english = EnglishLyrics(lyrics);
  // An English word is read whole, its pieces put together; the others' pieces as they are.
  using Pieces = std::vector<std::pair<size_t, std::string>>;  // the lyric it is in, its letters
  std::vector<Pieces> words;
  bool open = false;
  for (size_t i = 0; i < lyrics.size(); ++i) {
    if (!(lyrics[i].start >= 0)) continue;
    const std::vector<std::string> in = LyricWords(lyrics[i].text);
    for (size_t k = 0; k < in.size(); ++k) {
      if (k > 0 || !open || !english || words.back().size() >= 8) words.emplace_back();
      words.back().emplace_back(i, in[k]);
    }
    if (in.empty()) continue;
    const size_t last = lyrics[i].text.find_last_not_of("#^$/%* \t");
    open = last != std::string::npos && (lyrics[i].text[last] == '-' || lyrics[i].text[last] == '=');
  }

  std::vector<std::vector<Syllable>> sung(lyrics.size());
  auto give = [&](size_t lyric, const std::vector<Syllable>& s) { sung[lyric].insert(sung[lyric].end(), s.begin(), s.end()); };
  for (const Pieces& pieces : words) {
    if (!english) {
      for (const auto& [lyric, letters] : pieces) give(lyric, Split(AsWritten(NoApostrophe(letters))));
      continue;
    }
    std::string whole;
    for (const auto& [lyric, letters] : pieces) whole += letters;
    Sounds sounds;
    const bool known = EnglishWord(whole, sounds);
    const std::vector<Syllable> all = Split(sounds);
    const size_t n = pieces.size();
    if (n > 1 && (!known || all.size() < n)) {
      // Sung in more pieces than it is said in, or not known: each by itself.
      for (const auto& [lyric, letters] : pieces) give(lyric, Split(EnglishSpelling(NoApostrophe(letters))));
      continue;
    }
    // Said in more than it is sung in: the pieces with more vowels written take them.
    size_t at = 0;
    for (size_t k = 0; k < n; ++k) {
      size_t take = all.size() - at;
      if (k + 1 < n) {
        const size_t written = Split(EnglishSpelling(NoApostrophe(pieces[k].second))).size();
        take = std::clamp<size_t>(written, 1, take - (n - 1 - k));
      }
      give(pieces[k].first, {all.begin() + std::ptrdiff_t(at), all.begin() + std::ptrdiff_t(at + take)});
      at += take;
    }
  }

  std::vector<Syllable> out;
  for (size_t i = 0; i < lyrics.size(); ++i) {
    if (sung[i].empty()) continue;
    const Lyric& l = lyrics[i];
    double apart = 1e9;
    for (size_t k = i + 1; k < lyrics.size() && apart == 1e9; ++k) {
      if (lyrics[k].start > l.start) apart = lyrics[k].start - l.start;
    }
    const double n = double(sung[i].size());
    const bool ends = l.end > l.start;
    // The time from a syllable to the next one in the lyric, and how long the last is sung.
    double step, last;
    if (ends && l.exact) {
      step = last = std::max(60.0, std::min(l.end - l.start, apart)) / n;
    } else {
      // A whole word or a line in one lyric: at an even pace, most of the time there is.
      const double room = ends ? std::min(apart, l.end - l.start) : apart;
      step = std::min(apart / n, std::clamp(0.8 * room / n, 130.0, 300.0));
      last = SungFor(apart - step * (n - 1));
      if (ends) last = std::min(last, std::max(l.end - l.start - step * (n - 1), 60.0));
    }
    for (size_t k = 0; k < sung[i].size(); ++k) {
      Syllable s = sung[i][k];
      s.start = l.start + step * double(k);
      s.end = s.start + std::max(60.0, k + 1 < sung[i].size() && !(ends && l.exact) ? SungFor(step) : last);
      out.push_back(std::move(s));
    }
  }
  std::stable_sort(out.begin(), out.end(), [](const Syllable& a, const Syllable& b) { return a.start < b.start; });
  return out;
}

// Numbers that are the same for the same song.
struct Random {
  uint32_t s;
  float operator()(float a, float b) {
    s = s * 1664525u + 1013904223u;
    return a + (b - a) * float(s >> 8) / float(1 << 24);
  }
};

// --- the mouth --------------------------------------------------------------------------------------------------------

// A moment of the mouth: its shapes' weights (null: at rest), and whether it stays when another is too near.
struct MouthKey {
  double t;
  const float* shapes;
  int rank;
  float amount = 1;
};

// Rock Band's singers' timing, fitted to 170 songs (ms): the consonants go before the note, the vowel just before it.
constexpr double kConsonant = -130, kConsonantStep = 34, kVowelStart = -40, kVowelNext = 20, kVowelEnd = -240;
constexpr double kCoda = -75, kCodaStep = 46, kOpens = -355, kCloses = 370, kPause = 490, kTight = 35;

template <typename Strong>
std::vector<MouthKey> MouthKeys(const std::vector<Syllable>& syllables, const Strong& strong) {
  std::vector<MouthKey> keys;
  auto rank = [](Sound s) { return s == kM || s == kB || s == kP || s == kF || s == kV ? 3 : 1; };
  for (size_t i = 0; i < syllables.size(); ++i) {
    const Syllable& s = syllables[i];
    const double before = i ? s.start - syllables[i - 1].end : 1e9;
    const double after = i + 1 < syllables.size() ? syllables[i + 1].start - s.end : 1e9;
    Sounds onset = s.before;
    std::erase(onset, kHH);
    if (before > kPause) {
      keys.push_back({s.start + kOpens - kConsonantStep * double(std::max<size_t>(onset.size(), 1) - 1), nullptr, 0});
    }
    for (size_t k = 0; k < onset.size(); ++k) {
      keys.push_back({s.start + kConsonant - kConsonantStep * double(onset.size() - 1 - k), kBefore[onset[k]], rank(onset[k])});
    }
    const bool hum = !IsVowel(s.vowel);
    // The shapes are means, flatter than any one singer's: a long note and a hard one open the mouth more.
    const float amount = hum ? 1.0f : 0.94f + 0.16f * strong(s.start) + 0.3f * float(std::clamp((s.end - s.start - 150) / 450, 0.0, 1.0));
    auto vowel = [&](size_t k) { return hum ? kBefore[s.vowel] : kVowel[s.vowel][k]; };
    keys.push_back({s.start + kVowelStart, vowel(0), 2, amount});
    const double end = s.end + kVowelEnd;
    if (end > s.start + kVowelNext || s.end - s.start > 140) keys.push_back({s.start + kVowelNext, vowel(1), 0, amount});
    if (end > s.start + kVowelNext + 80) keys.push_back({end, vowel(2), 0, amount});
    for (size_t k = 0; k < s.after.size(); ++k) {
      keys.push_back({s.end + kCoda + kCodaStep * double(k), kAfter[s.after[k]], rank(s.after[k])});
    }
    if (after > kPause) {
      keys.push_back({s.end + kCloses + kCodaStep * double(std::max<size_t>(s.after.size(), 1) - 1), nullptr, 0});
    }
  }
  std::stable_sort(keys.begin(), keys.end(), [](const MouthKey& a, const MouthKey& b) { return a.t < b.t; });
  std::vector<MouthKey> out;
  for (const MouthKey& k : keys) {
    bool keep = true;
    while (keep && !out.empty() && k.t - out.back().t < kTight) {
      if (k.rank > out.back().rank) {
        out.pop_back();
      } else {
        keep = false;
      }
    }
    if (keep) out.push_back(k);
  }
  return out;
}

// --- the face ---------------------------------------------------------------------------------------------------------

// The whole song's face in Rock Band's shapes, a weight each, as its own songs have it: the mouth over the sounds and,
// as its singers do, the eyes half closed and shut on long notes, the brows held a second or two.
RockBandFace FaceOf(const std::vector<Syllable>& syllables, const std::vector<std::pair<double, float>>& force) {
  constexpr double kFrameMs = 1000.0 / 30;
  constexpr size_t kMouths = std::size(kShapes);
  constexpr size_t kBlink = kMouths * 2, kDown = kBlink + 1, kAngry = kBlink + 2, kPouty = kBlink + 3, kDramatic = kBlink + 4;
  constexpr size_t kAll = kBlink + 5;
  double song_end = 0;
  for (const Syllable& s : syllables) song_end = std::max(song_end, s.end);
  const size_t frames = size_t((song_end + 2000) / kFrameMs) + 1;
  std::vector<std::array<float, kAll>> w(frames, std::array<float, kAll>{});
  auto frame = [&](double ms) { return size_t(std::clamp(ms / kFrameMs, 0.0, double(frames - 1))); };
  auto strong = [&](double ms) {
    float f = 0.6f;
    for (const auto& [t, x] : force) {
      if (t <= ms + 300) f = x;
    }
    return f;
  };

  const std::vector<MouthKey> keys = MouthKeys(syllables, strong);
  for (size_t i = 0; i + 1 < keys.size(); ++i) {
    const MouthKey &a = keys[i], &b = keys[i + 1];
    // The loud shape's share (_hi), as its songs': 0.2 in a soft one, 0.4 in a hard one.
    const float loud = 0.15f + 0.27f * strong(a.t);
    for (size_t t = size_t(std::max(0.0, std::ceil(a.t / kFrameMs))); t < frames && double(t) * kFrameMs < b.t; ++t) {
      const float f = float((double(t) * kFrameMs - a.t) / (b.t - a.t));
      for (size_t s = 0; s < kMouths; ++s) {
        const float x = (a.shapes ? a.shapes[s] * a.amount * (1 - f) : 0) + (b.shapes ? b.shapes[s] * b.amount * f : 0);
        w[t][s * 2] = x * (1 - loud);
        w[t][s * 2 + 1] = x * loud;
      }
    }
  }

  // A shape held from a time to another, with a little to come and to go.
  auto hold = [&](size_t shape, double from, double to, float amount, double rise = 130, double fall = 200) {
    for (size_t t = frame(from - rise); t <= frame(to + fall); ++t) {
      const double ms = double(t) * kFrameMs;
      const float f = float(std::min({1.0, (ms - from + rise) / rise, (to + fall - ms) / fall}));
      if (f > 0) w[t][shape] = std::max(w[t][shape], amount * f);
    }
  };
  Random random{uint32_t(syllables.size()) * 2654435761u + 7u};
  double brow_until = -1e9, shut_until = -1e9, blink = 0;
  for (size_t i = 0; i < syllables.size();) {
    size_t stop = i + 1;  // a phrase: no pause in it
    while (stop < syllables.size() && syllables[stop].start - syllables[stop - 1].end < 900) ++stop;
    const double from = syllables[i].start - 250, to = syllables[stop - 1].end + 250;
    hold(kBlink, from, to, 0.2f, 250, 350);
    for (size_t k = i; k < stop; ++k) {
      const Syllable& s = syllables[k];
      const double length = s.end - s.start;
      const float f = strong(s.start);
      if (s.start >= brow_until) {
        brow_until = std::min(to, s.start + random(900, 2600));
        const float which = random(0, 1), much = random(0.75f, 1.1f);
        if (which < 0.28f + 0.4f * f) {
          hold(kDown, s.start - 60, brow_until, 0.6f * much);
          hold(kAngry, s.start - 60, brow_until, (0.35f + 0.4f * f) * much);
        } else if (which < 0.9f) {
          hold(kPouty, s.start - 60, brow_until, 0.7f * much);
        } else {
          hold(kDramatic, s.start - 60, brow_until, 0.5f * much);
        }
      }
      if (s.start >= shut_until + 1200 && random(0, 1) < (length > 1000 ? 0.6f : length > 600 ? 0.4f : 0.025f)) {
        shut_until = std::min(to, std::max(s.end - 60, s.start + random(700, 1900)));
        hold(kBlink, s.start, shut_until, 0.8f, 130, 170);
      }
    }
    for (blink = std::max(blink, from + random(300, 2500)); blink < to; blink += random(2200, 6500)) {
      static constexpr float kShut[] = {0.6f, 1, 1, 0.5f};
      for (size_t k = 0, t = frame(blink); k < std::size(kShut) && t + k < frames; ++k) {
        w[t + k][kBlink] = std::max(w[t + k][kBlink], kShut[k]);
      }
    }
    i = stop;
  }

  RockBandFace out;
  for (const std::string_view s : kShapes) {
    out.shapes.push_back(std::string(s) + "_lo");
    out.shapes.push_back(std::string(s) + "_hi");
  }
  for (const char* s : {"Blink", "Brow_down", "Brow_aggressive", "Brow_pouty", "Brow_dramatic"}) out.shapes.push_back(s);
  out.frames.resize(frames);
  std::array<uint8_t, kAll> now{};
  for (size_t t = 0; t < frames; ++t) {
    for (size_t s = 0; s < kAll; ++s) {
      const uint8_t x = uint8_t(std::lround(std::clamp(w[t][s], 0.0f, 1.0f) * 255));
      if (x != now[s]) out.frames[t].emplace_back(uint8_t(s), now[s] = x);
    }
  }
  return out;
}

// --- the .ska ---------------------------------------------------------------------------------------------------------

constexpr int kFirstBone = 63, kBones = 30;
// The face at rest is the bind: no turn but the head's own.
constexpr float kBindZ = -0.021f;

struct Key {
  int t;  // 60ths of a second
  std::array<float, 3> v;
};

// Keys that the line between their neighbours gives are left out.
void Thin(std::vector<Key>& keys, float allowed) {
  if (keys.size() < 3) return;
  std::vector<Key> out{keys.front()};
  size_t last = 0;
  for (size_t i = 1; i + 1 < keys.size(); ++i) {
    // Would a line from the last kept key to the next one pass by all those between?
    bool flat = true;
    const Key &a = keys[last], &b = keys[i + 1];
    for (size_t k = last + 1; k <= i && flat; ++k) {
      const float f = float(keys[k].t - a.t) / float(b.t - a.t);
      for (int c = 0; c < 3; ++c) flat &= std::fabs(a.v[c] + (b.v[c] - a.v[c]) * f - keys[k].v[c]) <= allowed;
    }
    if (flat) continue;
    out.push_back(keys[i]);
    last = i;
  }
  out.push_back(keys.back());
  keys = std::move(out);
}

using Bytes = std::vector<uint8_t>;
void Put16(Bytes& b, size_t at, uint32_t v) {
  b[at] = uint8_t(v >> 8);
  b[at + 1] = uint8_t(v);
}
void Put32(Bytes& b, size_t at, uint32_t v) {
  Put16(b, at, v >> 16);
  Put16(b, at + 2, v);
}
void PutF(Bytes& b, size_t at, float f) {
  uint32_t v;
  std::memcpy(&v, &f, 4);
  Put32(b, at, v);
}

// A face animation: 128 bones of which 63 to 92 move, each with its keys (turns: 60ths of a second and three s16;
// places: four floats).
Bytes Ska(const std::array<std::vector<Key>, kBones>& turns, const std::array<std::vector<Key>, kBones>& places, int ticks) {
  Bytes b(0x100, 0);
  auto pad = [&](size_t n) { b.resize((b.size() + n - 1) / n * n, 0); };
  uint32_t turn_keys = 0, place_keys = 0;
  std::array<uint16_t, kBones> turn_size{}, place_size{};
  std::array<uint32_t, kBones> turns_at{};
  for (int i = 0; i < kBones; ++i) {
    turns_at[size_t(i)] = uint32_t(b.size() - 0x100);
    for (const Key& k : turns[size_t(i)]) {
      const size_t at = b.size();
      b.resize(at + 8);
      Put16(b, at, uint32_t(k.t));
      for (int c = 0; c < 3; ++c) Put16(b, at + 2 + 2 * size_t(c), uint16_t(int16_t(std::lround(k.v[size_t(c)] * 32767.0f))));
    }
    turn_size[size_t(i)] = uint16_t(turns[size_t(i)].size() * 8);
    turn_keys += uint32_t(turns[size_t(i)].size());
    pad(16);
  }
  pad(0x80);
  const size_t places_at = b.size();
  for (int i = 0; i < kBones; ++i) {
    for (const Key& k : places[size_t(i)]) {
      const size_t at = b.size();
      b.resize(at + 16);
      PutF(b, at, float(k.t));
      for (int c = 0; c < 3; ++c) PutF(b, at + 4 + 4 * size_t(c), k.v[size_t(c)]);
    }
    place_size[size_t(i)] = uint16_t(places[size_t(i)].size() * 16);
    place_keys += uint32_t(places[size_t(i)].size());
  }
  pad(0x80);
  const size_t turn_sizes = b.size();
  b.resize(b.size() + 0x200, 0);
  for (int i = 0; i < kBones; ++i) {
    Put16(b, turn_sizes + 2 * size_t(kFirstBone + i), turn_size[size_t(i)]);
    Put16(b, turn_sizes + 0x100 + 2 * size_t(kFirstBone + i), place_size[size_t(i)]);
  }
  // The bones it moves; then, for every twentieth of it, where each bone's turn is to be looked for: its last key
  // before that moment (the disc's rule, 19,006 of its 19,200; the rest are a rounding).
  const size_t mask = b.size();
  b.resize(b.size() + 0x64, 0);
  Put32(b, mask, 128);
  Put32(b, mask + 8, 0x80000000u);
  Put32(b, mask + 12, 0x1FFFFFFFu);
  const size_t tables = mask + 0x14;
  for (uint32_t i = 0; i < 20; ++i) Put32(b, tables + 4 * size_t(i), 0x50 + 0x200 * i);
  b.resize(tables + 0x50 + 20 * 0x200, 0xFF);
  for (int i = 0; i < 20; ++i) {
    for (int bone = 0; bone < kBones; ++bone) {
      const std::vector<Key>& keys = turns[size_t(bone)];
      uint32_t key = 0;
      while (key + 1 < keys.size() && keys[key + 1].t < (ticks * i + 10) / 20) ++key;
      Put32(b, tables + 0x50 + 0x200 * size_t(i) + 4 * size_t(kFirstBone + bone), turns_at[size_t(bone)] + 8 * key);
    }
  }

  Put32(b, 0x00, uint32_t(b.size()));
  Put32(b, 0x04, 0x20);
  Put32(b, 0x08, 0x1F4);
  Put32(b, 0x0C, uint32_t(tables));
  Put32(b, 0x10, 0xFFFFFFFFu);
  Put32(b, 0x14, 0xFFFFFFFFu);
  Put32(b, 0x18, uint32_t(mask));
  Put32(b, 0x20, 0x68);
  Put32(b, 0x24, 0x964B5000u);
  PutF(b, 0x28, float(ticks) / 60.0f);
  Put16(b, 0x2C, 128);
  Put16(b, 0x2E, turn_keys);
  for (size_t at : {size_t(0x30), size_t(0x50)}) {
    Put32(b, at + 0x0C, 0x3F800000u);
    Put32(b, at + 0x10, 0xBEFFFFFDu);
    Put32(b, at + 0x14, 0xBEFFFFFEu);
    Put32(b, at + 0x18, 0xBF000000u);
    Put32(b, at + 0x1C, 0x3F000001u);
  }
  Put16(b, 0x70, place_keys);
  Put32(b, 0x74, 0xFFFFFFFFu);
  Put32(b, 0x78, 0x100);
  Put32(b, 0x7C, uint32_t(places_at));
  Put32(b, 0x80, uint32_t(turn_sizes));
  Put32(b, 0x84, uint32_t(turn_sizes + 0x100));
  return b;
}

// Where the eyes look: ahead, and now and then a little aside.
struct Gaze {
  int t;
  float side, up;
};
std::vector<Gaze> Wander(int ticks, Random& random) {
  auto tick = [](double ms) { return int(std::lround(ms * 60 / 1000)); };
  std::vector<Gaze> gaze{{0, 0, 0}};
  for (int t = tick(random(700, 1600)); t + 8 < ticks; t += tick(random(1000, 2800))) {
    const bool ahead = random(0, 1) < 0.55f;
    const Gaze to{t + 4, ahead ? 0.f : random(-0.10f, 0.10f), ahead ? 0.f : random(-0.03f, 0.03f)};
    gaze.push_back({t, gaze.back().side, gaze.back().up});
    gaze.push_back(to);
  }
  return gaze;
}

}  // namespace

FaceClip FaceClipOf(uint32_t start_ms, std::span<const FaceFrame> frames) {
  const int ticks = std::max(1, int(frames.size()) - 1) * 2;
  Random random{start_ms * 2654435761u + 7u};
  const std::vector<Gaze> gaze = Wander(ticks, random);
  std::array<std::vector<Key>, kBones> turns, places;
  for (size_t i = 0; i < size_t(kBones); ++i) {
    const int bone = kFirstBone + int(i);
    if (bone == 64 || bone == 65) {
      for (const Gaze& g : gaze) {
        const int t = std::min(g.t, ticks);
        if (!turns[i].empty() && t <= turns[i].back().t) continue;
        turns[i].push_back({t, {g.side, 0, kBindZ + g.up}});
      }
      if (turns[i].back().t < ticks) turns[i].push_back({ticks, {gaze.back().side, 0, kBindZ + gaze.back().up}});
      places[i] = {{0, {0, 0, 0}}, {ticks, {0, 0, 0}}};
    } else {
      for (size_t k = 0; k < frames.size(); ++k) {
        const float* v = frames[k].v[i];
        turns[i].push_back({int(k) * 2, {v[0], v[1], kBindZ + v[2]}});
        places[i].push_back({int(k) * 2, {v[3], v[4], v[5]}});
      }
    }
    Thin(turns[i], 0.006f);
    Thin(places[i], 0.0006f);
  }
  FaceClip clip;
  clip.start_ms = start_ms;
  clip.length_ms = uint32_t(ticks * 1000 / 60);
  clip.ska = Ska(turns, places, ticks);
  return clip;
}

bool EnglishLyrics(const std::vector<Lyric>& lyrics) {
  static const std::unordered_set<std::string_view> kEnglish = {"the", "you",  "and", "to",   "my",   "i",   "im",  "is",
                                                                "of",  "it",   "that", "your", "with", "all", "we",  "this",
                                                                "be",  "dont", "are", "for",  "what", "its", "they", "was"};
  static const std::unordered_set<std::string_view> kWritten = {"que", "de",  "el",  "la",  "y",   "mi",  "tu",  "te", "un",
                                                                "los", "se",  "en",  "por", "con", "las", "lo",  "es", "si",
                                                                "una", "yo",  "su",  "je",  "les", "et",  "che", "di", "il",
                                                                "und", "ich", "der", "das", "nao", "eu",  "o",   "da", "le"};
  int english = 0, written = 0;
  for (const Lyric& l : lyrics) {
    if (!l.text.empty() && l.text.back() == '-') continue;  // a piece of a word
    for (const std::string& word : LyricWords(l.text)) {
      const std::string w = NoApostrophe(word);
      english += int(kEnglish.count(w));
      written += int(kWritten.count(w));
    }
  }
  return english > written;
}

RockBandFace MakeLyricFace(const std::vector<Lyric>& lyrics, const std::vector<std::pair<double, float>>& force) {
  const std::vector<Syllable> syllables = SyllablesOf(lyrics);
  if (syllables.empty() || syllables.back().start > 6e6) return {};
  return FaceOf(syllables, force);
}

std::vector<FaceClip> MakeFaceClips(const std::vector<Lyric>& lyrics, const std::vector<std::pair<double, float>>& force) {
  const RockBandFace face = MakeLyricFace(lyrics, force);
  if (face.frames.empty()) return {};
  return MakeRockBandFaceClips({face}, {});
}

}  // namespace launcher
