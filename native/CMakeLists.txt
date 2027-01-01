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

function(dao_add_tool target)
  cmake_parse_arguments(ARG "" "SOURCE" "LIBS;DEFINITIONS" ${ARGN})
  if(NOT ARG_SOURCE)
    set(ARG_SOURCE tools/${target}.cpp)
  endif()
  add_executable(${target} ${ARG_SOURCE})
  target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(${target} PRIVATE dao_core ${ARG_LIBS})
  if(ARG_DEFINITIONS)
    target_compile_definitions(${target} PRIVATE ${ARG_DEFINITIONS})
  endif()
  dao_enable_warnings(${target})
endfunction()

function(dao_add_test name)
  cmake_parse_arguments(ARG "NO_CORE;NO_TEST" "SOURCE;TEST_NAME" "LIBS;DEFINITIONS" ${ARGN})
  set(target dao-${name}-tests)
  if(NOT ARG_SOURCE)
    string(REPLACE "-" "_" source_stem "${name}")
    set(ARG_SOURCE tests/${source_stem}_tests.cpp)
  endif()
  add_executable(${target} ${ARG_SOURCE})
  target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  if(NOT ARG_NO_CORE)
    target_link_libraries(${target} PRIVATE dao_core ${ARG_LIBS})
  elseif(ARG_LIBS)
    target_link_libraries(${target} PRIVATE ${ARG_LIBS})
  endif()
  if(ARG_DEFINITIONS)
    target_compile_definitions(${target} PRIVATE ${ARG_DEFINITIONS})
  endif()
  dao_enable_warnings(${target})
  if(NOT ARG_NO_TEST)
    if(ARG_TEST_NAME)
      set(test_name ${ARG_TEST_NAME})
    else()
      set(test_name ${name})
    endif()
    add_test(NAME ${test_name} COMMAND ${target})
  endif()
endfunction()

