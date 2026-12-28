// See wtde_song.h.

#include "wtde_song.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>

#include "backing_voices.h"
#include "clonehero_import.h"
#include "gh_formats.h"
#include "lip_sync.h"
#include "loudness.h"
#include "stage_show.h"

#define DR_MP3_NO_STDIO  // as audio_file.cpp, which has its code
#include "thirdparty/dr_libs/dr_mp3.h"

namespace launcher {

namespace fs = std::filesystem;

namespace {

std::string Utf8Of(const fs::path& p) {
  const std::u8string s = p.u8string();
  return std::string(s.begin(), s.end());
}

std::string Lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string_view Trim(std::string_view s) {
  while (!s.empty() && uint8_t(s.front()) <= ' ') s.remove_prefix(1);
  while (!s.empty() && uint8_t(s.back()) <= ' ') s.remove_suffix(1);
  return s;
}

// The lines of one section of an .ini, the keys in lower case; none when it has no such section.
std::optional<std::map<std::string, std::string>> Section(std::string_view ini, std::string_view section) {
  std::optional<std::map<std::string, std::string>> out;
  bool inside = false;
  for (size_t at = 0; at <= ini.size();) {
    const size_t end = std::min(ini.find('\n', at), ini.size());
    const std::string_view line = Trim(ini.substr(at, end - at));
    at = end + 1;
    if (line.empty() || line[0] == ';' || line[0] == '#') continue;
    if (line.front() == '[') {
      inside = Lower(std::string(Trim(line.substr(1, line.find(']') - 1)))) == section;
      if (inside && !out) out.emplace();
      continue;
    }
    const size_t eq = line.find('=');
    if (!inside || eq == std::string_view::npos) continue;
    std::string_view value = Trim(line.substr(eq + 1));
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
    out->insert_or_assign(Lower(std::string(Trim(line.substr(0, eq)))), std::string(value));
  }
  return out;
}

bool Ends(const std::string& s, std::string_view tail) {
  return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

// A bank's bytes from `at` on, without the encryption of `key`.
bool ReadPlain(std::ifstream& in, uint64_t at, std::span<uint8_t> out, const std::vector<uint8_t>& key) {
  in.clear();
  in.seekg(std::streamoff(at));
  if (!in.read(reinterpret_cast<char*>(out.data()), std::streamsize(out.size()))) return false;
  for (size_t i = 0; i < out.size() && !key.empty(); ++i) {
    uint8_t reversed = 0;
    for (int bit = 0; bit < 8; ++bit) reversed |= uint8_t((out[i] >> bit & 1) << (7 - bit));
    out[i] = uint8_t(reversed ^ key[(at + i) % key.size()]);
  }
  return true;
}

uint32_t LE32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

constexpr std::string_view kPakEnd = "_song.pak.xen", kBankEnd = ".fsb.xen";

std::string Utf8Of(const std::u16string& s) {
  if (s.empty()) return {};
  const wchar_t* w = reinterpret_cast<const wchar_t*>(s.data());
  std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, w, int(s.size()), nullptr, 0, nullptr, nullptr)), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, int(s.size()), out.data(), int(out.size()), nullptr, nullptr);
  return out;
}

const CustomSection* Of(const WtSongPak& song, const std::string& name) {
  const auto it = song.sections.find(name);
  return it == song.sections.end() || !it->second.size ? nullptr : &it->second;
}

// A part's notes at Expert: each one's time and its bits.
std::vector<std::pair<double, uint32_t>> Gems(const WtSongPak& song, const char* part) {
  std::vector<std::pair<double, uint32_t>> out;
  const CustomSection* s = Of(song, std::string(part) + "expertinstrument");
  for (size_t at = 0; s && at + s->size <= s->data.size() && s->size >= 7; at += s->size) {
    out.emplace_back(gh::BE32(s->data, at), s->data[at + 6]);
  }
  return out;
}

double Rate(const std::vector<std::pair<double, uint32_t>>& gems) {
  if (gems.empty()) return 0;
  const double span = (gems.back().first - gems.front().first) / 1000.0;
  return span > 1.0 ? double(gems.size()) / span : 1.0;
}

