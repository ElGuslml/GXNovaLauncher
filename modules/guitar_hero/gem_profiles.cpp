// The gem colour profiles (gem_profiles.h).

#include "gem_profiles.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iterator>
#include <system_error>

#include "gem_color_file.h"
#include "gh_formats.h"
#include "gh_qb_files.h"
#include "highway.h"
#include "qb_script.h"

namespace launcher {

namespace fs = std::filesystem;
using gem_colors::Color;
using gem_colors::Profile;

namespace {

constexpr size_t kMostFiles = 200;

std::string Utf8(const fs::path& path) {
  const std::u8string s = path.u8string();
  return std::string(reinterpret_cast<const char*>(s.data()), s.size());
}

std::string Lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

ghqb::Bytes ReadFile(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return ghqb::Bytes(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

// A set's color of an element: arrays of {element = <name> color = [r g b a]}.
std::optional<Color> ElementColor(const ghqb::QbGlobals& globals, const char* set, const std::string& element) {
  const std::shared_ptr<qb::Value> array = globals.FirstData(qb::Key(set));
  if (!array) return std::nullopt;
  const uint32_t name = qb::Key(element), kElement = qb::Key("element"), kColor = qb::Key("color");
  for (const std::shared_ptr<qb::Value>& s : array->elems) {
    const qb::Value* color = nullptr;
    bool found = false;
    for (const qb::Comp& c : s->comps) {
      if (c.name == kElement) found = c.v && c.v->word == name;
      if (c.name == kColor) color = c.v.get();
    }
    if (!found) continue;
    if (!color || color->elems.size() != 4) return std::nullopt;
    float v[4];
    for (size_t i = 0; i < 4; ++i) std::memcpy(&v[i], &color->elems[i]->word, 4);
    return Color{v[0], v[1], v[2], v[3]};
  }
  return std::nullopt;
}

}  // namespace

void GemProfiles::Update(const fs::path& folder, const fs::path& scripts) {
  const auto now = std::chrono::steady_clock::now();
  if (!sets_started_ && !scripts.empty()) {
    sets_started_ = true;
    sets_job_ = std::async(std::launch::async, [scripts]() -> Sets {
      Sets sets;
      try {
        fs::path pak = scripts, pab = scripts;
        pak += L".pak.xen";
        pab += L".pab.xen";
        const ghqb::QbGlobals globals = ghqb::ReadQbPab(gh::Inflate(ReadFile(pak)), gh::Inflate(ReadFile(pab)));
        for (const gem_colors::PresetSet& set : gem_colors::kPresets) {
          std::optional<Profile> p = gem_colors::Preset(set, [&](const char* from, const std::string& element) {
            return ElementColor(globals, from, element);
          });
          if (p) sets.emplace_back("<" + std::string(set.id) + ">", *p);
        }
      } catch (const std::exception&) {
        sets.clear();  // files that are not these: no sets
      }
      return sets;
    });
  }
  bool changed = false;
  if (sets_job_.valid() && sets_job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    sets_ = sets_job_.get();
    changed = true;
  }
  if (folder != folder_) {
    folder_ = folder;
    read_ = false;
  }
  if (!read_ || now - looked_ >= std::chrono::seconds(1)) {
    looked_ = now;
    // Its files' names, sizes and times: a profile copied in or edited elsewhere.
    uint64_t seen = 1469598103934665603ull;
    const auto mix = [&seen](uint64_t v) { seen = (seen ^ v) * 1099511628211ull; };
    std::error_code ec;
    for (fs::directory_iterator it(folder_, ec), end; !ec && it != end; it.increment(ec)) {
      if (Lower(Utf8(it->path().extension())) != ".toml") continue;
      std::error_code file_ec;
      mix(fs::hash_value(it->path()));
      mix(uint64_t(it->file_size(file_ec)));
      mix(uint64_t(it->last_write_time(file_ec).time_since_epoch().count()));
    }
    if (!read_ || seen != seen_) {
      seen_ = seen;
      read_ = true;
      ReadFolder();
      changed = true;
    }
  }
  if (changed || list_.empty()) MakeList();
}

void GemProfiles::ReadFolder() {
  own_.clear();
  std::error_code ec;
  for (fs::directory_iterator it(folder_, ec), end; !ec && it != end && own_.size() < kMostFiles; it.increment(ec)) {
    if (Lower(Utf8(it->path().extension())) != ".toml") continue;
    std::optional<Profile> profile = gem_colors::Read(it->path());
    if (!profile) continue;
    if (profile->name.empty()) profile->name = Utf8(it->path().stem());
    own_.push_back({Kind::kOwn, Utf8(it->path().filename()), std::move(*profile)});
  }
}

void GemProfiles::MakeList() {
  std::sort(own_.begin(), own_.end(), [](const Entry& a, const Entry& b) {
    const std::string x = Lower(a.profile.name), y = Lower(b.profile.name);
    return x != y ? x < y : a.value < b.value;
  });
  list_.clear();
  list_.push_back({Kind::kGame, "", Profile{}});
  list_.insert(list_.end(), own_.begin(), own_.end());
  for (const auto& [value, profile] : sets_) list_.push_back({Kind::kPreset, value, profile});
  ++serial_;
}

const GemProfiles::Entry* GemProfiles::Find(std::string_view value) const {
  for (const Entry& e : list_) {
    if (e.value == value) return &e;
  }
  return nullptr;
}

const gem_colors::Colors& GemProfiles::ColorsOf(std::string_view value) {
  if (colors_serial_ != serial_ || colors_of_ != value) {
    const Entry* e = Find(value);
    colors_ = gem_colors::Resolve(e ? e->profile : Profile{});
    colors_serial_ = serial_;
    colors_of_ = value;
  }
  return colors_;
}

fs::path GemProfiles::PathOf(std::string_view value) const { return folder_ / highway::PathFromUtf8(std::string(value)); }

std::string GemProfiles::FreeFile(const std::string& name, std::string_view mine) const {
  std::string stem;
  for (const char c : name) {
    if (static_cast<unsigned char>(c) >= 0x20 && !std::strchr("<>:\"/\\|?*", c)) stem += c;
  }
  while (!stem.empty() && (stem.back() == '.' || stem.back() == ' ')) stem.pop_back();
  while (!stem.empty() && (stem.front() == '.' || stem.front() == ' ')) stem.erase(stem.begin());
  // The names Windows keeps for its devices.
  const std::string lower = Lower(stem);
  const bool device = lower == "con" || lower == "prn" || lower == "aux" || lower == "nul" ||
                      (lower.size() == 4 && (lower.rfind("com", 0) == 0 || lower.rfind("lpt", 0) == 0) &&
                       std::isdigit(static_cast<unsigned char>(lower[3])));
  if (stem.empty() || device) stem = "Profile" + (stem.empty() ? std::string() : " " + stem);
  for (int n = 1; n < 1000; ++n) {
    const std::string file = stem + (n > 1 ? " " + std::to_string(n) : std::string()) + ".toml";
    if (!mine.empty() && Lower(file) == Lower(mine)) return file;
    std::error_code ec;
    if (!fs::exists(PathOf(file), ec)) return file;
  }
  return {};
}

bool GemProfiles::Write(std::string_view value, const Profile& profile) {
  // Written beside it first: a file cut short would lose the profile.
  std::error_code ec;
  fs::create_directories(folder_, ec);
  const fs::path path = PathOf(value);
  fs::path part = path;
  part += L".part";
  {
    std::ofstream file(part, std::ios::binary | std::ios::trunc);
    file << gem_colors::Text(profile);
    file.close();
    if (!file) {
      fs::remove(part, ec);
      return false;
    }
  }
  fs::rename(part, path, ec);
  if (ec) {
    std::error_code ignored;
    fs::remove(part, ignored);
    return false;
  }
  return true;
}

bool GemProfiles::NameTaken(const std::string& name, std::string_view mine) const {
  return std::any_of(own_.begin(), own_.end(), [&](const Entry& e) { return e.value != mine && Lower(e.profile.name) == Lower(name); });
}

std::string GemProfiles::FreeName(const std::string& name) const {
  std::string free = name;
  for (int n = 2; NameTaken(free); ++n) free = name + " " + std::to_string(n);
  return free;
}

std::string GemProfiles::Add(Profile profile) {
  profile.name = FreeName(profile.name);
  const std::string file = FreeFile(profile.name);
  if (file.empty() || !Write(file, profile)) return {};
  own_.push_back({Kind::kOwn, file, std::move(profile)});
  MakeList();
  return file;
}

std::string GemProfiles::Save(std::string_view value, const Profile& profile) {
  const Entry* e = Find(value);
  if (!e || e->kind != Kind::kOwn) return {};
  const std::string before(value), file = FreeFile(profile.name, before);
  if (file.empty() || !Write(before, profile)) return {};
  std::string now = before;
  if (file != before) {
    // The file keeps its name when it cannot take the new one: the profile is saved all the same.
    std::error_code ec;
    fs::rename(PathOf(before), PathOf(file), ec);
    if (!ec) now = file;
  }
  for (Entry& own : own_) {
    if (own.value == before) own = {Kind::kOwn, now, profile};
  }
  MakeList();
  return now;
}

bool GemProfiles::Remove(std::string_view value) {
  const std::string file(value);
  std::error_code ec;
  if (!fs::remove(PathOf(file), ec) || ec) return false;
  std::erase_if(own_, [&](const Entry& e) { return e.value == file; });
  MakeList();
  return true;
}

}  // namespace launcher
