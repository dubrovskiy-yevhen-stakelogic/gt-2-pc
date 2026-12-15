find_package(Vulkan 1.3 REQUIRED COMPONENTS glslc)
set(GT2_GLSLC ${Vulkan_GLSLC_EXECUTABLE})
set(GT2VK_SHADER_DIR "${CMAKE_CURRENT_BINARY_DIR}/shaders")
file(MAKE_DIRECTORY "${GT2VK_SHADER_DIR}")
set(GT2VK_SHADER_OUTPUTS)
foreach(shader warp.vert warp.frag scene.vert scene_environment.vert scene.frag scene_course.frag scene_cached.frag scene_cached_blend.frag scene_model.frag scene_model_diffuse.frag scene_model_glass.frag scene_ui.frag scene_controls.frag composite.vert composite.frag bloom.frag dof.frag)
  set(out "${GT2VK_SHADER_DIR}/${shader}.inc")
  add_custom_command(OUTPUT "${out}"
    COMMAND Vulkan::glslc -O -mfmt=c -o "${out}" "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/${shader}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/${shader}"
      "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/texture_mips.glsl" "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/scene_cached_common.glsl"
      "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/paint_clearcoat.glsl" "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/authored_glass.glsl"
      "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/distance_fade.glsl"
      "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/scene_model_common.glsl"
      "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/native_model_vertex.glsl"
      "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/native_model_fragment.glsl"
      "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/scene_vertex_layout.h" VERBATIM)
  list(APPEND GT2VK_SHADER_OUTPUTS "${out}")
endforeach()
set(dof_ms "${GT2VK_SHADER_DIR}/dof_ms.frag.inc")
add_custom_command(OUTPUT "${dof_ms}"
  COMMAND Vulkan::glslc -DGT2_MS_DEPTH -O -mfmt=c -o "${dof_ms}" "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/dof.frag"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/gt2view/shaders/dof.frag" VERBATIM)
list(APPEND GT2VK_SHADER_OUTPUTS "${dof_ms}")
include(cmake/stereo-shaders.cmake)
add_library(gt2vk STATIC
  src/gt2view/vk_context_sdl.cpp src/gt2view/vk_capabilities.cpp src/gt2view/vk_scene_renderer.cpp src/gt2view/render_capture.cpp
  src/gt2view/decoded_textures.cpp src/gt2view/hd_ui.cpp src/gt2view/stereo_foveation.cpp
  src/gt2view/hud.cpp src/gt2view/particles.cpp src/gt2view/procedural_cockpit.cpp
  src/gt2view/glow.cpp src/gt2view/menu_view.cpp src/gt2view/title_view.cpp
  src/gt2view/panel_view.cpp src/gt2view/race_overlay_screens.cpp src/gt2view/movie_view.cpp
  ${GT2VK_SHADER_OUTPUTS})
include(cmake/vr-hand-assets.cmake)
target_include_directories(gt2vk PRIVATE "${GT2VK_SHADER_DIR}")
target_link_libraries(gt2vk PUBLIC gt2export gt2gamelib Vulkan::Vulkan PRIVATE SDL2::SDL2)
add_library(gt2os STATIC src/platform/os/paths_sdl.cpp)
target_include_directories(gt2os PUBLIC src)
target_link_libraries(gt2os PRIVATE SDL2::SDL2)
add_library(gt2inputdev STATIC src/platform/input/input_system_sdl.cpp)
target_link_libraries(gt2inputdev PUBLIC gt2input PRIVATE SDL2::SDL2)
# These mathematical helpers are used by common camera/menu code even in flat mode.
add_library(gt2flatcamera STATIC src/platform/xr/vr_rig.cpp src/platform/xr/vr_driving.cpp)
target_include_directories(gt2flatcamera PUBLIC src)
file(GLOB GT2GAME_CPP CONFIGURE_DEPENDS tools/gt2game/*.cpp)
list(FILTER GT2GAME_CPP EXCLUDE REGEX "/game_window_(win32|xr|android|web)\\.cpp$")
add_executable(gt2game ${GT2GAME_CPP} ${GT2_DEV_DUMP_SOURCES})
target_link_libraries(gt2game PRIVATE gt2lan gt2vfs gt2formats gt2export gt2gamelib gt2audio gt2career
  gt2menu gt2shell gt2screens gt2camera gt2arcade gt2vk gt2inputdev gt2os gt2flatcamera SDL2::SDL2)
find_package(Threads REQUIRED)
target_link_libraries(gt2audio PRIVATE Threads::Threads)
if(BUILD_TESTING)
  add_executable(gt2hduipolicychecks tests/hd_ui_policy_checks.cpp)
  target_link_libraries(gt2hduipolicychecks PRIVATE gt2vk)
  add_test(NAME hd_ui_policy_checks COMMAND gt2hduipolicychecks)
  add_executable(gt2sdlchecks tests/sdl_checks.cpp)
  target_link_libraries(gt2sdlchecks PRIVATE gt2inputdev gt2audio SDL2::SDL2)
  add_test(NAME sdl_platform_checks COMMAND gt2sdlchecks)
  add_executable(gt2msaa2daudit tests/msaa_2d_audit.cpp)
  target_include_directories(gt2msaa2daudit PRIVATE src tests)
  target_link_libraries(gt2msaa2daudit PRIVATE gt2vk)
  # GitHub's macOS runners have no Metal device, so MoltenVK cannot run this.
  if(NOT APPLE)
    add_test(NAME msaa_2d_audit COMMAND gt2msaa2daudit)
  endif()
  add_test(NAME msaa_2d_audit_compatibility COMMAND gt2msaa2daudit)
  set_tests_properties(msaa_2d_audit_compatibility PROPERTIES ENVIRONMENT "GT2_VK_RENDERPASS=1")
  add_executable(gt2vertexarenachecks tests/vertex_arena_checks.cpp)
  target_include_directories(gt2vertexarenachecks PRIVATE src tests)
  target_link_libraries(gt2vertexarenachecks PRIVATE gt2vk gt2formats)
  # GitHub's macOS runners have no Metal device, so MoltenVK cannot run this.
  if(NOT APPLE)
    add_test(NAME vertex_arena_checks COMMAND gt2vertexarenachecks)
  endif()
endif()