// The kit's pieces by the notes' bits: a Guitar Hero kit's lanes.
constexpr std::pair<uint32_t, DrumPiece> kPieces[] = {{0x20, DrumPiece::kKick},   {0x40, DrumPiece::kKickLeft},
                                                     {0x02, DrumPiece::kSnare},  {0x04, DrumPiece::kHat},
                                                     {0x08, DrumPiece::kTom1},   {0x10, DrumPiece::kCrash},
                                                     {0x01, DrumPiece::kFloorTom}};

// The words the singer sings, each until its note's end. A word that begins with '=' goes on the one before.
std::vector<Lyric> Lyrics(const WtSongPak& song) {
  std::vector<Lyric> out;
  std::map<uint32_t, uint32_t> ends;
  if (const CustomSection* notes = Of(song, "vocals"); notes && notes->size == 7) {
    for (size_t at = 0; at + 7 <= notes->data.size(); at += 7) {
      const uint32_t t = gh::BE32(notes->data, at);
      ends[t] = t + gh::BE16(notes->data, at + 4);
    }
  }
  const CustomSection* words = Of(song, "vocallyrics");
  for (size_t at = 0; words && words->size == 68 && at + 68 <= words->data.size(); at += 68) {
    std::u16string text;
    for (size_t i = 4; i + 1 < 68; i += 2) {
      const char16_t c = char16_t(gh::BE16(words->data, at + i));
      if (!c) break;
      text += c;
    }
    if (text.compare(0, 2, u"\\L") == 0) text.erase(0, 2);
    const bool joined = !text.empty() && text[0] == u'=';
    if (joined) text.erase(0, 1);
    if (text.empty()) continue;
    if (joined && !out.empty() && !out.back().text.ends_with('-')) out.back().text += '-';
    Lyric l;
    l.start = gh::BE32(words->data, at);
    // Its note: at the same time, or the first a moment later.
    const auto note = ends.lower_bound(uint32_t(std::max(0.0, l.start - 20)));
    l.exact = note != ends.end() && note->first <= l.start + 60;
    if (l.exact) l.end = note->second;
    l.text = Utf8Of(text);
    out.push_back(std::move(l));
  }
  std::stable_sort(out.begin(), out.end(), [](const Lyric& a, const Lyric& b) { return a.start < b.start; });
  return out;
}

// The pak of a song that brings no show of its own: its sections with the show Clone Hero's songs get. What it does bring
// (the drummer's hits, most of the time) stays.
std::vector<uint8_t> WithShow(const WtSongPak& song, const std::string& id, const std::string& genre) {
  CustomSong out;
  out.id = id;
  out.sections = song.sections;
  CustomSection& markers = out.sections["guitarmarkers"];
  markers = {"gh5_marker_note", 8, {}};
  ShowSong show;
  show.id = id;
  show.genre = genre;
  for (const auto& [time, name] : song.section_names) {
    if (name.empty()) continue;
    out.section_names.push_back(name);
    gh::AppendBE32(markers.data, time);
    gh::AppendBE32(markers.data, CustomMarkerKey(name));
    show.sections.emplace_back(time, Utf8Of(name));
  }
  if (const CustomSection* beats = Of(song, "fretbar")) {
    for (size_t at = 0; at + 4 <= beats->data.size(); at += 4) show.beats.push_back(gh::BE32(beats->data, at));
  }
  const std::vector<Lyric> lyrics = Lyrics(song);
  for (size_t i = 0; i < lyrics.size(); ++i) {
    const double next = i + 1 < lyrics.size() ? lyrics[i + 1].start : 1e18;
    show.sung.emplace_back(lyrics[i].start, std::min(lyrics[i].end > lyrics[i].start ? lyrics[i].end : lyrics[i].start + 800, next));
  }
  if (const CustomSection* notes = Of(song, "vocals"); notes && notes->size == 7) {
    for (size_t at = 0; at + 7 <= notes->data.size(); at += 7) {
      const double t = gh::BE32(notes->data, at);
      show.sung.emplace_back(t, t + gh::BE16(notes->data, at + 4));
    }
  }
  std::sort(show.sung.begin(), show.sung.end());
  constexpr size_t kSinger = 3;
  out.faces[kSinger] = MakeFaceClips(lyrics, SingingForce(show));
  BackingSource backing;
  backing.lyrics = lyrics;
  backing.choruses = SingAlongs(show);
  backing.force = SingingForce(show);
  std::array<std::vector<FaceClip>, 3> others = BackingFaces(backing);
  for (size_t who = 0; who < 3; ++who) out.faces[who] = std::move(others[who]);
  for (const auto& [t, bits] : Gems(song, "guitar")) show.guitar.push_back({t, bits & 0x1F});
  for (const auto& [t, bits] : Gems(song, "bass")) show.bass.push_back({t, bits & 0x1F});
  for (const auto& [t, bits] : Gems(song, "drums")) {
    for (const auto& [bit, piece] : kPieces) {
      if (bits & bit && !(bit == 0x40 && bits & 0x20)) show.drums.emplace_back(t, piece);
    }
  }
  for (size_t who = 0; who < 4; ++who) {
    for (const FaceClip& f : out.faces[who]) show.faces[who].emplace_back(f.start_ms, double(f.start_ms) + f.length_ms);
  }
  out.show = MakeStageShow(show);
  auto own = [&](const char* track, std::vector<uint32_t>& of) {
    const auto it = song.tracks.find(track);
    if (it != song.tracks.end() && !it->second.empty()) of = it->second;
  };
  own("anim", out.show.hands);
  own("drums", out.show.drums);
  own("crowd", out.show.crowd);
  return CustomSongPak(out);
}

}  // namespace

