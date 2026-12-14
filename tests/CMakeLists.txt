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

# Real standalone mock CLAP instrument DLL for dual-CI LoadLibraryW host testing
add_library(mock_clap_plugin MODULE
    mock_clap_plugin.cpp
)
target_link_libraries(mock_clap_plugin PRIVATE clap_headers)
set_target_properties(mock_clap_plugin PROPERTIES
    AUTOMOC OFF
    PREFIX ""
    SUFFIX ".clap"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_executable(piano_core_tests
    test_hardware_expression.cpp
    test_music_theory.cpp
    test_song_library.cpp
    test_synth_engine.cpp
    test_recorder.cpp
    test_practice_engine.cpp
    test_phase2b_core.cpp
    test_clap_host.cpp
    test_accompaniment.cpp
)

add_dependencies(piano_core_tests mock_clap_plugin SoundTouch)

# Copy dynamically linked SoundTouch.dll next to piano_core_tests.exe for CTest on MSVC & MSYS2
add_custom_command(TARGET piano_core_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:SoundTouch>"
        "$<TARGET_FILE_DIR:piano_core_tests>/SoundTouch.dll"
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
