// The profiles' built-in avatars and colors (the profiles mockup's): each avatar an SVG body in a 64x64 box, drawn
// in a circle; the key is what profile.toml keeps.

#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace launcher::profiles {

struct Avatar {
  const char* key;
  const char* body;  // SVG elements in a viewBox of 0 0 64 64
};

inline constexpr std::array<Avatar, 5> kAvatars{{
    {"fox",
     "<path d='M12 14l12 10h16l12-10-4 22-16 16-16-16z' fill='#F2883A'/><path d='M20 38l12 14 12-14-12 2z' fill='#FFF4E6'/>"
     "<circle cx='25' cy='33' r='3' fill='#1A1210'/><circle cx='39' cy='33' r='3' fill='#1A1210'/>"
     "<path d='M30 46h4l-2 3z' fill='#1A1210'/>"},
    {"owl",
     "<path d='M18 14l8 10M46 14l-8 10' fill='none' stroke='#8C5A3C' stroke-width='6' stroke-linecap='round'/>"
     "<ellipse cx='32' cy='37' rx='18' ry='19' fill='#8C5A3C'/><circle cx='25' cy='33' r='7' fill='#FFF4E6'/>"
     "<circle cx='39' cy='33' r='7' fill='#FFF4E6'/><circle cx='25' cy='33' r='3' fill='#1A1210'/>"
     "<circle cx='39' cy='33' r='3' fill='#1A1210'/><path d='M30 40h4l-2 4z' fill='#F2C230'/>"},
    {"robot",
     "<line x1='32' y1='11' x2='32' y2='20' stroke='#9AA6B2' stroke-width='3'/><circle cx='32' cy='10' r='3' fill='#F26B3A'/>"
     "<rect x='14' y='20' width='36' height='30' rx='8' fill='#9AA6B2'/><circle cx='25' cy='34' r='5' fill='#3FE0F0'/>"
     "<circle cx='39' cy='34' r='5' fill='#3FE0F0'/><rect x='24' y='42' width='16' height='3' rx='1.5' fill='#1A1210'/>"},
    {"cat",
     "<path d='M14 14l10 11h16l10-11v26c0 9-8 14-18 14S14 49 14 40z' fill='#5A5A64'/>"
     "<ellipse cx='25' cy='35' rx='3' ry='4' fill='#7BD88F'/><ellipse cx='39' cy='35' rx='3' ry='4' fill='#7BD88F'/>"
     "<path d='M30 42h4l-2 3z' fill='#E66BA8'/>"},
    {"skull",
     "<path d='M32 10c-11 0-19 8-19 18 0 6 3 10 6 12v6c0 2 1 3 3 3h3v-4h3v4h8v-4h3v4h3c2 0 3-1 3-3v-6c3-2 6-6 6-12 0-10-8-"
     "18-19-18z' fill='#EDE6DA'/><circle cx='25' cy='29' r='5' fill='#1A1210'/><circle cx='39' cy='29' r='5' fill='#1A1210'/>"
     "<path d='M32 34l-3 6h6z' fill='#1A1210'/>"},
}};
// The disc behind an avatar.
inline constexpr uint32_t kAvatarDisc = 0x1E1614;

// A photo's place when its file is missing.
inline constexpr const char* kPhotoPlaceholder =
    "<circle cx='32' cy='26' r='11' fill='#9AA3B2'/><path d='M12 60 Q13 41 32 41 Q51 41 52 60 Z' fill='#9AA3B2'/>";
inline constexpr std::string_view kPhoto = "photo";

// The avatar's ring: orange, gold, green, sky, violet, pink (a profile keeps the index).
inline constexpr std::array<uint32_t, 6> kColors{0xF26B3A, 0xF2C230, 0x5BD69B, 0x5AA0F2, 0x9A7CF2, 0xE66BA8};

inline const Avatar* FindAvatar(std::string_view key) {
  for (const Avatar& avatar : kAvatars) {
    if (key == avatar.key) {
      return &avatar;
    }
  }
  return nullptr;
}

}  // namespace launcher::profiles