bool WtdeSong::HasMusic() const {
  for (const char* suffix : {"1", "2", "3"}) {
    if (std::none_of(banks.begin(), banks.end(), [&](const Bank& b) { return b.suffix == suffix; })) return false;
  }
  return true;
}

std::string WtdeSong::Info(const char* key) const {
  const auto it = info.find(key);
  return it == info.end() ? std::string() : it->second;
}

namespace {

// The folders of that name (lower case) in `dir`, in whatever case they are written: the mods are made on Windows,
// and their "MUSIC" is "Music" only there.
std::vector<fs::path> FoldersNamed(const fs::path& dir, std::string_view name) {
  std::vector<fs::path> out;
  std::error_code ec;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code type;
    if (Lower(Utf8Of(it->path().filename())) == name && it->is_directory(type)) out.push_back(it->path());
  }
  std::sort(out.begin(), out.end());
  return out;
}

}  // namespace

std::optional<WtdeSong> ReadWtdeSong(const fs::path& folder, std::string_view ini) {
  std::optional<std::map<std::string, std::string>> info = Section(ini, "songinfo");
  if (!info) return std::nullopt;
  WtdeSong song;
  song.folder = folder;
  song.info = std::move(*info);
  song.checksum = song.Info("checksum");
  if (const auto mod = Section(ini, "modinfo")) {
    if (const auto author = mod->find("author"); author != mod->end()) song.author = author->second;
  }
  const std::vector<fs::path> contents = FoldersNamed(folder, "content");
  const std::string wanted = Lower("a" + song.checksum) + std::string(kPakEnd);
  std::error_code ec;
  std::vector<fs::path> music;  // the banks' folders: Content\Music, then Content
  for (const fs::path& content : contents) {
    ec.clear();
    for (fs::directory_iterator it(content, ec), end; !ec && it != end; it.increment(ec)) {
      const std::string name = Lower(Utf8Of(it->path().filename()));
      if (name[0] != 'a' || !Ends(name, kPakEnd)) continue;
      if (song.pak.empty() || name == wanted) song.pak = it->path();
    }
    for (fs::path& dir : FoldersNamed(content, "music")) music.push_back(std::move(dir));
  }
  music.insert(music.end(), contents.begin(), contents.end());
  if (song.checksum.empty() && !song.pak.empty()) {
    const std::string name = Utf8Of(song.pak.filename());
    song.checksum = name.substr(1, name.size() - 1 - kPakEnd.size());
  }
  const std::string stem = Lower(song.checksum);
  for (const fs::path& dir : music) {
    ec.clear();
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
      const std::string name = Lower(Utf8Of(it->path().filename()));
      if (!Ends(name, kBankEnd)) continue;
      const std::string base = name.substr(0, name.size() - kBankEnd.size());
      for (const char* suffix : {"1", "2", "3", "preview"}) {
        if (!Ends(base, std::string("_") + suffix)) continue;
        const bool own = base == stem + "_" + suffix;
        const auto have = std::find_if(song.banks.begin(), song.banks.end(),
                                       [&](const WtdeSong::Bank& b) { return b.suffix == suffix; });
        if (have == song.banks.end()) song.banks.push_back({suffix, it->path()});
        else if (own) have->file = it->path();
      }
    }
  }
  std::sort(song.banks.begin(), song.banks.end(), [](const auto& a, const auto& b) { return a.suffix < b.suffix; });
  return song;
}

