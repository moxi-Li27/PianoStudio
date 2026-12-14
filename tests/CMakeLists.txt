find_package(GTest CONFIG QUIET)
if(NOT GTest_FOUND)
    include(FetchContent)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(googletest)
endif()

add_executable(piano_core_tests
    test_hardware_expression.cpp
    test_music_theory.cpp
    test_song_library.cpp
    test_synth_engine.cpp
    test_recorder.cpp
    test_practice_engine.cpp
    test_phase2b_core.cpp
)

target_link_libraries(piano_core_tests PRIVATE
    piano_core
    GTest::gtest_main
)

if(MSVC)
    target_compile_options(piano_core_tests PRIVATE /utf-8 /W3 /permissive-)
else()
    target_compile_options(piano_core_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

include(GoogleTest)
gtest_discover_tests(piano_core_tests)
