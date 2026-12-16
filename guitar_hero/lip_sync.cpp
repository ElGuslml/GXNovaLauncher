// lip_sync.h.

#include "lip_sync.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace launcher {
namespace {

// --- the letters ------------------------------------------------------------------------------------------------------

// A lyric's words in small letters: the accents off (but the n with its tilde, as N), an apostrophe dropped, anything
// else a space.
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
  for (wchar_t c : apart) {
    if (c == L'<') tag = true;
    if (tag) {
      if (c == L'>') tag = false;
      continue;
    }
    if (c >= 0x0300 && c <= 0x036F) continue;
    if (c == L'\'' || c == 0x2019) continue;
    if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a');
    if (c >= L'a' && c <= L'z') {
      word += char(c);
    } else if (!word.empty()) {
      out.push_back(std::move(word));
      word.clear();
    }
  }
  if (!word.empty()) out.push_back(std::move(word));
  return out;
}

bool Vowel(char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u'; }

// The words a rule would misread, the commonest of the songs'.
const std::unordered_map<std::string_view, std::string_view>& EnglishWords() {
  static const std::unordered_map<std::string_view, std::string_view> words = {
      {"the", "La"},      {"a", "a"},         {"i", "AI"},       {"im", "AIM"},      {"ill", "AIL"},     {"ive", "AIF"},
      {"id", "AIL"},      {"you", "IU"},      {"youre", "IO"},   {"your", "IO"},     {"youll", "IUL"},   {"youve", "IUF"},
      {"my", "MAI"},      {"me", "MI"},       {"we", "UI"},      {"were", "UO"},     {"well", "UEL"},    {"weve", "UIF"},
      {"he", "I"},        {"shes", "SIS"},    {"she", "SI"},     {"be", "MI"},       {"to", "LU"},       {"too", "LU"},
      {"two", "LU"},      {"do", "LU"},       {"who", "U"},      {"of", "aF"},       {"was", "UaS"},     {"what", "UaL"},
      {"are", "A"},       {"is", "IS"},       {"have", "AF"},    {"live", "LIF"},    {"love", "LaF"},    {"come", "aM"},
      {"some", "SaM"},    {"one", "UaL"},     {"gone", "OL"},    {"done", "LaL"},    {"none", "LaL"},    {"does", "LaS"},
      {"said", "SEL"},    {"says", "SES"},    {"there", "LE"},   {"their", "LE"},    {"theyre", "LE"},   {"where", "UE"},
      {"they", "LEI"},    {"eyes", "AIS"},    {"eye", "AI"},     {"now", "LAU"},     {"how", "AU"},      {"down", "LAUL"},
      {"town", "LAUL"},   {"crowd", "AUL"},   {"crown", "AUL"},  {"brown", "MAUL"},  {"power", "MAUa"},  {"flower", "FLAUa"},
      {"great", "EIL"},   {"break", "MEI"},   {"heart", "AL"},   {"dead", "LEL"},    {"head", "EL"},     {"bread", "MEL"},
      {"death", "LEL"},   {"breath", "MEL"},  {"instead", "ISLEL"}, {"ready", "ELI"}, {"through", "LU"}, {"could", "UL"},
      {"would", "UUL"},   {"should", "SUL"},  {"over", "OUFa"},  {"never", "LEFa"},  {"ever", "EFa"},    {"every", "EFI"},
      {"heaven", "EFaL"}, {"give", "IF"},     {"world", "UOL"},  {"word", "UOL"},    {"words", "UOLS"},  {"work", "UO"},
      {"blood", "MLaL"},  {"flood", "FLaL"},  {"again", "aEL"},  {"been", "MIL"},    {"people", "MIMOL"},{"woman", "UUMaL"},
      {"oh", "OU"},       {"ooh", "U"},       {"yeah", "IE"},    {"hey", "EI"},      {"whoa", "UOU"},    {"woah", "UOU"},
      {"nothing", "LaLI"},{"something", "SaMLI"}, {"other", "aLa"}, {"mother", "MaLa"}, {"brother", "MaLa"}, {"another", "aLaLa"},
      {"dont", "LOUL"},   {"wont", "UOUL"},   {"cant", "AL"},    {"want", "UOL"},    {"why", "UAI"},     {"by", "MAI"},
      {"cry", "AI"},      {"fly", "FLAI"},    {"sky", "SAI"},    {"try", "LAI"},     {"dry", "LAI"},     {"buy", "MAI"},
      {"high", "AI"},     {"ah", "A"},        {"la", "LA"},      {"na", "LA"},       {"da", "LA"},       {"uh", "a"},
      {"mmm", "M"},       {"mm", "M"},        {"hmm", "M"},      {"touch", "LaS"},   {"young", "IaL"},   {"enough", "IaF"},
      {"put", "MUL"},     {"pull", "MUL"},    {"push", "MUS"},   {"full", "FUL"},    {"good", "UL"},     {"look", "LU"},
      {"took", "LU"},     {"eyed", "AIL"},    {"four", "FO"},    {"our", "AU"},      {"hour", "AU"},     {"soul", "SOUL"},
      {"lose", "LUS"},    {"move", "MUF"},    {"prove", "MUF"},  {"water", "UOLa"},  {"wasnt", "UaSaL"}, {"isnt", "ISaL"},
      {"didnt", "LILaL"}, {"aint", "EIL"},    {"gonna", "OLa"},  {"wanna", "UOLa"},  {"gotta", "OLa"},   {"cause", "OS"},
      {"because", "MIOS"},{"friend", "FEL"},  {"against", "aELSL"}, {"its", "ILS"},  {"into", "ILU"},    {"no", "LOU"},
      {"so", "SOU"},      {"go", "OU"},       {"know", "LOU"},   {"both", "MOUL"},   {"most", "MOUSL"},  {"woe", "UOU"},
      {"as", "AS"},       {"has", "AS"},      {"and", "AL"},     {"half", "AF"},     {"laugh", "LAF"},   {"walk", "UO"},
      {"talk", "LO"},     {"heard", "OL"},    {"earth", "OL"},   {"search", "SOS"},  {"learn", "LOL"},   {"tear", "LI"},
      {"sure", "SU"},     {"honest", "OLESL"},{"mind", "MAIL"},  {"behind", "MIAIL"},{"soldier", "SOULSa"}, {"hero", "IOU"}};
  return words;
}

void Put(std::string& out, char c) {
  // A sound twice in a row is one.
  if (out.empty() || out.back() != c) out += c;
}

char Consonant(char c, char next) {
  switch (c) {
    case 'm': case 'b': case 'p': return 'M';
    case 'f': case 'v': return 'F';
    case 's': case 'z': case 'x': case 'j': return 'S';
    case 'c': return next == 'e' || next == 'i' || next == 'y' || next == 'h' ? 'S' : 0;
    case 'l': case 't': case 'd': case 'n': return 'L';
    default: return 0;
  }
}

// An English word or syllable, by its spelling.
std::string English(const std::string& w) {
  if (const auto it = EnglishWords().find(w); it != EnglishWords().end()) return std::string(it->second);
  std::string out;
  const size_t n = w.size();
  auto is = [&](size_t i, std::string_view s) { return w.compare(i, s.size(), s) == 0; };
  // A vowel, a consonant and a last e that is not heard ("lone", "time"): the vowel's own name.
  auto long_at = [&](size_t i) {
    return i + 3 == n && !Vowel(w[i + 1]) && w[i + 1] != 'w' && w[i + 1] != 'x' && w[i + 2] == 'e';
  };
  for (size_t i = 0; i < n;) {
    const char c = w[i];
    const char next = i + 1 < n ? w[i + 1] : 0;
    struct Rule {
      std::string_view letters, sounds;
    };
    static constexpr Rule kRules[] = {
        {"eigh", "EI"}, {"ough", "O"}, {"augh", "O"}, {"tion", "SaL"}, {"sion", "SaL"}, {"igh", "AI"},
        {"ould", "UL"}, {"ind", "AIL"}, {"ild", "AIL"}, {"old", "OUL"}, {"oll", "OUL"}, {"all", "OL"},
        {"air", "E"},   {"are", "E"},  {"ear", "I"},  {"eer", "I"},  {"ore", "O"},  {"ire", "AI"},
        {"ure", "U"},   {"ai", "EI"},  {"ay", "EI"},  {"ei", "EI"},  {"ey", "I"},   {"ee", "I"},
        {"ea", "I"},    {"ie", "I"},   {"oa", "OU"},  {"ow", "OU"},  {"oe", "OU"},  {"ou", "AU"},
        {"oo", "U"},    {"au", "O"},   {"aw", "O"},   {"oi", "OI"},  {"oy", "OI"},  {"ew", "U"},
        {"ue", "U"},    {"ui", "U"},   {"er", "a"},   {"ir", "O"},   {"ur", "O"},   {"ar", "A"},
        {"or", "O"},    {"ph", "F"},   {"th", "L"},   {"sh", "S"},   {"ch", "S"},   {"gh", ""},
        {"kn", "L"},    {"wh", "U"},   {"wr", ""},    {"ck", ""},    {"qu", "U"},   {"ng", ""}};
    const Rule* rule = nullptr;
    for (const Rule& r : kRules) {
      if (!is(i, r.letters)) continue;
      // "are", "ore" and the like only at the end; "old" and "ind" not before a vowel.
      const size_t end = i + r.letters.size();
      if (r.letters.size() == 3 && r.letters.back() == 'e' && end != n) continue;
      if ((r.letters == "ind" || r.letters == "ild") && end != n) continue;
      rule = &r;
      break;
    }
    if (rule) {
      for (char s : rule->sounds) Put(out, s);
      i += rule->letters.size();
      continue;
    }
    if (Vowel(c)) {
      if (c == 'e' && i + 1 == n && out.find_first_of("AEIOUa") != std::string::npos) break;  // a last e
      if (long_at(i)) {
        for (char s : std::string_view(c == 'a' ? "EI" : c == 'e' ? "I" : c == 'i' ? "AI" : c == 'o' ? "OU" : "U")) Put(out, s);
      } else if (i + 1 == n && n > 1) {  // an open syllable: "go-", "ba-"
        for (char s : std::string_view(c == 'a' ? "a" : c == 'e' ? "I" : c == 'i' ? "I" : c == 'o' ? "OU" : "U")) Put(out, s);
      } else {
        Put(out, c == 'u' ? 'a' : char(c - 'a' + 'A'));
      }
      ++i;
      continue;
    }
    if (c == 'y') {
      Put(out, 'I');
    } else if (c == 'w') {
      if (Vowel(next)) Put(out, 'U');
    } else if (const char s = Consonant(c, next)) {
      Put(out, s);
    }
    ++i;
  }
  return out;
}

// A word as it is written: Spanish's letters.
std::string AsWritten(const std::string& w) {
  std::string out;
  const size_t n = w.size();
  for (size_t i = 0; i < n; ++i) {
    const char c = w[i];
    const char next = i + 1 < n ? w[i + 1] : 0;
    if (Vowel(c)) {
      if (c == 'u' && i > 0 && (w[i - 1] == 'q' || w[i - 1] == 'g') && (next == 'e' || next == 'i')) continue;
      Put(out, char(c - 'a' + 'A'));
    } else if (c == 'y' || (c == 'l' && next == 'l')) {
      Put(out, 'I');
      if (c == 'l') ++i;
    } else if (c == 'w') {
      Put(out, 'U');
    } else if (c == 'v') {
      Put(out, 'M');  // Spanish's v is its b
    } else if (c == 'j' || c == 'x') {
    } else if (const char s = Consonant(c, next)) {
      Put(out, s);
    }
  }
  return out;
}

// --- the mouth --------------------------------------------------------------------------------------------------------

constexpr int kFirstBone = 63, kBones = 30;

struct Pose {
  float v[kBones][6];  // a bone's turn (the quaternion's x, y, z past the bind's) and its place past the bind's (m)
};

#include "lip_poses.inc"

// The face at rest is the bind: no turn but the head's own.
constexpr float kBindZ = -0.021f;

// Whether the bone is one the sounds move (the others: the brows, the eyes and their lids).
constexpr bool Mouth(int bone) {
  return bone == 63 || (bone >= 68 && bone <= 71) || (bone >= 77 && bone <= 80) || bone >= 83;
}

// A moment of the mouth: the time (ms from the animation's start), the shape and how much of it.
struct MouthKey {
  double t;
  char sound;
  float amount;
};

const Pose& PoseOf(char sound) {
  switch (sound) {
    case 'A': case 'a': return kPoseA;
    case 'E': return kPoseE;
    case 'I': return kPoseI;
    case 'O': return kPoseO;
    case 'U': return kPoseU;
    case 'M': return kPoseM;
    case 'F': return kPoseF;
    case 'S': return kPoseS;
    default: return kPoseL;
  }
}

bool IsVowel(char s) { return s == 'A' || s == 'E' || s == 'I' || s == 'O' || s == 'U' || s == 'a'; }

// A syllable: what its mouth does before the vowel, the vowel (and the one it slides to), what it does after.
struct Syllable {
  double start = 0, end = 0;
  char before = 0, vowel = 0, slide = 0, after = 0;
};

char Stronger(char a, char b) {
  static constexpr std::string_view kOrder = "MFSL";
  const size_t x = a ? kOrder.find(a) : 9, y = b ? kOrder.find(b) : 9;
  return x <= y ? a : b;
}

// The syllables of a lyric's sounds, over its time.
void Syllables(const std::string& sounds, double start, double end, std::vector<Syllable>& out) {
  std::vector<Syllable> all;
  char waiting = 0;
  for (size_t i = 0; i < sounds.size(); ++i) {
    const char s = sounds[i];
    if (!IsVowel(s)) {
      waiting = waiting ? Stronger(waiting, s) : s;
      if (!all.empty()) all.back().after = all.back().after ? Stronger(all.back().after, s) : s;
      continue;
    }
    // Two vowels together are one syllable, its mouth moving from one to the other.
    if (!all.empty() && i > 0 && IsVowel(sounds[i - 1]) && !all.back().slide) {
      all.back().slide = s;
      continue;
    }
    Syllable y;
    y.before = waiting;
    y.vowel = s;
    if (!all.empty()) all.back().after = 0;  // it is the next one's
    all.push_back(y);
    waiting = 0;
  }
  if (all.empty()) {
    if (sounds.empty()) return;
    Syllable y;  // a hum
    y.vowel = sounds[0];
    all.push_back(y);
  }
  const double step = (end - start) / double(all.size());
  for (size_t i = 0; i < all.size(); ++i) {
    all[i].start = start + step * double(i);
    all[i].end = start + step * double(i + 1);
    out.push_back(all[i]);
  }
}

// Numbers that are the same for the same song.
struct Random {
  uint32_t s;
  float operator()(float a, float b) {
    s = s * 1664525u + 1013904223u;
    return a + (b - a) * float(s >> 8) / float(1 << 24);
  }
};

// The face's timing, the game's own singers' (median of 351 first notes and 1,014 last ones): the mouth goes ahead of
// the sung note.
constexpr double kConsonantMs = -180, kVowelMs = -60, kVowelEndMs = -290, kAfterMs = -200;
constexpr double kBreathMs = -420;
// A pause this long lets the mouth fall toward its rest.
constexpr double kGap = 320;
constexpr float kAmount = 1.12f, kShort = 0.92f, kWeak = 0.75f, kEnd = 0.4f;

std::vector<MouthKey> MouthKeys(const std::vector<Syllable>& syllables, double origin, Random& random) {
  std::vector<MouthKey> keys;
  auto add = [&](double t, char sound, float amount) {
    t -= origin;
    if (!keys.empty() && t < keys.back().t + 34) return;
    keys.push_back({std::max(t, 0.0), sound, amount});
  };
  keys.push_back({0, 'A', 0});
  for (size_t i = 0; i < syllables.size(); ++i) {
    const Syllable& s = syllables[i];
    const double before = i ? s.start - syllables[i - 1].end : 1e9;
    const double after = i + 1 < syllables.size() ? syllables[i + 1].start - s.end : 1e9;
    const double length = s.end - s.start;
    float amount = random(kAmount - 0.1f, kAmount + 0.1f);
    if (length < 150) amount *= kShort;
    if (length > 600) amount *= 1.1f;
    if (s.vowel == 'a') amount *= kWeak;
    if (before > 700) {  // a breath
      add(s.start + kBreathMs - 200, 'A', 0.18f);
      add(s.start + kBreathMs, 'A', 0.45f);
    }
    if (s.before) {
      add(s.start + kConsonantMs, s.before, 1.0f);
    } else {
      add(s.start + kConsonantMs, s.vowel, 0.55f * amount);
    }
    add(s.start + kVowelMs, s.vowel, amount);
    const double hold = s.end + kVowelEndMs;
    if (hold > s.start + kVowelMs + 60) {
      if (hold - s.start > 900) add(s.start + kVowelMs + (hold - s.start) * 0.5, s.vowel, amount * 0.92f);
      add(hold, s.slide ? s.slide : s.vowel, amount * 0.85f);
    } else if (s.slide && length > 170) {
      add(s.start + kVowelMs + 60, s.slide, amount * 0.85f);
    }
    if (after > kGap) {
      if (s.after) add(s.end + kAfterMs, s.after, 0.9f);
      add(s.end, 'A', kEnd);
      add(s.end + 300, 'A', 0.22f);
      if (after > 1400) add(s.end + 900, 'A', 0.1f);
    }
  }
  return keys;
}

// --- the .ska ---------------------------------------------------------------------------------------------------------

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

FaceClip MakeClip(const std::vector<Syllable>& syllables, Random& random) {
  constexpr double kLeadIn = 900, kLeadOut = 900;
  const double origin = std::max(0.0, std::floor(syllables.front().start - kLeadIn));
  const double length = syllables.back().end + kLeadOut - origin;
  const int ticks = int(std::ceil(length * 60 / 1000));
  const std::vector<MouthKey> mouth = MouthKeys(syllables, origin, random);

  // The brows rise with the long notes; the eyes blink and wander.
  std::vector<std::pair<int, float>> brows{{0, 0.f}}, lids{{0, 0.f}};
  auto tick = [](double ms) { return int(std::lround(ms * 60 / 1000)); };
  for (const Syllable& s : syllables) {
    if (s.end - s.start < 380) continue;
    const int up = tick(s.start - origin - 120), down = tick(s.end - origin - 200);
    if (up - 14 <= brows.back().first || down <= up + 4) continue;
    const float amount = random(0.5f, 1.0f);
    brows.insert(brows.end(), {{up - 14, 0.1f}, {up, amount}, {down, amount * 0.9f}});
    if (down + 18 < ticks) brows.push_back({down + 18, 0.1f});
  }
  for (int t = tick(random(400, 1800)); t + 16 < ticks; t += tick(random(1900, 4600))) {
    lids.insert(lids.end(), {{t, 0.f}, {t + 4, 1.f}, {t + 6, 1.f}, {t + 13, 0.f}});
  }
  const std::vector<Gaze> gaze = Wander(ticks, random);

  std::array<std::vector<Key>, kBones> turns, places;
  for (int i = 0; i < kBones; ++i) {
    const int bone = kFirstBone + i;
    auto put = [&](int t, const float* v, float amount) {
      t = std::clamp(t, 0, ticks);
      auto& q = turns[size_t(i)];
      auto& p = places[size_t(i)];
      if (!q.empty() && t <= q.back().t) return;
      q.push_back({t, {v[0] * amount, v[1] * amount, kBindZ + v[2] * amount}});
      p.push_back({t, {v[3] * amount, v[4] * amount, v[5] * amount}});
    };
    static constexpr float kNone[6] = {};
    if (Mouth(bone)) {
      for (const MouthKey& k : mouth) put(tick(k.t), PoseOf(k.sound).v[i], k.amount);
    } else if (bone == 64 || bone == 65) {
      for (const Gaze& g : gaze) {
        const float v[6] = {g.side, 0, g.up, 0, 0, 0};
        put(g.t, v, 1.0f);
      }
    } else if (bone == 66 || bone == 67 || bone == 81 || bone == 82) {
      for (const auto& [t, a] : lids) put(t, kPoseBlink.v[i], a);
    } else {
      for (const auto& [t, a] : brows) put(t, kPoseBrows.v[i], a);
    }
    put(ticks, kNone, 0.0f);
    Thin(turns[size_t(i)], 0.006f);
    Thin(places[size_t(i)], 0.0006f);
  }
  FaceClip clip;
  clip.start_ms = uint32_t(origin);
  clip.length_ms = uint32_t(ticks * 1000 / 60);
  clip.ska = Ska(turns, places, ticks);
  return clip;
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
    for (const std::string& w : LyricWords(l.text)) {
      english += int(kEnglish.count(w));
      written += int(kWritten.count(w));
    }
  }
  return english > written;
}

