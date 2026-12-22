// WoR's QB scripts in both directions (qb_script.h; local_docs/88: the bytecode, its jumps' rules, the struct
// literals' layout). Written from our Python compiler (qbasm.py, qbstruct.py, qbsrc.py), which every script of the
// game's qb.pab goes through byte for byte; local_docs/evidence/88_qb_compiler/qb_script_test.cpp checks this one
// the same way.

#include "qb_script.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace qb {
namespace {

struct Error : std::runtime_error {
  using std::runtime_error::runtime_error;
};

const uint32_t* CrcTable() {
  static uint32_t table[256];
  static bool made = [] {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1;
      table[i] = c;
    }
    return true;
  }();
  (void)made;
  return table;
}

uint32_t LE32(std::span<const uint8_t> b, size_t at) {
  if (at + 4 > b.size()) throw Error("past the end");
  return uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24;
}
uint16_t LE16(std::span<const uint8_t> b, size_t at) {
  if (at + 2 > b.size()) throw Error("past the end");
  return uint16_t(b[at] | b[at + 1] << 8);
}
uint32_t BE32(std::span<const uint8_t> b, size_t at) {
  if (at + 4 > b.size()) throw Error("past the end");
  return uint32_t(b[at]) << 24 | uint32_t(b[at + 1]) << 16 | uint32_t(b[at + 2]) << 8 | uint32_t(b[at + 3]);
}
void PutLE32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i)));
}
void SetLE32(std::vector<uint8_t>& b, size_t at, uint32_t v) {
  for (int i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (8 * i));
}
void SetLE16(std::vector<uint8_t>& b, size_t at, uint32_t v) {
  b[at] = uint8_t(v);
  b[at + 1] = uint8_t(v >> 8);
}
void PutBE32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 3; i >= 0; --i) b.push_back(uint8_t(v >> (8 * i)));
}
void SetBE32(std::vector<uint8_t>& b, size_t at, uint32_t v) {
  for (int i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (8 * (3 - i)));
}

std::string Hex8(uint32_t v) {
  char s[16];
  std::snprintf(s, sizeof s, "%08X", v);
  return s;
}

// --- tokens -----------------------------------------------------------------------------------------------------------

// One-byte tokens and their words (0x2D a local's '<' written '%', 0x4B a global's '$').
const std::map<uint8_t, std::string>& OneByte() {
  static const std::map<uint8_t, std::string> m = {
      {0x03, "{"},      {0x04, "}"},      {0x05, "["},       {0x06, "]"},        {0x07, "="},       {0x08, "."},
      {0x09, ","},      {0x0A, "-"},      {0x0B, "+"},       {0x0C, "/"},        {0x0D, "*"},       {0x0E, "("},
      {0x0F, ")"},      {0x12, "<"},      {0x13, "<="},      {0x14, ">"},        {0x15, ">="},      {0x20, "begin"},
      {0x21, "repeat"}, {0x22, "break"},  {0x24, "endscript"}, {0x28, "endif"},  {0x29, "return"},  {0x2C, "<...>"},
      {0x2D, "%"},      {0x32, "OR"},     {0x33, "AND"},     {0x39, "NOT"},      {0x3C, "switch"},  {0x3D, "endswitch"},
      {0x3E, "case"},   {0x3F, "default"}, {0x42, ":"},      {0x4B, "$"},        {0x4D, "!="}};
  return m;
}
const std::unordered_map<std::string, uint8_t>& Words() {
  static const std::unordered_map<std::string, uint8_t> m = [] {
    std::unordered_map<std::string, uint8_t> r;
    for (const auto& [t, w] : OneByte()) r[w] = t;
    return r;
  }();
  return m;
}
const std::map<uint8_t, std::string> kRandom = {{0x2F, "random"}, {0x40, "random2"}, {0x41, "random3"}};
std::optional<uint8_t> RandomToken(std::string_view w) {
  for (const auto& [t, n] : kRandom)
    if (w == n) return t;
  return std::nullopt;
}

struct Tok {
  uint8_t t = 0;
  size_t s = 0, e = 0;
  uint32_t v = 0;
  uint32_t f[3] = {};
  std::vector<uint8_t> bytes;     // a string's (with its NUL), a struct literal's body
  std::vector<uint8_t> pad;       // a struct literal's padding
  std::vector<size_t> targets;    // jumps' targets (positions in the body)
  std::vector<uint16_t> weights;  // a random's
};

std::vector<Tok> Walk(std::span<const uint8_t> b) {
  std::vector<Tok> out;
  size_t i = 0;
  while (i < b.size()) {
    Tok k;
    k.t = b[i];
    k.s = i;
    i += 1;
    switch (k.t) {
      case 0x16: case 0x17: case 0x1A: case 0x4E:
        k.v = LE32(b, i);
        i += 4;
        break;
      case 0x1B: {
        const uint32_t n = LE32(b, i);
        if (i + 4 + n > b.size()) throw Error("a string past the end");
        k.bytes.assign(b.begin() + i + 4, b.begin() + i + 4 + n);
        i += 4 + n;
        break;
      }
      case 0x1E:
        for (int j = 0; j < 3; ++j) k.f[j] = LE32(b, i + 4 * j);
        i += 12;
        break;
      case 0x1F:
        for (int j = 0; j < 2; ++j) k.f[j] = LE32(b, i + 4 * j);
        i += 8;
        break;
      case 0x47: case 0x48: case 0x49:
        k.targets = {(k.s + 1) + LE16(b, i)};
        i += 2;
        break;
      case 0x27:
        k.targets = {(k.s + 1) + LE16(b, i), (k.s + 3) + LE16(b, i + 2)};
        i += 4;
        break;
      case 0x2E:
        k.targets = {(k.s + 5) + LE32(b, i)};
        i += 4;
        break;
      case 0x2F: case 0x40: case 0x41: {
        const uint32_t n = LE32(b, i);
        if (n > 4096) throw Error("a random's count");
        for (uint32_t j = 0; j < n; ++j) k.weights.push_back(LE16(b, i + 4 + 2 * j));
        const size_t at = i + 4 + 2 * n;
        for (uint32_t j = 0; j < n; ++j) k.targets.push_back(at + 4 * j + 4 + LE32(b, at + 4 * j));
        i += 4 + 6 * n;
        break;
      }
      case 0x4A: {
        const uint16_t n = LE16(b, i);
        i += 2;
        while (i % 4) {
          if (i >= b.size()) throw Error("a struct past the end");
          k.pad.push_back(b[i]);
          i += 1;
        }
        if (i + n > b.size()) throw Error("a struct past the end");
        k.bytes.assign(b.begin() + i, b.begin() + i + n);
        i += n;
        break;
      }
      default:
        break;
    }
    if (i > b.size()) throw Error("a token past the end");
    k.e = i;
    out.push_back(std::move(k));
  }
  return out;
}

// --- values' text -----------------------------------------------------------------------------------------------------

float Bits(uint32_t bits) {
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}
uint32_t FloatBits(float f) {
  uint32_t b;
  std::memcpy(&b, &f, 4);
  return b;
}

