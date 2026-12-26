// The launcher's embedded files (resources.cpp in this folder).

#pragma once

#include <string_view>

namespace ui {

std::string_view EmbeddedFile(int id);  // empty when there is none

}  // namespace ui