std::optional<std::pair<std::string, std::string>> ReadWtdeCategory(std::string_view ini) {
  const std::optional<std::map<std::string, std::string>> info = Section(ini, "categoryinfo");
  if (!info) return std::nullopt;
  const auto checksum = info->find("checksum"), name = info->find("name");
  if (checksum == info->end() || name == info->end() || checksum->second.empty() || name->second.empty()) return std::nullopt;
  return std::pair{Lower(checksum->second), name->second};
}

WtdeBank ReadWtdeBank(const fs::path& file) {
  WtdeBank out;
  std::error_code ec;
  out.size = fs::file_size(file, ec);
  std::ifstream in(file, std::ios::binary);
  std::array<uint8_t, 128> head{};
  if (ec || !in || !in.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size()))) {
    throw std::runtime_error("a bank that could not be read");
  }
  if (std::memcmp(head.data(), "FSB4", 4) != 0) {
    std::string name = Utf8Of(file.filename());
    if (Ends(Lower(name), kBankEnd)) name.resize(name.size() - kBankEnd.size());
    const std::vector<uint8_t> key = SongBankKey(name);
    if (key.empty() || !ReadPlain(in, 0, head, key) || std::memcmp(head.data(), "FSB4", 4) != 0) {
      throw std::runtime_error("a bank of another format");
    }
    out.encrypted = Lower(name);
  }
  // The bank's header (48 bytes), then its one sample's: its size and its name (32 bytes), its length in samples, its
  // size, its loop, its mode, its rate, ..., its channels.
  const uint8_t* sample = head.data() + 48;
  constexpr uint32_t kMpeg = 0x200;
  if (LE32(head.data() + 4) != 1 || !(LE32(sample + 48) & kMpeg)) throw std::runtime_error("a bank whose music is not MP3");
  out.data = 48 + LE32(head.data() + 8);
  out.frames = LE32(sample + 32);
  out.rate = LE32(sample + 52);
  out.channels = sample[62] | sample[63] << 8;
  if (!out.frames || out.rate < 8000 || out.rate > 96000 || out.channels < 1 || out.channels > 16) {
    throw std::runtime_error("a bank with a header that makes no sense");
  }
  return out;
}

namespace {

// An MPEG-1 or 2 layer III frame's bytes, 0 when `h` is not the start of one.
uint32_t FrameBytes(const uint8_t* h) {
  static constexpr int kRates1[] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0};
  static constexpr int kRates2[] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0};
  static constexpr int kHertz[] = {44100, 48000, 32000, 0};
  if (h[0] != 0xFF || (h[1] & 0xE6) != 0xE2 || (h[1] >> 3 & 3) < 2) return 0;
  const bool one = (h[1] >> 3 & 3) == 3;
  const int rate = (one ? kRates1 : kRates2)[h[2] >> 4], hertz = kHertz[h[2] >> 2 & 3] / (one ? 1 : 2);
  if (!rate || !hertz) return 0;
  return uint32_t((one ? 144000 : 72000) * rate / hertz) + (h[2] >> 1 & 1);
}

