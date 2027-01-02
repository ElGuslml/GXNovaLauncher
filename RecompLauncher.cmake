# The launcher for a game: include() this file, then call recomp_launcher_add(). It makes gxnova.dll, the launcher, and
# <target>, a small program that opens it; IN_GAME puts it in the game's own program as well (gxnova.h).
#
#   recomp_launcher_add(<target>
#       OUTPUT_NAME <name>              the executable's name, without .exe ("Kameo Launcher")
#       GAME_DIR <dir>                  the game's own launcher files: game.h, game.cpp, palette.h, art/
#       RC <file>                       the game's resource script: the icon, the file properties, and the fonts and
#                                       art as "fonts/..." and "art/..." (found in this folder and GAME_DIR)
#       SDK_DIR <dir>                   the ReXGlue SDK tree: SDL3, Dear ImGui, toml++ and stb (its targets imgui and
#                                       SDL3::SDL3 must exist)
#       [INCLUDE_DIRS <dir>...]         more include directories (the game's src/ for project.h, res/ for version.h)
#       [DEFAULT_GAME_ROOT <dir>]       a development build's game files: the launcher then skips the first run
#       [IN_GAME <game target>]         the launcher inside the game's executable, which calls gxnova::OpenLauncher first
#       [MODULES <module>...])          what the launcher has beyond the common pages (module.h): guitar_hero, or none
#
#   recomp_launcher_add_profiles(<game target> SDK_DIR <dir>)
#       the game executable reads which profile it runs with (profile_store.h's ForGame): the store's code compiled
#       into it, without the launcher's UI
#
# On Windows drawn with Direct3D 11. On POSIX systems <target> is the launcher itself, one program without gxnova.dll,
# drawn with SDL's GPU API (src/posix, whose windows.h has the part of Win32 the shared code uses); RC and IN_GAME are
# not used there, and it needs libcurl. SDL3 and Dear ImGui come from the SDK tree, nanosvg draws the icons and art.

set(RECOMP_LAUNCHER_DIR "${CMAKE_CURRENT_LIST_DIR}")

# include/ has what a game includes (game_types.h, gxnova.h, ...); src/ is the launcher's own. The root stays in the list
# for what is named from it: "fonts/..." in a game's resource script and "thirdparty/..." in the sources.
set(RECOMP_LAUNCHER_INCLUDE_DIRS "${RECOMP_LAUNCHER_DIR}/include" "${RECOMP_LAUNCHER_DIR}/src/core"
    "${RECOMP_LAUNCHER_DIR}/src/pages" "${RECOMP_LAUNCHER_DIR}/src/services" "${RECOMP_LAUNCHER_DIR}/src"
    "${RECOMP_LAUNCHER_DIR}")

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
  add_library(recomp_launcher_audio STATIC "${dir}/modules/guitar_hero/audio_file.cpp"
      "${dir}/modules/guitar_hero/vorbis.cpp" "${dir}/modules/guitar_hero/loudness.cpp")
  target_compile_definitions(recomp_launcher_audio PRIVATE UNICODE _UNICODE NOMINMAX)
  target_include_directories(recomp_launcher_audio PUBLIC "${dir}/modules/guitar_hero" PRIVATE "${dir}")
  target_link_libraries(recomp_launcher_audio PRIVATE recomp_launcher_opus)
endfunction()

