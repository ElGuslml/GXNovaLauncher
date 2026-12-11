// WoR's QB scripts, their bytecode and our readable form of it (GHWoRRecomp's local_docs/88): a compiler in both
// directions, the game's own forms. A copy of GHWoRRecomp's src/qb_script.{h,cpp} (the game compiles its imported
// scripts with it), with the struct literals' values public for the venues' importer (venue_import.cpp): change both. Names are written #XXXXXXXX (the game has no table of them); a name written as a word becomes its
// key. Every script of the game's qb.pab comes back byte for byte through Source and Compile
// (local_docs/evidence/88_qb_compiler/qb_script_test.cpp, run on the game's own scripts).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace qb {

// A name's key: lower case, '/' as '\', CRC-32 without the final inversion.
uint32_t Key(std::string_view name);
// A localized string's key: the same CRC of "\L" and the text in UTF-16LE (the text given in UTF-8).
uint32_t QsKey(std::string_view utf8_text);
// The CRC the keys use, over bytes as they are (the contents checksum of our scripts).
uint32_t Crc(std::span<const uint8_t> bytes, uint32_t crc = 0xFFFFFFFF);

// A script's body stored compressed (Okumura LZSS, 4096-byte window, a flag bit 1 for a literal).
std::vector<uint8_t> Lzss(std::span<const uint8_t> src, size_t size);

// The readable form of a body (if / elseif / else / endif, switch / case, random @w ... endrandom, <x>, $x, ...).
// False with `error` set when the bytecode does not follow the forms (none of the game's scripts).
bool Source(std::span<const uint8_t> body, std::string& text, std::string* error = nullptr);
// A body from the readable form.
bool Compile(std::string_view text, std::vector<uint8_t>& body, std::string* error = nullptr);

// A line in the form Source writes it (names #XXXXXXXX, struct literals written again), to find a line of Source's
// text from one written with names.
std::string CanonicalLine(std::string_view line);

// A file of "script name ... endscript" blocks, "//" comments anywhere (text after the name on its line starts the
// body without a newline, as the game's scripts with their parameters' defaults do).
struct Script {
  std::string name;
  uint32_t key = 0;
  uint32_t checksum = 0;
  std::vector<uint8_t> body;
};
bool CompileFile(std::string_view text, std::vector<Script>& scripts, std::string* error = nullptr);

// A value of a QB file's item or of a struct literal (qbstruct.py's tree): inline words (01 int, 02 float bits, 0D
// name, 1A global, 1C localized string), 03 a string, 05 / 06 a pair / vector (header word, float bits), 0A a struct,
// 0C an array, 0x2_ a local's reference (with a struct when `ref`).
struct Value;
struct Comp {
  uint8_t type = 0;
  uint32_t name = 0;
  std::shared_ptr<Value> v;
};
struct Value {
  uint32_t word = 0;                      // inline values, a reference's word
  std::vector<uint8_t> str;               // 03
  std::vector<uint32_t> words;            // 05 / 06: header and float bits
  std::vector<Comp> comps;                // 0A, and a reference's struct (ref = true)
  bool ref = false;
  uint8_t array_type = 0, array_f3 = 0;   // 0C
  std::optional<uint32_t> extra;
  std::vector<std::shared_ptr<Value>> elems;
};
// A value of type `ty` whose word is `word` in `b` (offsets from b's start). Throws std::runtime_error when the bytes
// do not follow the form.
std::shared_ptr<Value> DecodeValue(std::span<const uint8_t> b, uint8_t ty, uint32_t word);
// A value's out-of-line data written at the end of `o` (as the games' compiler lays it out); the word for its item or
// component (the value itself for the inline types).
uint32_t EncodeData(std::vector<uint8_t>& o, uint8_t ty, const Value& v);
// A struct's value from its text in qbstruct.py's form ({name=value,...}: [t:...] arrays, #XXXXXXXX keys); throws
// std::runtime_error when the text does not follow it.
std::shared_ptr<Value> ParseStructText(std::string_view text);
// Each name token (0x16) of a body and each word of its struct literals (0x4A) that `map` gives another value
// replaced in place (rename_zone._map_script); how many were replaced.
size_t MapScriptKeys(std::vector<uint8_t>& body, const std::function<std::optional<uint32_t>(uint32_t)>& map);

}  // namespace qb