// A bank's music: MP3, a frame of each pair of channels in turn. Decodes stretches of a pair.
class BankMusic {
 public:
  explicit BankMusic(const fs::path& file) : bank_(ReadWtdeBank(file)), in_(file, std::ios::binary) {
    if (!bank_.encrypted.empty()) key_ = SongBankKey(bank_.encrypted);
    pairs_ = size_t(std::max(1, bank_.channels / 2));
    uint8_t head[4];
    if (!ReadPlain(in_, bank_.data, head, key_) || !(frame_ = FrameBytes(head))) throw std::runtime_error("a bank without MP3 frames");
    // Every frame of the same bytes (48 kHz) is where it is reckoned to be; else the whole bank's are looked for.
    const uint64_t frames = (bank_.size - bank_.data) / frame_;
    for (const uint64_t k : {frames / 3, frames / 2, frames - 1}) {
      if (!frames || !ReadPlain(in_, bank_.data + k * frame_, head, key_) || FrameBytes(head) != frame_) frame_ = 0;
      if (!frame_) break;
    }
    if (frame_) return;
    all_.resize(size_t(bank_.size));
    if (!ReadPlain(in_, 0, all_, key_)) throw std::runtime_error("a bank that could not be read");
    for (size_t at = bank_.data; at + 4 <= all_.size();) {
      const uint32_t bytes = FrameBytes(all_.data() + at);
      if (!bytes) {
        ++at;  // the padding between two
        continue;
      }
      at_.push_back(uint32_t(at));
      at += bytes;
    }
  }
  uint32_t rate() const { return bank_.rate; }
  uint64_t frames() const { return bank_.frames; }
  size_t pairs() const { return pairs_; }

  // `count` samples (left and right) of a pair from `first` on, added to `mix` times `weight`.
  void Add(size_t pair, uint64_t first, size_t count, float weight, float* mix) {
    constexpr uint64_t kStep = 1152, kBefore = 3;  // a frame's samples; those decoded first (they lean on the ones before)
    const uint64_t from = first / kStep, start = from > kBefore ? from - kBefore : 0;
    std::vector<uint8_t> bytes;
    for (uint64_t k = start; k * kStep < first + count; ++k) {
      const uint64_t index = k * pairs_ + pair;
      const size_t had = bytes.size();
      if (frame_) {
        const uint64_t at = bank_.data + index * frame_;
        if (at + frame_ > bank_.size) break;
        bytes.resize(had + frame_);
        if (!ReadPlain(in_, at, std::span(bytes).subspan(had), key_)) break;
      } else {
        if (index >= at_.size()) break;
        const size_t at = at_[size_t(index)], size = FrameBytes(all_.data() + at);
        if (at + size > all_.size()) break;
        bytes.insert(bytes.end(), all_.begin() + std::ptrdiff_t(at), all_.begin() + std::ptrdiff_t(at + size));
      }
    }
    drmp3dec decoder;
    drmp3dec_init(&decoder);
    std::array<drmp3_int16, DRMP3_MAX_SAMPLES_PER_FRAME> pcm;
    uint64_t t = start * kStep;
    for (size_t at = 0; at < bytes.size();) {
      drmp3dec_frame_info info{};
      const int samples = drmp3dec_decode_frame(&decoder, bytes.data() + at, int(bytes.size() - at), pcm.data(), &info);
      if (!info.frame_bytes) break;
      at += size_t(info.frame_bytes);
      const int channels = std::max(1, info.channels);
      for (int i = 0; i < samples; ++i) {
        const uint64_t s = t + uint64_t(i);
        if (s < first || s >= first + count) continue;
        for (size_t c = 0; c < 2; ++c) {
          mix[(s - first) * 2 + c] += weight * float(pcm[size_t(i * channels) + std::min<size_t>(c, size_t(channels - 1))]) / 32768.0f;
        }
      }
      t += kStep;  // a first frame whose start is missing gives none
    }
  }

 private:
  WtdeBank bank_;
  std::ifstream in_;
  std::vector<uint8_t> key_;
  size_t pairs_ = 1;
  uint32_t frame_ = 0;          // every frame's bytes; 0: they differ
  std::vector<uint8_t> all_;    // then the whole bank, and where each starts
  std::vector<uint32_t> at_;
};

}  // namespace

