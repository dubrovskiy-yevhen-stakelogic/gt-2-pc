cmake_minimum_required(VERSION 3.22)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(gt4import LANGUAGES CXX)
  set(CMAKE_CXX_STANDARD 20)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  if(MSVC)
    add_compile_options(/W4 /WX /permissive- /utf-8)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
  else()
    add_compile_options(-Wall -Wextra -Werror -Wno-missing-field-initializers -Wno-unused-const-variable)
  endif()
endif()

add_library(gt4importformats STATIC
  native/gt4formats/common.cpp
  native/gt4formats/car4.cpp
  native/gt4formats/mdls.cpp
  native/gt4formats/tex1.cpp
  native/game/math/vu0_matrix.cpp
  native/ee/fpu.cpp
  native/ee/vu_float.cpp
  native/specdb/specdb.cpp)
target_include_directories(gt4importformats PUBLIC native)
if(MSVC)
  target_compile_options(gt4importformats PRIVATE /W4 /permissive- /utf-8)
  target_compile_definitions(gt4importformats PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

add_executable(gt4assettool asset_main.cpp)
add_executable(gt4nativemetadata ../../scripts/gt4_native_metadata.cpp)
add_executable(gt4materialmetadata ../../scripts/gt4_material_metadata.cpp)
add_executable(gt4specdbexport specdb_export.cpp)
add_library(gt4showroomphysics STATIC
  native/game/menu/garage_car.cpp
  native/game/physics/carparams.cpp
  native/game/physics/carparams_init.cpp
  native/game/physics/carparams_specdb.cpp
  native/game/physics/wheel_ground.cpp
  native/game/physics/steering.cpp
  native/game/physics/drivetrain.cpp
  native/game/physics/engine.cpp
  native/game/math/libm.cpp
  native/game/math/geom.cpp
  native/game/math/trig.cpp
  native/game/math/quat.cpp)
target_link_libraries(gt4showroomphysics PUBLIC gt4importformats)
add_executable(gt4showroomexport showroom_export.cpp)
target_link_libraries(gt4showroomexport PRIVATE gt4showroomphysics)
set_target_properties(gt4showroomexport PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
foreach(target IN ITEMS gt4assettool gt4nativemetadata gt4materialmetadata gt4specdbexport)
  target_link_libraries(${target} PRIVATE gt4importformats)
  set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endforeach()

add_custom_target(gt4-import-tools DEPENDS gt4assettool gt4nativemetadata gt4materialmetadata gt4specdbexport gt4showroomexport)

# Native controller kernel, kept separate from GT2 state and rendering.
add_library(gt4aikernel STATIC native/game/physics/ai_driver.cpp native/game/physics/ai_line.cpp native/game/race/ai_params.cpp native/game/course/line_set.cpp)
target_link_libraries(gt4aikernel PUBLIC gt4showroomphysics)

if(BUILD_TESTING AND NOT ANDROID AND NOT EMSCRIPTEN)
  add_executable(gt4aikernelchecks ../../tests/gt4_ai_kernel_checks.cpp)
  target_link_libraries(gt4aikernelchecks PRIVATE gt4aikernel)
  set_target_properties(gt4aikernelchecks PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  add_test(NAME gt4_ai_kernel_checks COMMAND gt4aikernelchecks)
endif()

add_library(gt4physicskernel STATIC
  native/game/course/runway.cpp
  native/game/physics/car_update.cpp
  native/game/physics/car_step.cpp
  native/game/physics/controller_feedback.cpp
  native/game/physics/engine_sound.cpp
  native/game/physics/tyre_sound.cpp
  native/game/physics/surface_effects.cpp
  native/game/physics/drivetrain_step.cpp
  native/game/physics/drivetrain_split.cpp
  native/game/physics/ev_drive.cpp
  native/game/physics/hybrid_drive.cpp
  native/game/physics/carsetup.cpp
  native/game/race/dynamics.cpp
  native/game/physics/motion.cpp
  native/game/physics/tyre_forces.cpp
  native/game/physics/wheel_forces.cpp
  native/game/physics/suspension.cpp
  native/game/physics/contact.cpp
  native/game/physics/speed_update.cpp
  native/game/physics/engine_speed.cpp
  native/game/physics/gearbox.cpp
  native/game/physics/tyre_state.cpp
  native/game/physics/driver_aids.cpp
  native/game/physics/car_pairs.cpp
)
target_link_libraries(gt4physicskernel PUBLIC gt4aikernel)
# The upstream drivetrain port retains an unused Rpm helper. Keep its source
# byte-identical for oracle provenance while retaining all other -Werror checks.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  set_source_files_properties(native/game/physics/drivetrain_split.cpp
    PROPERTIES COMPILE_OPTIONS "-Wno-unused-function")
endif()

if(BUILD_TESTING AND NOT ANDROID AND NOT EMSCRIPTEN)
  add_executable(gt4physicskernelchecks ../../tests/gt4_physics_kernel_checks.cpp)
  target_link_libraries(gt4physicskernelchecks PRIVATE gt4physicskernel)
  set_target_properties(gt4physicskernelchecks PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  add_test(NAME gt4_physics_kernel_checks COMMAND gt4physicskernelchecks)
endif()

if(BUILD_TESTING AND NOT ANDROID AND NOT EMSCRIPTEN)
  add_executable(gt4surfacechecks ../../tests/gt4_surface_checks.cpp)
  target_link_libraries(gt4surfacechecks PRIVATE gt4physicskernel)
  set_target_properties(gt4surfacechecks PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()

# Complete original dynamics call graph, including native input and race-state callees.
add_library(gt4dynamicskernel STATIC
  native/game/camera/camera_designer.cpp
  native/game/camera/camera_pit.cpp
  native/game/camera/camera_render.cpp
  native/game/camera/camera_view.cpp
  native/game/course/progress.cpp
  native/game/heap/heap.cpp
  native/game/math/decimal_text.cpp
  native/game/menu/rng.cpp
  native/game/physics/active_aero.cpp
  native/game/physics/ai_line_build.cpp
  native/game/physics/car_driver.cpp
  native/game/physics/car_driver_body.cpp
  native/game/physics/car_driver_class3.cpp
  native/game/physics/car_driver_modes.cpp
  native/game/physics/car_driver_steer.cpp
  native/game/physics/car_input.cpp
  native/game/physics/collision_solver.cpp
  native/game/physics/dynamics_step.cpp
  native/game/physics/pit_rebuild.cpp
  native/game/physics/pit_rules.cpp
  native/game/physics/pit_stop.cpp
  native/game/physics/player_input.cpp
  native/game/physics/race_gaps.cpp
  native/game/physics/solver.cpp
  native/game/physics/spec_pulse.cpp
  native/game/physics/step_misc.cpp
  native/game/physics/throttle_limits.cpp
  native/game/physics/wheel_contact.cpp
  native/game/physics/wheel_probe.cpp
  native/game/race/audio_trace.cpp
  native/game/race/car_afterfire.cpp
  native/game/race/car_audio_spatial.cpp
  native/game/race/car_audio_state.cpp
  native/game/race/car_model.cpp
  native/game/race/car_names.cpp
  native/game/race/car_setup_host.cpp
  native/game/race/course_animation.cpp
  native/game/race/display_construct.cpp
  native/game/race/display_frame.cpp
  native/game/race/display_instruments.cpp
  native/game/race/display_layout.cpp
  native/game/race/display_messages.cpp
  native/game/race/display_options.cpp
  native/game/race/display_reset.cpp
  native/game/race/display_start.cpp
  native/game/race/display_timing.cpp
  native/game/race/display_update.cpp
  native/game/race/license_judge.cpp
  native/game/race/model_expression.cpp
  native/game/race/model_instance.cpp
  native/game/race/model_update.cpp
  native/game/race/model_vertices.cpp
  native/game/race/params.cpp
  native/game/race/pause_flow.cpp
  native/game/race/pit_menu.cpp
  native/game/race/race_car_files.cpp
  native/game/race/race_carparams.cpp
  native/game/race/race_music.cpp
  native/game/race/race_setup.cpp
  native/game/race/race_vf27.cpp
  native/game/race/race_vf28.cpp
  native/game/race/race_vf38.cpp
  native/game/race/replay_bindings.cpp
  native/game/race/replay_helpers.cpp
  native/game/race/replay_model.cpp
  native/game/race/replay_transition.cpp
  native/game/race/result_bindings.cpp
  native/game/race/result_flow.cpp
  native/game/race/result_lifecycle.cpp
  native/game/race/session_bindings.cpp
  native/game/race/session_dispatch.cpp
  native/game/race/session_events.cpp
  native/game/race/session_finish.cpp
  native/game/race/session_freerun.cpp
  native/game/race/session_host.cpp
  native/game/race/session_laps.cpp
  native/game/specdb_guest/specdb_guest.cpp
  native/game/strobe/actions.cpp
  native/game/strobe/asset.cpp
  native/game/strobe/constants.cpp
  native/game/strobe/construct.cpp
  native/game/strobe/heap_storage.cpp
  native/game/strobe/input.cpp
  native/game/strobe/object_init.cpp
  native/game/strobe/properties.cpp
  native/game/strobe/runtime.cpp
  native/game/strobe/scene.cpp
  native/game/strobe/sound.cpp
  native/game/strobe/sprite_members.cpp
  native/game/strobe/storage.cpp
  native/game/strobe/text.cpp
  native/game/strobe/timeline.cpp
  native/game/strobe/value.cpp
  native/gt4audio/adpcm.cpp
  native/gt4audio/containers.cpp
  native/gt4audio/core_image.cpp
  native/gt4audio/engine_sound.cpp
  native/gt4audio/sddrv.cpp
  native/gt4audio/spu.cpp
)
target_link_libraries(gt4dynamicskernel PUBLIC gt4physicskernel)

target_sources(gt4dynamicskernel PRIVATE
  native/game/camera/camera_manager.cpp
  native/game/camera/camera_onboard.cpp
  native/game/camera/camera_pathanim.cpp
  native/game/camera/camera_setup.cpp
  native/game/race/race_setup_tables.cpp
)

add_library(gt4vehiclebridge STATIC vehicle_arena.cpp vehicle_awareness.cpp)
target_include_directories(gt4vehiclebridge PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gt4vehiclebridge PUBLIC gt4dynamicskernel)
if(BUILD_TESTING AND NOT ANDROID AND NOT EMSCRIPTEN)
  add_executable(gt4vehiclechecks ../../tests/gt4_vehicle_checks.cpp)
  target_link_libraries(gt4vehiclechecks PRIVATE gt4vehiclebridge)
  set_target_properties(gt4vehiclechecks PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()