add_library(dao_core STATIC
  src/content/campaign.cpp
  src/content/catalog.cpp
  src/content/chargen.cpp
  src/content/content_overlay.cpp
  src/content/mod_stack.cpp
  src/content/origins.cpp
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
  src/ui/chargen_menu.cpp
  src/ui/font_face.cpp
  src/ui/game_menu.cpp
  src/ui/inventory_menu.cpp
  src/ui/journal_menu.cpp
  src/ui/main_hud.cpp
  src/ui/options_menu.cpp
  src/ui/save_menu.cpp
  src/ui/title_screen.cpp
  src/runtime/runtime.cpp
  src/world/area_collision.cpp
  src/world/area_layout.cpp
  src/world/area_objects.cpp
  src/world/appearance.cpp
  src/world/body_parts.cpp
  src/world/item_defs.cpp
  src/world/actor_binding.cpp
  src/world/area_templates.cpp
  src/world/trigger_state.cpp
  src/world/script_runner.cpp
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
  src/world/party_formation.cpp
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
  set(DAO_SHADERS_HEADER ${CMAKE_CURRENT_BINARY_DIR}/generated/dao/render/shaders_generated.hpp)
  set(DAO_SHADER_SOURCES
      simple_vert:vert:dao_simple.vert
      simple_frag:frag:dao_simple.frag
      post_vert:vert:post.vert
      post_mask:frag:post_mask.frag
      post_blur:frag:post_blur.frag
      post_composite:frag:post_composite.frag
      display_multiply:frag:display_multiply.frag
      shadow_vert:vert:dao_shadow.vert
      shadow_frag:frag:dao_shadow.frag
      shadow_blur:frag:dao_shadow_blur.frag)
  set(DAO_SPIRV_OUTPUTS)
  set(DAO_SPIRV_ARGS)
  foreach(shader_entry IN LISTS DAO_SHADER_SOURCES)
    string(REPLACE ":" ";" shader_parts "${shader_entry}")
    list(GET shader_parts 0 shader_name)
    list(GET shader_parts 1 shader_stage)
    list(GET shader_parts 2 shader_file)
    set(spirv_out ${DAO_SPIRV_DIR}/${shader_name}.spv)
    add_custom_command(
      OUTPUT ${spirv_out}
      COMMAND ${CMAKE_COMMAND} -E make_directory ${DAO_SPIRV_DIR}
      COMMAND ${GLSLC_EXECUTABLE} -fshader-stage=${shader_stage}
              ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader_file} -o ${spirv_out}
      DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader_file}
      COMMENT "Compiling ${shader_file}")
    list(APPEND DAO_SPIRV_OUTPUTS ${spirv_out})
    list(APPEND DAO_SPIRV_ARGS ${spirv_out})
  endforeach()
  add_custom_command(
    OUTPUT ${DAO_SHADERS_HEADER}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_spirv.py
            ${DAO_SHADERS_HEADER} ${DAO_SPIRV_ARGS}
    DEPENDS ${DAO_SPIRV_OUTPUTS}
            ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_spirv.py
    COMMENT "Embedding SPIR-V shaders")

  target_sources(dao_core PRIVATE src/render/vulkan.cpp ${DAO_SPIRV_OUTPUTS}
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

# Headless tools that only need dao_core.
dao_add_tool(dao-container-scan)
dao_add_tool(dao-gff3-dump)
dao_add_tool(dao-area-scan)
dao_add_tool(dao-gff4-scan)
dao_add_tool(dao-gff4-values)
dao_add_tool(dao-adpcm-scan)
dao_add_tool(dao-fev-scan)
dao_add_tool(dao-fsb-scan)
dao_add_tool(dao-phy-scan)
dao_add_tool(dao-opf-scan)
dao_add_tool(dao-physics-probe)
dao_add_tool(dao-physics-drop)
dao_add_tool(dao-physics-walk)
dao_add_tool(dao-physics-actors)
dao_add_tool(dao-physics-props)
dao_add_tool(dao-rml-scan)
dao_add_tool(dao-content-catalog)
dao_add_tool(dao-resource-index)
dao_add_tool(dao-area-layout-scan)
dao_add_tool(dao-area-collision-scan)
dao_add_tool(dao-resource-manager)
dao_add_tool(dao-area-scene)
dao_add_tool(dao-area-objects)
dao_add_tool(dao-area-templates)
dao_add_tool(dao-campaign)
dao_add_tool(dao-runtime)
dao_add_tool(dao-dialog-walk)
dao_add_tool(dao-trigger-run)
dao_add_tool(dao-script-run)
dao_add_tool(dao-chargen-shot)
dao_add_tool(dao-script-ldf)
dao_add_tool(dao-ncs-scan)
dao_add_tool(dao-talk-table)
dao_add_tool(dao-mesh)
dao_add_tool(dao-dds)
dao_add_tool(dao-material)
dao_add_tool(dao-model)
dao_add_tool(dao-skeleton)
dao_add_tool(dao-skin)
dao_add_tool(dao-anim)
dao_add_tool(dao-cut)
dao_add_tool(dao-cub)
dao_add_tool(dao-assemble)
dao_add_tool(dao-cutplay)
dao_add_tool(dao-facefx)
dao_add_tool(dao-dialog)
dao_add_tool(dao-plot-table)
dao_add_tool(dao-save)
dao_add_tool(dao-saves)
dao_add_tool(dao-actors)

# The renderer/viewer tools are optional: they link SDL2 and are the only
# presentation binaries. The headless runtime and all other tools build without it.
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
    src/viewer/actor_binding.cpp
    src/viewer/common.cpp
    src/viewer/audio.cpp
    src/viewer/audio_runtime.cpp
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
    src/viewer/main_hud_setup.cpp
    src/viewer/portraits.cpp
    src/viewer/chargen_backdrop.cpp
    src/viewer/input.cpp
    src/viewer/options.cpp
    src/viewer/ambient.cpp
    src/viewer/area_load.cpp
    src/viewer/area_queries.cpp
    src/viewer/prop_binding.cpp
    src/viewer/room_assembly.cpp
    src/viewer/scene_draw.cpp
    src/viewer/material_loading.cpp
    src/viewer/camera_framing.cpp
    src/viewer/player_setup.cpp
    src/viewer/camera_projection.cpp
    src/viewer/cut_frames.cpp
    src/viewer/startup.cpp
    src/viewer/area_setup.cpp
    src/viewer/backend_setup.cpp
    src/viewer/interactive_boot.cpp
    src/viewer/cut_binding.cpp
    src/viewer/combat_anim.cpp
    src/viewer/equipment.cpp
    src/viewer/cut_roles.cpp
    src/viewer/dialogue_cut.cpp
    src/viewer/script_cut.cpp
    src/viewer/dialogue_camera.cpp
    src/viewer/dialogue_session_ops.cpp
    src/viewer/menu_save_ops.cpp
    src/viewer/inventory_menu_ops.cpp
    src/viewer/journal_menu_ops.cpp
    src/viewer/save_snapshot.cpp
    src/viewer/still_frame.cpp
    src/viewer/ui_wiring.cpp
    src/viewer/session_state.cpp
  )
  target_include_directories(dao-area-view-lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(dao-area-view-lib PUBLIC dao_core SDL2::SDL2)
  target_compile_definitions(dao-area-view-lib PUBLIC DAO_HAVE_SDL=1 DAO_AREA_VIEW_NO_MAIN=1)
  if(DAO_FFMPEG_FOUND)
    target_link_libraries(dao-area-view-lib PUBLIC PkgConfig::DAO_FFMPEG)
    target_compile_definitions(dao-area-view-lib PUBLIC DAO_HAVE_FFMPEG=1)
  endif()
  target_include_directories(dao-area-view-lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  dao_enable_warnings(dao-area-view-lib)

  dao_add_tool(dao-area-view SOURCE tools/dao-area-view-main.cpp LIBS dao-area-view-lib)
  dao_add_tool(dao-view LIBS SDL2::SDL2)
  dao_add_tool(dao-game LIBS dao-area-view-lib SDL2::SDL2)
  if(TARGET dao-chargen-shot)
    target_link_libraries(dao-chargen-shot PRIVATE dao-area-view-lib)
    target_compile_definitions(dao-chargen-shot PRIVATE DAO_CHARGEN_SHOT_VIEWER=1)
  endif()
dao_add_tool(dao-title-shot)
  dao_add_test(input tests/input_tests.cpp NO_CORE LIBS SDL2::SDL2 NO_TEST)
  dao_add_test(session-state SOURCE tests/session_state_tests.cpp NO_CORE LIBS dao-area-view-lib)
  dao_add_test(journal-menu SOURCE tests/journal_menu_tests.cpp NO_CORE LIBS dao-area-view-lib)
  dao_add_test(inventory-menu SOURCE tests/inventory_menu_tests.cpp NO_CORE LIBS dao-area-view-lib)
  dao_add_test(viewer-options SOURCE tests/viewer_options_tests.cpp NO_CORE LIBS dao-area-view-lib)
endif()

dao_add_tool(dao-room-view)
dao_add_tool(dao-nav-dump)
dao_add_tool(dao-walk)

if(DAO_BUILD_TESTS)
  enable_testing()

  dao_add_test(adpcm)
  dao_add_test(font NO_CORE)
  dao_add_test(platform)
  if(TARGET dao-input-tests)
    add_test(NAME input COMMAND dao-input-tests)
  endif()
  dao_add_test(placement)
  dao_add_test(fev)
  dao_add_test(dialog-session)
  dao_add_test(hud)
  dao_add_test(container)
  dao_add_test(gff3)
  dao_add_test(gff4)
  dao_add_test(gff4-values)
  dao_add_test(physics)
  dao_add_test(physics-world)
  dao_add_test(room-layout)
  dao_add_test(content-index)
  dao_add_test(mod-stack)
  dao_add_test(area-layout)
  dao_add_test(collision)
  dao_add_test(area-scene)
  dao_add_test(nav-path)
  dao_add_test(party-formation)
  dao_add_test(area-objects)
  dao_add_test(area-templates)
  dao_add_test(trigger-volume)
  dao_add_test(campaign)
  dao_add_test(origins)
  dao_add_test(runtime TEST_NAME runtime-shell)
  dao_add_test(script-vm)
  dao_add_test(script-runner)
  dao_add_test(plot-table)
  dao_add_test(savegame)
  dao_add_test(save-menu)
  dao_add_test(options-menu)
  dao_add_test(chargen-menu)
  dao_add_test(title-screen)
  dao_add_test(script-ldf)
  dao_add_test(ncs)
  dao_add_test(talk-table)
  dao_add_test(talk-table-set)
  dao_add_test(mesh)
  dao_add_test(dds)
  dao_add_test(material)
  dao_add_test(model)
  dao_add_test(skinning)
  dao_add_test(anim SOURCE tests/animation_tests.cpp TEST_NAME animation)
  dao_add_test(dialog)
  dao_add_test(actor SOURCE tests/actor_binding_tests.cpp TEST_NAME actor_binding)
  dao_add_test(cutscene-playback TEST_NAME cutscene_playback)
  dao_add_test(facefx)
  dao_add_test(render)
  dao_add_test(vulkan SOURCE tests/vulkan_render_tests.cpp TEST_NAME vulkan_render)
  if(DAO_SANITIZERS OR DAO_FUZZERS)
    # The Vulkan loader/ICD and DBus libraries leak process-lifetime allocations;
    # keep LeakSanitizer active for every other test.
    set_tests_properties(vulkan_render PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
  endif()
  dao_add_test(body SOURCE tests/body_parts_tests.cpp TEST_NAME body_parts)

  if(DAO_FUZZERS)
    foreach(fuzz_name container gff3 gff4 mesh phy opf dds ncs)
      add_test(NAME fuzz_${fuzz_name} COMMAND fuzz_${fuzz_name} -runs=100)
    endforeach()
  endif()
endif()
