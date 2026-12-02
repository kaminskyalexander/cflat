cmake_minimum_required(VERSION 3.25)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
project(cflat LANGUAGES C CXX)

find_package(LLVM REQUIRED CONFIG)
if(NOT LLVM_VERSION_MAJOR STREQUAL "23")
    message(FATAL_ERROR "cflat requires LLVM 23")
endif()

separate_arguments(llvm_definitions NATIVE_COMMAND "${LLVM_DEFINITIONS}")

add_library(cflat_llvm INTERFACE)
target_compile_features(cflat_llvm INTERFACE cxx_std_23)
target_include_directories(cflat_llvm SYSTEM INTERFACE ${LLVM_INCLUDE_DIRS})
target_compile_options(cflat_llvm INTERFACE ${llvm_definitions})

add_subdirectory(tools/cflat-tblgen)

set(cflat_grammar "${PROJECT_SOURCE_DIR}/data/cflat.td")

# Correctness tests
option(BUILD_TESTING "Build cflat tests" OFF)
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(unittests)
endif()
