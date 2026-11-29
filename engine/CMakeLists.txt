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
# Vendored reference SGP4 (Vallado et al., AIAA 2006-6753). Unmodified upstream code:
# compiled with warnings off (not ours to change) and strict IEEE semantics, since the
# verification suite compares against reference output at the 1e-8 km level.
# ---------------------------------------------------------------------------
add_library(vallado_sgp4 STATIC third_party/vallado_sgp4/SGP4.cpp)
target_include_directories(vallado_sgp4 SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/vallado_sgp4)
set_target_properties(vallado_sgp4 PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(vallado_sgp4 PRIVATE /W0 /fp:precise)
    target_compile_definitions(vallado_sgp4 PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(vallado_sgp4 PRIVATE -w -ffp-contract=off)
endif()

# ---------------------------------------------------------------------------
# Core library: pure computation, no I/O.
# ---------------------------------------------------------------------------
add_library(astrovision_core STATIC
    src/batch.cpp
    src/elements.cpp
    src/frames.cpp
    src/geodesy.cpp
    src/omm.cpp
    src/passes.cpp
    src/sgp4.cpp
    src/sun.cpp
    src/time.cpp
    src/tle.cpp
    src/topocentric.cpp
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
# SGP4.h is an implementation detail: linked privately, never exposed in public headers.
target_link_libraries(astrovision_core PRIVATE vallado_sgp4)
if(MSVC)
    target_compile_options(astrovision_core PRIVATE /fp:precise)
else()
    target_compile_options(astrovision_core PRIVATE -ffp-contract=off)
endif()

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
