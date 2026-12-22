// Reading and writing the options file's values (settings.cpp; a module's options, module.h).

#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "settings.h"

namespace launcher {

// A key's value as text ("" when the file lacks it), a number, a boolean.
std::string GetString(const Config& c, const std::string& key);
int GetInt(const Config& c, const std::string& key, int fallback);
double GetDouble(const Config& c, const std::string& key, double fallback);
bool GetBool(const Config& c, const std::string& key, bool fallback);
// A TOML basic string with its escapes, for a text that can need them (a recording device's name); and its writing.
std::string GetEscapedString(const Config& c, const std::string& key);
std::string Escaped(std::string_view s);
// A list in one string, its items separated by `separator` (none empty); and written with '|'.
std::vector<std::string> SplitList(std::string_view s, char separator);
std::string JoinList(const std::vector<std::string>& items);

}  // namespace launcher
