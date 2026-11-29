include(FetchContent)

FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    FIND_PACKAGE_ARGS NAMES GTest)
# Use the dynamic CRT on MSVC to match the rest of the build.
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(astrovision_tests
    test_batch.cpp
    test_frames.cpp
    test_geodesy.cpp
    test_omm.cpp
    test_passes.cpp
    test_sgp4_physics.cpp
    test_sgp4_verification.cpp
    test_sun.cpp
    test_time.cpp
    test_tle.cpp
    test_topocentric.cpp
    test_vec3.cpp
)
# vallado_sgp4 is linked directly so the verification suite can call the reference
# twoline2rv and compare against it.
target_link_libraries(astrovision_tests PRIVATE astrovision::core vallado_sgp4 GTest::gtest_main)
target_compile_definitions(astrovision_tests PRIVATE
    ASTROVISION_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
astrovision_set_warnings(astrovision_tests)

include(GoogleTest)
gtest_discover_tests(astrovision_tests DISCOVERY_MODE PRE_TEST)
