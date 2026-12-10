cmake_minimum_required(VERSION 3.16)
project(PhysicalDrummer VERSION 1.0.7 LANGUAGES C)

# Single source of truth for the release version: generated header,
# fed into the plugin descriptor, bundle metadata and packaging.
configure_file(src/pd_version.h.in "${CMAKE_BINARY_DIR}/pd_version.h" @ONLY)
add_compile_definitions(PD_VERSION_STR="${PROJECT_VERSION}")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(PD_BUILD_PLUGIN "Build the CLAP/VST3 plugin (requires CPLUG sources in third_party/)" ON)
option(PD_BUILD_TESTS "Build tests" ON)

if(MSVC)
  add_compile_options(/W4 /permissive-)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
  add_compile_options(-Wall -Wextra)
endif()

# ---------------------------------------------------------------------------
# C core: vendored firmware DSP + patch formats + instance
# ---------------------------------------------------------------------------
add_library(pd_core STATIC
  src/pd_patch.c
  src/pd_engine.c
  src/pd_params.c
  src/pd_instance.c)
target_include_directories(pd_core PUBLIC src)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # editor + DSP use log/exp/sqrt; without libm, dlopen(RTLD_NOW) fails
  target_link_libraries(pd_core PUBLIC m)
endif()
# the vendored headers use C99 designated initialisers etc; make sure the
# compiler stays in C11 mode for them
set_target_properties(pd_core PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)

add_executable(pdtool tools/pdtool.c)
target_link_libraries(pdtool PRIVATE pd_core)

# ---------------------------------------------------------------------------
# Raylib: offscreen editor renderer (src/gui/pd_raylib.c draws into a
# RenderTexture; the native CPLUG backends still own the host window).
# Vendored under third_party/raylib (upstream 5.5, see its LICENSE).
# ---------------------------------------------------------------------------
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
set(WITH_PIC ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/raylib)

if(PD_BUILD_TESTS)
  enable_testing()
  add_executable(test_patch tests/test_patch.c)
  target_link_libraries(test_patch PRIVATE pd_core)
  if(UNIX)
    target_link_libraries(test_patch PRIVATE m)
  endif()
  add_test(NAME patch COMMAND test_patch)

  add_executable(test_engine tests/test_engine.c)
  target_link_libraries(test_engine PRIVATE pd_core)
  if(UNIX)
    target_link_libraries(test_engine PRIVATE m)
  endif()
  add_test(NAME engine COMMAND test_engine)

  # editor input path: click text fields, type, copy-preset dialog
  add_executable(test_editor tests/test_editor.c src/pd_editor.c src/pd_editor_draw.c src/gui/pd_raylib.c)
  target_include_directories(test_editor PRIVATE src "${CMAKE_BINARY_DIR}")
  target_link_libraries(test_editor PRIVATE pd_core raylib)
  if(UNIX)
    target_link_libraries(test_editor PRIVATE m)
  endif()
  add_test(NAME editor COMMAND test_editor)

  # screenshot QA harness: renders one editor frame to PNG (dev tool)
  add_executable(pd_shot tools/pd_shot.c src/pd_editor.c src/pd_editor_draw.c src/gui/pd_raylib.c)
  target_include_directories(pd_shot PRIVATE src "${CMAKE_BINARY_DIR}")
  target_link_libraries(pd_shot PRIVATE pd_core raylib)
  if(UNIX)
    target_link_libraries(pd_shot PRIVATE m)
  endif()
endif()

