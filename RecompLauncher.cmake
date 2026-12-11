# The launcher's executable for a game: include() this file, then call recomp_launcher_add().
#
#   recomp_launcher_add(<target>
#       OUTPUT_NAME <name>              the executable's name, without .exe ("Kameo Launcher")
#       GAME_DIR <dir>                  the game's own launcher files: game.h, game.cpp, palette.h, art/
#       RC <file>                       the game's resource script: the icon, the file properties, and the fonts and
#                                       art as "fonts/..." and "art/..." (found in this folder and GAME_DIR)
#       SDK_DIR <dir>                   the ReXGlue SDK tree: SDL3, Dear ImGui, toml++ and stb (its targets imgui and
#                                       SDL3::SDL3 must exist)
#       [INCLUDE_DIRS <dir>...]         more include directories (the game's src/ for project.h, res/ for version.h)
#       [DEFAULT_GAME_ROOT <dir>])      a development build's game files: the launcher then skips the first run
#
#   recomp_launcher_add_profiles(<game target> SDK_DIR <dir>)
#       the game executable reads which profile it runs with (profile_store.h's ForGame): the store's code compiled
#       into it, without the launcher's UI
#
# Windows only: SDL3 and Dear ImGui linked statically, drawn with Direct3D 11, nanosvg for the icons and art.

set(RECOMP_LAUNCHER_DIR "${CMAKE_CURRENT_LIST_DIR}")

# audio_file.h (Ogg Vorbis, Opus, MP3, WAV), for the launcher and for a game that plays the player's own songs: the target
# recomp_launcher_audio.
function(recomp_launcher_audio)
  if(TARGET recomp_launcher_audio)
    return()
  endif()
  set(dir "${RECOMP_LAUNCHER_DIR}")
  file(GLOB opus CONFIGURE_DEPENDS "${dir}/thirdparty/opus/src/*.c" "${dir}/thirdparty/opus/celt/*.c"
      "${dir}/thirdparty/opus/silk/*.c")
  add_library(recomp_launcher_opus STATIC ${opus})
  target_compile_definitions(recomp_launcher_opus PRIVATE OPUS_BUILD USE_ALLOCA HAVE_LRINTF HAVE_LRINT)
  target_include_directories(recomp_launcher_opus PUBLIC "${dir}/thirdparty/opus/include")
  target_include_directories(recomp_launcher_opus PRIVATE "${dir}/thirdparty/opus/celt" "${dir}/thirdparty/opus/silk")
  target_compile_options(recomp_launcher_opus PRIVATE -w)
  add_library(recomp_launcher_audio STATIC "${dir}/audio_file.cpp" "${dir}/vorbis.cpp")
  target_compile_definitions(recomp_launcher_audio PRIVATE UNICODE _UNICODE NOMINMAX)
  target_include_directories(recomp_launcher_audio PUBLIC "${dir}")
  target_link_libraries(recomp_launcher_audio PRIVATE recomp_launcher_opus)
endfunction()