std::optional<uint32_t> ParseFloat(std::string_view s) {
  if (s.size() >= 4 && s.substr(0, 2) == "f'" && s.back() == '\'') {
    uint32_t v = 0;
    if (std::from_chars(s.data() + 2, s.data() + s.size() - 1, v, 16).ec != std::errc()) return std::nullopt;
    return v;
  }
  float f = 0;
#if defined(__APPLE__)
  // libc++'s from_chars for floats needs macOS 26 (the macOS build targets 14): strtof on a copy, refusing what
  // from_chars would refuse (leading space or '+', hexadecimal, inf and nan). As the game's src/qb_script.cpp.
  if (s.empty() || std::isspace(uint8_t(s[0])) || s[0] == '+' || s.find_first_of("xXiInN") != std::string_view::npos)
    return std::nullopt;
  const std::string text(s);
  char* end = nullptr;
  f = std::strtof(text.c_str(), &end);
  if (end != text.c_str() + text.size()) return std::nullopt;
#else
  auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), f);
  if (ec != std::errc() || p != s.data() + s.size()) return std::nullopt;
#endif
  return FloatBits(f);
}

bool IsFloatWord(std::string_view w);

// The shortest text that reads back to the same bits, f'XXXXXXXX' when there is none the assembler takes as a float
// (a NaN's payload, a negative NaN).
std::string FloatText(uint32_t bits) {
  char buf[64];
  auto [p, ec] = std::to_chars(buf, buf + sizeof buf, Bits(bits));
  std::string s(buf, p);
  if (s.find_first_of(".en") == std::string::npos) s += ".0";
  const auto back = ParseFloat(s);
  if (!back || *back != bits || !IsFloatWord(s)) s = "f'" + Hex8(bits) + "'";
  return s;
}

std::string StrText(std::span<const uint8_t> raw) {
  std::string out = "\"";
  for (uint8_t c : raw) {
    if (c == '"' || c == '\\') {
      out += '\\';
      out += char(c);
    } else if (c >= 0x20 && c < 0x7F) {
      out += char(c);
    } else {
      char h[8];
      std::snprintf(h, sizeof h, "\\x%02X", c);
      out += h;
    }
  }
  return out + "\"";
}

bool IsUpperHex(char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'); }

// "\xHH" (upper-case hex, as StrText writes it) and "\c" escapes undone; the bytes as they are otherwise.
std::string Unescape(std::string_view s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '\\' && i + 1 < s.size()) {
      if (s[i + 1] == 'x' && i + 3 < s.size() && IsUpperHex(s[i + 2]) && IsUpperHex(s[i + 3])) {
        unsigned v = 0;
        std::from_chars(s.data() + i + 2, s.data() + i + 4, v, 16);
        out += char(v);
        i += 3;
        continue;
      }
      out += s[i + 1];
      ++i;
    } else {
      out += s[i];
    }
  }
  return out;
}

bool IsNameStart(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; }
bool IsNameChar(char c) {
  return IsNameStart(c) || (c >= '0' && c <= '9') || c == '\\' || c == '/' || c == '.' || c == ':';
}
bool IsPlainName(std::string_view w) {
  if (w.empty() || !IsNameStart(w[0])) return false;
  return std::all_of(w.begin(), w.end(), IsNameChar);
}
bool IsHexKey(std::string_view w) {  // #XXXXXXXX
  if (w.size() != 9 || w[0] != '#') return false;
  return std::all_of(w.begin() + 1, w.end(), [](char c) { return std::isxdigit(uint8_t(c)); });
}
uint32_t KeyOf(std::string_view w) {
  if (IsHexKey(w)) {
    uint32_t v = 0;
    std::from_chars(w.data() + 1, w.data() + 9, v, 16);
    return v;
  }
  return Key(w);
}
bool IsInt(std::string_view w) {
  size_t i = w.size() && w[0] == '-' ? 1 : 0;
  if (i >= w.size()) return false;
  for (; i < w.size(); ++i)
    if (w[i] < '0' || w[i] > '9') return false;
  return true;
}
bool IsFloatWord(std::string_view w) {
  if (w.size() >= 4 && w.substr(0, 2) == "f'" && w.back() == '\'') return true;
  std::string_view v = w;
  if (!v.empty() && v[0] == '-') v.remove_prefix(1);
  if (v == "inf" || w == "nan") return true;
  if (v.empty()) return false;
  // [\d.]+(e[-+]?\d+)?
  size_t i = 0;
  while (i < v.size() && ((v[i] >= '0' && v[i] <= '9') || v[i] == '.')) ++i;
  if (i == 0) return false;
  if (i == v.size()) return true;
  if (v[i] != 'e') return false;
  ++i;
  if (i < v.size() && (v[i] == '-' || v[i] == '+')) ++i;
  if (i == v.size()) return false;
  for (; i < v.size(); ++i)
    if (v[i] < '0' || v[i] > '9') return false;
  return true;
}

// --- struct literals (qbstruct.py) ------------------------------------------------------------------------------------

std::vector<Comp> DecStruct(std::span<const uint8_t> b, size_t at, int depth);

std::shared_ptr<Value> DecValue(std::span<const uint8_t> b, uint8_t ty, uint32_t word, int depth) {
  auto v = std::make_shared<Value>();
  if (depth > 32) throw Error("a struct too deep");
  if (ty == 0x03) {
    size_t end = word;
    while (end < b.size() && b[end]) ++end;
    if (end >= b.size()) throw Error("a string past the end");
    v->str.assign(b.begin() + word, b.begin() + end);
  } else if (ty == 0x05 || ty == 0x06) {
    for (int i = 0; i < (ty == 0x05 ? 3 : 4); ++i) v->words.push_back(BE32(b, word + 4 * i));
  } else if (ty == 0x0A) {
    v->comps = DecStruct(b, word, depth + 1);
  } else if (ty == 0x0C) {
    if (word + 12 > b.size() || b[word] != 0 || b[word + 1] != 1) throw Error("an array's header");
    v->array_type = b[word + 2];
    v->array_f3 = b[word + 3];
    const uint32_t n = BE32(b, word + 4), w = BE32(b, word + 8);
    if (n == 0) {
      v->extra = w;
    } else if (n == 1) {
      v->elems.push_back(DecValue(b, v->array_type, w, depth + 1));
    } else {
      for (uint32_t j = 0; j < n; ++j) v->elems.push_back(DecValue(b, v->array_type, BE32(b, w + 4 * j), depth + 1));
    }
  } else if ((ty & 0x20) && word != 0x69696969) {
    v->ref = true;
    v->comps = DecStruct(b, word, depth + 1);
  } else {
    v->word = word;
  }
  return v;
}

std::vector<Comp> DecStruct(std::span<const uint8_t> b, size_t at, int depth) {
  if (BE32(b, at) != 0x100) throw Error("a struct's header");
  std::vector<Comp> comps;
  uint32_t c = BE32(b, at + 4);
  int guard = 0;
  while (c) {
    if (++guard > 100000 || c + 16 > b.size()) throw Error("a struct's components");
    if (b[c] != 0 || b[c + 1] != 1 || b[c + 3] != 0) throw Error("a component's header");
    Comp k;
    k.type = b[c + 2];
    k.name = BE32(b, c + 4);
    k.v = DecValue(b, k.type, BE32(b, c + 8), depth);
    comps.push_back(std::move(k));
    c = BE32(b, c + 12);
  }
  return comps;
}

