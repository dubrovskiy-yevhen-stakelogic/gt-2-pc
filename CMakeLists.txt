cmake_minimum_required(VERSION 3.22)
project(gt2pc VERSION 1.3.1 LANGUAGES C CXX)
configure_file(src/game/version.in.h ${CMAKE_CURRENT_BINARY_DIR}/release-version/gt2_version.h @ONLY)
include_directories(${CMAKE_CURRENT_BINARY_DIR}/release-version)
option(GT2_COCKPIT_PREVIEW "Enable garage cockpit inspection" ON)
add_compile_definitions(GT2_COCKPIT_PREVIEW=$<BOOL:${GT2_COCKPIT_PREVIEW}>)
option(GT2_BUILD_XRSIM "Build the optional OpenXR development simulator" OFF)
option(GT2_BUILD_MACOS_CLIENT "Build the macOS flat client (SDL2 and MoltenVK)" ${APPLE})
if(GT2_BUILD_MACOS_CLIENT)
  if(NOT APPLE)
    message(FATAL_ERROR "GT2_BUILD_MACOS_CLIENT requires a macOS toolchain")
  endif()
  find_package(SDL2 2.26 REQUIRED CONFIG)
endif()
option(GT2_BUILD_LINUX_CLIENT "Build the Linux / Steam Deck desktop client" OFF)
if(GT2_BUILD_LINUX_CLIENT)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID)
    message(FATAL_ERROR "GT2_BUILD_LINUX_CLIENT requires a desktop Linux toolchain")
  endif()
  find_package(SDL2 2.26 REQUIRED CONFIG)
endif()
include(CTest)
if(BUILD_TESTING)
  find_program(GT2_NODE_EXECUTABLE NAMES node nodejs)
  if(GT2_NODE_EXECUTABLE)
    add_test(NAME web_rumble_checks COMMAND ${GT2_NODE_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/web_rumble_checks.cjs)
  endif()
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(EMSCRIPTEN)
  add_compile_options(-fexceptions -sUSE_SDL=2)
  add_link_options(-fexceptions)
endif()

option(GT2_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
message(STATUS "GT2 warnings as errors: ${GT2_WARNINGS_AS_ERRORS}")
if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8)
  if(GT2_WARNINGS_AS_ERRORS)
    add_compile_options(/WX)
  endif()
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
  add_compile_options(-Wall -Wextra -Wno-missing-field-initializers -Wno-unused-const-variable)
  # The dense one-line style trips the indentation heuristic (GCC since 6, Clang since 20)
  # without any real ambiguity.
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
     (CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 20))
    add_compile_options(-Wno-misleading-indentation)
  endif()
  if(GT2_WARNINGS_AS_ERRORS)
    add_compile_options(-Werror)
  endif()
endif()

if(NOT EMSCRIPTEN)
  add_subdirectory(tools/gt4import)
endif()

# --- asset access and formats (no game code involved) ---
add_library(gt2vfs STATIC
  src/gt2vfs/inflate.cpp
  src/gt2vfs/disc_image.cpp
  src/gt2vfs/gtfs.cpp)
target_include_directories(gt2vfs PUBLIC src)

add_library(gt2formats STATIC
  src/gt2formats/boot_images.cpp
  src/gt2formats/hd_media.cpp
  src/gt2formats/backdrop.cpp
  src/gt2formats/car_info.cpp
  src/gt2formats/car_model.cpp
  src/gt2formats/car_params.cpp
  src/gt2formats/car_texture.cpp
  src/gt2formats/psx_vram.cpp
  src/gt2formats/track.cpp
  src/gt2formats/course_data.cpp
  src/gt2formats/course_map.cpp
  src/gt2formats/overlay_data.cpp
  src/gt2formats/sound_bank.cpp
  src/gt2formats/hud_assets.cpp
  src/gt2formats/sponsor_boards.cpp
  src/gt2formats/json.cpp
  src/gt2formats/car_json.cpp
  src/gt2formats/track_json.cpp
  src/gt2formats/png_reader.cpp
  src/gt2formats/paint_delta.cpp
  src/gt2formats/model_set_preload.cpp
  src/gt2formats/gltf_reader.cpp
  src/gt2formats/license_data.cpp
  src/gt2formats/gtmode_tables.cpp
  src/gt2formats/save_data.cpp
  src/gt2formats/save_ids.cpp
  src/gt2formats/dataset.cpp
  src/gt2formats/xa_audio.cpp
  src/gt2formats/str_video.cpp
  src/gt2formats/gt_menu.cpp
  src/gt2formats/gt_menu_images.cpp
  src/gt2formats/gt_menu_list.cpp
  src/gt2formats/seqg.cpp
  src/gt2formats/title_assets.cpp
  src/gt2formats/replay.cpp
  src/gt2formats/replay_card.cpp
  src/gt2formats/exe_map.cpp
  src/gt2formats/exe_profile.cpp
  src/gt2formats/arcade_data.cpp
  src/gt2formats/arcade_menu_data.cpp
  src/gt2formats/sha1.cpp)
target_include_directories(gt2formats PUBLIC src)
target_link_libraries(gt2formats PUBLIC gt2vfs)

add_library(gt2export STATIC
  src/gt2export/png_writer.cpp
  src/gt2export/car_mesh.cpp
  src/gt2export/car_gltf.cpp
  src/gt2export/car_preview.cpp
  src/gt2export/track_preview.cpp
  src/gt2export/track_gltf.cpp
  src/gt2export/png_deflate.cpp)
target_include_directories(gt2export PUBLIC src)
target_link_libraries(gt2export PUBLIC gt2formats)

add_executable(gt2tool tools/gt2tool/main.cpp tools/gt2tool/menu_cmds.cpp tools/gt2tool/profile_cmds.cpp tools/gt2tool/arcade_cmds.cpp tools/gt2tool/track_cmds.cpp tools/gt2tool/movie_cmds.cpp tools/gt2tool/replay_cmds.cpp)
target_link_libraries(gt2tool PRIVATE gt2vfs gt2formats gt2export gt2career)
add_executable(gt2install tools/gt2install/main.cpp)
target_link_libraries(gt2install PRIVATE gt2vfs gt2formats)
add_executable(gt2media tools/gt2media/main.cpp)
target_link_libraries(gt2media PRIVATE gt2formats gt2export)
if(WIN32)
  add_executable(gt2bootcapture tools/gt2bootcapture/main.cpp)
  target_link_libraries(gt2bootcapture PRIVATE gt2formats)
endif()

# --- guest runtime: interpreter, HLE kernel, hardware boundary ---
add_library(gt2interp STATIC
  src/interp/r3000.cpp
  src/interp/gte.cpp
  src/machine/machine.cpp
  src/machine/cdrom.cpp
  src/machine/gpu.cpp
  src/machine/spu.cpp
  src/machine/memcard.cpp
  src/machine/mdec.cpp)
target_link_libraries(gt2interp PUBLIC gt2vfs gt2formats)
target_include_directories(gt2interp PUBLIC src)

# --- scene extraction: running game -> camera + car transforms for the native renderer ---
add_library(gt2scene STATIC src/scene/scene_extractor.cpp)
target_link_libraries(gt2scene PUBLIC gt2vfs gt2formats gt2export gt2interp)

