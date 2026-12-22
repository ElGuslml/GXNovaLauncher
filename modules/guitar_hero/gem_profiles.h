// The gem colour profiles of Customize > Highway > Note colors (page_gem_colors.cpp): the game's own colours, the
// player's profiles (a file each, gem_color_file.h, in the game's user data folder) and the sets of the game's disc,
// read from the installed game's scripts.

#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gem_color_profile.h"

namespace launcher {

class GemProfiles {
 public:
  enum class Kind { kGame, kOwn, kPreset };
  struct Entry {
    Kind kind = Kind::kOwn;
    std::string value;  // the option's: "", the file's name (UTF-8) or "<pink>"
    gem_colors::Profile profile;
  };

  GemProfiles() = default;
  GemProfiles(const GemProfiles&) = delete;
  GemProfiles& operator=(const GemProfiles&) = delete;

  // The folder looked at again when its files changed, at most once a second.
  // `scripts`: the game's scripts without their extensions (game::HighwayScene), read once, on a thread.
  void Update(const std::filesystem::path& folder, const std::filesystem::path& scripts);
  // The game's, the player's by their names, and the disc's once they are read.
  const std::vector<Entry>& List() const { return list_; }
  const Entry* Find(std::string_view value) const;
  bool ReadingSets() const { return sets_job_.valid(); }
  // The colours of an option's value; the game's for one that is not there.
  const gem_colors::Colors& ColorsOf(std::string_view value);

  // A new profile, its name made different from the others'; its value, or "" when it could not be written.
  std::string Add(gem_colors::Profile profile);
  // Whether a profile of the player's other than `mine` (its value) has that name, capitals aside.
  bool NameTaken(const std::string& name, std::string_view mine = {}) const;
  // A name none of them has: `name`, or with a number after it.
  std::string FreeName(const std::string& name) const;
  // One of the player's written over, its file named as the profile; its new value, or "" when it could not be done.
  std::string Save(std::string_view value, const gem_colors::Profile& profile);
  bool Remove(std::string_view value);

 private:
  using Sets = std::vector<std::pair<std::string, gem_colors::Profile>>;
  void ReadFolder();
  void MakeList();
  std::filesystem::path PathOf(std::string_view value) const;
  // A file name for a profile's name that no other file has (`mine`: the one it may take, its own).
  std::string FreeFile(const std::string& name, std::string_view mine = {}) const;
  bool Write(std::string_view value, const gem_colors::Profile& profile);

  std::filesystem::path folder_;
  uint64_t seen_ = 0;  // what the folder had when it was read
  bool read_ = false;
  std::chrono::steady_clock::time_point looked_{};
  std::vector<Entry> own_;
  Sets sets_;
  bool sets_started_ = false;
  std::future<Sets> sets_job_;
  std::vector<Entry> list_;

  int serial_ = 0;  // one more at each change of the list or of a profile
  int colors_serial_ = -1;
  std::string colors_of_;
  gem_colors::Colors colors_;
};

}  // namespace launcher
