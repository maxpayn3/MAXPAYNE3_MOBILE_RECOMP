# Max Payne 3 recompiled game code -> Android ARM64 static library
cmake_minimum_required(VERSION 3.20)
project(mp3_ppc CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT PPC_DIR OR NOT SIMDE_DIR)
  message(FATAL_ERROR "Pass -DPPC_DIR=<out/ppc> -DSIMDE_DIR=<simde>")
endif()
file(GLOB PPC_SRC CONFIGURE_DEPENDS ${PPC_DIR}/*.cpp)
add_library(mp3_ppc STATIC ${PPC_SRC})
target_include_directories(mp3_ppc PRIVATE ${PPC_DIR} ${SIMDE_DIR})
target_compile_options(mp3_ppc PRIVATE -O1 -fno-strict-aliasing -ffp-contract=off -fPIC
  -Wno-unused-label -Wno-unused-variable -Wno-unused-but-set-variable -Wno-switch -Wno-unused-value)