# gh_import: DLC > Import from the command line (tools/gh_import.cpp), for the systems without the launcher's window.
function(recomp_launcher_add_import_tool target)
  cmake_parse_arguments(ARG "" "SDK_DIR" "INCLUDE_DIRS" ${ARGN})
  set(dir "${RECOMP_LAUNCHER_DIR}")
  set(module "${dir}/modules/guitar_hero")
  add_executable(${target}
      "${dir}/tools/gh_import.cpp"
      "${dir}/src/services/dlc.cpp"
      "${dir}/src/services/iso.cpp"
      "${module}/character_import.cpp"
      "${module}/dlc_index.cpp"
      "${module}/gh_formats.cpp"
      "${module}/gh_models.cpp"
      "${module}/gh_qb_files.cpp"
      "${module}/hair_cloth.cpp"
      "${module}/hair_find.cpp"
      "${module}/highway_import.cpp"
      "${module}/import_versions.cpp"
      "${module}/qb_script.cpp"
      "${module}/setlists.cpp"
      "${module}/ska_v0.cpp"
      "${module}/song_import.cpp"
      "${module}/venue_import.cpp"
      "${module}/venue_wt_anims.cpp"
      "${module}/venue_wt_models.cpp"
      "${module}/wtde_skin.cpp"
      "${module}/xenos_tex.cpp"
      "${dir}/thirdparty/meshoptimizer/simplifier.cpp"
      "${dir}/thirdparty/meshoptimizer/allocator.cpp")
  target_compile_features(${target} PRIVATE cxx_std_23)
  target_include_directories(${target} PRIVATE "${module}" ${RECOMP_LAUNCHER_INCLUDE_DIRS}
      "${dir}/thirdparty/meshoptimizer" "${dir}/thirdparty/stb" "${ARG_SDK_DIR}/thirdparty/stb" ${ARG_INCLUDE_DIRS})
  recomp_launcher_audio()
  target_link_libraries(${target} PRIVATE recomp_launcher_audio)
endfunction()

# On POSIX systems: a file of src/posix in place of one that is Windows' (Direct3D, WIC).
function(recomp_launcher_replace_source target source with)
  get_target_property(sources ${target} SOURCES)
  list(TRANSFORM sources REPLACE "^${source}$" "${with}")
  set_target_properties(${target} PROPERTIES SOURCES "${sources}")
endfunction()

# The Guitar Hero module (modules/guitar_hero/): the note highway's preview and pictures, the imports from other Guitar Hero
# games, the Custom tab.
function(recomp_launcher_add_guitar_hero target)
  set(dir "${RECOMP_LAUNCHER_DIR}")
  set(module "${dir}/modules/guitar_hero")
  target_sources(${target} PRIVATE
      "${module}/guitar_hero.cpp"
      "${module}/gh_options.cpp"
      "${module}/gh_texts.cpp"
      "${module}/page_highway.cpp"
      "${module}/page_gem_colors.cpp"
      "${module}/gem_profiles.cpp"
      "${module}/highway.cpp"
      "${module}/highway_scene.cpp"
      "${module}/highway_render.cpp"
      "${module}/page_characters.cpp"
      "${module}/page_custom.cpp"
      "${module}/page_custom_songs.cpp"
      "${module}/page_song_generation.cpp"
      "${module}/page_rescan.cpp"
      "${module}/page_dlc_charts.cpp"
      "${module}/page_import_notice.cpp"
      "${module}/page_custom_board.cpp"
      "${module}/page_custom_songs_board.cpp"
      "${module}/clonehero_import.cpp"
      "${module}/playlists.cpp"
      "${module}/dlc_charts.cpp"
      "${module}/dlc_index.cpp"
      "${module}/setlists.cpp"
      "${module}/page_setlists_board.cpp"
      "${module}/rockband_import.cpp"
      "${module}/rb_face.cpp"
      "${module}/backing_voices.cpp"
      "${module}/rb_performance.cpp"
      "${module}/sng_file.cpp"
      "${module}/character_preview.cpp"
      "${module}/page_import.cpp"
      "${module}/page_import_board.cpp"
      "${module}/character_import.cpp"
      "${module}/gh_formats.cpp"
      "${module}/gh_models.cpp"
      "${module}/hair_cloth.cpp"
      "${module}/hair_find.cpp"
      "${module}/highway_import.cpp"
      "${module}/import_versions.cpp"
      "${module}/gh_qb_files.cpp"
      "${module}/drum_ai.cpp"
      "${module}/drum_classify.cpp"
      "${module}/drum_hits.cpp"
      "${module}/lip_sync.cpp"
      "${module}/song_import.cpp"
      "${module}/wtde_song.cpp"
      "${module}/stage_show.cpp"
      "${module}/venue_import.cpp"
      "${module}/vocal_chart.cpp"
      "${module}/venue_wt_anims.cpp"
      "${module}/ska_v0.cpp"
      "${module}/venue_wt_models.cpp"
      "${module}/wtde_skin.cpp"
      "${module}/xenos_tex.cpp"
      "${module}/qb_script.cpp"
      "${dir}/thirdparty/meshoptimizer/simplifier.cpp"
      "${dir}/thirdparty/meshoptimizer/allocator.cpp")
  target_include_directories(${target} PRIVATE "${module}" "${dir}/thirdparty/meshoptimizer"
      "${dir}/thirdparty/onnxruntime")
  recomp_launcher_audio()
  target_link_libraries(${target} PRIVATE recomp_launcher_audio)
  if(NOT WIN32)
    recomp_launcher_replace_source(${target} "${module}/drum_ai.cpp" "${dir}/src/posix/drum_ai.cpp")
    return()
  endif()
  target_link_libraries(${target} PRIVATE dxgi)

  set(RECOMP_LAUNCHER_DRUM_AI_DIR "" CACHE PATH "Directory containing the optional drum AI redistributables")
  if(RECOMP_LAUNCHER_DRUM_AI_DIR)
    set(drum_ai_files)
    foreach(file onnxruntime.dll DirectML.dll drums.fp16.onnx)
      set(source "${RECOMP_LAUNCHER_DRUM_AI_DIR}/${file}")
      if(NOT EXISTS "${source}")
        message(FATAL_ERROR "Missing drum AI asset: ${source}")
      endif()
      list(APPEND drum_ai_files "${source}")
    endforeach()
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${drum_ai_files}")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${drum_ai_files} "$<TARGET_FILE_DIR:${target}>"
        VERBATIM)
  endif()