add_executable(gt2run tools/gt2run/main.cpp tools/gt2run/scene_probe.cpp tools/gt2run/car_probe.cpp tools/gt2run/watch.cpp tools/gt2run/calltrace.cpp tools/gt2run/session.cpp tools/gt2run/movie_check.cpp)
target_link_libraries(gt2run PRIVATE gt2vfs gt2interp gt2export gt2scene)

# --- the game's own code (product). Must never link gt2interp. ---
add_library(gt2gamelib STATIC
  src/game/sim/car_body.cpp
  src/game/sim/track_collision.cpp
  src/game/sim/drive_shafts.cpp
  src/game/sim/tyres.cpp
  src/game/sim/drivetrain.cpp
  src/game/sim/ground.cpp
  src/game/sim/car_contact.cpp
  src/game/sim/physics_core.cpp
  src/game/sim/car_setup.cpp
  src/game/sim/race_sim.cpp
  src/game/sim/race_shell.cpp
  src/game/sim/ai_driver.cpp
  src/game/sim/cpu_variation.cpp
  src/game/sim/disc_data.cpp)
target_link_libraries(gt2gamelib PUBLIC gt2formats)
include(cmake/network.cmake)

# The game's sound (product): the ported car sound logic, the native mixer, the Windows device. Never links gt2interp.
if(EMSCRIPTEN)
  set(GT2_AUDIO_DEVICE src/game/audio/audio_device_web.cpp)
elseif(ANDROID)
  set(GT2_AUDIO_DEVICE src/game/audio/audio_device_aaudio.cpp)
elseif(WIN32)
  set(GT2_AUDIO_DEVICE src/game/audio/audio_device_win32.cpp)
elseif(GT2_BUILD_MACOS_CLIENT OR GT2_BUILD_LINUX_CLIENT)
  set(GT2_AUDIO_DEVICE src/game/audio/audio_device_sdl.cpp)
else()
  # Unix currently builds headless tools; opening a playback device is unsupported.
  set(GT2_AUDIO_DEVICE src/game/audio/audio_device_headless.cpp)
endif()
add_library(gt2audio STATIC
  src/game/audio/car_sound.cpp
  src/game/audio/mixer.cpp
  ${GT2_AUDIO_DEVICE}
  src/game/audio/race_audio.cpp
  src/game/audio/music_player.cpp
  src/game/audio/race_music.cpp
  src/game/audio/sequencer.cpp
  src/game/audio/menu_audio.cpp
  src/game/audio/menu_music.cpp)
target_link_libraries(gt2audio PUBLIC gt2gamelib gt2camera gt2vfs)
if(WIN32)
  target_link_libraries(gt2audio PUBLIC winmm)
elseif(ANDROID)
  target_link_libraries(gt2audio PUBLIC aaudio)
elseif(GT2_BUILD_MACOS_CLIENT OR GT2_BUILD_LINUX_CLIENT)
  target_link_libraries(gt2audio PRIVATE SDL2::SDL2)
endif()

# The GT-mode career (product): career state + save game, garage / money / parts rules, results, events. Never links gt2interp.
add_library(gt2career STATIC
  src/game/career/career_state.cpp
  src/game/career/cheats.cpp
  src/game/career/garage.cpp
  src/game/career/results.cpp
  src/game/career/events.cpp
  src/game/career/tuning.cpp
  src/game/career/championship.cpp
  src/game/career/machine_test.cpp)
target_link_libraries(gt2career PUBLIC gt2gamelib gt2vfs)

# The GT-mode menu runtime (product): pages, cursor navigation, actions, dynamic texts. No rendering API, never gt2interp.
add_library(gt2menu STATIC
  src/game/menu/menu_nav.cpp
  src/game/menu/menu_runtime.cpp
  src/game/menu/menu_car.cpp)
target_link_libraries(gt2menu PUBLIC gt2career gt2formats)

# The title overlay's shell (product): title menu, options, memory-card manager rules and their frames. Never gt2interp.
add_library(gt2shell STATIC
  src/game/shell/title_options.cpp
  src/game/shell/title_menu.cpp
  src/game/shell/title_attract.cpp
  src/game/shell/title_copy.cpp
  src/game/shell/title_draw.cpp
  src/game/shell/title_screens.cpp
  src/game/shell/title_replay.cpp
  src/game/shell/title_transfer.cpp
  src/game/shell/key_config.cpp
  src/game/shell/analog_config.cpp
  src/game/shell/arcade_title.cpp)
target_link_libraries(gt2shell PUBLIC gt2career gt2formats)

# The arcade disc's menus (product): the race build of the arcade menus and their availability rules (US Arcade v1.1
# member 2), the menus' state machine and frames. Never gt2interp.
add_library(gt2arcade STATIC
  src/game/arcade/arcade_setup.cpp
  src/game/arcade/arcade_results.cpp
  src/game/arcade/arcade_menus.cpp
  src/game/arcade/expanded_garage.cpp
  src/game/arcade/arcade_widgets.cpp
  src/game/arcade/arcade_battle.cpp
  src/game/arcade/arcade_car_page.cpp
  src/game/arcade/arcade_course_page.cpp
  src/game/arcade/arcade_bonus.cpp
  src/game/arcade/arcade_card.cpp)
target_link_libraries(gt2arcade PUBLIC gt2shell gt2menu gt2career gt2formats gt2screens)
add_executable(gt2cockpitfilterchecks tests/cockpit_filter_checks.cpp)
target_link_libraries(gt2cockpitfilterchecks PRIVATE gt2formats gt2vfs)
add_executable(gt2arcadegaragechecks tests/arcade_garage_checks.cpp)
target_link_libraries(gt2arcadegaragechecks PRIVATE gt2arcade)

# The race overlay's full-screen menus (product): assets + CPU frame builders (licence menu, event menu, settings). Never gt2interp.
add_library(gt2screens STATIC src/gt2view/race_menus.cpp src/gt2view/race_record_screens.cpp src/gt2view/race_result_screens.cpp src/gt2view/race_session_screens.cpp src/gt2view/race_card_screens.cpp src/gt2view/power_graph.cpp src/gt2view/change_parts.cpp src/gt2view/machine_test_views.cpp src/gt2formats/race_menu_assets.cpp)
target_link_libraries(gt2screens PUBLIC gt2shell gt2career gt2menu gt2formats)

# The race cameras (product): the race overlay's camera object and the executable's camera library it uses. Never gt2interp.
add_library(gt2camera STATIC src/game/camera/race_camera.cpp src/game/camera/game_camera.cpp)
target_link_libraries(gt2camera PUBLIC gt2gamelib gt2formats)