void Align4(std::vector<uint8_t>& o) {
  while (o.size() % 4) o.push_back(0);
}
uint32_t EncStruct(std::vector<uint8_t>& o, const std::vector<Comp>& comps);

uint32_t EncData(std::vector<uint8_t>& o, uint8_t ty, const Value& v, bool align = true) {
  if (ty == 0x03) {
    const uint32_t at = uint32_t(o.size());
    o.insert(o.end(), v.str.begin(), v.str.end());
    o.push_back(0);
    if (align) Align4(o);
    return at;
  }
  if (ty == 0x05 || ty == 0x06) {
    const uint32_t at = uint32_t(o.size());
    for (uint32_t w : v.words) PutBE32(o, w);
    return at;
  }
  if (ty == 0x0A) return EncStruct(o, v.comps);
  if (ty == 0x0C) {
    const uint32_t at = uint32_t(o.size());
    o.insert(o.end(), {0, 1, v.array_type, v.array_f3});
    PutBE32(o, uint32_t(v.elems.size()));
    PutBE32(o, 0);
    if (v.elems.empty()) {
      SetBE32(o, at + 8, v.extra.value_or(0));
    } else if (v.elems.size() == 1) {
      SetBE32(o, at + 8, EncData(o, v.array_type, *v.elems[0]));
    } else {
      const uint32_t list = uint32_t(o.size());
      o.resize(o.size() + 4 * v.elems.size());
      SetBE32(o, at + 8, list);
      for (size_t j = 0; j < v.elems.size(); ++j)
        SetBE32(o, list + 4 * uint32_t(j), EncData(o, v.array_type, *v.elems[j], false));
      Align4(o);
    }
    return at;
  }
  if (v.ref) return EncStruct(o, v.comps);
  return v.word;
}

uint32_t EncStruct(std::vector<uint8_t>& o, const std::vector<Comp>& comps) {
  const uint32_t at = uint32_t(o.size());
  PutBE32(o, 0x100);
  PutBE32(o, 0);
  uint32_t prev_next = at + 4;
  for (const Comp& k : comps) {
    const uint32_t c = uint32_t(o.size());
    o.resize(o.size() + 16);
    SetBE32(o, prev_next, c);
    o[c] = 0;
    o[c + 1] = 1;
    o[c + 2] = k.type;
    o[c + 3] = 0;
    const uint32_t word = EncData(o, k.type, *k.v);
    SetBE32(o, c + 4, k.name);
    SetBE32(o, c + 8, word);
    prev_next = c + 12;
  }
  return at;
}

const std::map<uint8_t, char> kTags = {{0x01, 'i'}, {0x02, 'f'}, {0x03, 's'}, {0x05, 'p'}, {0x06, 'v'},
                                       {0x0A, 't'}, {0x0C, 'a'}, {0x0D, 'n'}, {0x1A, 'g'}, {0x1C, 'q'}};

std::string FmtStruct(const std::vector<Comp>& comps);

std::string FmtValue(uint8_t ty, const Value& v) {
  switch (ty) {
    case 0x01: return std::to_string(int32_t(v.word));
    case 0x02: return FloatText(v.word);
    case 0x03: return StrText(v.str);
    case 0x0D: return "#" + Hex8(v.word);
    case 0x1A: return "$#" + Hex8(v.word);
    case 0x1C: return "qs'" + Hex8(v.word) + "'";
    case 0x05: case 0x06: {
      std::string s = "(";
      for (size_t i = 1; i < v.words.size(); ++i) s += (i > 1 ? "," : "") + FloatText(v.words[i]);
      s += ")";
      if (v.words[0] != 0x10000) s += "!" + Hex8(v.words[0]);
      return s;
    }
    case 0x0A: return FmtStruct(v.comps);
    case 0x0C: {
      std::string tag;
      auto it = kTags.find(v.array_type);
      if (it != kTags.end()) {
        tag = std::string(1, it->second);
      } else {
        char t[8];
        std::snprintf(t, sizeof t, "x%02X", v.array_type);
        tag = t;
      }
      std::string s = "[" + tag + ":";
      for (size_t i = 0; i < v.elems.size(); ++i) s += (i ? "," : "") + FmtValue(v.array_type, *v.elems[i]);
      s += "]";
      if (v.array_f3 || (v.extra && *v.extra)) {
        char t[8];
        std::snprintf(t, sizeof t, "!%02X", v.array_f3);
        s += t;
        if (v.extra && *v.extra) s += "/" + Hex8(*v.extra);
      }
      return s;
    }
    default: break;
  }
  char t[24];
  if (ty & 0x20) {
    if (v.ref) {
      std::snprintf(t, sizeof t, "<ref%02X>", ty);
      return t + FmtStruct(v.comps);
    }
    if (v.word == 0x69696969) {
      std::snprintf(t, sizeof t, "<ref%02X>", ty);
      return t;
    }
    std::snprintf(t, sizeof t, "<ref%02X=%08X>", ty, v.word);
    return t;
  }
  std::snprintf(t, sizeof t, "<x%02X=%08X>", ty, v.word);
  return t;
}

std::string FmtStruct(const std::vector<Comp>& comps) {
  std::string s = "{";
  for (size_t i = 0; i < comps.size(); ++i) {
    if (i) s += ",";
    const std::string val = FmtValue(comps[i].type, *comps[i].v);
    s += comps[i].name == 0 ? val : "#" + Hex8(comps[i].name) + "=" + val;
  }
  return s + "}";
}

struct Parser {
  std::string_view t;
  size_t i = 0;
  char peek() const { return i < t.size() ? t[i] : '\0'; }
  bool starts(std::string_view s) const { return t.substr(i, s.size()) == s; }
  void eat(char c) {
    if (peek() != c) throw Error(std::string("expected ") + c);
    ++i;
  }
  std::string_view name() {  // #XXXXXXXX or a plain name
    const size_t s = i;
    if (peek() == '#') {
      i += 9;
      if (i > t.size()) throw Error("a key past the end");
      return t.substr(s, 9);
    }
    if (!IsNameStart(peek())) throw Error("a name expected");
    while (i < t.size() && IsNameChar(t[i])) ++i;
    return t.substr(s, i - s);
  }
};

std::vector<Comp> ParseStruct(Parser& p);

