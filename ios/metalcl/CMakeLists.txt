# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
cmake_minimum_required(VERSION 3.25)
project(MastIOSOpenCL LANGUAGES C CXX OBJCXX)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  message(FATAL_ERROR "This target requires the iOS device or simulator SDK")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_OBJCXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
get_filename_component(MAST "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(METALCL "${MAST}/src/metalcl")
set(METALCL_COMPILER_FRAMEWORK "" CACHE PATH "Matching iOS MetalCLCompiler.framework")
option(MAST_OPENCL_RUNTIME_ONLY "Build diagnostics without the kernel compiler; never package this as complete OpenCL" OFF)
if(NOT MAST_OPENCL_RUNTIME_ONLY AND NOT EXISTS "${METALCL_COMPILER_FRAMEWORK}/MetalCLCompiler")
  message(FATAL_ERROR "Build MetalCLCompiler for this SDK, or explicitly select MAST_OPENCL_RUNTIME_ONLY for diagnostics")
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(runtime)
foreach(part api client device context queue memory svm enqueue command_buffer image gl_sharing external direct3d program)
  list(APPEND runtime "${METALCL}/src/core/runtime/${part}.mm")
endforeach()
list(APPEND runtime "${METALCL}/src/core/runtime/printf.cc" "${METALCL}/src/core/runtime/cache.cc")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/gen")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen/dispatch.inc"
  COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/generate_dispatch.py"
    "${METALCL}" "${CMAKE_CURRENT_BINARY_DIR}/gen/dispatch.inc" ${runtime}
  DEPENDS ${runtime} "${METALCL}/tools/gen/gen_dispatch.py"
    "${METALCL}/vendor/opencl-headers/CL/cl_icd.h" generate_dispatch.py
  VERBATIM)
add_library(metalcl SHARED "${MAST}/ios/ends.c" ${runtime}
  "${CMAKE_CURRENT_BINARY_DIR}/gen/dispatch.inc"
  "${METALCL}/src/mast/bridge.mm" "${METALCL}/src/mast/present.mm" "${METALCL}/src/mast/unsupported.mm")
target_include_directories(metalcl PRIVATE "${MAST}/include" "${METALCL}/vendor/opencl-headers"
  "${METALCL}/vendor/spirv-headers" "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_definitions(metalcl PRIVATE MAST_IOS METALCL_VERSION="1.4.0-ios")
target_compile_options(metalcl PRIVATE -O2 -fblocks -Wall -Wno-deprecated-declarations
  -Wno-unguarded-availability-new "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
target_link_libraries(metalcl PRIVATE "-framework Metal" "-framework Foundation"
  "-framework CoreFoundation" "-framework QuartzCore")
target_link_options(metalcl PRIVATE -Wl,-dead_strip -Wl,-no_deduplicate
  -Wl,-exported_symbol,_mbi_bridge_entry -Wl,-exported_symbol,_mast_engine_begin
  -Wl,-exported_symbol,_mast_engine_leave -Wl,-exported_symbol,_mast_engine_end)
set_target_properties(metalcl PROPERTIES INSTALL_NAME_DIR "@rpath" BUILD_WITH_INSTALL_NAME_DIR TRUE)
