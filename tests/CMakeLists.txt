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
    test_theme_spec.cpp
)

add_dependencies(piano_core_tests mock_clap_plugin SoundTouch)

# theme_spec.h is Qt-free and lives under src/qt; tests include it directly.
target_include_directories(piano_core_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src/qt
)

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

# ---------------------------------------------------------------------------
# Optional Qt side theme tests: Runtime ThemeSpec / QPalette / QSS.
# GTest + Qt6::Gui only (no Qt6::Test, no QApplication, no AUTOMOC).
# Skipped when Qt is not available (e.g. -DPIANOSTUDIO_BUILD_APP=OFF and no Qt
# on CMAKE_PREFIX_PATH / PATH).
# ---------------------------------------------------------------------------
if(NOT TARGET Qt6::Gui)
    find_package(Qt6 QUIET COMPONENTS Gui)
endif()
if(TARGET Qt6::Gui)
    add_executable(piano_theme_qt_tests
        test_theme_tokens.cpp
        ../src/qt/theme_tokens.cpp
    )
    set_target_properties(piano_theme_qt_tests PROPERTIES
        AUTOMOC OFF
        AUTORCC OFF
        AUTOUIC OFF
    )
    target_include_directories(piano_theme_qt_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/src/qt
    )
    target_link_libraries(piano_theme_qt_tests PRIVATE
        GTest::gtest_main
        Qt6::Gui
    )
    target_compile_definitions(piano_theme_qt_tests PRIVATE NOMINMAX)
    if(MSVC)
        target_compile_options(piano_theme_qt_tests PRIVATE /utf-8 /W3 /permissive-)
    else()
        target_compile_options(piano_theme_qt_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()

    # Keep the CTest executable self-contained: copy Qt6Core/Qt6Gui next to it
    # so it runs without relying on Qt's bin directory being on PATH (MSVC CI).
    add_custom_command(TARGET piano_theme_qt_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:Qt6::Core>"
            "$<TARGET_FILE_DIR:piano_theme_qt_tests>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:Qt6::Gui>"
            "$<TARGET_FILE_DIR:piano_theme_qt_tests>"
    )

    # Deliberately plain add_test: the binary is discovered lazily by CTest,
    # not by gtest_discover_tests at build time (avoids DLL-load failures while
    # discovering on MSVC).
    add_test(NAME piano_theme_qt_tests COMMAND piano_theme_qt_tests)
endif()