endfunction()

function(recomp_launcher_add target)
  cmake_parse_arguments(ARG "" "OUTPUT_NAME;GAME_DIR;RC;SDK_DIR;DEFAULT_GAME_ROOT;IN_GAME" "INCLUDE_DIRS;MODULES" ${ARGN})
  foreach(required OUTPUT_NAME GAME_DIR RC SDK_DIR)
    if(NOT ARG_${required})
      message(FATAL_ERROR "recomp_launcher_add(${target}): ${required} is missing")
    endif()
  endforeach()
  set(dir "${RECOMP_LAUNCHER_DIR}")

  # The launcher: gxnova.dll (gxnova.h).
  if(WIN32)
    set(dll ${target}_dll)
    add_library(${dll} SHARED)
  else()
    set(dll ${target})
    add_executable(${dll})
  endif()
  target_sources(${dll} PRIVATE
      "${dir}/src/core/main.cpp"
      "${dir}/src/core/launcher_log.cpp"
      "${dir}/src/core/app.cpp"
      "${dir}/src/core/shell.cpp"
      "${dir}/src/core/board_shell.cpp"
      "${dir}/src/core/settings.cpp"
      "${dir}/src/core/texts.cpp"
      "${dir}/src/pages/page_home.cpp"
      "${dir}/src/pages/page_settings.cpp"
      "${dir}/src/pages/page_settings_board.cpp"
      "${dir}/src/pages/page_background.cpp"
      "${dir}/src/pages/page_controls.cpp"
      "${dir}/src/pages/page_controls_board.cpp"
      "${dir}/src/pages/page_midi.cpp"
      "${dir}/src/services/controllers.cpp"
      "${dir}/src/pages/page_keyboard.cpp"
      "${dir}/src/pages/page_microphone.cpp"
      "${dir}/src/pages/page_updates.cpp"
      "${dir}/src/pages/page_achievements.cpp"
      "${dir}/src/pages/page_install.cpp"
      "${dir}/src/pages/page_dlc.cpp"
      "${dir}/src/pages/page_dlc_board.cpp"
      "${dir}/src/pages/page_dlc_install.cpp"
      "${dir}/src/services/dlc.cpp"
      "${dir}/src/pages/page_mod_packs.cpp"
      "${dir}/src/pages/page_mod_packs_board.cpp"
      "${dir}/src/services/mod_packs.cpp"
      "${dir}/src/pages/page_pipelines.cpp"
      "${dir}/src/services/pipelines.cpp"
      "${dir}/src/services/iso.cpp"
      "${dir}/src/services/install.cpp"
      "${dir}/src/services/achievements.cpp"
      "${dir}/src/services/net.cpp"
      "${dir}/src/services/updater.cpp"
      "${dir}/src/services/zip.cpp"
      "${dir}/src/services/profile_store.cpp"
      "${dir}/src/services/save_backups.cpp"
      "${dir}/src/services/data_import.cpp"
      "${dir}/src/services/prepare.cpp"
      "${dir}/src/pages/page_saves.cpp"
      "${dir}/src/pages/page_profile.cpp"
      "${dir}/src/pages/page_profiles.cpp"
      "${dir}/src/pages/page_profile_summary.cpp"
      "${dir}/src/pages/page_profile_game.cpp"
      "${dir}/src/pages/page_profile_edit.cpp"
      "${dir}/src/pages/profile_view.cpp"
      "${dir}/src/services/picture.cpp"
      "${dir}/src/ui/gfx.cpp"
      "${dir}/src/ui/ui.cpp"
      "${dir}/src/ui/board.cpp"
      "${dir}/src/ui/backdrop.cpp"
      "${dir}/src/ui/keyboard.cpp"
      "${ARG_GAME_DIR}/game.cpp"
      "${ARG_SDK_DIR}/thirdparty/imgui/backends/imgui_impl_sdl3.cpp"
)
  if(WIN32)
    target_sources(${dll} PRIVATE "${ARG_SDK_DIR}/thirdparty/imgui/backends/imgui_impl_dx11.cpp" "${ARG_RC}")
    set_target_properties(${dll} PROPERTIES OUTPUT_NAME "gxnova" PREFIX "" DEBUG_POSTFIX "" RELWITHDEBINFO_POSTFIX "")
  else()
    target_sources(${dll} PRIVATE "${ARG_SDK_DIR}/thirdparty/imgui/backends/imgui_impl_sdlgpu3.cpp"
        "${dir}/src/posix/main_posix.cpp" "${dir}/src/posix/resources.cpp" "${dir}/src/posix/win32.cpp")
    recomp_launcher_replace_source(${dll} "${dir}/src/ui/gfx.cpp" "${dir}/src/posix/gfx.cpp")
    recomp_launcher_replace_source(${dll} "${dir}/src/services/picture.cpp" "${dir}/src/posix/picture.cpp")
    set_target_properties(${dll} PROPERTIES OUTPUT_NAME "${ARG_OUTPUT_NAME}")
    target_include_directories(${dll} PRIVATE "${dir}/src/posix")
    target_compile_features(${dll} PRIVATE cxx_std_23)
    target_compile_definitions(${dll} PRIVATE RECOMP_LAUNCHER_POSIX=1 LAUNCHER_FONTS_DIR="${dir}/fonts"
        LAUNCHER_ART_DIR="${ARG_GAME_DIR}/art")
    if(EXISTS "${ARG_GAME_DIR}/art/background.jpg")
      target_compile_definitions(${dll} PRIVATE LAUNCHER_HAS_PICTURE=1)
    endif()
    file(GLOB embedded CONFIGURE_DEPENDS "${dir}/fonts/*.ttf" "${ARG_GAME_DIR}/art/*.svg" "${ARG_GAME_DIR}/art/*.jpg")
    set_source_files_properties("${dir}/src/posix/resources.cpp" PROPERTIES OBJECT_DEPENDS "${embedded}")
  endif()
  # The module (module.h): one at most, its files in a folder of its own.
  if(NOT ARG_MODULES)
    target_sources(${dll} PRIVATE "${dir}/src/core/module_none.cpp")
  elseif(ARG_MODULES STREQUAL "guitar_hero")
    recomp_launcher_add_guitar_hero(${dll})
  else()
    message(FATAL_ERROR "recomp_launcher_add(${target}): MODULES ${ARG_MODULES}: no such module (guitar_hero)")
  endif()
  target_compile_definitions(${dll} PRIVATE UNICODE _UNICODE NOMINMAX IMGUI_DEFINE_MATH_OPERATORS)
  if(ARG_DEFAULT_GAME_ROOT)
    target_compile_definitions(${dll} PRIVATE LAUNCHER_DEFAULT_GAME_ROOT="${ARG_DEFAULT_GAME_ROOT}")
  endif()
  # The game's folder first: its game.h and palette.h are what the common code includes.
  target_include_directories(${dll} PRIVATE "${ARG_GAME_DIR}" ${RECOMP_LAUNCHER_INCLUDE_DIRS} ${ARG_INCLUDE_DIRS}
      "${dir}/thirdparty/nanosvg" "${dir}/thirdparty/stb" "${ARG_SDK_DIR}/thirdparty/imgui/backends" "${ARG_SDK_DIR}/thirdparty/tomlplusplus"
      "${ARG_SDK_DIR}/thirdparty/inja/third_party/include" "${ARG_SDK_DIR}/thirdparty/stb")
  # Dear ImGui: the SDK's imgui target where it has one (before 0.13); SDK 0.13 builds it into its rexbase library for
  # the game, so the launcher compiles its sources itself, with ImGui's default configuration.
  if(TARGET imgui)
    target_link_libraries(${dll} PRIVATE imgui)
  else()
    target_sources(${dll} PRIVATE "${ARG_SDK_DIR}/thirdparty/imgui/imgui.cpp"
        "${ARG_SDK_DIR}/thirdparty/imgui/imgui_draw.cpp" "${ARG_SDK_DIR}/thirdparty/imgui/imgui_tables.cpp"
        "${ARG_SDK_DIR}/thirdparty/imgui/imgui_widgets.cpp")
    target_include_directories(${dll} PRIVATE "${ARG_SDK_DIR}/thirdparty/imgui")
  endif()
  # SDL3: static before SDK 0.13, its DLL with 0.13 (SDL3.dll, beside the game's executable already).
  target_link_libraries(${dll} PRIVATE SDL3::SDL3)
  if(NOT WIN32)
    find_package(CURL REQUIRED)
    target_link_libraries(${dll} PRIVATE CURL::libcurl ${CMAKE_DL_LIBS})
    return()
  endif()
  target_link_libraries(${dll} PRIVATE d3d11 dxgi d3dcompiler shcore windowscodecs ole32 winhttp
      bcrypt shell32 secur32 iphlpapi ws2_32 normaliz)
  # Xbox One guitars' tilt through GameInput, as the SDK's SDL driver reads it (an SDK with its GameInput header and
  # reader, the ghmetal line's change 110: src/input/sdl before SDK 0.13, src/hid/sdl3 with it; without them the
  # Controls page reads those guitars as SDL gives them).
  foreach(reader_dir "src/hid/sdl3" "src/input/sdl")
    set(gameinput_reader "${ARG_SDK_DIR}/${reader_dir}/gameinput_instruments.cpp")
    if(EXISTS "${gameinput_reader}" AND EXISTS "${ARG_SDK_DIR}/thirdparty/gameinput/include/GameInput.h")
      target_sources(${dll} PRIVATE "${gameinput_reader}")
      target_include_directories(${dll} PRIVATE "${ARG_SDK_DIR}/${reader_dir}"
          "${ARG_SDK_DIR}/thirdparty/gameinput/include")
      target_compile_definitions(${dll} PRIVATE LAUNCHER_HAS_GAMEINPUT=1)
      if(reader_dir STREQUAL "src/hid/sdl3")
        target_compile_definitions(${dll} PRIVATE LAUNCHER_GAMEINPUT_IN_HID=1)
      endif()
      break()
    endif()
  endforeach()
  # MIDI drum kits, read as the SDK's SDL driver reads them (an SDK with its MIDI reader; without it the Controls page
  # lists none). It reads them with WinMM: Windows only.
  if(WIN32 AND EXISTS "${ARG_SDK_DIR}/src/hid/sdl3/midi_input.cpp")
    target_sources(${dll} PRIVATE "${ARG_SDK_DIR}/src/hid/sdl3/midi_input.cpp")
    target_include_directories(${dll} PRIVATE "${ARG_SDK_DIR}/src/hid/sdl3")
    target_link_libraries(${dll} PRIVATE winmm)
    target_compile_definitions(${dll} PRIVATE LAUNCHER_HAS_MIDI=1)
  endif()

  # The launcher's own program, which opens it. The game's resource script gives it its icon and file properties, and
  # with GXNOVA_HOST defined leaves the fonts and the art to the DLL.
  add_executable(${target} WIN32 "${dir}/src/core/gxnova_host.cpp" "${ARG_RC}")
  set_target_properties(${target} PROPERTIES OUTPUT_NAME "${ARG_OUTPUT_NAME}")
  target_compile_definitions(${target} PRIVATE UNICODE _UNICODE NOMINMAX GXNOVA_HOST=1
      "$<$<COMPILE_LANGUAGE:CXX>:GXNOVA_HOST_NAME=L\"${ARG_OUTPUT_NAME}\">")
  target_include_directories(${target} PRIVATE "${ARG_GAME_DIR}" "${dir}/include" "${dir}" ${ARG_INCLUDE_DIRS})
  add_dependencies(${target} ${dll})
  # The launcher inside the game's own program: its main calls gxnova::OpenLauncher (gxnova.h) first.
  if(ARG_IN_GAME)
    target_compile_definitions(${dll} PRIVATE GXNOVA_IN_GAME=1)
    target_compile_definitions(${ARG_IN_GAME} PRIVATE GXNOVA_IN_GAME=1)
    target_include_directories(${ARG_IN_GAME} PRIVATE "${dir}/include")
    add_dependencies(${ARG_IN_GAME} ${dll})
  endif()

  # The resource compiler gets the same include directories, where it also looks for the files a resource names: the
  # script finds "fonts/..." here and "art/..." in the game's folder. A change to any of them rebuilds the resources.
  file(GLOB resources CONFIGURE_DEPENDS "${dir}/fonts/*.ttf" "${ARG_GAME_DIR}/art/*.svg"
      "${ARG_GAME_DIR}/art/*.jpg" "${dir}/include/launcher_version.h")
  set_source_files_properties("${ARG_RC}" PROPERTIES OBJECT_DEPENDS "${resources}")
endfunction()

function(recomp_launcher_add_profiles target)
  cmake_parse_arguments(ARG "" "SDK_DIR" "" ${ARGN})
  if(NOT ARG_SDK_DIR)
    message(FATAL_ERROR "recomp_launcher_add_profiles(${target}): SDK_DIR is missing")
  endif()
  target_sources(${target} PRIVATE "${RECOMP_LAUNCHER_DIR}/src/services/profile_store.cpp")
  target_include_directories(${target} PRIVATE "${RECOMP_LAUNCHER_DIR}/include" "${ARG_SDK_DIR}/thirdparty/tomlplusplus")
  if(WIN32)
    target_link_libraries(${target} PRIVATE shell32 ole32)
  else()
    # The part of Win32 the store uses (src/posix), seen by these two files only.
    target_sources(${target} PRIVATE "${RECOMP_LAUNCHER_DIR}/src/posix/win32.cpp")
    set_property(SOURCE "${RECOMP_LAUNCHER_DIR}/src/services/profile_store.cpp"
        "${RECOMP_LAUNCHER_DIR}/src/posix/win32.cpp" APPEND PROPERTY INCLUDE_DIRECTORIES
        "${RECOMP_LAUNCHER_DIR}/src/posix")
  endif()
endfunction()
