# MIT License
# Copyright (c) 2026 dbjwhs

include(FetchContent)

# Fetch GoogleTest
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0
)

# For Windows: Prevent overriding the parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(googletest)

# GoogleTest is a third-party dependency fetched via FetchContent. The root
# CMakeLists applies -Wall -Wextra -Werror project-wide, and those flags also
# land on GoogleTest's own translation units. Newer compilers emit warnings
# inside GoogleTest's headers (e.g. AppleClang 21 raises -Wcharacter-conversion
# in gtest-printers.h) which -Werror then promotes to hard errors, breaking a
# clean from-scratch build of the test targets. Song's strict warning policy is
# for Song's own code, not vendored third-party sources, so silence warnings on
# the GoogleTest/GoogleMock targets. First-party targets (song, songc, the test
# executables, sing, examples, fuzz) keep -Wall -Wextra -Werror unchanged.
foreach(_gtest_target gtest gtest_main gmock gmock_main)
    if(TARGET ${_gtest_target})
        target_compile_options(${_gtest_target} PRIVATE -w)
    endif()
endforeach()

# Enable testing
include(GoogleTest)

# Test executable
add_executable(song_tests
    buffer_test.cpp
    wire_test.cpp
    pipe_test.cpp
    process_test.cpp
    manager_test.cpp
    transport_test.cpp
    discovery_test.cpp
    security_test.cpp
    registry_test.cpp
    object_test.cpp
    logging_test.cpp
    runtime_test.cpp
    lexer_test.cpp
    parser_test.cpp
    resolver_test.cpp
    codegen_test.cpp
    scaffold_test.cpp
    python_codegen_test.cpp
    rust_codegen_test.cpp
    stress_test.cpp
    tls_test.cpp
    stream_test.cpp
    version_test.cpp
    build_info_test.cpp
    gap_tests.cpp
    prop_notify_test.cpp
    fanout_test.cpp
    fuzz_test.cpp
    golden_test.cpp
    ${CMAKE_SOURCE_DIR}/compiler/lexer.cpp
    ${CMAKE_SOURCE_DIR}/compiler/parser.cpp
    ${CMAKE_SOURCE_DIR}/compiler/resolver.cpp
    ${CMAKE_SOURCE_DIR}/compiler/codegen.cpp
    ${CMAKE_SOURCE_DIR}/compiler/python_codegen.cpp
    ${CMAKE_SOURCE_DIR}/compiler/rust_codegen.cpp
    ${CMAKE_SOURCE_DIR}/compiler/scaffold.cpp
)

target_link_libraries(song_tests
    song
    GTest::gtest_main
)

target_include_directories(song_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/compiler
)

# Provide source directory path for test cert discovery
target_compile_definitions(song_tests PRIVATE
    SONG_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    SONG_CXX_COMPILER="${CMAKE_CXX_COMPILER}"
)

# Discover tests for CTest
# RESOURCE_LOCK prevents parallel execution of tests that use network ports
gtest_discover_tests(song_tests
    PROPERTIES RESOURCE_LOCK network_ports
)

# songc reports what it was built from.
add_test(NAME songc_version COMMAND songc --version)
set_tests_properties(songc_version PROPERTIES
    PASS_REGULAR_EXPRESSION "^songc [0-9]+\\.[0-9]+\\.[0-9]+ \\(")