# ---------------------------------------------------------------------------
# Plugin (CLAP + VST3 via CPLUG, all C)
# ---------------------------------------------------------------------------
if(PD_BUILD_PLUGIN)
  set(PD_PLUGIN_NAME "Physical Drummer")
  set(PD_DIST_DIR "${CMAKE_BINARY_DIR}/dist")

  if(WIN32)
    set(PD_GUI_SRC src/gui/gui_win.c)
  elseif(APPLE)
    set(PD_GUI_SRC src/gui/gui_macos.c)
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(PD_GUI_SRC src/gui/gui_linux.c)
  else()
    message(FATAL_ERROR "PD_BUILD_PLUGIN: unsupported platform ${CMAKE_SYSTEM_NAME}")
  endif()

  add_library(physical_drummer_plugin MODULE
    src/plugin.c
    src/pd_editor.c
    src/pd_editor_draw.c
    src/gui/pd_raylib.c
    ${PD_GUI_SRC}
    third_party/cplug/cplug_clap.c
    third_party/cplug/cplug_vst3.c)
  target_include_directories(physical_drummer_plugin PRIVATE
    src
    "${CMAKE_BINARY_DIR}"
    third_party/cplug)
  target_link_libraries(physical_drummer_plugin PRIVATE pd_core raylib)
  set_target_properties(physical_drummer_plugin PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON
    LIBRARY_OUTPUT_DIRECTORY "${PD_DIST_DIR}"
    OUTPUT_NAME "${PD_PLUGIN_NAME}")

  # force-include the CPLUG configuration header (the CPLUG way)
  if(MSVC)
    target_compile_options(physical_drummer_plugin PRIVATE
      "/FI${CMAKE_CURRENT_SOURCE_DIR}/src/plugin_config.h")
  else()
    target_compile_options(physical_drummer_plugin PRIVATE
      "-include${CMAKE_CURRENT_SOURCE_DIR}/src/plugin_config.h")
  endif()

  configure_file(packaging/moduleinfo.json.in
    "${CMAKE_BINARY_DIR}/moduleinfo.json" @ONLY)
  configure_file(packaging/macos/Info.plist.in
    "${CMAKE_BINARY_DIR}/Info.plist" @ONLY)

  if(WIN32)
    target_link_libraries(physical_drummer_plugin PRIVATE user32 gdi32)
    set_target_properties(physical_drummer_plugin PROPERTIES PREFIX "")
    add_custom_command(TARGET physical_drummer_plugin POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:physical_drummer_plugin>"
              "${PD_DIST_DIR}/PhysicalDrummer.clap"
      COMMAND ${CMAKE_COMMAND} -E make_directory
              "${PD_DIST_DIR}/PhysicalDrummer.vst3/Contents/x86_64-win"
              "${PD_DIST_DIR}/PhysicalDrummer.vst3/Contents/Resources"
      COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:physical_drummer_plugin>"
              "${PD_DIST_DIR}/PhysicalDrummer.vst3/Contents/x86_64-win/PhysicalDrummer.vst3"
      COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_BINARY_DIR}/moduleinfo.json"
              "${PD_DIST_DIR}/PhysicalDrummer.vst3/Contents/Resources/moduleinfo.json"
      COMMENT "Staging PhysicalDrummer.clap and PhysicalDrummer.vst3 (Windows bundle)")
  elseif(APPLE)
    target_link_libraries(physical_drummer_plugin PRIVATE
      "-framework Cocoa" "-framework CoreGraphics" "-framework CoreFoundation")
    set_target_properties(physical_drummer_plugin PROPERTIES PREFIX "")
    # CMake's MACOSX_BUNDLE assembly does not run for MODULE libraries
    # with a custom LIBRARY_OUTPUT_DIRECTORY, so stage the bundles by
    # hand (same layout as the Windows/Linux staging above):
    #   Physical Drummer.clap/Contents/{MacOS/Physical Drummer, Info.plist, PkgInfo, Resources/moduleinfo.json}
    #   Physical Drummer.vst3/... (copy of the .clap bundle)
    add_custom_command(TARGET physical_drummer_plugin POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory
              "${PD_DIST_DIR}/Physical Drummer.clap/Contents/MacOS"
              "${PD_DIST_DIR}/Physical Drummer.clap/Contents/Resources"
      COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:physical_drummer_plugin>"
              "${PD_DIST_DIR}/Physical Drummer.clap/Contents/MacOS/Physical Drummer"
      COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_BINARY_DIR}/Info.plist"
              "${PD_DIST_DIR}/Physical Drummer.clap/Contents/Info.plist"
      COMMAND ${CMAKE_COMMAND} -E echo "BNDL????" > "${PD_DIST_DIR}/Physical Drummer.clap/Contents/PkgInfo"
      COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_BINARY_DIR}/moduleinfo.json"
              "${PD_DIST_DIR}/Physical Drummer.clap/Contents/Resources/moduleinfo.json"
      COMMAND ${CMAKE_COMMAND} -E remove_directory "${PD_DIST_DIR}/Physical Drummer.vst3"
      COMMAND ${CMAKE_COMMAND} -E copy_directory
              "${PD_DIST_DIR}/Physical Drummer.clap" "${PD_DIST_DIR}/Physical Drummer.vst3"
      COMMENT "Staging Physical Drummer.clap and Physical Drummer.vst3 (macOS bundles)")
  else() # Linux
    find_package(X11 REQUIRED)
    find_package(Threads REQUIRED)
    target_link_libraries(physical_drummer_plugin PRIVATE X11::X11 Threads::Threads)
    set_target_properties(physical_drummer_plugin PROPERTIES PREFIX "" SUFFIX ".so")
    add_custom_command(TARGET physical_drummer_plugin POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:physical_drummer_plugin>"
              "${PD_DIST_DIR}/PhysicalDrummer.clap"
      COMMAND ${CMAKE_COMMAND} -E make_directory
              "${PD_DIST_DIR}/PhysicalDrummer.vst3/Contents/x86_64-linux"
              "${PD_DIST_DIR}/PhysicalDrummer.vst3/Contents/Resources"
      COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:physical_drummer_plugin>"
              "${PD_DIST_DIR}/PhysicalDrummer.vst3/Contents/x86_64-linux/PhysicalDrummer.vst3"
      COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_BINARY_DIR}/moduleinfo.json"
              "${PD_DIST_DIR}/PhysicalDrummer.vst3/Contents/Resources/moduleinfo.json"
      COMMENT "Staging PhysicalDrummer.clap and PhysicalDrummer.vst3 (Linux bundle)")
  endif()

  if(PD_BUILD_TESTS)
    enable_testing()
    add_executable(test_clap_host tests/test_clap_host.c)
    target_include_directories(test_clap_host PRIVATE third_party/cplug)
    if(UNIX AND NOT APPLE)
      target_link_libraries(test_clap_host PRIVATE dl m)
    endif()
    if(APPLE)
      set(PD_CLAP_PATH "${PD_DIST_DIR}/Physical Drummer.clap/Contents/MacOS/Physical Drummer")
    else()
      set(PD_CLAP_PATH "${PD_DIST_DIR}/PhysicalDrummer.clap")
    endif()
    add_test(NAME clap_host COMMAND test_clap_host "${PD_CLAP_PATH}")

    add_executable(test_vst3_host tests/test_vst3_host.c)
    target_include_directories(test_vst3_host PRIVATE third_party/cplug)
    if(UNIX AND NOT APPLE)
      target_link_libraries(test_vst3_host PRIVATE dl m)
    endif()
    if(APPLE)
      set(PD_VST3_PATH "${PD_DIST_DIR}/Physical Drummer.vst3/Contents/MacOS/Physical Drummer")
    elseif(WIN32)
      set(PD_VST3_PATH "${PD_DIST_DIR}/PhysicalDrummer.vst3/Contents/x86_64-win/PhysicalDrummer.vst3")
    else()
      set(PD_VST3_PATH "${PD_DIST_DIR}/PhysicalDrummer.vst3/Contents/x86_64-linux/PhysicalDrummer.vst3")
    endif()
    add_test(NAME vst3_host COMMAND test_vst3_host "${PD_VST3_PATH}")
  endif()
endif()