std::pair<uint8_t, std::shared_ptr<Value>> ParseValue(Parser& p, std::optional<uint8_t> ety = std::nullopt) {
  auto v = std::make_shared<Value>();
  const char c = p.peek();
  static const std::set<uint8_t> known = {0x01, 0x02, 0x03, 0x05, 0x06, 0x0A, 0x0C, 0x0D, 0x1A, 0x1C};
  if (ety && !known.count(*ety)) {
    uint32_t w = 0;
    if (std::from_chars(p.t.data() + p.i, p.t.data() + p.i + 8, w, 16).ec != std::errc()) throw Error("hex");
    p.i += 8;
    v->word = w;
    return {*ety, v};
  }
  if (c == '{') {
    v->comps = ParseStruct(p);
    return {0x0A, v};
  }
  if (c == '[') {
    p.eat('[');
    uint8_t et = 0;
    if (p.peek() == 'x') {
      unsigned x = 0;
      std::from_chars(p.t.data() + p.i + 1, p.t.data() + p.i + 3, x, 16);
      et = uint8_t(x);
      p.i += 3;
    } else {
      const char tag = p.peek();
      bool found = false;
      for (const auto& [ty, ch] : kTags)
        if (ch == tag) {
          et = ty;
          found = true;
        }
      if (!found) throw Error("an array's tag");
      p.i += 1;
    }
    p.eat(':');
    v->array_type = et;
    while (p.peek() != ']') {
      v->elems.push_back(ParseValue(p, et).second);
      if (p.peek() == ',') p.eat(',');
      if (p.i >= p.t.size()) throw Error("an array past the end");
    }
    p.eat(']');
    if (p.peek() == '!') {
      unsigned f3 = 0;
      std::from_chars(p.t.data() + p.i + 1, p.t.data() + p.i + 3, f3, 16);
      v->array_f3 = uint8_t(f3);
      p.i += 3;
      if (p.peek() == '/') {
        uint32_t x = 0;
        std::from_chars(p.t.data() + p.i + 1, p.t.data() + p.i + 9, x, 16);
        v->extra = x;
        p.i += 9;
      }
    }
    return {0x0C, v};
  }
  if (c == '"') {
    size_t j = p.i + 1;
    while (j < p.t.size() && p.t[j] != '"') j += p.t[j] == '\\' ? 2 : 1;
    const std::string raw = Unescape(p.t.substr(p.i + 1, j - p.i - 1));
    v->str.assign(raw.begin(), raw.end());
    p.i = j + 1;
    return {0x03, v};
  }
  if (p.starts("qs\"")) {
    size_t j = p.i + 3;
    while (j < p.t.size() && p.t[j] != '"') j += p.t[j] == '\\' ? 2 : 1;
    v->word = QsKey(Unescape(p.t.substr(p.i + 3, j - p.i - 3)));
    p.i = j + 1;
    return {0x1C, v};
  }
  if (p.starts("qs'")) {
    uint32_t w = 0;
    std::from_chars(p.t.data() + p.i + 3, p.t.data() + p.i + 11, w, 16);
    v->word = w;
    p.i += 12;
    return {0x1C, v};
  }
  if (c == '$') {
    p.eat('$');
    v->word = KeyOf(p.name());
    return {0x1A, v};
  }
  if (c == '<') {
    // <refTT>, <refTT=XXXXXXXX>, <refTT>{...}, <xTT=XXXXXXXX>
    const bool ref = p.starts("<ref");
    p.i += ref ? 4 : 2;
    unsigned ty = 0;
    std::from_chars(p.t.data() + p.i, p.t.data() + p.i + 2, ty, 16);
    p.i += 2;
    uint32_t word = 0x69696969;
    if (p.peek() == '=') {
      std::from_chars(p.t.data() + p.i + 1, p.t.data() + p.i + 9, word, 16);
      p.i += 9;
    }
    p.eat('>');
    if (ref && p.peek() == '{') {
      v->ref = true;
      v->comps = ParseStruct(p);
      return {uint8_t(ty), v};
    }
    v->word = word;
    return {uint8_t(ty), v};
  }
  if (c == '(') {
    const size_t close = p.t.find(')', p.i);
    if (close == std::string_view::npos) throw Error("a vector past the end");
    std::string_view inner = p.t.substr(p.i + 1, close - p.i - 1);
    std::vector<uint32_t> fl;
    size_t a = 0;
    while (a <= inner.size()) {
      size_t b = inner.find(',', a);
      if (b == std::string_view::npos) b = inner.size();
      const auto f = ParseFloat(inner.substr(a, b - a));
      if (!f) throw Error("a vector's float");
      fl.push_back(*f);
      a = b + 1;
    }
    p.i = close + 1;
    uint32_t hdr = 0x10000;
    if (p.peek() == '!') {
      std::from_chars(p.t.data() + p.i + 1, p.t.data() + p.i + 9, hdr, 16);
      p.i += 9;
    }
    v->words.push_back(hdr);
    v->words.insert(v->words.end(), fl.begin(), fl.end());
    return {uint8_t(fl.size() == 2 ? 0x05 : 0x06), v};
  }
  // a number or a name: up to the next ',', '}', ']'
  size_t j = p.i;
  while (j < p.t.size() && p.t[j] != ',' && p.t[j] != '}' && p.t[j] != ']') ++j;
  const std::string_view w = p.t.substr(p.i, j - p.i);
  if (IsInt(w)) {
    int64_t n = 0;
    std::from_chars(w.data(), w.data() + w.size(), n);
    v->word = uint32_t(n);
    p.i = j;
    return {0x01, v};
  }
  if (IsFloatWord(w)) {
    const auto f = ParseFloat(w);
    if (!f) throw Error("a float");
    v->word = *f;
    p.i = j;
    return {0x02, v};
  }
  v->word = KeyOf(p.name());
  return {0x0D, v};
}

std::vector<Comp> ParseStruct(Parser& p) {
  p.eat('{');
  std::vector<Comp> comps;
  while (p.peek() != '}') {
    if (p.i >= p.t.size()) throw Error("a struct past the end");
    Comp k;
    // name= ?
    const size_t save = p.i;
    bool named = false;
    if (p.peek() == '#' || IsNameStart(p.peek())) {
      const std::string_view n = p.name();
      if (p.peek() == '=') {
        p.i += 1;
        k.name = KeyOf(n);
        named = true;
      }
    }
    if (!named) p.i = save;
    auto [ty, v] = ParseValue(p);
    k.type = ty;
    k.v = v;
    comps.push_back(std::move(k));
    if (p.peek() == ',') p.eat(',');
  }
  p.eat('}');
  return comps;
}

// --- words of a line --------------------------------------------------------------------------------------------------

size_t SkipString(std::string_view line, size_t i) {  // i at the opening quote
  ++i;
  while (i < line.size() && line[i] != '"') i += line[i] == '\\' ? 2 : 1;
  if (i >= line.size()) throw Error("a string without its end");
  return i + 1;
}

std::vector<std::string> LineWords(std::string_view line) {
  std::vector<std::string> out;
  size_t i = 0;
  const size_t n = line.size();
  while (i < n) {
    if (std::isspace(uint8_t(line[i]))) {
      ++i;
      continue;
    }
    const size_t s = i;
    if (line.substr(i, 6) == "struct" && i + 6 < n && (line[i + 6] == '{' || line[i + 6] == '!')) {
      int depth = 0;
      while (i < n) {
        const char c = line[i];
        if (c == '"') {
          i = SkipString(line, i);
          continue;
        }
        if (c == '{') ++depth;
        if (c == '}' && --depth == 0) {
          ++i;
          break;
        }
        ++i;
      }
    } else if (line[i] == '"') {
      i = SkipString(line, i);
    } else if (line.substr(i, 3) == "qs\"") {
      i = SkipString(line, i + 2);
    } else {
      while (i < n && !std::isspace(uint8_t(line[i]))) ++i;
    }
    out.emplace_back(line.substr(s, i - s));
  }
  return out;
}

// Words with "\n" between lines.
std::vector<std::string> TextWords(std::string_view text) {
  std::vector<std::string> out;
  size_t a = 0;
  bool first = true;
  while (a <= text.size()) {
    size_t b = text.find('\n', a);
    if (b == std::string_view::npos) b = text.size();
    if (!first) out.push_back("\n");
    first = false;
    for (auto& w : LineWords(text.substr(a, b - a))) out.push_back(std::move(w));
    a = b + 1;
  }
  return out;
}

