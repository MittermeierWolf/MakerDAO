cmake_minimum_required(VERSION 3.24)

project(dao_port_native VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DAO_BUILD_TESTS "Build the native test executables" ON)
option(DAO_SANITIZERS "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(DAO_FUZZERS "Build libFuzzer entry points (requires Clang; enables ASan/UBSan)" OFF)

if(DAO_FUZZERS AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "DAO_FUZZERS=ON requires Clang/Clang++ (libFuzzer)")
endif()
if(DAO_SANITIZERS OR DAO_FUZZERS)
  if(MSVC)
    message(FATAL_ERROR "DAO_SANITIZERS/DAO_FUZZERS require GCC or Clang")
  endif()
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
  message(STATUS "dao: AddressSanitizer + UndefinedBehaviorSanitizer enabled")
endif()

find_package(ZLIB REQUIRED)

# Jolt Physics (MIT) — rigid-body solver, vendored under third_party/JoltPhysics.
# Only the core library is built: GPU compute (hair/cloth shaders), samples,
# tests, install rules, LTO and -Werror are all off so it stays a plain C++17
# static library. Rigid bodies are all DAO needs.
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
set(ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(GENERATE_DEBUG_SYMBOLS OFF CACHE BOOL "" FORCE)
set(JPH_USE_VK OFF CACHE BOOL "" FORCE)
set(JPH_USE_DX12 OFF CACHE BOOL "" FORCE)
set(JPH_USE_MTL OFF CACHE BOOL "" FORCE)
set(JPH_USE_WGPU OFF CACHE BOOL "" FORCE)
set(JPH_USE_CPU_COMPUTE OFF CACHE BOOL "" FORCE)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
# UBSan's vptr check needs C++ typeinfo for polymorphic Jolt classes; Jolt disables
# RTTI by default, which otherwise leaves undefined typeinfo symbols at link time.
if(DAO_SANITIZERS OR DAO_FUZZERS)
  set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
endif()
add_subdirectory(third_party/JoltPhysics/Build)

function(dao_enable_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive-)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
  endif()
endfunction()

add_library(dao_core STATIC
  src/content/campaign.cpp
  src/content/catalog.cpp
  src/content/container.cpp
  src/content/resource_index.cpp
  src/content/resource_manager.cpp
  src/content/ncs.cpp
  src/content/script_ldf.cpp
  src/content/script_vm.cpp
  src/content/dialog.cpp
  src/content/dialog_session.cpp
  src/content/plot_table.cpp
  src/content/savegame.cpp
  src/content/talk_table.cpp
  src/content/talk_table_set.cpp
  src/platform/platform.cpp
  src/gff3/gff3.cpp
  src/gff4/gff4.cpp
  src/audio/adpcm.cpp
  src/audio/fev.cpp
  src/audio/fsb.cpp
  src/physics/opf_scene.cpp
  src/physics/phy_scene.cpp
  src/physics/pose.cpp
  src/physics/world.cpp
  src/physics/world_builder.cpp
  src/render/dds.cpp
  src/render/placement.cpp
  src/render/render.cpp
  src/ui/font_face.cpp
  src/ui/game_menu.cpp
  src/ui/save_menu.cpp
  src/runtime/runtime.cpp
  src/world/area_collision.cpp
  src/world/area_layout.cpp
  src/world/area_objects.cpp
  src/world/appearance.cpp
  src/world/body_parts.cpp
  src/world/actor_binding.cpp
  src/world/area_templates.cpp
  src/world/trigger_state.cpp
  src/world/trigger_volume.cpp
  src/world/area_scene.cpp
  src/world/material.cpp
  src/world/mesh.cpp
  src/world/model.cpp
  src/world/animation.cpp
  src/world/cutscene.cpp
  src/world/stage.cpp
  src/world/curve.cpp
  src/world/cutscene_playback.cpp
  src/world/facefx.cpp
  src/world/cub.cpp
  src/world/assembly.cpp
  src/world/actor_collision.cpp
  src/world/placeable_collision.cpp
  src/world/dialog.cpp
  src/world/model_collision.cpp
  src/world/nav_grid.cpp
  src/world/nav_path.cpp
  src/world/navigation.cpp
  src/world/room_layout.cpp
  src/world/skinning.cpp
  src/xml/xml.cpp
)

# Keep the native core's double arithmetic bit-identical to the Python oracle:
# Jolt exports PUBLIC -mfma, and at -O3 the compiler would otherwise contract
# a*b+c into an FMA (1-ulp differences that break the parity digests).
if(NOT MSVC)
  target_compile_options(dao_core PRIVATE -ffp-contract=off)
endif()

# FreeType is optional: it gives the overlays a real typeface at any resolution, and the
# build falls back to the bitmap font when it is not installed.
find_package(Freetype QUIET)
if(Freetype_FOUND)
  target_compile_definitions(dao_core PUBLIC DAO_HAVE_FREETYPE=1)
  target_link_libraries(dao_core PUBLIC Freetype::Freetype)
  message(STATUS "dao: FreeType ${FREETYPE_VERSION_STRING} found, overlay text uses a real font")
else()
  message(STATUS "dao: FreeType not found, overlay text falls back to the 5x7 bitmap font")
endif()


# Vulkan backend is optional: the software backend always builds, and the GPU
# path only compiles when a Vulkan loader, glslc and python are available.
find_package(Vulkan QUIET)
find_program(GLSLC_EXECUTABLE glslc)
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Vulkan_FOUND AND GLSLC_EXECUTABLE AND Python3_Interpreter_FOUND)
  set(DAO_SPIRV_DIR ${CMAKE_CURRENT_BINARY_DIR}/shaders)
  set(DAO_SPIRV_VERT ${DAO_SPIRV_DIR}/dao_simple.vert.spv)
  set(DAO_SPIRV_FRAG ${DAO_SPIRV_DIR}/dao_simple.frag.spv)
  add_custom_command(
    OUTPUT ${DAO_SPIRV_VERT}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${DAO_SPIRV_DIR}
    COMMAND ${GLSLC_EXECUTABLE} -fshader-stage=vert
            ${CMAKE_CURRENT_SOURCE_DIR}/shaders/dao_simple.vert -o ${DAO_SPIRV_VERT}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/dao_simple.vert
    COMMENT "Compiling dao_simple.vert")
  add_custom_command(
    OUTPUT ${DAO_SPIRV_FRAG}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${DAO_SPIRV_DIR}
    COMMAND ${GLSLC_EXECUTABLE} -fshader-stage=frag
            ${CMAKE_CURRENT_SOURCE_DIR}/shaders/dao_simple.frag -o ${DAO_SPIRV_FRAG}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/dao_simple.frag
    COMMENT "Compiling dao_simple.frag")
  set(DAO_SHADERS_HEADER ${CMAKE_CURRENT_BINARY_DIR}/generated/dao/render/shaders_generated.hpp)
  add_custom_command(
    OUTPUT ${DAO_SHADERS_HEADER}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_spirv.py
            ${DAO_SPIRV_VERT} ${DAO_SPIRV_FRAG} ${DAO_SHADERS_HEADER}
    DEPENDS ${DAO_SPIRV_VERT} ${DAO_SPIRV_FRAG}
            ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_spirv.py
    COMMENT "Embedding SPIR-V shaders")

  target_sources(dao_core PRIVATE src/render/vulkan.cpp ${DAO_SPIRV_VERT} ${DAO_SPIRV_FRAG}
                                 ${DAO_SHADERS_HEADER})
  # PUBLIC: tools that present through the backend need the Vulkan types from
  # dao/render/vulkan.hpp.
  target_compile_definitions(dao_core PUBLIC DAO_HAS_VULKAN=1)
  target_include_directories(dao_core PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
  target_link_libraries(dao_core PUBLIC Vulkan::Vulkan)
  message(STATUS "Vulkan backend enabled")
else()
  message(STATUS "Vulkan backend disabled (loader, glslc or python missing)")
endif()

target_include_directories(dao_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(dao_core PUBLIC ZLIB::ZLIB)
target_link_libraries(dao_core PRIVATE Jolt)
dao_enable_warnings(dao_core)

if(DAO_FUZZERS)
  # Keep the fuzz build independent of Jolt/SDL: only the byte readers and
  # their direct dependencies are compiled into this coverage-instrumented
  # library.
  add_library(dao_fuzz_core STATIC
    src/content/container.cpp
    src/content/ncs.cpp
    src/gff3/gff3.cpp
    src/gff4/gff4.cpp
    src/world/mesh.cpp
    src/physics/phy_scene.cpp
    src/physics/opf_scene.cpp
    src/physics/pose.cpp
    src/render/dds.cpp
    src/xml/xml.cpp
  )
  target_include_directories(dao_fuzz_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(dao_fuzz_core PRIVATE ZLIB::ZLIB)
  target_compile_options(dao_fuzz_core PRIVATE -fsanitize=fuzzer-no-link)
  dao_enable_warnings(dao_fuzz_core)

  function(dao_add_fuzzer target source)
    add_executable(${target} ${source})
    target_link_libraries(${target} PRIVATE dao_fuzz_core)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_options(${target} PRIVATE -fsanitize=fuzzer-no-link)
    target_link_options(${target} PRIVATE -fsanitize=fuzzer)
    dao_enable_warnings(${target})
  endfunction()

  foreach(fuzz_name container gff3 gff4 mesh phy opf dds ncs)
    dao_add_fuzzer(fuzz_${fuzz_name} fuzz/fuzz_${fuzz_name}.cpp)
  endforeach()
  message(STATUS "dao: libFuzzer targets enabled (fuzz_container, fuzz_gff3, fuzz_gff4, fuzz_mesh, fuzz_phy, fuzz_opf, fuzz_dds, fuzz_ncs)")
endif()

add_executable(dao-container-scan tools/dao-container-scan.cpp)
target_link_libraries(dao-container-scan PRIVATE dao_core)
dao_enable_warnings(dao-container-scan)

add_executable(dao-gff3-dump tools/dao-gff3-dump.cpp)
target_link_libraries(dao-gff3-dump PRIVATE dao_core)
dao_enable_warnings(dao-gff3-dump)

add_executable(dao-area-scan tools/dao-area-scan.cpp)
target_link_libraries(dao-area-scan PRIVATE dao_core)
dao_enable_warnings(dao-area-scan)

add_executable(dao-gff4-scan tools/dao-gff4-scan.cpp)
target_link_libraries(dao-gff4-scan PRIVATE dao_core)
dao_enable_warnings(dao-gff4-scan)

add_executable(dao-gff4-values tools/dao-gff4-values.cpp)
target_link_libraries(dao-gff4-values PRIVATE dao_core)
dao_enable_warnings(dao-gff4-values)

add_executable(dao-adpcm-tests tests/adpcm_tests.cpp)
target_link_libraries(dao-adpcm-tests PRIVATE dao_core)
dao_enable_warnings(dao-adpcm-tests)
add_test(NAME adpcm COMMAND dao-adpcm-tests)

add_executable(dao-adpcm-scan tools/dao-adpcm-scan.cpp)
target_link_libraries(dao-adpcm-scan PRIVATE dao_core)
dao_enable_warnings(dao-adpcm-scan)

add_executable(dao-fev-scan tools/dao-fev-scan.cpp)
target_link_libraries(dao-fev-scan PRIVATE dao_core)
dao_enable_warnings(dao-fev-scan)

add_executable(dao-fsb-scan tools/dao-fsb-scan.cpp)
target_link_libraries(dao-fsb-scan PRIVATE dao_core)
dao_enable_warnings(dao-fsb-scan)

add_executable(dao-phy-scan tools/dao-phy-scan.cpp)
target_link_libraries(dao-phy-scan PRIVATE dao_core)
dao_enable_warnings(dao-phy-scan)

add_executable(dao-opf-scan tools/dao-opf-scan.cpp)
target_link_libraries(dao-opf-scan PRIVATE dao_core)
dao_enable_warnings(dao-opf-scan)

add_executable(dao-physics-probe tools/dao-physics-probe.cpp)
target_link_libraries(dao-physics-probe PRIVATE dao_core)
dao_enable_warnings(dao-physics-probe)

add_executable(dao-physics-drop tools/dao-physics-drop.cpp)
target_link_libraries(dao-physics-drop PRIVATE dao_core)
dao_enable_warnings(dao-physics-drop)

add_executable(dao-physics-walk tools/dao-physics-walk.cpp)
target_link_libraries(dao-physics-walk PRIVATE dao_core)
dao_enable_warnings(dao-physics-walk)

add_executable(dao-physics-actors tools/dao-physics-actors.cpp)
target_link_libraries(dao-physics-actors PRIVATE dao_core)
dao_enable_warnings(dao-physics-actors)

add_executable(dao-physics-props tools/dao-physics-props.cpp)
target_link_libraries(dao-physics-props PRIVATE dao_core)
dao_enable_warnings(dao-physics-props)

add_executable(dao-rml-scan tools/dao-rml-scan.cpp)
target_link_libraries(dao-rml-scan PRIVATE dao_core)
dao_enable_warnings(dao-rml-scan)

add_executable(dao-content-catalog tools/dao-content-catalog.cpp)
target_link_libraries(dao-content-catalog PRIVATE dao_core)
dao_enable_warnings(dao-content-catalog)

add_executable(dao-resource-index tools/dao-resource-index.cpp)
target_link_libraries(dao-resource-index PRIVATE dao_core)
dao_enable_warnings(dao-resource-index)

add_executable(dao-area-layout-scan tools/dao-area-layout-scan.cpp)
target_link_libraries(dao-area-layout-scan PRIVATE dao_core)
dao_enable_warnings(dao-area-layout-scan)

add_executable(dao-area-collision-scan tools/dao-area-collision-scan.cpp)
target_link_libraries(dao-area-collision-scan PRIVATE dao_core)
dao_enable_warnings(dao-area-collision-scan)

add_executable(dao-resource-manager tools/dao-resource-manager.cpp)
target_link_libraries(dao-resource-manager PRIVATE dao_core)
dao_enable_warnings(dao-resource-manager)

add_executable(dao-area-scene tools/dao-area-scene.cpp)
target_link_libraries(dao-area-scene PRIVATE dao_core)
dao_enable_warnings(dao-area-scene)

add_executable(dao-area-objects tools/dao-area-objects.cpp)
target_link_libraries(dao-area-objects PRIVATE dao_core)
dao_enable_warnings(dao-area-objects)

add_executable(dao-area-templates tools/dao-area-templates.cpp)
target_link_libraries(dao-area-templates PRIVATE dao_core)
dao_enable_warnings(dao-area-templates)

add_executable(dao-campaign tools/dao-campaign.cpp)
target_link_libraries(dao-campaign PRIVATE dao_core)
dao_enable_warnings(dao-campaign)

add_executable(dao-runtime tools/dao-runtime.cpp)
target_link_libraries(dao-runtime PRIVATE dao_core)
dao_enable_warnings(dao-runtime)

add_executable(dao-dialog-walk tools/dao-dialog-walk.cpp)
target_link_libraries(dao-dialog-walk PRIVATE dao_core)
dao_enable_warnings(dao-dialog-walk)

add_executable(dao-trigger-run tools/dao-trigger-run.cpp)
target_link_libraries(dao-trigger-run PRIVATE dao_core)
dao_enable_warnings(dao-trigger-run)

add_executable(dao-script-run tools/dao-script-run.cpp)
target_link_libraries(dao-script-run PRIVATE dao_core)
dao_enable_warnings(dao-script-run)

add_executable(dao-script-ldf tools/dao-script-ldf.cpp)
target_link_libraries(dao-script-ldf PRIVATE dao_core)
dao_enable_warnings(dao-script-ldf)

add_executable(dao-ncs-scan tools/dao-ncs-scan.cpp)
target_link_libraries(dao-ncs-scan PRIVATE dao_core)
dao_enable_warnings(dao-ncs-scan)

add_executable(dao-talk-table tools/dao-talk-table.cpp)
target_link_libraries(dao-talk-table PRIVATE dao_core)
dao_enable_warnings(dao-talk-table)

add_executable(dao-mesh tools/dao-mesh.cpp)
target_link_libraries(dao-mesh PRIVATE dao_core)
dao_enable_warnings(dao-mesh)

add_executable(dao-dds tools/dao-dds.cpp)
target_link_libraries(dao-dds PRIVATE dao_core)
dao_enable_warnings(dao-dds)

add_executable(dao-material tools/dao-material.cpp)
target_link_libraries(dao-material PRIVATE dao_core)
dao_enable_warnings(dao-material)

add_executable(dao-model tools/dao-model.cpp)
target_link_libraries(dao-model PRIVATE dao_core)
dao_enable_warnings(dao-model)

add_executable(dao-skeleton tools/dao-skeleton.cpp)
target_link_libraries(dao-skeleton PRIVATE dao_core)
dao_enable_warnings(dao-skeleton)

add_executable(dao-skin tools/dao-skin.cpp)
target_link_libraries(dao-skin PRIVATE dao_core)
dao_enable_warnings(dao-skin)

add_executable(dao-anim tools/dao-anim.cpp)
target_link_libraries(dao-anim PRIVATE dao_core)
dao_enable_warnings(dao-anim)

add_executable(dao-cut tools/dao-cut.cpp)
target_link_libraries(dao-cut PRIVATE dao_core)
dao_enable_warnings(dao-cut)

add_executable(dao-cub tools/dao-cub.cpp)
target_link_libraries(dao-cub PRIVATE dao_core)
dao_enable_warnings(dao-cub)

add_executable(dao-assemble tools/dao-assemble.cpp)
target_link_libraries(dao-assemble PRIVATE dao_core)
dao_enable_warnings(dao-assemble)

add_executable(dao-cutplay tools/dao-cutplay.cpp)
target_link_libraries(dao-cutplay PRIVATE dao_core)
dao_enable_warnings(dao-cutplay)

add_executable(dao-facefx tools/dao-facefx.cpp)
target_link_libraries(dao-facefx PRIVATE dao_core)
dao_enable_warnings(dao-facefx)

add_executable(dao-dialog tools/dao-dialog.cpp)
target_link_libraries(dao-dialog PRIVATE dao_core)
dao_enable_warnings(dao-dialog)

add_executable(dao-plot-table tools/dao-plot-table.cpp)
target_link_libraries(dao-plot-table PRIVATE dao_core)
dao_enable_warnings(dao-plot-table)

add_executable(dao-save tools/dao-save.cpp)
target_link_libraries(dao-save PRIVATE dao_core)
dao_enable_warnings(dao-save)

add_executable(dao-saves tools/dao-saves.cpp)
target_link_libraries(dao-saves PRIVATE dao_core)
dao_enable_warnings(dao-saves)

add_executable(dao-actors tools/dao-actors.cpp)
target_link_libraries(dao-actors PRIVATE dao_core)
dao_enable_warnings(dao-actors)

# The renderer tool is optional: it links SDL2 and is the only presentation
# binary. The headless runtime and all other tools build without it.
find_package(SDL2 QUIET)
find_package(PkgConfig QUIET)
set(DAO_FFMPEG_FOUND OFF)
if(PkgConfig_FOUND)
  pkg_check_modules(DAO_FFMPEG QUIET IMPORTED_TARGET libavcodec libavformat libavutil libswresample libswscale)
  if(DAO_FFMPEG_FOUND)
    message(STATUS "dao: FFmpeg audio decode enabled for dao-area-view (LGPL)")
  endif()
endif()
if(SDL2_FOUND)
  add_library(dao-area-view-lib STATIC
    tools/dao-area-view.cpp
    src/viewer/common.cpp
    src/viewer/audio.cpp
    src/viewer/look_at.cpp
    src/viewer/material.cpp
    src/viewer/effects.cpp
    src/viewer/scene.cpp
    src/viewer/appearance.cpp
    src/viewer/room.cpp
    src/viewer/lighting.cpp
    src/viewer/collision.cpp
    src/viewer/triggers.cpp
    src/viewer/camera.cpp
    src/viewer/actors.cpp
    src/viewer/player.cpp
    src/viewer/dialogue.cpp
    src/viewer/hud.cpp
    src/viewer/input.cpp
    src/viewer/options.cpp
    src/viewer/ambient.cpp
    src/viewer/cut_binding.cpp
  )
  target_include_directories(dao-area-view-lib PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(dao-area-view-lib PUBLIC dao_core SDL2::SDL2)
  target_compile_definitions(dao-area-view-lib PRIVATE DAO_HAVE_SDL=1 DAO_AREA_VIEW_NO_MAIN=1)
  if(DAO_FFMPEG_FOUND)
    target_link_libraries(dao-area-view-lib PUBLIC PkgConfig::DAO_FFMPEG)
    target_compile_definitions(dao-area-view-lib PRIVATE DAO_HAVE_FFMPEG=1)
  endif()
  target_include_directories(dao-area-view-lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

  add_executable(dao-area-view tools/dao-area-view-main.cpp)
  target_link_libraries(dao-area-view PRIVATE dao-area-view-lib)

add_executable(dao-room-view tools/dao-room-view.cpp)
target_link_libraries(dao-room-view PRIVATE dao_core)

add_executable(dao-nav-dump tools/dao-nav-dump.cpp)
target_link_libraries(dao-nav-dump PRIVATE dao_core)

add_executable(dao-walk tools/dao-walk.cpp)
target_link_libraries(dao-walk PRIVATE dao_core)

add_executable(dao-view tools/dao-view.cpp)
  target_link_libraries(dao-view PRIVATE dao_core SDL2::SDL2)
  dao_enable_warnings(dao-view)

  add_executable(dao-game tools/dao-game.cpp)
  target_link_libraries(dao-game PRIVATE dao-area-view-lib SDL2::SDL2)
  target_include_directories(dao-game PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  dao_enable_warnings(dao-game)

  add_executable(dao-input-tests tests/input_tests.cpp)
  target_link_libraries(dao-input-tests PRIVATE SDL2::SDL2)
  target_include_directories(dao-input-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  dao_enable_warnings(dao-input-tests)
endif()

if(DAO_BUILD_TESTS)
  enable_testing()

  add_executable(dao-font-tests tests/font_tests.cpp)
  target_include_directories(dao-font-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME font COMMAND dao-font-tests)
  dao_enable_warnings(dao-font-tests)

  add_executable(dao-platform-tests tests/platform_tests.cpp)
  target_link_libraries(dao-platform-tests PRIVATE dao_core)
  dao_enable_warnings(dao-platform-tests)
  add_test(NAME platform COMMAND dao-platform-tests)

  if(TARGET dao-input-tests)
    add_test(NAME input COMMAND dao-input-tests)
  endif()
  add_executable(dao-placement-tests tests/placement_tests.cpp)
  target_link_libraries(dao-placement-tests PRIVATE dao_core)
  add_test(NAME placement COMMAND dao-placement-tests)

  add_executable(dao-dialog-session-tests tests/dialog_session_tests.cpp)
  target_link_libraries(dao-dialog-session-tests PRIVATE dao_core)
  add_test(NAME dialog-session COMMAND dao-dialog-session-tests)
  dao_enable_warnings(dao-dialog-session-tests)

  add_executable(dao-hud-tests tests/hud_tests.cpp)
  target_link_libraries(dao-hud-tests PRIVATE dao_core)
  add_test(NAME hud COMMAND dao-hud-tests)
  dao_enable_warnings(dao-hud-tests)

  add_executable(dao-container-tests tests/container_tests.cpp)
  target_link_libraries(dao-container-tests PRIVATE dao_core)
  dao_enable_warnings(dao-container-tests)
  add_test(NAME container COMMAND dao-container-tests)

  add_executable(dao-gff3-tests tests/gff3_tests.cpp)
  target_link_libraries(dao-gff3-tests PRIVATE dao_core)
  dao_enable_warnings(dao-gff3-tests)
  add_test(NAME gff3 COMMAND dao-gff3-tests)

  add_executable(dao-gff4-tests tests/gff4_tests.cpp)
  target_link_libraries(dao-gff4-tests PRIVATE dao_core)
  dao_enable_warnings(dao-gff4-tests)
  add_test(NAME gff4 COMMAND dao-gff4-tests)

  add_executable(dao-gff4-values-tests tests/gff4_values_tests.cpp)
  target_link_libraries(dao-gff4-values-tests PRIVATE dao_core)
  dao_enable_warnings(dao-gff4-values-tests)
  add_test(NAME gff4-values COMMAND dao-gff4-values-tests)

  add_executable(dao-physics-tests tests/physics_tests.cpp)
  target_link_libraries(dao-physics-tests PRIVATE dao_core)
  dao_enable_warnings(dao-physics-tests)
  add_test(NAME physics COMMAND dao-physics-tests)

  add_executable(dao-physics-world-tests tests/physics_world_tests.cpp)
  target_link_libraries(dao-physics-world-tests PRIVATE dao_core)
  dao_enable_warnings(dao-physics-world-tests)
  add_test(NAME physics-world COMMAND dao-physics-world-tests)

  add_executable(dao-room-layout-tests tests/room_layout_tests.cpp)
  target_link_libraries(dao-room-layout-tests PRIVATE dao_core)
  dao_enable_warnings(dao-room-layout-tests)
  add_test(NAME room-layout COMMAND dao-room-layout-tests)

  add_executable(dao-content-index-tests tests/content_index_tests.cpp)
  target_link_libraries(dao-content-index-tests PRIVATE dao_core)
  dao_enable_warnings(dao-content-index-tests)
  add_test(NAME content-index COMMAND dao-content-index-tests)

  add_executable(dao-area-layout-tests tests/area_layout_tests.cpp)
  target_link_libraries(dao-area-layout-tests PRIVATE dao_core)
  dao_enable_warnings(dao-area-layout-tests)
  add_test(NAME area-layout COMMAND dao-area-layout-tests)

  add_executable(dao-collision-tests tests/collision_tests.cpp)
  target_link_libraries(dao-collision-tests PRIVATE dao_core)
  dao_enable_warnings(dao-collision-tests)
  add_test(NAME collision COMMAND dao-collision-tests)

  add_executable(dao-area-scene-tests tests/area_scene_tests.cpp)
  target_link_libraries(dao-area-scene-tests PRIVATE dao_core)
  dao_enable_warnings(dao-area-scene-tests)
  add_test(NAME area-scene COMMAND dao-area-scene-tests)

  add_executable(dao-nav-path-tests tests/nav_path_tests.cpp)
  target_link_libraries(dao-nav-path-tests PRIVATE dao_core)
  dao_enable_warnings(dao-nav-path-tests)
  add_test(NAME nav-path COMMAND dao-nav-path-tests)

  add_executable(dao-area-objects-tests tests/area_objects_tests.cpp)
  target_link_libraries(dao-area-objects-tests PRIVATE dao_core)
  dao_enable_warnings(dao-area-objects-tests)
  add_test(NAME area-objects COMMAND dao-area-objects-tests)

  add_executable(dao-area-templates-tests tests/area_templates_tests.cpp)
  target_link_libraries(dao-area-templates-tests PRIVATE dao_core)
  dao_enable_warnings(dao-area-templates-tests)
  add_test(NAME area-templates COMMAND dao-area-templates-tests)

  add_executable(dao-trigger-volume-tests tests/trigger_volume_tests.cpp)
  target_link_libraries(dao-trigger-volume-tests PRIVATE dao_core)
  dao_enable_warnings(dao-trigger-volume-tests)
  add_test(NAME trigger-volume COMMAND dao-trigger-volume-tests)

  add_executable(dao-campaign-tests tests/campaign_tests.cpp)
  target_link_libraries(dao-campaign-tests PRIVATE dao_core)
  dao_enable_warnings(dao-campaign-tests)
  add_test(NAME campaign COMMAND dao-campaign-tests)

  add_executable(dao-runtime-tests tests/runtime_tests.cpp)
  target_link_libraries(dao-runtime-tests PRIVATE dao_core)
  dao_enable_warnings(dao-runtime-tests)
  add_test(NAME runtime-shell COMMAND dao-runtime-tests)

  add_executable(dao-script-vm-tests tests/script_vm_tests.cpp)
  target_link_libraries(dao-script-vm-tests PRIVATE dao_core)
  dao_enable_warnings(dao-script-vm-tests)
  add_test(NAME script-vm COMMAND dao-script-vm-tests)

  add_executable(dao-plot-table-tests tests/plot_table_tests.cpp)
  target_link_libraries(dao-plot-table-tests PRIVATE dao_core)
  dao_enable_warnings(dao-plot-table-tests)
  add_test(NAME plot-table COMMAND dao-plot-table-tests)

  add_executable(dao-savegame-tests tests/savegame_tests.cpp)
  target_link_libraries(dao-savegame-tests PRIVATE dao_core)
  dao_enable_warnings(dao-savegame-tests)
  add_test(NAME savegame COMMAND dao-savegame-tests)

  add_executable(dao-save-menu-tests tests/save_menu_tests.cpp)
  target_link_libraries(dao-save-menu-tests PRIVATE dao_core)
  dao_enable_warnings(dao-save-menu-tests)
  add_test(NAME save-menu COMMAND dao-save-menu-tests)

  add_executable(dao-script-ldf-tests tests/script_ldf_tests.cpp)
  target_link_libraries(dao-script-ldf-tests PRIVATE dao_core)
  dao_enable_warnings(dao-script-ldf-tests)
  add_test(NAME script-ldf COMMAND dao-script-ldf-tests)

  add_executable(dao-ncs-tests tests/ncs_tests.cpp)
  target_link_libraries(dao-ncs-tests PRIVATE dao_core)
  dao_enable_warnings(dao-ncs-tests)
  add_test(NAME ncs COMMAND dao-ncs-tests)

  add_executable(dao-talk-table-tests tests/talk_table_tests.cpp)
  target_link_libraries(dao-talk-table-tests PRIVATE dao_core)
  dao_enable_warnings(dao-talk-table-tests)
  add_test(NAME talk-table COMMAND dao-talk-table-tests)

  add_executable(dao-talk-table-set-tests tests/talk_table_set_tests.cpp)
  target_link_libraries(dao-talk-table-set-tests PRIVATE dao_core)
  dao_enable_warnings(dao-talk-table-set-tests)
  add_test(NAME talk-table-set COMMAND dao-talk-table-set-tests)

  add_executable(dao-mesh-tests tests/mesh_tests.cpp)
  target_link_libraries(dao-mesh-tests PRIVATE dao_core)
  dao_enable_warnings(dao-mesh-tests)
  add_test(NAME mesh COMMAND dao-mesh-tests)

  add_executable(dao-dds-tests tests/dds_tests.cpp)
  target_link_libraries(dao-dds-tests PRIVATE dao_core)
  dao_enable_warnings(dao-dds-tests)
  add_test(NAME dds COMMAND dao-dds-tests)

  add_executable(dao-material-tests tests/material_tests.cpp)
  target_link_libraries(dao-material-tests PRIVATE dao_core)
  dao_enable_warnings(dao-material-tests)
  add_test(NAME material COMMAND dao-material-tests)

  add_executable(dao-model-tests tests/model_tests.cpp)
  target_link_libraries(dao-model-tests PRIVATE dao_core)
  dao_enable_warnings(dao-model-tests)
  add_test(NAME model COMMAND dao-model-tests)

  add_executable(dao-skinning-tests tests/skinning_tests.cpp)
  target_link_libraries(dao-skinning-tests PRIVATE dao_core)
  dao_enable_warnings(dao-skinning-tests)
  add_test(NAME skinning COMMAND dao-skinning-tests)

  add_executable(dao-anim-tests tests/animation_tests.cpp)
  target_link_libraries(dao-anim-tests PRIVATE dao_core)
  dao_enable_warnings(dao-anim-tests)
  add_test(NAME animation COMMAND dao-anim-tests)

  add_executable(dao-dialog-tests tests/dialog_tests.cpp)
  target_link_libraries(dao-dialog-tests PRIVATE dao_core)
  dao_enable_warnings(dao-dialog-tests)
  add_test(NAME dialog COMMAND dao-dialog-tests)

  add_executable(dao-actor-tests tests/actor_binding_tests.cpp)
  target_link_libraries(dao-actor-tests PRIVATE dao_core)
  dao_enable_warnings(dao-actor-tests)
  add_test(NAME actor_binding COMMAND dao-actor-tests)

  add_executable(dao-cutscene-playback-tests tests/cutscene_playback_tests.cpp)
  target_link_libraries(dao-cutscene-playback-tests PRIVATE dao_core)
  dao_enable_warnings(dao-cutscene-playback-tests)
  add_test(NAME cutscene_playback COMMAND dao-cutscene-playback-tests)

  add_executable(dao-facefx-tests tests/facefx_tests.cpp)
  target_link_libraries(dao-facefx-tests PRIVATE dao_core)
  dao_enable_warnings(dao-facefx-tests)
  add_test(NAME facefx COMMAND dao-facefx-tests)

  add_executable(dao-render-tests tests/render_tests.cpp)
  target_link_libraries(dao-render-tests PRIVATE dao_core)
  dao_enable_warnings(dao-render-tests)
  add_test(NAME render COMMAND dao-render-tests)

  add_executable(dao-vulkan-tests tests/vulkan_render_tests.cpp)
  target_link_libraries(dao-vulkan-tests PRIVATE dao_core)
  dao_enable_warnings(dao-vulkan-tests)
  add_test(NAME vulkan_render COMMAND dao-vulkan-tests)
  if(DAO_SANITIZERS OR DAO_FUZZERS)
    # The Vulkan loader/ICD and DBus libraries leak process-lifetime allocations;
    # keep LeakSanitizer active for every other test.
    set_tests_properties(vulkan_render PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
  endif()

  add_executable(dao-body-tests tests/body_parts_tests.cpp)
  target_link_libraries(dao-body-tests PRIVATE dao_core)
  dao_enable_warnings(dao-body-tests)
  add_test(NAME body_parts COMMAND dao-body-tests)

  if(DAO_FUZZERS)
    foreach(fuzz_name container gff3 gff4 mesh phy opf dds ncs)
      add_test(NAME fuzz_${fuzz_name} COMMAND fuzz_${fuzz_name} -runs=100)
    endforeach()
  endif()
endif()
