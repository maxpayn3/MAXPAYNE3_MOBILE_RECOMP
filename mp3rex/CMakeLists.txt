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
set(MP3_HOST_SOURCES src/mp3_hooks.cpp)

# OBJECT and never STATIC, an archive drops the REX_EXPORT symbols.
add_library(mp3_common OBJECT ${MP3_HOST_SOURCES})
rexglue_setup_host_library(mp3_common)

if (ANDROID)
  # Android: SDLActivity loads libmain.so and calls SDL_main (see src/android_main.cpp).
  add_library(mp3 SHARED src/main.cpp src/android_main.cpp)
  set_target_properties(mp3 PROPERTIES OUTPUT_NAME main)
  target_link_options(mp3 PRIVATE -Wl,-Bsymbolic-functions)
  target_link_libraries(mp3 PRIVATE log android SDL3::SDL3)
elseif (WIN32)
  add_executable(mp3 WIN32 src/main.cpp)
else ()
  add_executable(mp3 src/main.cpp)
endif ()

rexglue_setup_target(mp3)
target_link_libraries(mp3 PRIVATE mp3_common)