std::string Join(const std::vector<std::string>& words) {
  std::string s;
  bool line_start = true;
  for (const std::string& w : words) {
    if (w == "\n") {
      s += "\n";
      line_start = true;
      continue;
    }
    if (!line_start) s += " ";
    s += w;
    line_start = false;
  }
  return s;
}

// --- the assembler (qbasm.asm): label form -> bytes ------------------------------------------------------------------

struct Fix {
  bool u32;
  size_t at, base;
  std::string label;  // "@name" or "+N"
};

void AsmWord(const std::string& w, std::vector<uint8_t>& out, std::map<std::string, size_t>& labels,
             std::vector<Fix>& fix) {
  auto& words = Words();
  if (w.size() > 2 && w[0] == '@' && w.back() == ':') {
    labels[w.substr(1, w.size() - 2)] = out.size();
    return;
  }
  if (auto it = words.find(w); it != words.end()) {
    out.push_back(it->second);
    return;
  }
  if (IsHexKey(w)) {
    out.push_back(0x16);
    PutLE32(out, KeyOf(w));
    return;
  }
  if (w.rfind("qs'", 0) == 0) {
    uint32_t k = 0;
    std::from_chars(w.data() + 3, w.data() + 11, k, 16);
    out.push_back(0x4E);
    PutLE32(out, k);
    return;
  }
  if (w.rfind("qs\"", 0) == 0) {
    out.push_back(0x4E);
    PutLE32(out, QsKey(Unescape(std::string_view(w).substr(3, w.size() - 4))));
    return;
  }
  if (w.size() > 2 && w[0] == '<' && w.back() == '>' && (IsPlainName(w.substr(1, w.size() - 2)) ||
                                                          IsHexKey(w.substr(1, w.size() - 2)))) {
    out.push_back(0x2D);
    out.push_back(0x16);
    PutLE32(out, KeyOf(std::string_view(w).substr(1, w.size() - 2)));
    return;
  }
  if (w.size() > 1 && w[0] == '$' && (IsPlainName(w.substr(1)) || IsHexKey(w.substr(1)))) {
    out.push_back(0x4B);
    out.push_back(0x16);
    PutLE32(out, KeyOf(std::string_view(w).substr(1)));
    return;
  }
  if (w[0] == '"') {
    const std::string raw = Unescape(std::string_view(w).substr(1, w.size() - 2));
    out.push_back(0x1B);
    PutLE32(out, uint32_t(raw.size() + 1));
    out.insert(out.end(), raw.begin(), raw.end());
    out.push_back(0);
    return;
  }
  if (w.rfind("s'", 0) == 0) {
    std::string_view hex = std::string_view(w).substr(2, w.size() - 3);
    out.push_back(0x1B);
    PutLE32(out, uint32_t(hex.size() / 2));
    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
      unsigned v = 0;
      std::from_chars(hex.data() + i, hex.data() + i + 2, v, 16);
      out.push_back(uint8_t(v));
    }
    return;
  }
  if (w.size() > 2 && w[0] == '(' && w.back() == ')' && w.find(',') != std::string::npos) {
    std::vector<uint32_t> fl;
    std::string_view inner = std::string_view(w).substr(1, w.size() - 2);
    size_t a = 0;
    while (a <= inner.size()) {
      size_t b = inner.find(',', a);
      if (b == std::string_view::npos) b = inner.size();
      const auto f = ParseFloat(inner.substr(a, b - a));
      if (!f) throw Error("a vector's float: " + w);
      fl.push_back(*f);
      a = b + 1;
    }
    out.push_back(fl.size() == 3 ? 0x1E : 0x1F);
    for (uint32_t f : fl) PutLE32(out, f);
    return;
  }
  auto jump = [&](std::string_view prefix) { return w.rfind(prefix, 0) == 0; };
  if (jump("if>") || jump("else>") || jump("break>")) {
    const size_t gt = w.find('>');
    const std::string k = w.substr(0, gt);
    out.push_back(k == "if" ? 0x47 : k == "else" ? 0x48 : 0x49);
    fix.push_back({false, out.size(), out.size(), w.substr(gt + 1)});
    out.insert(out.end(), {0, 0});
    return;
  }
  if (jump("elseif>")) {
    const std::string rest = w.substr(7);
    const size_t comma = rest.find(',');
    out.push_back(0x27);
    fix.push_back({false, out.size(), out.size(), rest.substr(0, comma)});
    fix.push_back({false, out.size() + 2, out.size() + 2, rest.substr(comma + 1)});
    out.insert(out.end(), {0, 0, 0, 0});
    return;
  }
  if (jump("jump>")) {
    out.push_back(0x2E);
    fix.push_back({true, out.size(), out.size() + 4, w.substr(5)});
    out.insert(out.end(), {0, 0, 0, 0});
    return;
  }
  if (const size_t brace = w.find('{'); brace != std::string::npos && w.back() == '}' &&
                                          RandomToken(std::string_view(w).substr(0, brace))) {
    // random{w@L,...}
    std::vector<std::pair<uint32_t, std::string>> items;
    std::string_view rest = std::string_view(w).substr(brace + 1, w.size() - brace - 2);
    size_t a = 0;
    while (a <= rest.size()) {
      size_t b = rest.find(',', a);
      if (b == std::string_view::npos) b = rest.size();
      std::string_view item = rest.substr(a, b - a);
      size_t d = 0;
      while (d < item.size() && item[d] >= '0' && item[d] <= '9') ++d;
      uint32_t weight = 0;
      std::from_chars(item.data(), item.data() + d, weight);
      items.emplace_back(weight, std::string(item.substr(d)));
      a = b + 1;
    }
    out.push_back(*RandomToken(std::string_view(w).substr(0, brace)));
    PutLE32(out, uint32_t(items.size()));
    for (auto& [weight, _] : items) out.insert(out.end(), {uint8_t(weight), uint8_t(weight >> 8)});
    for (auto& [_, lab] : items) {
      fix.push_back({true, out.size(), out.size() + 4, lab});
      out.insert(out.end(), {0, 0, 0, 0});
    }
    return;
  }
  if (w.rfind("struct{", 0) == 0 || w.rfind("struct!", 0) == 0) {
    std::string_view inner = std::string_view(w).substr(6);
    std::optional<std::vector<uint8_t>> pad;
    if (inner.rfind("!pad=", 0) == 0) {
      const size_t brace = inner.find('{');
      std::string_view hex = inner.substr(5, brace - 5);
      std::vector<uint8_t> p;
      for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        unsigned v = 0;
        std::from_chars(hex.data() + i, hex.data() + i + 2, v, 16);
        p.push_back(uint8_t(v));
      }
      pad = p;
      inner = inner.substr(brace);
    }
    Parser p{inner};
    const std::vector<Comp> comps = ParseStruct(p);
    if (p.i != inner.size()) throw Error("text after a struct literal: " + w);
    std::vector<uint8_t> body;
    EncStruct(body, comps);
    out.push_back(0x4A);
    out.insert(out.end(), {uint8_t(body.size()), uint8_t(body.size() >> 8)});
    const size_t n = (4 - out.size() % 4) % 4;
    if (pad) out.insert(out.end(), pad->begin(), pad->end());
    else out.insert(out.end(), n, 0);
    out.insert(out.end(), body.begin(), body.end());
    return;
  }
  if (w.size() == 3 && w[0] == 't' && IsUpperHex(w[1]) && IsUpperHex(w[2])) {
    unsigned v = 0;
    std::from_chars(w.data() + 1, w.data() + 3, v, 16);
    out.push_back(uint8_t(v));
    return;
  }
  if (IsInt(w)) {
    int64_t n = 0;
    std::from_chars(w.data(), w.data() + w.size(), n);
    out.push_back(0x17);
    PutLE32(out, uint32_t(n));
    return;
  }
  if (IsFloatWord(w)) {
    const auto f = ParseFloat(w);
    if (!f) throw Error("a float: " + w);
    out.push_back(0x1A);
    PutLE32(out, *f);
    return;
  }
  if (!IsPlainName(w)) throw Error("a word not understood: " + w);
  out.push_back(0x16);
  PutLE32(out, Key(w));
}

