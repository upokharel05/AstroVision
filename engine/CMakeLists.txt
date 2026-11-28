cmake_minimum_required(VERSION 3.28)

project(astrovision_engine
    VERSION 0.1.0
    DESCRIPTION "AstroVision orbital engine (SGP4, frames, geodesy, pass prediction)"
    LANGUAGES CXX)

option(ASTROVISION_BUILD_TESTS "Build the GoogleTest suite" ${PROJECT_IS_TOP_LEVEL})
option(ASTROVISION_BUILD_PYTHON "Build the pybind11 extension module" OFF)
option(ASTROVISION_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(cmake/CompilerWarnings.cmake)

configure_file(include/astrovision/version.hpp.in
               ${CMAKE_CURRENT_BINARY_DIR}/generated/astrovision/version.hpp @ONLY)

# ---------------------------------------------------------------------------
# Core library: pure computation, no I/O.
# ---------------------------------------------------------------------------
add_library(astrovision_core STATIC
    src/time.cpp
)
add_library(astrovision::core ALIAS astrovision_core)

target_include_directories(astrovision_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_BINARY_DIR}/generated
)
target_compile_features(astrovision_core PUBLIC cxx_std_20)
# Needed so the static library can be linked into the Python extension (shared object) on Linux.
set_target_properties(astrovision_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
astrovision_set_warnings(astrovision_core)

if(MSVC)
    # /utf-8: sources contain UTF-8 symbols in comments. /Zc:__cplusplus: report the real standard.
    target_compile_options(astrovision_core PUBLIC /utf-8 /Zc:__cplusplus)
endif()

if(ASTROVISION_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(ASTROVISION_BUILD_PYTHON)
    add_subdirectory(bindings)
endif()