function(recomp_launcher_add target)
  cmake_parse_arguments(ARG "" "OUTPUT_NAME;GAME_DIR;RC;SDK_DIR;DEFAULT_GAME_ROOT" "INCLUDE_DIRS" ${ARGN})
  foreach(required OUTPUT_NAME GAME_DIR RC SDK_DIR)
    if(NOT ARG_${required})
      message(FATAL_ERROR "recomp_launcher_add(${target}): ${required} is missing")
    endif()
  endforeach()
  set(dir "${RECOMP_LAUNCHER_DIR}")

  add_executable(${target} WIN32
      "${dir}/main.cpp"
      "${dir}/launcher_log.cpp"
      "${dir}/app.cpp"
      "${dir}/shell.cpp"
      "${dir}/settings.cpp"
      "${dir}/texts.cpp"
      "${dir}/page_play.cpp"
      "${dir}/page_settings.cpp"
      "${dir}/page_controls.cpp"
      "${dir}/controllers.cpp"
      "${dir}/page_keyboard.cpp"
      "${dir}/page_microphone.cpp"
      "${dir}/page_updates.cpp"
      "${dir}/page_highway.cpp"
      "${dir}/highway.cpp"
      "${dir}/page_achievements.cpp"
      "${dir}/page_install.cpp"
      "${dir}/page_dlc.cpp"
      "${dir}/page_dlc_install.cpp"
      "${dir}/dlc.cpp"
      "${dir}/page_mod_packs.cpp"
      "${dir}/mod_packs.cpp"
      "${dir}/page_characters.cpp"
      "${dir}/page_custom.cpp"
      "${dir}/page_custom_songs.cpp"
      "${dir}/clonehero_import.cpp"
      "${dir}/rockband_import.cpp"
      "${dir}/sng_file.cpp"
      "${dir}/character_preview.cpp"
      "${dir}/page_import.cpp"
      "${dir}/character_import.cpp"
      "${dir}/gh_formats.cpp"
      "${dir}/gh_models.cpp"
      "${dir}/hair_cloth.cpp"
      "${dir}/highway_import.cpp"
      "${dir}/gh_qb_files.cpp"
      "${dir}/lip_sync.cpp"
      "${dir}/song_import.cpp"
      "${dir}/stage_show.cpp"
      "${dir}/venue_import.cpp"
      "${dir}/venue_wt_anims.cpp"
      "${dir}/venue_wt_models.cpp"
      "${dir}/wtde_skin.cpp"
      "${dir}/xenos_tex.cpp"
      "${dir}/thirdparty/meshoptimizer/simplifier.cpp"
      "${dir}/thirdparty/meshoptimizer/allocator.cpp"
      "${dir}/qb_script.cpp"
      "${dir}/page_pipelines.cpp"
      "${dir}/pipelines.cpp"
      "${dir}/iso.cpp"
      "${dir}/install.cpp"
      "${dir}/achievements.cpp"
      "${dir}/net.cpp"
      "${dir}/updater.cpp"
      "${dir}/zip.cpp"
      "${dir}/profile_store.cpp"
      "${dir}/page_profile.cpp"
      "${dir}/page_profiles.cpp"
      "${dir}/page_profile_summary.cpp"
      "${dir}/page_profile_game.cpp"
      "${dir}/page_profile_edit.cpp"
      "${dir}/profile_view.cpp"
      "${dir}/picture.cpp"
      "${dir}/ui/gfx.cpp"
      "${dir}/ui/ui.cpp"
      "${ARG_GAME_DIR}/game.cpp"
      "${ARG_SDK_DIR}/thirdparty/imgui/backends/imgui_impl_sdl3.cpp"
      "${ARG_SDK_DIR}/thirdparty/imgui/backends/imgui_impl_dx11.cpp"
      "${ARG_RC}")
  set_target_properties(${target} PROPERTIES OUTPUT_NAME "${ARG_OUTPUT_NAME}")
  target_compile_definitions(${target} PRIVATE UNICODE _UNICODE NOMINMAX IMGUI_DEFINE_MATH_OPERATORS)
  if(ARG_DEFAULT_GAME_ROOT)
    target_compile_definitions(${target} PRIVATE LAUNCHER_DEFAULT_GAME_ROOT="${ARG_DEFAULT_GAME_ROOT}")
  endif()
  # The game's folder first: its game.h and palette.h are what the common code includes.
  target_include_directories(${target} PRIVATE "${ARG_GAME_DIR}" "${dir}" ${ARG_INCLUDE_DIRS} "${dir}/thirdparty/nanosvg"
      "${dir}/thirdparty/stb" "${dir}/thirdparty/meshoptimizer" "${ARG_SDK_DIR}/thirdparty/imgui/backends" "${ARG_SDK_DIR}/thirdparty/tomlplusplus"
      "${ARG_SDK_DIR}/thirdparty/inja/third_party/include" "${ARG_SDK_DIR}/thirdparty/stb")
  # Dear ImGui: the SDK's imgui target where it has one (before 0.13); SDK 0.13 builds it into its rexbase library for
  # the game, so the launcher compiles its sources itself, with ImGui's default configuration.
  if(TARGET imgui)
    target_link_libraries(${target} PRIVATE imgui)
  else()
    target_sources(${target} PRIVATE "${ARG_SDK_DIR}/thirdparty/imgui/imgui.cpp"
        "${ARG_SDK_DIR}/thirdparty/imgui/imgui_draw.cpp" "${ARG_SDK_DIR}/thirdparty/imgui/imgui_tables.cpp"
        "${ARG_SDK_DIR}/thirdparty/imgui/imgui_widgets.cpp")
    target_include_directories(${target} PRIVATE "${ARG_SDK_DIR}/thirdparty/imgui")
  endif()
  recomp_launcher_audio()
  target_link_libraries(${target} PRIVATE recomp_launcher_audio)
  # SDL3: static before SDK 0.13, its DLL with 0.13 (SDL3.dll, beside the game's executable already).
  target_link_libraries(${target} PRIVATE SDL3::SDL3 d3d11 dxgi d3dcompiler shcore windowscodecs ole32 winhttp
      bcrypt shell32 secur32 iphlpapi ws2_32 normaliz)
  # Xbox One guitars' tilt through GameInput, as the SDK's SDL driver reads it (an SDK with its GameInput header and
  # reader, the ghmetal line's change 110: src/input/sdl before SDK 0.13, src/hid/sdl3 with it; without them the
  # Controls page reads those guitars as SDL gives them).
  foreach(reader_dir "src/hid/sdl3" "src/input/sdl")
    set(gameinput_reader "${ARG_SDK_DIR}/${reader_dir}/gameinput_instruments.cpp")
    if(EXISTS "${gameinput_reader}" AND EXISTS "${ARG_SDK_DIR}/thirdparty/gameinput/include/GameInput.h")
      target_sources(${target} PRIVATE "${gameinput_reader}")
      target_include_directories(${target} PRIVATE "${ARG_SDK_DIR}/${reader_dir}"
          "${ARG_SDK_DIR}/thirdparty/gameinput/include")
      target_compile_definitions(${target} PRIVATE LAUNCHER_HAS_GAMEINPUT=1)
      if(reader_dir STREQUAL "src/hid/sdl3")
        target_compile_definitions(${target} PRIVATE LAUNCHER_GAMEINPUT_IN_HID=1)
      endif()
      break()
    endif()
  endforeach()

  # The resource compiler gets the same include directories, where it also looks for the files a resource names: the
  # script finds "fonts/..." here and "art/..." in the game's folder. A change to any of them rebuilds the resources.
  file(GLOB resources CONFIGURE_DEPENDS "${dir}/fonts/*.ttf" "${ARG_GAME_DIR}/art/*.svg" "${dir}/launcher_version.h")
  set_source_files_properties("${ARG_RC}" PROPERTIES OBJECT_DEPENDS "${resources}")
endfunction()

function(recomp_launcher_add_profiles target)
  cmake_parse_arguments(ARG "" "SDK_DIR" "" ${ARGN})
  if(NOT ARG_SDK_DIR)
    message(FATAL_ERROR "recomp_launcher_add_profiles(${target}): SDK_DIR is missing")
  endif()
  target_sources(${target} PRIVATE "${RECOMP_LAUNCHER_DIR}/profile_store.cpp")
  target_include_directories(${target} PRIVATE "${RECOMP_LAUNCHER_DIR}" "${ARG_SDK_DIR}/thirdparty/tomlplusplus")
  target_link_libraries(${target} PRIVATE shell32 ole32)
endfunction()
