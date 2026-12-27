# --- Test framework ---
# Prefer the distribution package: it needs no network, which matters on CI
# runners and when building offline. Fall back to fetching a pinned release
# so a developer on a distro without Catch2 v3 is not blocked.
find_package(Catch2 3 QUIET)

if(NOT Catch2_FOUND)
    message(STATUS "Catch2 v3 not found, fetching it")
    include(FetchContent)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.5.2
    )
    FetchContent_MakeAvailable(Catch2)
else()
    message(STATUS "Using system Catch2 ${Catch2_VERSION}")
endif()

# --- Link target ---
# Prefer the static library: it is the same translation units without the
# dynamic loader in the way, so a test run needs no LD_LIBRARY_PATH.
if(TARGET fronius_static)
    set(FRONIUS_TEST_LIB fronius_static)
else()
    set(FRONIUS_TEST_LIB fronius_shared)
endif()

set(TEST_SOURCES
    test_modbus_utils.cpp
    test_modbus_error.cpp
    test_modbus_config.cpp
    test_register_decode.cpp
    test_inverter_inputs.cpp
)

add_executable(fronius_tests ${TEST_SOURCES})

target_link_libraries(fronius_tests
    PRIVATE
        ${FRONIUS_TEST_LIB}
        Catch2::Catch2WithMain
)

set_target_properties(fronius_tests PROPERTIES CXX_STANDARD 23)

# Register every Catch2 TEST_CASE as its own CTest entry, so a failure names
# the behaviour that broke rather than just the binary. Costs one process
# launch per case, which is nothing at this size, and buys `ctest -R` name
# filtering and `ctest -j` parallelism.
include(Catch)
catch_discover_tests(fronius_tests)