# The controller (product): the PS1 pad as the game reads it (libpad handlers, the race's logical pad, the actuators),
# ported from the original, and the PC devices (XInput, DirectInput, the scripted fake pad). Never gt2interp.
add_library(gt2input STATIC src/platform/input/ps1_pad.cpp src/platform/input/dualsense_report.cpp src/platform/input/wheel.cpp src/platform/input/wheel_profiles.cpp src/platform/input/wheel_setup.cpp src/platform/input/wheel_hardware.cpp)
if(WIN32)
  target_compile_definitions(gt2input PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(gt2input PUBLIC dinput8 dxguid user32)
endif()
target_link_libraries(gt2input PUBLIC gt2formats)
if(BUILD_TESTING AND NOT ANDROID AND NOT EMSCRIPTEN)
  add_executable(gt2sdlaudiochecks tests/sdl_audio_checks.cpp src/game/audio/audio_device_sdl.cpp)
  target_include_directories(gt2sdlaudiochecks PRIVATE tests/sdl_audio_stub)
  target_link_libraries(gt2sdlaudiochecks PRIVATE gt2audio)
  add_test(NAME sdl_audio_worker_checks COMMAND gt2sdlaudiochecks)
endif()

if(BUILD_TESTING)
  add_executable(gt2checks tests/checks.cpp)
  target_link_libraries(gt2checks PRIVATE gt2input gt2arcade gt2gamelib gt2audio gt2shell)
  add_test(NAME regression_checks COMMAND gt2checks)
  add_executable(gt2paintdeltachecks tests/paint_delta_checks.cpp)
  target_link_libraries(gt2paintdeltachecks PRIVATE gt2formats)
  add_test(NAME paint_delta_checks COMMAND gt2paintdeltachecks)
  add_executable(gt2disclaunchchecks tests/disc_launch_checks.cpp)
  add_test(NAME disc_launch_checks COMMAND gt2disclaunchchecks)
  add_executable(gt2menushortcutchecks tests/menu_shortcut_checks.cpp)
  target_include_directories(gt2menushortcutchecks PRIVATE src)
  add_test(NAME menu_shortcut_checks COMMAND gt2menushortcutchecks)
  add_executable(gt2menushaderchecks tests/menu_shader_checks.cpp)
  target_include_directories(gt2menushaderchecks PRIVATE src)
  add_test(NAME menu_shader_checks COMMAND gt2menushaderchecks)
  add_executable(gt2menuwheelchecks tests/menu_wheel_checks.cpp)
  target_link_libraries(gt2menuwheelchecks PRIVATE gt2menu)
  add_test(NAME menu_wheel_checks COMMAND gt2menuwheelchecks)
  add_executable(gt2audioclockchecks tests/audio_clock_checks.cpp)
  target_link_libraries(gt2audioclockchecks PRIVATE gt2audio)
  add_test(NAME audio_clock_checks COMMAND gt2audioclockchecks)
  add_executable(gt2wheelchecks tests/wheel_checks.cpp)
  target_link_libraries(gt2wheelchecks PRIVATE gt2input gt2gamelib)
  add_test(NAME wheel_checks COMMAND gt2wheelchecks)
  add_executable(gt2tyrewearscalechecks tests/tyre_wear_scale_checks.cpp)
  target_include_directories(gt2tyrewearscalechecks PRIVATE src)
  target_link_libraries(gt2tyrewearscalechecks PRIVATE gt2formats)
  add_test(NAME tyre_wear_scale_checks COMMAND gt2tyrewearscalechecks)
  add_executable(gt2cpuvariationchecks tests/cpu_variation_checks.cpp)
  target_include_directories(gt2cpuvariationchecks PRIVATE src)
  target_link_libraries(gt2cpuvariationchecks PRIVATE gt2gamelib)
  add_test(NAME cpu_variation_checks COMMAND gt2cpuvariationchecks)
  add_executable(gt2visualdamagechecks tests/visual_damage_checks.cpp)
  target_include_directories(gt2visualdamagechecks PRIVATE src)
  target_link_libraries(gt2visualdamagechecks PRIVATE gt2gamelib)
  add_test(NAME visual_damage_checks COMMAND gt2visualdamagechecks)
  add_executable(gt2graphicssettingschecks tests/graphics_settings_checks.cpp)
  target_link_libraries(gt2graphicssettingschecks PRIVATE gt2shell)
  add_test(NAME graphics_settings_checks COMMAND gt2graphicssettingschecks)
  add_executable(gt2voicegainchecks tests/voice_gain_checks.cpp)
  target_include_directories(gt2voicegainchecks PRIVATE src)
  add_test(NAME voice_gain_checks COMMAND gt2voicegainchecks)
endif()
if(WIN32)
  add_library(gt2inputdev STATIC src/platform/input/input_system_win32.cpp src/platform/input/dualsense.cpp)
  target_compile_definitions(gt2inputdev PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(gt2inputdev PUBLIC gt2input dinput8 dxguid hid)
  if(BUILD_TESTING)
    add_executable(gt2xinputchecks tests/xinput_reconnect_checks.cpp)
    target_compile_definitions(gt2xinputchecks PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(gt2xinputchecks PRIVATE gt2inputdev)
    add_test(NAME xinput_reconnect_checks COMMAND gt2xinputchecks)
  endif()
endif()

# DEVELOPMENT ONLY: the simulation constants / race data / car records of a RAM dump, for cross-checking the
# disc-derived data (src/game/sim/disc_data.*). Not part of gt2gamelib: only the programs that opt in compile it.
set(GT2_DEV_DUMP_SOURCES src/game/sim/dev_dump_constants.cpp)

if(NOT EMSCRIPTEN)
# The native race diagnostic never creates a window, opens audio or writes saves.
add_executable(gt2netcheck tools/gt2netcheck/main.cpp tools/gt2game/network_check.cpp tools/gt2game/network_setup.cpp
  tools/gt2game/race_common.cpp tools/gt2game/mods.cpp ${GT2_DEV_DUMP_SOURCES})
target_include_directories(gt2netcheck PRIVATE tools/gt2game)
target_link_libraries(gt2netcheck PRIVATE gt2lan gt2audio gt2export gt2input gt2career)
# The online damage feed checks need an owned disc (the free network_checks do not). Registered only
# when one is supplied: cmake -DGT2_NETWORK_TEST_DISC=<disc-folder-or-image>.
set(GT2_NETWORK_TEST_DISC "" CACHE PATH "Owned GT2 disc/folder for the disc-backed network checks")
if(BUILD_TESTING AND GT2_NETWORK_TEST_DISC)
  add_test(NAME network_check_online_damage COMMAND gt2netcheck "${GT2_NETWORK_TEST_DISC}" seattle 6 --online-damage-check)
  set_tests_properties(network_check_online_damage PROPERTIES TIMEOUT 60 LABELS "network")
endif()
add_executable(gt2server tools/gt2server/main.cpp tools/gt2game/network_setup.cpp
  tools/gt2game/race_common.cpp tools/gt2game/mods.cpp ${GT2_DEV_DUMP_SOURCES})
target_include_directories(gt2server PRIVATE tools/gt2game)
target_link_libraries(gt2server PRIVATE gt2lan gt2audio gt2export gt2input gt2career)
add_executable(gt2lobby tools/gt2lobby/main.cpp tools/gt2game/network_setup.cpp
  tools/gt2game/race_common.cpp tools/gt2game/mods.cpp ${GT2_DEV_DUMP_SOURCES})
target_include_directories(gt2lobby PRIVATE tools/gt2game)
target_link_libraries(gt2lobby PRIVATE gt2lan gt2audio gt2export gt2input gt2career)
add_executable(gt2contentcheck tools/gt2contentcheck/main.cpp tools/gt2game/network_setup.cpp
  tools/gt2game/race_common.cpp tools/gt2game/mods.cpp ${GT2_DEV_DUMP_SOURCES})
target_include_directories(gt2contentcheck PRIVATE tools/gt2game)
target_link_libraries(gt2contentcheck PRIVATE gt2lan gt2audio gt2export gt2input gt2career)



endif()

# Differential testing of ported simulation code (src/game/sim) against the original in the interpreter.
add_executable(gt2verify
  tools/gt2verify/main.cpp
  tools/gt2verify/verify_drive_shafts.cpp
  tools/gt2verify/verify_tyres.cpp
  tools/gt2verify/verify_drivetrain.cpp
  tools/gt2verify/verify_ground.cpp
  tools/gt2verify/verify_contact.cpp
  tools/gt2verify/verify_core.cpp
  tools/gt2verify/verify_setup.cpp
  tools/gt2verify/verify_params.cpp
  tools/gt2verify/verify_race.cpp
  tools/gt2verify/verify_ai.cpp
  tools/gt2verify/verify_data.cpp
  tools/gt2verify/verify_shell.cpp
  tools/gt2verify/verify_sound.cpp
  tools/gt2verify/verify_license.cpp
  tools/gt2verify/verify_career.cpp
  tools/gt2verify/verify_menu.cpp
  tools/gt2verify/verify_title.cpp
  tools/gt2verify/verify_title_replay.cpp
  tools/gt2verify/verify_title_transfer.cpp
  tools/gt2verify/verify_camera.cpp
  tools/gt2verify/verify_grid.cpp
  tools/gt2verify/verify_replay.cpp
  tools/gt2verify/verify_arcade_menu.cpp
  tools/gt2verify/verify_arcade_results.cpp
  tools/gt2verify/verify_arcade_title.cpp
  tools/gt2verify/verify_pad.cpp
  tools/gt2verify/verify_wheels.cpp
  tools/gt2verify/verify_battle.cpp
  tools/gt2verify/verify_machine_test.cpp
  ${GT2_DEV_DUMP_SOURCES})
target_link_libraries(gt2verify PRIVATE gt2interp gt2gamelib gt2audio gt2career gt2menu gt2vfs gt2shell gt2camera gt2scene gt2arcade gt2input)

# --- Vulkan renderer and the programs that use it (need the Vulkan SDK: headers, loader, glslc) ---
find_package(Vulkan COMPONENTS glslc)
if(Vulkan_FOUND AND Vulkan_glslc_FOUND AND WIN32)
  set(GT2VK_SHADER_DIR ${CMAKE_CURRENT_BINARY_DIR}/shaders)
  file(MAKE_DIRECTORY ${GT2VK_SHADER_DIR})
  set(GT2VK_SHADER_OUTPUTS)
  foreach(shader scene.vert scene_environment.vert scene.frag scene_course.frag scene_cached.frag scene_cached_blend.frag scene_model.frag scene_model_diffuse.frag scene_model_glass.frag scene_ui.frag scene_controls.frag composite.vert composite.frag bloom.frag dof.frag)
    set(src ${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/${shader})
    set(out ${GT2VK_SHADER_DIR}/${shader}.inc)
    add_custom_command(OUTPUT ${out}
      COMMAND Vulkan::glslc -O -mfmt=c -o ${out} ${src}
      DEPENDS ${src} ${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/scene_model_common.glsl ${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/texture_mips.glsl ${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/scene_cached_common.glsl ${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/paint_clearcoat.glsl ${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/authored_glass.glsl ${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/distance_fade.glsl ${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/native_model_vertex.glsl ${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/scene_vertex_layout.h ${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/native_model_fragment.glsl VERBATIM)
    list(APPEND GT2VK_SHADER_OUTPUTS ${out})
  endforeach()
  set(dof_ms "${GT2VK_SHADER_DIR}/dof_ms.frag.inc")
  add_custom_command(OUTPUT "${dof_ms}"
    COMMAND Vulkan::glslc -DGT2_MS_DEPTH -O -mfmt=c -o "${dof_ms}" "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/dof.frag"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/dof.frag" VERBATIM)
  list(APPEND GT2VK_SHADER_OUTPUTS "${dof_ms}")

  set(GT2_GLSLC ${Vulkan_GLSLC_EXECUTABLE})
  option(GT2_WARP_AUDIT "Build the offscreen Quest motion-vector check" OFF)
  if(GT2_WARP_AUDIT)
    foreach(shader warp.vert warp.frag warp_ms.frag)
      set(out "${GT2VK_SHADER_DIR}/${shader}.inc")
      set(flags)
      if(shader STREQUAL "warp_ms.frag")
        set(shader warp.frag)
        set(flags -DWARP_MS)
      endif()
      set(source "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/${shader}")
      add_custom_command(OUTPUT "${out}" COMMAND Vulkan::glslc ${flags} -O -mfmt=c -o "${out}" "${source}" DEPENDS "${source}" VERBATIM)
      list(APPEND GT2VK_SHADER_OUTPUTS "${out}")
    endforeach()
  endif()
  include(cmake/stereo-shaders.cmake)
  add_library(gt2vk STATIC src/gt2view/vk_context.cpp src/gt2view/vk_capabilities.cpp src/gt2view/vk_scene_renderer.cpp src/gt2view/render_capture.cpp src/gt2view/decoded_textures.cpp src/gt2view/hd_ui.cpp src/gt2view/stereo_foveation.cpp src/gt2view/hud.cpp src/gt2view/particles.cpp src/gt2view/procedural_cockpit.cpp src/gt2view/glow.cpp src/gt2view/menu_view.cpp src/gt2view/title_view.cpp src/gt2view/panel_view.cpp src/gt2view/race_overlay_screens.cpp src/gt2view/movie_view.cpp ${GT2VK_SHADER_OUTPUTS})
  include(cmake/vr-hand-assets.cmake)
  target_include_directories(gt2vk PRIVATE ${GT2VK_SHADER_DIR})
  target_compile_definitions(gt2vk PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(gt2vk PUBLIC gt2export gt2gamelib Vulkan::Vulkan)

  add_executable(gt4normaladdresschecks tests/gt4_normal_address_checks.cpp)
  target_link_libraries(gt4normaladdresschecks PRIVATE gt2vk)
  add_executable(gt2renderbench tools/gt2renderbench/main.cpp)
  target_link_libraries(gt2renderbench PRIVATE gt2vk gt2xr)
  if(BUILD_TESTING)
    add_executable(gt2hduipolicychecks tests/hd_ui_policy_checks.cpp)
    target_link_libraries(gt2hduipolicychecks PRIVATE gt2vk)
    add_test(NAME hd_ui_policy_checks COMMAND gt2hduipolicychecks)
    add_executable(gt2deferreduploadchecks tests/deferred_upload_checks.cpp)
    if(GT2_WARP_AUDIT)
      target_compile_definitions(gt2vk PUBLIC GT2_WARP_AUDIT)
      add_executable(gt2warpchecks tests/warp_checks.cpp)
      target_link_libraries(gt2warpchecks PRIVATE gt2vk gt2formats)
      add_test(NAME stereo_motion_vectors COMMAND gt2warpchecks)
    endif()
    add_executable(gt2cachedworldchecks tests/cached_world_checks.cpp)
    target_link_libraries(gt2cachedworldchecks PRIVATE gt2vk gt2formats)
    add_test(NAME cached_world_checks COMMAND gt2cachedworldchecks)

    add_executable(gt2vrwheeluploadchecks tests/vr_wheel_upload_checks.cpp)
    target_link_libraries(gt2vrwheeluploadchecks PRIVATE gt2vk gt2export)
    add_test(NAME vr_wheel_upload_checks COMMAND gt2vrwheeluploadchecks)
    target_include_directories(gt2deferreduploadchecks PRIVATE src tests)
    target_link_libraries(gt2deferreduploadchecks PRIVATE gt2vk gt2formats)
    add_test(NAME deferred_upload_checks COMMAND gt2deferreduploadchecks)
    add_executable(gt2paintaudit tests/paint_stereo_audit.cpp)
    target_link_libraries(gt2paintaudit PRIVATE gt2vk gt2xr)
    add_executable(gt2msaa2daudit tests/msaa_2d_audit.cpp)
    target_include_directories(gt2msaa2daudit PRIVATE src tests)
    target_link_libraries(gt2msaa2daudit PRIVATE gt2vk gt2formats)
    add_test(NAME msaa_2d_audit COMMAND gt2msaa2daudit)
    add_test(NAME msaa_2d_audit_compatibility COMMAND gt2msaa2daudit)
    set_tests_properties(msaa_2d_audit_compatibility PROPERTIES ENVIRONMENT "GT2_VK_RENDERPASS=1")
    add_test(NAME msaa_2d_audit_vulkan11 COMMAND gt2msaa2daudit)
    set_tests_properties(msaa_2d_audit_vulkan11 PROPERTIES ENVIRONMENT "GT2_TEST_VK_API=1.1")
    add_test(NAME msaa_2d_audit_vulkan12 COMMAND gt2msaa2daudit)
    set_tests_properties(msaa_2d_audit_vulkan12 PROPERTIES ENVIRONMENT "GT2_TEST_VK_API=1.2")
    add_executable(gt2vertexarenachecks tests/vertex_arena_checks.cpp)
    target_include_directories(gt2vertexarenachecks PRIVATE src tests)
    target_link_libraries(gt2vertexarenachecks PRIVATE gt2vk gt2formats)
    add_test(NAME vertex_arena_checks COMMAND gt2vertexarenachecks)
  endif()
  if(BUILD_TESTING)
    add_executable(gt2cockpitaudit tests/cockpit_render_audit.cpp)
    target_link_libraries(gt2cockpitaudit PRIVATE gt2vk gt2vfs gt2formats)
    add_executable(gt2expansionrender tests/expansion_render_audit.cpp)
    target_link_libraries(gt2expansionrender PRIVATE gt2vk gt2vfs gt2formats)
  endif()
  add_executable(gt2view src/gt2view/main.cpp)
  target_link_libraries(gt2view PRIVATE gt2vfs gt2formats gt2export gt2vk)

  # The product: native game. Must never link gt2interp (no PS1 code execution inside the game).
  add_executable(gt2game tools/gt2game/main.cpp tools/gt2game/menu_mode.cpp tools/gt2game/title_mode.cpp tools/gt2game/game_window.cpp tools/gt2game/race_common.cpp tools/gt2game/split_race.cpp
  tools/gt2game/race_view.cpp tools/gt2game/career_race.cpp tools/gt2game/panel.cpp tools/gt2game/settings_screen.cpp tools/gt2game/race_menu_check.cpp tools/gt2game/machine_test_check.cpp tools/gt2game/change_parts_check.cpp tools/gt2game/race_result_check.cpp tools/gt2game/arcade_race.cpp tools/gt2game/arcade_mode.cpp tools/gt2game/arcade_title.cpp tools/gt2game/title_attract.cpp tools/gt2game/arcade_post_race.cpp tools/gt2game/ghost_replay.cpp tools/gt2game/arcade_menu_check.cpp tools/gt2game/graphics_options.cpp tools/gt2game/frame_interp.cpp tools/gt2game/mods.cpp tools/gt2game/mod_scene.cpp tools/gt2game/movie_player.cpp ${GT2_DEV_DUMP_SOURCES})
  target_sources(gt2game PRIVATE tools/gt2game/gt4_track_menu.cpp tools/gt2game/online_race.cpp tools/gt2game/network_setup.cpp)
  target_link_libraries(gt2game PRIVATE gt2lan)
  target_sources(gt2game PRIVATE tools/gt2game/pc_overlay.cpp tools/gt2game/boot_screen.cpp tools/gt2game/game_main.cpp tools/gt2game/game_window_win32.cpp tools/gt2game/game_window_xr.cpp tools/gt2game/cockpit_preview.cpp)
  add_library(gt2os STATIC src/platform/os/paths_win32.cpp)
  target_include_directories(gt2os PUBLIC src)
  add_library(gt2xr STATIC src/platform/xr/xr_actions.cpp src/platform/xr/xr_session.cpp src/platform/xr/vr_rig.cpp src/platform/xr/vr_driving.cpp)
  target_include_directories(gt2xr PUBLIC src PRIVATE third_party/openxr/include)
  target_link_libraries(gt2xr PUBLIC Vulkan::Vulkan)
  target_compile_definitions(gt2xr PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(gt2game PRIVATE gt2xr gt2os)
  target_link_libraries(gt2game PRIVATE gt2vfs gt2formats gt2export gt2gamelib gt2audio gt2career gt2menu gt2shell gt2screens gt2camera gt2arcade gt2vk gt2inputdev user32 gdi32 winmm dwmapi)
  if(MSVC)
    # --diagnose and the startup error must work on a machine without vulkan-1.dll: the loader is resolved lazily.
    target_link_options(gt2game PRIVATE "/DELAYLOAD:vulkan-1.dll")
    target_link_libraries(gt2game PRIVATE delayimp)
  endif()

  add_executable(gt2play tools/gt2play/main.cpp)
  target_link_libraries(gt2play PRIVATE gt2vfs gt2interp gt2export gt2scene gt2vk user32 gdi32 winmm)

  # DEVELOPMENT ONLY: xrsim, an OpenXR simulator runtime + self-test (docs/research/xrsim.md). Not part of the game.
  if(GT2_BUILD_XRSIM)
    add_subdirectory(tools/xrsim)
  endif()
else()
  if(WIN32)
    message(FATAL_ERROR "The game requires the Vulkan SDK including glslc. Run INSTALL.bat to install dependencies.")
  endif()
endif()

if(ANDROID)
  include(cmake/android.cmake)
endif()
if(GT2_BUILD_MACOS_CLIENT)
  include(cmake/macos.cmake)
endif()
if(EMSCRIPTEN)
  include(cmake/web.cmake)
endif()
if(GT2_BUILD_LINUX_CLIENT)
  include(cmake/linux.cmake)
endif()
if(BUILD_TESTING AND TARGET gt2vk AND (WIN32 OR GT2_BUILD_MACOS_CLIENT OR GT2_BUILD_LINUX_CLIENT))
  add_executable(gt2surfacechecks tests/surface_format_checks.cpp)
  target_include_directories(gt2surfacechecks PRIVATE src ${Vulkan_INCLUDE_DIRS})
  add_test(NAME display_surface_format_checks COMMAND gt2surfacechecks)
  add_executable(gt2profilechecks tests/vulkan_profile_checks.cpp)
  target_sources(gt2profilechecks PRIVATE src/gt2view/vk_capabilities.cpp)
  target_include_directories(gt2profilechecks PRIVATE src ${Vulkan_INCLUDE_DIRS})
  target_link_libraries(gt2profilechecks PRIVATE ${CMAKE_DL_LIBS})
  add_test(NAME vulkan_profile_checks COMMAND gt2profilechecks)
endif()

if(BUILD_TESTING AND NOT ANDROID)
  add_executable(gt2expansionchecks tests/car_expansion_checks.cpp)
  add_executable(gt2gt4visual tests/gt4_visual_audit.cpp)
  target_link_libraries(gt2gt4visual PRIVATE gt2vk gt2formats gt2career)
  add_executable(gt2menumodelaudit tests/menu_model_audit.cpp)
  add_executable(gt2stockcarcoverage tests/stock_car_coverage_audit.cpp)
  target_link_libraries(gt2stockcarcoverage PRIVATE gt2vk gt2export gt2formats gt2vfs)
  add_executable(gt2stocksurfaceaudit tests/stock_car_coverage_audit.cpp)
  target_compile_definitions(gt2stocksurfaceaudit PRIVATE GT2_SURFACE_AUDIT=1)
  target_link_libraries(gt2stocksurfaceaudit PRIVATE gt2vk gt2export gt2formats gt2vfs)
  add_executable(gt2stockliveryaudit tests/stock_livery_audit.cpp)
  target_link_libraries(gt2stockliveryaudit PRIVATE gt2vk gt2export gt2formats gt2vfs)
  set(GT2_ASSET_TEST_DISC "" CACHE PATH "Imported GT2 Simulation disc for stock car visual regressions")
  if(GT2_ASSET_TEST_DISC)
    add_test(NAME stock_car_coverage COMMAND gt2stockcarcoverage "${GT2_ASSET_TEST_DISC}" "${CMAKE_CURRENT_BINARY_DIR}/work/stock-car-coverage")
    add_test(NAME stock_car_livery COMMAND gt2stockliveryaudit "${GT2_ASSET_TEST_DISC}" "${CMAKE_CURRENT_BINARY_DIR}/work/stock-car-livery")
    add_test(NAME stock_car_surface COMMAND gt2stocksurfaceaudit "${GT2_ASSET_TEST_DISC}" "${CMAKE_CURRENT_BINARY_DIR}/work/stock-car-surface")
    set_tests_properties(stock_car_coverage stock_car_livery stock_car_surface PROPERTIES LABELS "visual;stock-car")
  endif()
  add_executable(gt2hdpictureregression tests/hd_picture_regression.cpp)
  target_link_libraries(gt2hdpictureregression PRIVATE gt2vk gt2formats)
  add_executable(gt2racerenderaudit tests/race_render_audit.cpp)
  add_executable(gt2paintprobechecks tests/paint_probe_checks.cpp)
  add_executable(gt2carmaterialaudit tests/car_material_render_audit.cpp)
  add_executable(gt2environmentaudit tests/gt4_environment_render_audit.cpp)
  target_link_libraries(gt2environmentaudit PRIVATE gt2vk gt2formats gt2gamelib)
  add_executable(gt2cabinsealaudit tests/gt4_cabin_seal_audit.cpp)
  add_executable(gt2windowaudit tests/cockpit_window_audit.cpp)
  target_link_libraries(gt2windowaudit PRIVATE gt2vk gt2formats)
  add_executable(gt2cabinpaintaudit tests/cabin_paint_audit.cpp)
  target_link_libraries(gt2cabinpaintaudit PRIVATE gt2vk gt2formats)
  add_executable(gt2cockpitmaterialaudit tests/cockpit_material_audit.cpp)
  target_link_libraries(gt2cockpitmaterialaudit PRIVATE gt2vk gt2formats)
  add_executable(gt2surfaceaudit tests/cockpit_surface_audit.cpp)
  target_link_libraries(gt2surfaceaudit PRIVATE gt2vk gt2formats)
  add_executable(gt2shapeaudit tests/cockpit_shape_audit.cpp)
  target_link_libraries(gt2shapeaudit PRIVATE gt2vk gt2formats)
    add_executable(gt2frameaudit tests/cockpit_frame_audit.cpp)
    target_link_libraries(gt2frameaudit PRIVATE gt2vk gt2formats)
    add_executable(gt2wallaudit tests/course_wall_audit.cpp)
    target_link_libraries(gt2wallaudit PRIVATE gt2formats)
  add_executable(gt2stockenvironmentchecks tests/stock_reflection_environment.cpp)
  target_link_libraries(gt2stockenvironmentchecks PRIVATE gt2vk gt2formats)
  add_executable(gt2stockwheelaudit tests/stock_wheel_clearance_audit.cpp)
  target_link_libraries(gt2stockwheelaudit PRIVATE gt2vk gt2formats)
  add_executable(gt2stockreflectionparity tests/stock_reflection_parity.cpp)
  target_link_libraries(gt2stockreflectionparity PRIVATE gt2vk gt2formats)
  add_executable(gt2groundaudit tests/gt4_ground_audit.cpp)
  target_link_libraries(gt2groundaudit PRIVATE gt2vk gt2formats)
  add_executable(gt2geometryaudit tests/gt4_geometry_audit.cpp)
  add_executable(gt2interioraudit tests/native_interior_audit.cpp)
  target_link_libraries(gt2interioraudit PRIVATE gt2vk gt2formats)
  add_executable(gt2paintwheelaudit tests/car_paint_wheel_audit.cpp)
  target_link_libraries(gt2paintwheelaudit PRIVATE gt2vk gt2formats)
  add_executable(gt2cockpitregression tests/cockpit_regression_audit.cpp)
  target_link_libraries(gt2cockpitregression PRIVATE gt2vk gt2formats)
  add_executable(gt2presentationaudit tests/cockpit_presentation_audit.cpp)
  add_executable(gt2reflectionregression tests/car_reflection_regression.cpp)
    add_executable(gt2showroomaudit tests/showroom_regression_audit.cpp)
    target_link_libraries(gt2showroomaudit PRIVATE gt2vk gt2formats)
  add_executable(gt2cockpitshopchecks tests/cockpit_shop_checks.cpp)
  target_link_libraries(gt2cockpitshopchecks PRIVATE gt2menu gt2career gt2formats gt2export)
  target_link_libraries(gt2reflectionregression PRIVATE gt2vk gt2formats)
  add_executable(gt2distancefadechecks tests/distance_fade_checks.cpp tools/gt2game/graphics_options.cpp)
  target_include_directories(gt2distancefadechecks PRIVATE src tests tools)
  target_link_libraries(gt2distancefadechecks PRIVATE gt2vk gt2formats gt2shell gt2export)
  add_test(NAME distance_fade_checks COMMAND gt2distancefadechecks)
  add_executable(gt2postfilterchecks tests/post_filter_checks.cpp tools/gt2game/graphics_options.cpp)
  target_include_directories(gt2postfilterchecks PRIVATE src tests tools)
  target_link_libraries(gt2postfilterchecks PRIVATE gt2vk gt2formats gt2shell gt2export)
  add_test(NAME post_filter_checks COMMAND gt2postfilterchecks)
  add_executable(gt2bloomchecks tests/bloom_checks.cpp tools/gt2game/graphics_options.cpp)
  target_include_directories(gt2bloomchecks PRIVATE src tests tools)
  target_link_libraries(gt2bloomchecks PRIVATE gt2vk gt2formats gt2shell gt2export)
  add_test(NAME bloom_checks COMMAND gt2bloomchecks)
  add_executable(gt2dofchecks tests/dof_checks.cpp tools/gt2game/graphics_options.cpp)
  target_include_directories(gt2dofchecks PRIVATE src tests tools)
  target_link_libraries(gt2dofchecks PRIVATE gt2vk gt2formats gt2shell gt2export)
  add_test(NAME dof_checks COMMAND gt2dofchecks)
  target_link_libraries(gt2presentationaudit PRIVATE gt2vk gt2formats gt2gamelib)
  target_link_libraries(gt2geometryaudit PRIVATE gt2vk gt2formats)
  target_link_libraries(gt2cabinsealaudit PRIVATE gt2vk gt2formats)
  add_executable(gt2nativecontractaudit tests/gt4_material_contract_audit.cpp)
  add_executable(gt2roadcontactaudit tests/gt4_road_contact_audit.cpp)
  target_link_libraries(gt2roadcontactaudit PRIVATE gt2vk gt2formats)
  target_link_libraries(gt2nativecontractaudit PRIVATE gt2vk gt2formats)
  add_executable(gt2nativerenderaudit tests/gt4_native_render_audit.cpp)
  target_link_libraries(gt2nativerenderaudit PRIVATE gt2vk gt2formats)
  target_link_libraries(gt2carmaterialaudit PRIVATE gt2vk gt2formats)
  target_link_libraries(gt2paintprobechecks PRIVATE gt2vk gt2formats)
  target_link_libraries(gt2racerenderaudit PRIVATE gt2vk gt2formats gt2menu gt2career)
  target_link_libraries(gt2menumodelaudit PRIVATE gt2vk gt2arcade gt2menu gt2career gt2formats)
  add_executable(gt2paintdepthaudit tests/paint_depth_audit.cpp)
  target_link_libraries(gt2paintdepthaudit PRIVATE gt2vk)
  add_test(NAME native_material_depth_audit COMMAND gt2paintdepthaudit work/native-material-depth)
  add_test(NAME native_material_depth_general_audit COMMAND gt2paintdepthaudit work/native-material-depth-general)
  set_tests_properties(native_material_depth_general_audit PROPERTIES ENVIRONMENT "GT2_AUDIT_GENERAL_MODEL_SHADER=1")
  target_link_libraries(gt2expansionchecks PRIVATE gt2menu gt2career gt2formats)
  add_test(NAME car_expansion_checks COMMAND gt2expansionchecks)
  add_executable(gt2modelsetchecks tests/model_set_checks.cpp)
  add_executable(gt2tracksurface tests/track_surface_audit.cpp)
  target_link_libraries(gt2tracksurface PRIVATE gt2gamelib gt2formats)
  add_executable(gt2staticcourseaudit tests/static_course_cache_audit.cpp)
  target_link_libraries(gt2staticcourseaudit PRIVATE gt2vfs gt2formats gt2vk)
  add_executable(gt2courserender tests/track_render_audit.cpp)
  target_link_libraries(gt2courserender PRIVATE gt2vfs gt2formats gt2vk)
  add_executable(gt2gt4courseaudit tests/gt4_course_visibility_audit.cpp)
  target_link_libraries(gt2gt4courseaudit PRIVATE gt2vfs gt2formats gt2vk)
  add_executable(gt2bodyreflectionaudit tests/body_reflection_audit.cpp)
  target_link_libraries(gt2bodyreflectionaudit PRIVATE gt2vfs gt2formats gt2vk)
  add_executable(gt2courseviews tests/course_view_audit.cpp)
  target_link_libraries(gt2courseviews PRIVATE gt2vfs gt2formats gt2vk)
  target_link_libraries(gt2modelsetchecks PRIVATE gt2formats gt2shell)
  add_test(NAME gt4_model_set_checks COMMAND gt2modelsetchecks)
  add_executable(gt2assetchecks tests/asset_checks.cpp)
  target_compile_definitions(gt2assetchecks PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(gt2assetchecks PRIVATE gt2export gt2audio gt2shell)
  add_test(NAME asset_geometry_checks COMMAND gt2assetchecks)
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(NAME native_wheel_pose_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_gt4_wheel_pose.py)
    add_test(NAME native_instance_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/native_instance_checks.py)
    add_test(NAME quest_import_access_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/quest_import_access_checks.py)
    add_test(NAME gt4_import_package_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/gt4_import_package_checks.py)
    add_test(NAME gt4_pack_install_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/gt4_pack_install_checks.py)
    add_test(NAME quest_gt4_bundle_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/quest_gt4_bundle_checks.py)
    add_test(NAME vr_package_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/vr_package_checks.py)
    add_test(NAME prepare_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/prepare_checks.py $<TARGET_FILE:gt2install>)
    if(WIN32)
      add_test(NAME windows_first_run_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_first_run_checks.py)
      add_test(NAME windows_dependency_zip_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_dependency_zip_checks.py)
      add_test(NAME windows_import_completion_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_import_completion_checks.py)
      add_test(NAME quest_mod_install_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/quest_mod_install_checks.py)
      add_test(NAME windows_quest_gt4_install_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_quest_gt4_install_checks.py)
    endif()
    add_test(NAME backdrop_runner_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/backdrop_runner_checks.py)
    add_test(NAME backdrop_followup_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/backdrop_followup_checks.py)
    add_test(NAME cockpit_window_runner_checks COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/cockpit_window_runner_checks.py)
  endif()
  add_executable(gt2hdchecks tests/hd_checks.cpp)
  target_link_libraries(gt2hdchecks PRIVATE gt2formats gt2shell)
  add_test(NAME hd_media_checks COMMAND gt2hdchecks)
  add_executable(gt2vrchecks tests/vr_checks.cpp src/platform/xr/vr_rig.cpp src/platform/xr/vr_driving.cpp)
  target_include_directories(gt2vrchecks PRIVATE src)
  add_test(NAME vr_rig_checks COMMAND gt2vrchecks)
  add_executable(gt2drivingchecks tests/driving_checks.cpp src/platform/xr/vr_driving.cpp)
  target_link_libraries(gt2drivingchecks PRIVATE gt2formats)
  add_test(NAME vr_driving_checks COMMAND gt2drivingchecks)
  add_executable(gt2expandedgaragechecks tests/expanded_career_garage_checks.cpp)
  target_link_libraries(gt2expandedgaragechecks PRIVATE gt2career gt2formats gt2shell)
  add_test(NAME expanded_career_garage_checks COMMAND gt2expandedgaragechecks)
  add_executable(gt2questchecks tests/quest_features_checks.cpp)
  target_link_libraries(gt2questchecks PRIVATE gt2career gt2formats)
  add_test(NAME quest_career_checks COMMAND gt2questchecks)
endif()

if(WIN32 AND BUILD_TESTING)
  add_executable(gt2cockpitwindowdepthaudit tests/cockpit_window_intrusion240_audit.cpp)
  target_link_libraries(gt2cockpitwindowdepthaudit PRIVATE gt2vk gt2formats)
  add_executable(gt2cockpitbackingchecks tests/cockpit_backing_fit_checks.cpp)
  target_include_directories(gt2cockpitbackingchecks PRIVATE src src/gt2view)
  add_test(NAME cockpit_backing_checks COMMAND gt2cockpitbackingchecks)
endif()

if(BUILD_TESTING AND TARGET gt2vk AND NOT ANDROID AND NOT EMSCRIPTEN)
  if(TARGET gt2xr)
    add_executable(gt2authoredcaraudit tests/authored_car_audit.cpp)
    target_link_libraries(gt2authoredcaraudit PRIVATE gt2vk gt2xr gt2formats gt2export)
  endif()
  add_executable(gt2authoredfitaudit tests/authored_fit_audit.cpp)
  target_link_libraries(gt2authoredfitaudit PRIVATE gt2vk gt2formats gt2export)
endif()

if(BUILD_TESTING AND TARGET gt2vk AND NOT ANDROID AND NOT EMSCRIPTEN)
  add_executable(gt2sponsorpackaudit tests/sponsor_pack_audit.cpp)
  target_link_libraries(gt2sponsorpackaudit PRIVATE gt2vk gt2export)
  add_executable(gt2generatedtexturechecks tests/generated_texture_checks.cpp)
  target_link_libraries(gt2generatedtexturechecks PRIVATE gt2vk gt2export)
  add_test(NAME generated_texture_mono_checks COMMAND gt2generatedtexturechecks --mono)
  # macOS ships a flat client; its virtual Intel GPU cannot render MSAA array attachments.
  if(NOT APPLE)
    add_test(NAME generated_texture_checks COMMAND gt2generatedtexturechecks)
  endif()
endif()

if(BUILD_TESTING AND NOT ANDROID)
  add_executable(gt2startgriddiscchecks tests/start_grid_disc_checks.cpp)
  target_link_libraries(gt2startgriddiscchecks PRIVATE gt2gamelib)
endif()

if(TARGET gt4vehiclebridge)
  add_library(gt4gt2surface STATIC tools/gt4import/gt2_course_surface.cpp)
  target_include_directories(gt4gt2surface PUBLIC tools/gt4import)
  target_link_libraries(gt4gt2surface PUBLIC gt2gamelib gt4physicskernel)
  if(BUILD_TESTING AND NOT ANDROID AND NOT EMSCRIPTEN)
    add_executable(gt4gt2surfacechecks tests/gt4_gt2_surface_checks.cpp)
    target_link_libraries(gt4gt2surfacechecks PRIVATE gt4gt2surface)
    add_executable(gt4gt2vehiclechecks tests/gt4_gt2_vehicle_checks.cpp)
    target_link_libraries(gt4gt2vehiclechecks PRIVATE gt4gt2surface gt4vehiclebridge)
  endif()
  add_library(gt4racebridge STATIC tools/gt4import/race_bridge.cpp)
  target_link_libraries(gt4racebridge PUBLIC gt4vehiclebridge gt4gt2surface gt2gamelib)
  if(BUILD_TESTING AND NOT ANDROID AND NOT EMSCRIPTEN)
    add_executable(gt4gt2racechecks tests/gt4_gt2_race_checks.cpp)
    target_link_libraries(gt4gt2racechecks PRIVATE gt4racebridge)
    add_executable(gt4gt2catalogchecks tests/gt4_gt2_catalog_checks.cpp)
    target_link_libraries(gt4gt2catalogchecks PRIVATE gt4racebridge)
    add_executable(gt4gt2careerchecks tests/gt4_gt2_career_checks.cpp)
    target_link_libraries(gt4gt2careerchecks PRIVATE gt4racebridge gt2career)
    add_executable(gt4gt2modechecks tests/gt4_gt2_mode_checks.cpp tools/gt2game/native_race.cpp)
    target_compile_definitions(gt4gt2modechecks PRIVATE GT2_NATIVE_GT4=1)
    target_link_libraries(gt4gt2modechecks PRIVATE gt4racebridge)
    add_executable(gt4gt2attachchecks tests/gt4_gt2_attach_checks.cpp tools/gt2game/native_race.cpp)
    target_compile_definitions(gt4gt2attachchecks PRIVATE GT2_NATIVE_GT4=1)
    target_link_libraries(gt4gt2attachchecks PRIVATE gt4racebridge)
    set(GT2_NATIVE_TEST_DISC "" CACHE PATH "Imported GT2 disc for native physics adapter checks")
    set(GT2_NATIVE_TEST_DATA "" CACHE PATH "Prepared native GT4 physics data for adapter checks")
    if(GT2_NATIVE_TEST_DISC AND GT2_NATIVE_TEST_DATA)
      add_test(NAME native_gt2_surfaces COMMAND gt4gt2surfacechecks "${GT2_NATIVE_TEST_DISC}" --all)
      add_test(NAME native_gt2_vehicle COMMAND gt4gt2vehiclechecks "${GT2_NATIVE_TEST_DISC}" "${GT2_NATIVE_TEST_DATA}")
      add_test(NAME native_gt2_race COMMAND gt4gt2racechecks "${GT2_NATIVE_TEST_DISC}" "${GT2_NATIVE_TEST_DATA}" seattle 7800 varied)
      add_test(NAME native_gt2_traffic COMMAND gt4gt2racechecks "${GT2_NATIVE_TEST_DISC}" "${GT2_NATIVE_TEST_DATA}" seattle 1700 traffic)
      add_test(NAME native_gt2_modes COMMAND gt4gt2modechecks "${GT2_NATIVE_TEST_DISC}" "${GT2_NATIVE_TEST_DATA}" seattle)
      add_test(NAME native_gt2_dirt_handling COMMAND gt4gt2modechecks "${GT2_NATIVE_TEST_DISC}" "${GT2_NATIVE_TEST_DATA}" handling)
      add_test(NAME native_gt2_rally_modes COMMAND gt4gt2modechecks "${GT2_NATIVE_TEST_DISC}" "${GT2_NATIVE_TEST_DATA}" tahiti_d_new)
      add_test(NAME native_gt2_attach COMMAND gt4gt2attachchecks "${GT2_NATIVE_TEST_DISC}" "${GT2_NATIVE_TEST_DATA}")
      add_test(NAME native_gt2_career COMMAND gt4gt2careerchecks "${GT2_NATIVE_TEST_DISC}" "${GT2_NATIVE_TEST_DATA}")
      add_test(NAME native_gt2_catalog COMMAND gt4gt2catalogchecks "${GT2_NATIVE_TEST_DISC}" "${GT2_NATIVE_TEST_DATA}")
      add_test(NAME native_gt2_career_win COMMAND gt4gt2careerchecks "${GT2_NATIVE_TEST_DISC}" "${GT2_NATIVE_TEST_DATA}" seattle solo)
      set_tests_properties(native_gt2_dirt_handling native_gt2_modes native_gt2_rally_modes native_gt2_surfaces native_gt2_vehicle native_gt2_race native_gt2_traffic native_gt2_attach native_gt2_career native_gt2_career_win native_gt2_catalog
        PROPERTIES LABELS "native-gt2" TIMEOUT 900)
    endif()

  endif()
endif()
if(TARGET gt2game)
add_executable(gt2expandedcontactchecks tests/expanded_contact_checks.cpp)
target_link_libraries(gt2expandedcontactchecks PRIVATE gt2gamelib gt2career)
add_test(NAME expanded_contact_checks COMMAND gt2expandedcontactchecks)
endif()

if(TARGET gt2game)
  target_sources(gt2game PRIVATE tools/gt2game/native_race.cpp)
  if(TARGET gt4racebridge)
    target_link_libraries(gt2game PRIVATE gt4racebridge)
    target_compile_definitions(gt2game PRIVATE GT2_NATIVE_GT4=1)
  endif()
endif()

if(BUILD_TESTING AND NOT ANDROID)
  add_executable(gt2coursefilterchecks tests/course_cutout_rate_checks.cpp)
  target_include_directories(gt2coursefilterchecks PRIVATE src)
  add_test(NAME gt4_course_cutout_rate COMMAND gt2coursefilterchecks)
endif()

if(BUILD_TESTING AND NOT ANDROID AND NOT EMSCRIPTEN)
  add_executable(gt4trackchecks tests/gt4_track_checks.cpp)
  target_link_libraries(gt4trackchecks PRIVATE gt2gamelib gt2formats gt2camera)
endif()