std::vector<uint8_t> Assemble(const std::vector<std::string>& words) {
  std::vector<uint8_t> out;
  std::map<std::string, size_t> labels;
  std::vector<Fix> fix;
  for (const std::string& w : words) {
    if (w == "\n") out.push_back(0x01);
    else AsmWord(w, out, labels, fix);
  }
  for (const Fix& f : fix) {
    int64_t off;
    if (!f.label.empty() && f.label[0] == '+') {
      off = std::stoll(f.label.substr(1));
    } else {
      auto it = labels.find(f.label.substr(1));
      if (it == labels.end()) throw Error("a jump to no label: " + f.label);
      off = int64_t(it->second) - int64_t(f.base);
    }
    if (f.u32) SetLE32(out, f.at, uint32_t(off));
    else SetLE16(out, f.at, uint32_t(off));
  }
  return out;
}

// --- the readable form (qbsrc.py) -------------------------------------------------------------------------------------

std::string TokenWord(const Tok& k) {
  auto& one = OneByte();
  switch (k.t) {
    case 0x01: return "\n";
    case 0x16: return "#" + Hex8(k.v);
    case 0x17: return std::to_string(int32_t(k.v));
    case 0x1A: return FloatText(k.v);
    case 0x4E: return "qs'" + Hex8(k.v) + "'";
    case 0x1B: {
      const bool plain = !k.bytes.empty() && k.bytes.back() == 0 &&
                         std::find(k.bytes.begin(), k.bytes.end() - 1, 0) == k.bytes.end() - 1;
      if (plain) return StrText(std::span<const uint8_t>(k.bytes).subspan(0, k.bytes.size() - 1));
      std::string s = "s'";
      for (uint8_t c : k.bytes) {
        char h[4];
        std::snprintf(h, sizeof h, "%02x", c);
        s += h;
      }
      return s + "'";
    }
    case 0x1E: return "(" + FloatText(k.f[0]) + "," + FloatText(k.f[1]) + "," + FloatText(k.f[2]) + ")";
    case 0x1F: return "(" + FloatText(k.f[0]) + "," + FloatText(k.f[1]) + ")";
    case 0x4A: {
      std::string s = "struct";
      if (std::any_of(k.pad.begin(), k.pad.end(), [](uint8_t c) { return c != 0; })) {
        s += "!pad=";
        for (uint8_t c : k.pad) {
          char h[4];
          std::snprintf(h, sizeof h, "%02x", c);
          s += h;
        }
      }
      return s + FmtStruct(DecStruct(k.bytes, 0, 0));
    }
    default: break;
  }
  if (auto it = one.find(k.t); it != one.end()) return it->second;
  char t[8];
  std::snprintf(t, sizeof t, "t%02X", k.t);
  return t;
}

std::string RawRef(size_t target, size_t base) { return "+" + std::to_string(int64_t(target) - int64_t(base)); }

}  // namespace

std::shared_ptr<Value> DecodeValue(std::span<const uint8_t> b, uint8_t ty, uint32_t word) {
  try {
    return DecValue(b, ty, word, 0);
  } catch (const Error& e) {
    throw std::runtime_error(e.what());
  }
}

uint32_t EncodeData(std::vector<uint8_t>& o, uint8_t ty, const Value& v) { return EncData(o, ty, v); }

std::shared_ptr<Value> ParseStructText(std::string_view text) {
  try {
    Parser p{text};
    auto v = std::make_shared<Value>();
    v->comps = ParseStruct(p);
    if (p.i != text.size()) throw Error("text after the struct");
    return v;
  } catch (const Error& e) {
    throw std::runtime_error(e.what());
  }
}

size_t MapScriptKeys(std::vector<uint8_t>& body, const std::function<std::optional<uint32_t>(uint32_t)>& map) {
  std::vector<Tok> toks;
  try {
    toks = Walk(body);
  } catch (const Error& e) {
    throw std::runtime_error(e.what());
  }
  size_t count = 0;
  for (const Tok& k : toks) {
    if (k.t == 0x16) {
      if (auto to = map(k.v)) {
        SetLE32(body, k.s + 1, *to);
        ++count;
      }
    } else if (k.t == 0x4A) {
      const size_t at = k.e - k.bytes.size();
      for (size_t i = 0; i + 3 < k.bytes.size(); i += 4) {
        if (auto to = map(BE32(k.bytes, i))) {
          SetBE32(body, at + i, *to);
          ++count;
        }
      }
    }
  }
  return count;
}

uint32_t Crc(std::span<const uint8_t> bytes, uint32_t crc) {
  const uint32_t* t = CrcTable();
  for (uint8_t b : bytes) crc = t[(crc ^ b) & 0xFF] ^ (crc >> 8);
  return crc;
}