std::string MouthSounds(const std::string& text, bool english) {
  std::string out;
  for (const std::string& w : LyricWords(text)) out += english ? English(w) : AsWritten(w);
  return out;
}

std::vector<FaceClip> MakeFaceClips(const std::vector<Lyric>& lyrics) {
  const bool english = EnglishLyrics(lyrics);
  std::vector<Syllable> all;
  for (size_t i = 0; i < lyrics.size(); ++i) {
    const Lyric& l = lyrics[i];
    const std::string sounds = MouthSounds(l.text, english);
    if (sounds.empty() || !(l.start >= 0)) continue;
    const int vowels = int(std::count_if(sounds.begin(), sounds.end(), IsVowel));
    // How long it is sung: as the chart says, else until the next one; never more than a held note's while.
    double end = l.end > l.start ? l.end : l.start + 220.0 * std::max(vowels, 1) + 380.0;
    if (i + 1 < lyrics.size() && lyrics[i + 1].start > l.start) end = std::min(end, lyrics[i + 1].start);
    if (end < l.start + 60) end = l.start + 60;
    Syllables(sounds, l.start, end, all);
  }
  std::stable_sort(all.begin(), all.end(), [](const Syllable& a, const Syllable& b) { return a.start < b.start; });

  std::vector<FaceClip> out;
  Random random{uint32_t(all.size()) * 2654435761u + 7u};
  constexpr double kApart = 3500, kLongest = 45000;
  for (size_t i = 0; i < all.size();) {
    size_t end = i + 1;
    while (end < all.size() && all[end].start - all[end - 1].end < kApart) {
      // A long stretch is cut at a pause.
      if (all[end].start - all[i].start > kLongest && all[end].start - all[end - 1].end > 1900) break;
      if (all[end].start - all[i].start > kLongest * 2) break;
      ++end;
    }
    out.push_back(MakeClip(std::vector<Syllable>(all.begin() + std::ptrdiff_t(i), all.begin() + std::ptrdiff_t(end)), random));
    i = end;
  }
  return out;
}

}  // namespace launcher