double MeasureWtdeLoudness(const WtdeSong& song) {
  // What each bank's pairs of channels play, as in the game's own songs; the crowd is left out.
  static constexpr struct {
    const char* bank;
    const char* pairs[4];
  } kLayout[] = {{"1", {"drums_1", "drums_2", "drums_3", "drums_4"}}, {"2", {"guitar", "bass", "vocals", nullptr}},
                 {"3", {"song", nullptr, nullptr, nullptr}}};
  constexpr size_t kPlaces = 24;
  std::vector<std::vector<float>> mix(kPlaces);
  uint32_t rate = 0;
  uint64_t frames = 0;
  for (const auto& layout : kLayout) {
    const auto file = std::find_if(song.banks.begin(), song.banks.end(),
                                   [&](const WtdeSong::Bank& b) { return b.suffix == layout.bank; });
    if (file == song.banks.end()) continue;
    BankMusic music(file->file);
    if (!rate) {
      rate = music.rate();
      frames = music.frames();
      for (std::vector<float>& m : mix) m.assign(size_t(rate) * 2, 0.0f);
      if (frames < rate) return loudness::Meter::kSilence;
    }
    if (music.rate() != rate) continue;
    for (size_t pair = 0; pair < std::min<size_t>(4, music.pairs()); ++pair) {
      if (!layout.pairs[pair]) continue;
      const double weight = loudness::StemWeightDb(layout.pairs[pair]);
      if (std::isinf(weight)) continue;
      for (size_t place = 0; place < kPlaces; ++place) {
        music.Add(pair, (frames - rate) * (place + 1) / (kPlaces + 1), rate, float(std::pow(10.0, weight / 20.0)), mix[place].data());
      }
    }
  }
  if (!rate) return loudness::Meter::kSilence;
  loudness::Meter meter(rate, 2);
  for (const std::vector<float>& m : mix) meter.Add(m.data(), m.size() / 2);
  return meter.Integrated();
}

WtdeChart MakeWtdeChart(const WtSongConverter& converter, const WtdeSong& song, std::span<const uint8_t> pak,
                        const std::string& id) {
  WtSong wt;
  wt.name = id;
  wt.custom = true;
  wt.key = Lower(song.checksum);
  // Its name inside the pak: song.ini's, else the file's.
  std::string file = Lower(Utf8Of(song.pak.filename()));
  if (Ends(file, kPakEnd)) file = file.substr(1, file.size() - 1 - kPakEnd.size());
  if (!converter.HasSong(pak, wt.key) && converter.HasSong(pak, file)) wt.key = file;
  WtSongPak made = converter.Convert(pak, wt);

  WtdeChart out;
  const auto guitar = Gems(made, "guitar"), bass = Gems(made, "bass"), drums = Gems(made, "drums");
  if (!guitar.empty()) out.parts |= kChartGuitar;
  if (!bass.empty()) out.parts |= kChartBass;
  if (!drums.empty()) out.parts |= kChartDrums;
  out.guitar_rate = Rate(guitar);
  out.bass_rate = Rate(bass);
  out.drums_rate = Rate(drums);
  if (const CustomSection* notes = Of(made, "vocals"); notes && notes->size == 7 && made.counts["vocallyrics"]) {
    out.parts |= kChartVocals;
    double sung = 0;
    const size_t count = notes->data.size() / 7;
    for (size_t i = 0; i < count; ++i) sung += gh::BE16(notes->data, 7 * i + 4);
    out.vocals_rate = sung > 1000 ? double(count) / (sung / 1000.0) : 1.0;
  }
  out.double_kick = made.second_pedal;
  out.last_ms = made.last_ms;
  out.anims = made.anims;
  out.lost_anims = made.lost_anims;
  out.clips = made.clips;
  out.lost_clips = made.lost_clips;
  out.loops = made.loops;
  out.other_loops = made.other_loops;
  out.notes_cut = made.notes_cut;
  out.own_show = made.clips || made.loops || made.other_loops || !made.tracks["lightshow"].empty();
  out.pak = out.own_show ? std::move(made.pak) : WithShow(made, id, song.Info("genre"));
  return out;
}

}  // namespace launcher