uint32_t Key(std::string_view name) {
  const uint32_t* t = CrcTable();
  uint32_t crc = 0xFFFFFFFF;
  for (char c : name) {
    c = c == '/' ? '\\' : c;
    const uint8_t b = uint8_t(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    crc = t[(crc ^ b) & 0xFF] ^ (crc >> 8);
  }
  return crc;
}

uint32_t QsKey(std::string_view utf8) {
  std::vector<uint8_t> u16 = {'\\', 0, 'L', 0};
  for (size_t i = 0; i < utf8.size();) {
    uint32_t c = uint8_t(utf8[i]);
    int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    if (n > 1) c &= (0xFF >> (n + 1));
    for (int k = 1; k < n && i + k < utf8.size(); ++k) c = (c << 6) | (uint8_t(utf8[i + k]) & 0x3F);
    i += n;
    if (c >= 0x10000) {
      c -= 0x10000;
      const uint32_t hi = 0xD800 + (c >> 10), lo = 0xDC00 + (c & 0x3FF);
      u16.insert(u16.end(), {uint8_t(hi), uint8_t(hi >> 8), uint8_t(lo), uint8_t(lo >> 8)});
    } else {
      u16.insert(u16.end(), {uint8_t(c), uint8_t(c >> 8)});
    }
  }
  return Crc(u16);
}

std::vector<uint8_t> Lzss(std::span<const uint8_t> src, size_t size) {
  std::vector<uint8_t> out;
  // The window starts as spaces, as Okumura's and the game's (sub_824819F8 fills it with 0x20202020): a reference
  // into it before it is written gives 0x20, the begin token in some scripts (band_lobby_build_select_venue_submenu's
  // loop). Zeros there made a 0x00 token, on which the game's token walk at a script's load (sub_823E4630) never
  // advances: the game hung at its first call (local_docs/95).
  uint8_t window[4096];
  std::memset(window, 0x20, sizeof(window));
  size_t r = 4096 - 18, i = 0;
  uint32_t flags = 0;
  while (out.size() < size && i < src.size()) {
    flags >>= 1;
    if (!(flags & 0x100)) {
      flags = src[i++] | 0xFF00;
      if (i >= src.size()) break;
    }
    if (flags & 1) {
      const uint8_t c = src[i++];
      out.push_back(c);
      window[r] = c;
      r = (r + 1) & 4095;
    } else {
      if (i + 1 >= src.size()) break;
      const uint8_t lo = src[i], hi = src[i + 1];
      i += 2;
      const size_t pos = lo | ((hi & 0xF0) << 4);
      for (int k = 0; k < (hi & 0x0F) + 3; ++k) {
        const uint8_t c = window[(pos + k) & 4095];
        out.push_back(c);
        window[r] = c;
        r = (r + 1) & 4095;
      }
    }
  }
  out.resize(std::min(out.size(), size));
  return out;
}

bool Source(std::span<const uint8_t> body, std::string& text, std::string* error) {
  try {
    const std::vector<Tok> toks = Walk(body);
    std::set<size_t> starts;
    for (const Tok& k : toks) starts.insert(k.s);
    // Where each random ends (where its branches' jumps land) and each branch's start (its weight goes there).
    std::map<size_t, int> endrandom;
    std::map<size_t, std::string> branch;
    for (const Tok& k : toks) {
      if (!kRandom.count(k.t)) continue;
      std::set<size_t> jumps;
      for (const Tok& j : toks)
        if (j.t == 0x2E && j.s > k.s && j.s < k.targets.back()) jumps.insert(j.targets[0]);
      if (jumps.size() != 1) throw Error("a random's end");
      endrandom[*jumps.begin()] += 1;
      for (size_t n = 0; n < k.targets.size(); ++n) {
        if (branch.count(k.targets[n])) throw Error("two branches at one place");
        branch[k.targets[n]] = "@" + std::to_string(k.weights[n]);
      }
    }
    std::vector<std::string> out;
    std::vector<std::string> stack;  // "loop" / "switch"
    int prev = -1;
    std::string prefix;
    for (size_t n = 0; n < toks.size(); ++n) {
      const Tok& k = toks[n];
      if (auto it = endrandom.find(k.s); it != endrandom.end()) {
        for (int j = 0; j < it->second; ++j) out.push_back("endrandom");
        endrandom.erase(it);
      }
      if (auto it = branch.find(k.s); it != branch.end()) {
        out.push_back(it->second);
        branch.erase(it);
      }
      const Tok* nxt = n + 1 < toks.size() ? &toks[n + 1] : nullptr;
      auto inner = [&]() -> std::string {
        for (auto it = stack.rbegin(); it != stack.rend(); ++it) return *it;
        return "";
      };
      if ((k.t == 0x2D || k.t == 0x4B) && nxt && nxt->t == 0x16 && !branch.count(nxt->s) &&
          !endrandom.count(nxt->s)) {
        prefix = k.t == 0x2D ? "<" : "$";
      } else if (k.t == 0x16 && !prefix.empty()) {
        out.push_back(prefix + "#" + Hex8(k.v) + (prefix == "<" ? ">" : ""));
        prefix.clear();
      } else if (k.t == 0x47) {
        out.push_back(starts.count(k.targets[0]) ? "if" : "if>" + RawRef(k.targets[0], k.s + 1));
      } else if (k.t == 0x27) {
        if (!starts.count(k.targets[0]) || !starts.count(k.targets[1])) throw Error("an elseif's raw jump");
        out.push_back("elseif");
      } else if (k.t == 0x48) {
        if (!starts.count(k.targets[0])) throw Error("an else's raw jump");
        out.push_back("else");
      } else if (k.t == 0x49) {
        if (prev != 0x3E && prev != 0x3F) {
          if (!starts.count(k.targets[0])) throw Error("a break's raw jump");
          out.push_back("break");
        }
      } else if (k.t == 0x22) {
        out.push_back(inner() == "switch" ? "loopbreak" : "break");
      } else if (k.t == 0x2E) {
        // a branch's jump: implicit, put back before the next branch's weight
      } else if (kRandom.count(k.t)) {
        out.push_back(kRandom.at(k.t));
      } else if (k.t == 0x00) {
        stack.push_back("loop");
        out.push_back("begin*");
      } else {
        if (k.t == 0x20) stack.push_back("loop");
        if (k.t == 0x3C) stack.push_back("switch");
        if (k.t == 0x21 || k.t == 0x3D) {
          const std::string want = k.t == 0x21 ? "loop" : "switch";
          if (stack.empty() || stack.back() != want) throw Error("unbalanced " + want);
          stack.pop_back();
        }
        out.push_back(TokenWord(k));
      }
      prev = k.t;
    }
    for (auto& [_, count] : endrandom)
      for (int j = 0; j < count; ++j) out.push_back("endrandom");
    text = Join(out);
    return true;
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    return false;
  }
}

bool Compile(std::string_view text, std::vector<uint8_t>& body, std::string* error) {
  try {
    // Words, "//" to the end of its line dropped.
    std::vector<std::string> words;
    bool comment = false;
    for (std::string& w : TextWords(text)) {
      if (w == "\n") {
        comment = false;
        words.push_back(w);
      } else if (comment) {
        continue;
      } else if (w.rfind("//", 0) == 0) {
        comment = true;
      } else {
        words.push_back(std::move(w));
      }
    }
    std::vector<std::string> out;
    int count = 0;
    auto label = [&] { return "Q" + std::to_string(++count); };
    struct If {
      std::string next, end;
    };
    struct Block {
      bool is_switch;
      std::string link, end;
    };
    struct Random {
      std::string type, end;
      std::vector<uint32_t> weights;
      std::vector<std::string> labels;
      size_t at;
    };
    std::vector<If> ifs;
    std::vector<Block> blocks;
    std::vector<Random> randoms;
    auto is_weight = [](const std::string& w) {
      return w.size() > 1 && w[0] == '@' && std::all_of(w.begin() + 1, w.end(), [](char c) { return c >= '0' && c <= '9'; });
    };
    for (const std::string& w : words) {
      if (w == "if" || w.rfind("if>+", 0) == 0) {
        If f{label(), label()};
        out.push_back(w == "if" ? "if>@" + f.next : w);
        ifs.push_back(f);
      } else if (w == "elseif") {
        if (ifs.empty()) throw Error("elseif without if");
        If& f = ifs.back();
        out.push_back("@" + f.next + ":");
        f.next = label();
        out.push_back("elseif>@" + f.next + ",@" + f.end);
      } else if (w == "else") {
        if (ifs.empty()) throw Error("else without if");
        If& f = ifs.back();
        out.push_back("else>@" + f.end);
        out.push_back("@" + f.next + ":");
        f.next.clear();
      } else if (w == "endif") {
        if (ifs.empty()) throw Error("endif without if");
        If f = ifs.back();
        ifs.pop_back();
        out.push_back("endif");
        if (!f.next.empty()) out.push_back("@" + f.next + ":");
        out.push_back("@" + f.end + ":");
      } else if (w == "switch") {
        blocks.push_back({true, "", label()});
        out.push_back("switch");
      } else if (w == "case" || w == "default") {
        Block* b = nullptr;
        for (auto it = blocks.rbegin(); it != blocks.rend(); ++it)
          if (it->is_switch) {
            b = &*it;
            break;
          }
        if (!b) throw Error(w + " outside a switch");
        if (!b->link.empty()) out.push_back("@" + b->link + ":");
        b->link = label();
        out.push_back(w);
        out.push_back("break>@" + b->link);
      } else if (w == "endswitch") {
        if (blocks.empty() || !blocks.back().is_switch) throw Error("endswitch without switch");
        Block b = blocks.back();
        blocks.pop_back();
        if (!b.link.empty()) out.push_back("@" + b.link + ":");
        out.push_back("endswitch");
        out.push_back("@" + b.end + ":");
      } else if (w == "break") {
        out.push_back(!blocks.empty() && blocks.back().is_switch ? "break>@" + blocks.back().end : "break");
      } else if (w == "loopbreak") {
        out.push_back("break");
      } else if (w == "begin" || w == "begin*") {
        blocks.push_back({false, "", ""});
        out.push_back(w == "begin" ? "begin" : "t00");
      } else if (w == "repeat") {
        if (blocks.empty() || blocks.back().is_switch) throw Error("repeat without begin");
        blocks.pop_back();
        out.push_back("repeat");
      } else if (RandomToken(w)) {
        randoms.push_back({w, label(), {}, {}, out.size()});
        out.push_back("");  // the random token, written at endrandom
      } else if (is_weight(w) && !randoms.empty()) {
        Random& r = randoms.back();
        if (!r.labels.empty()) out.push_back("jump>@" + r.end);
        r.weights.push_back(uint32_t(std::stoul(w.substr(1))));
        r.labels.push_back(label());
        out.push_back("@" + r.labels.back() + ":");
      } else if (w == "endrandom") {
        if (randoms.empty()) throw Error("endrandom without random");
        Random r = randoms.back();
        randoms.pop_back();
        std::string s = r.type + "{";
        for (size_t i = 0; i < r.labels.size(); ++i)
          s += (i ? "," : "") + std::to_string(r.weights[i]) + "@" + r.labels[i];
        out[r.at] = s + "}";
        out.push_back("@" + r.end + ":");
      } else {
        out.push_back(w);
      }
    }
    if (!ifs.empty() || !blocks.empty() || !randoms.empty()) throw Error("an if, a loop, a switch or a random open");
    body = Assemble(out);
    return true;
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    return false;
  }
}

std::string CanonicalLine(std::string_view line) {
  static const std::set<std::string> keep = {"if", "else", "elseif", "endif", "begin*", "loopbreak", "endrandom",
                                             "random", "random2", "random3"};
  std::vector<std::string> words;
  try {
    words = LineWords(line);
  } catch (const std::exception&) {
    return std::string(line);
  }
  std::vector<std::string> out;
  for (std::string& w : words) {
    const bool raw_token = w.size() == 3 && w[0] == 't' && IsUpperHex(w[1]) && IsUpperHex(w[2]);
    if (Words().count(w) || keep.count(w) || IsHexKey(w) || IsInt(w) || raw_token) {
      out.push_back(w);
    } else if (w.size() > 4 && w.rfind("qs\"", 0) == 0 && w.back() == '"') {
      out.push_back("qs'" + Hex8(QsKey(Unescape(std::string_view(w).substr(3, w.size() - 4)))) + "'");
    } else if (IsFloatWord(w)) {
      const auto f = ParseFloat(w);
      out.push_back(f ? FloatText(*f) : w);
    } else if (w.size() > 2 && w[0] == '<' && w.back() == '>' && IsPlainName(w.substr(1, w.size() - 2))) {
      out.push_back("<#" + Hex8(Key(w.substr(1, w.size() - 2))) + ">");
    } else if (w.size() > 1 && w[0] == '$' && IsPlainName(w.substr(1))) {
      out.push_back("$#" + Hex8(Key(w.substr(1))));
    } else if (w.rfind("struct{", 0) == 0) {
      try {
        Parser p{std::string_view(w).substr(6)};
        out.push_back("struct" + FmtStruct(ParseStruct(p)));
      } catch (const std::exception&) {
        out.push_back(w);
      }
    } else if (IsPlainName(w)) {
      out.push_back("#" + Hex8(Key(w)));
    } else {
      out.push_back(w);
    }
  }
  return Join(out);
}

bool CompileFile(std::string_view text, std::vector<Script>& scripts, std::string* error) {
  auto strip = [](std::string_view line) {
    std::string out;
    for (size_t i = 0; i < line.size();) {
      if (line[i] == '"') {
        size_t j = i + 1;
        while (j < line.size() && line[j] != '"') j += line[j] == '\\' ? 2 : 1;
        out.append(line.substr(i, std::min(j + 1, line.size()) - i));
        i = j + 1;
      } else if (line.substr(i, 2) == "//") {
        break;
      } else {
        out += line[i++];
      }
    }
    return out;
  };
  auto trim = [](std::string s) {
    while (!s.empty() && std::isspace(uint8_t(s.back()))) s.pop_back();
    size_t i = 0;
    while (i < s.size() && std::isspace(uint8_t(s[i]))) ++i;
    return s.substr(i);
  };
  std::vector<std::string_view> lines;
  for (size_t a = 0; a <= text.size();) {
    size_t b = text.find('\n', a);
    if (b == std::string_view::npos) b = text.size();
    std::string_view l = text.substr(a, b - a);
    if (!l.empty() && l.back() == '\r') l.remove_suffix(1);
    lines.push_back(l);
    a = b + 1;
  }
  size_t i = 0;
  while (i < lines.size()) {
    const std::string head = trim(strip(lines[i]));
    if (head.empty()) {
      ++i;
      continue;
    }
    if (head.rfind("script", 0) != 0 || head.size() < 8 || !std::isspace(uint8_t(head[6]))) {
      if (error) *error = "line " + std::to_string(i + 1) + ": expected 'script name'";
      return false;
    }
    std::string rest = trim(head.substr(6));
    const size_t sp = rest.find_first_of(" \t");
    Script s;
    s.name = rest.substr(0, sp);
    const std::string first = sp == std::string::npos ? "" : trim(rest.substr(sp));
    std::string block = first;
    ++i;
    while (i < lines.size() && trim(strip(lines[i])) != "endscript") {
      block += "\n";
      block += lines[i];
      ++i;
    }
    if (i == lines.size()) {
      if (error) *error = "script " + s.name + ": no endscript";
      return false;
    }
    block += "\nendscript";
    std::string e;
    if (!Compile(block, s.body, &e)) {
      if (error) *error = "script " + s.name + ": " + e;
      return false;
    }
    s.key = IsHexKey(s.name) ? KeyOf(s.name) : Key(s.name);
    s.checksum = Crc(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(block.data()), block.size()));
    scripts.push_back(std::move(s));
    ++i;
  }
  return true;
}

}  // namespace qb
