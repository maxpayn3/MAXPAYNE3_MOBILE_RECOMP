# mp3 - ReXGlue Recompiled Project
#
# The SDK package provides rexglue_project and the rexglue_setup_* functions.

cmake_minimum_required(VERSION 3.25)
project(mp3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (REXSDK_DIR)
  add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
else ()
  find_package(rexglue 0.13.1 REQUIRED CONFIG)
endif ()
rexglue_project(mp3 OUTPUT_DIR generated/default)

# Host sources. src/main.cpp stays on the executable.
# Native renderer Stage 1: graphics call probe (src/d3d_probe*.cpp, docs/native/STAGE0_D3D_MAP.md).
set(MP3_HOST_SOURCES src/mp3_hooks.cpp src/d3d_probe.cpp src/d3d_probe_hooks.cpp)

# OBJECT and never STATIC, an archive drops the REX_EXPORT symbols.
add_library(mp3_common OBJECT ${MP3_HOST_SOURCES})
rexglue_setup_host_library(mp3_common)

if (ANDROID)
  # Android: SDLActivity loads libmain.so and calls SDL_main (see src/android_main.cpp).
  add_library(mp3 SHARED src/main.cpp src/android_main.cpp)
  set_target_properties(mp3 PROPERTIES OUTPUT_NAME main)
  target_link_options(mp3 PRIVATE -Wl,-Bsymbolic-functions)
  target_link_libraries(mp3 PRIVATE log android SDL3::SDL3)
  # libadrenotools (BSD-2): optional custom Vulkan driver (Mesa Turnip) for Adreno GPUs.
  set(_rex_saved_shared ${BUILD_SHARED_LIBS})
  set(BUILD_SHARED_LIBS OFF)
  add_subdirectory(thirdparty/libadrenotools EXCLUDE_FROM_ALL)
  set(BUILD_SHARED_LIBS ${_rex_saved_shared})
  target_link_libraries(mp3 PRIVATE adrenotools)
  # Hook libraries adrenotools loads at runtime from the app's native library folder.
  add_dependencies(mp3 main_hook hook_impl c11_threads_compat)
elseif (WIN32)
  add_executable(mp3 WIN32 src/main.cpp)
else ()
  add_executable(mp3 src/main.cpp)
endif ()

rexglue_setup_target(mp3)
target_link_libraries(mp3 PRIVATE mp3_common)
