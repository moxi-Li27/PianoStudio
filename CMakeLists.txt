cmake_minimum_required(VERSION 3.20)
project(PianoStudio VERSION 1.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(PIANOSTUDIO_BUILD_TESTS "Build core engine unit tests with CTest + GoogleTest" ON)
option(PIANOSTUDIO_BUILD_APP "Build Qt 6 desktop application" ON)

# ============================================================================
# Third-Party: MIT-licensed miniz (zero external zlib DLL, MSVC & GCC clean)
# ============================================================================
add_library(miniz STATIC
    third_party/miniz/miniz.h
    third_party/miniz/miniz.c
)
target_include_directories(miniz PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniz)
if(MSVC)
    target_compile_definitions(miniz PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(miniz PRIVATE /W0)
else()
    target_compile_options(miniz PRIVATE -w)
endif()

# ============================================================================
# Third-Party: MIT-licensed CLAP v1.2.2 C Headers (Header-Only INTERFACE)
# ============================================================================
add_library(clap_headers INTERFACE)
target_include_directories(clap_headers INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/clap/include
)

# ============================================================================
# Third-Party: MIT/PD Single-Header Audio Decoders (WAV / FLAC / MP3 / Ogg)
# ============================================================================
add_library(audio_decoders INTERFACE)
target_include_directories(audio_decoders INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/audio_decoders
)

# ============================================================================
# Third-Party: SoundTouch v2.3.3 (LGPLv2.1 — STRICTLY Dynamically Linked DLL!)
# ============================================================================
set(SOUNDTOUCH_ZIP "${CMAKE_BINARY_DIR}/_deps/soundtouch-2.3.3.zip")
set(SOUNDTOUCH_EXTRACT "${CMAKE_BINARY_DIR}/_deps/soundtouch-extract")
set(SOUNDTOUCH_SRC_DIR "${SOUNDTOUCH_EXTRACT}/soundtouch")
if(NOT EXISTS "${SOUNDTOUCH_SRC_DIR}/include/SoundTouch.h")
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/_deps")
    if(NOT EXISTS "${SOUNDTOUCH_ZIP}")
        message(STATUS "Downloading SoundTouch 2.3.3 (LGPLv2.1) for dynamic SoundTouch.dll build...")
        file(DOWNLOAD
            "https://codeberg.org/soundtouch/soundtouch/archive/2.3.3.zip"
            "${SOUNDTOUCH_ZIP}"
            SHOW_PROGRESS
            TLS_VERIFY ON
            STATUS _st_dl_status
        )
        list(GET _st_dl_status 0 _st_dl_code)
        if(NOT _st_dl_code EQUAL 0)
            message(FATAL_ERROR "Failed to download SoundTouch 2.3.3: ${_st_dl_status}")
        endif()
    endif()
    file(ARCHIVE_EXTRACT INPUT "${SOUNDTOUCH_ZIP}" DESTINATION "${SOUNDTOUCH_EXTRACT}")
endif()

add_library(SoundTouch SHARED
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/AAFilter.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/BPMDetect.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/FIFOSampleBuffer.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/FIRFilter.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/InterpolateCubic.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/InterpolateLinear.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/InterpolateShannon.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/PeakFinder.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/RateTransposer.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/SoundTouch.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/TDStretch.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/cpu_detect_x86.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/mmx_optimized.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouch/sse_optimized.cpp
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouchDLL/SoundTouchDLL.cpp
)
target_include_directories(SoundTouch PUBLIC
    ${SOUNDTOUCH_SRC_DIR}/include
    ${SOUNDTOUCH_SRC_DIR}/source/SoundTouchDLL
)
target_compile_definitions(SoundTouch PRIVATE
    DLL_EXPORTS
    SOUNDTOUCH_FLOAT_SAMPLES
)
if(MSVC)
    target_compile_definitions(SoundTouch PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(SoundTouch PRIVATE /W0)
else()
    target_compile_options(SoundTouch PRIVATE -w)
endif()
set_target_properties(SoundTouch PROPERTIES
    AUTOMOC OFF
    PREFIX ""
    OUTPUT_NAME "SoundTouch"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/dist_qt"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_SOURCE_DIR}/dist_qt"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_SOURCE_DIR}/dist_qt"
)

# ============================================================================
# Pure C++20 Qt-Free Core Engine Library (shared by App and Unit Tests)
# ============================================================================
add_library(piano_core STATIC
    src/hardware_expression.h
    src/hardware_expression.cpp
    src/music_theory.h
    src/music_theory.cpp
    src/midi_input.h
    src/midi_input.cpp
    src/sf2_loader.h
    src/sf2_loader.cpp
    src/synth_engine.h
    src/synth_engine.cpp
    src/plugins/instrument_plugin.h
    src/plugins/synth_router.h
    src/plugins/synth_router.cpp
    src/plugins/clap/clap_scanner.h
    src/plugins/clap/clap_scanner.cpp
    src/plugins/clap/clap_plugin_instance.h
    src/plugins/clap/clap_plugin_instance.cpp
    src/accompaniment/time_stretcher.h
    src/accompaniment/soundtouch_stretcher.h
    src/accompaniment/soundtouch_stretcher.cpp
    src/accompaniment/audio_decoder.h
    src/accompaniment/audio_decoder.cpp
    src/accompaniment/accompaniment_player.h
    src/accompaniment/accompaniment_player.cpp
    src/audio_wasapi_utils.h
    src/audio_engine.h
    src/audio_engine.cpp
    src/audio_wasapi.cpp
    src/audio_asio.cpp
    src/recorder.h
    src/recorder.cpp
    src/song_utils.h
    src/song_library.h
    src/song_library.cpp
    src/midi_parser.cpp
    src/musicxml_parser.cpp
    src/builtin_curriculum.cpp
    src/practice_engine.h
    src/practice_engine.cpp
    src/practice_analytics.h
    src/practice_analytics.cpp
    src/practice_bookmarks.h
    src/practice_bookmarks.cpp
    src/sight_reading_mastery.h
    src/sight_reading_mastery.cpp
)

target_include_directories(piano_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(piano_core PUBLIC
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

if(MSVC)
    target_compile_definitions(piano_core PUBLIC _CRT_SECURE_NO_WARNINGS)
    target_compile_options(piano_core PRIVATE /utf-8 /W3 /permissive-)
else()
    target_compile_options(piano_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

target_link_libraries(piano_core PUBLIC
    miniz
    clap_headers
    audio_decoders
    SoundTouch
    winmm
    ole32
    uuid
    advapi32
)

# ============================================================================
# Qt 6 Desktop Application (Zero Private Modules, Zero ElaWidgetTools!)
# ============================================================================
if(PIANOSTUDIO_BUILD_APP)
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTORCC ON)
    set(CMAKE_AUTOUIC ON)

    find_package(QT NAMES Qt6 REQUIRED COMPONENTS Widgets Svg OpenGL OpenGLWidgets)
    find_package(Qt6 REQUIRED COMPONENTS Widgets Svg OpenGL OpenGLWidgets)

    set(QT_UI_SOURCES
        src/qt/theme_spec.h
        src/qt/theme_tokens.h
        src/qt/theme_tokens.cpp
        src/qt/theme_manager.h
        src/qt/theme_manager.cpp
        src/qt/theme_chrome.h
        src/qt/theme_chrome.cpp
        src/qt/appearance_popover.h
        src/qt/appearance_popover.cpp
        src/qt/music_font.h
        src/qt/toggle_switch.h
        src/qt/toggle_switch.cpp
        src/qt/toast_banner.h
        src/qt/toast_banner.cpp
        src/qt/grand_staff_widget.h
        src/qt/grand_staff_widget.cpp
        src/qt/piano_keyboard_widget.h
        src/qt/piano_keyboard_widget.cpp
        src/qt/drill_staff_widget.h
        src/qt/sight_reading_page.h
        src/qt/sight_reading_page.cpp
        src/qt/theory_guide_page.h
        src/qt/theory_guide_page.cpp
        src/qt/sheet_layout_engine.h
        src/qt/sheet_layout_engine.cpp
        src/qt/sheet_overlay_layer.h
        src/qt/sheet_overlay_layer.cpp
        src/qt/rolling_score_widget.h
        src/qt/rolling_score_widget.cpp
        src/qt/clips_notes_drawer.h
        src/qt/clips_notes_drawer.cpp
        src/qt/sheet_music_widget.h
        src/qt/sheet_music_widget.cpp
        src/qt/sheet_engraving.cpp
        src/qt/score_import_dialog.h
        src/qt/score_import_dialog.cpp
        src/qt/recordings_dialog.h
        src/qt/recordings_dialog.cpp
        src/qt/practice_stats_dialog.h
        src/qt/practice_stats_dialog.cpp
        src/qt/overlay_drawer.h
        src/qt/overlay_drawer.cpp
        src/qt/song_library_drawer.h
        src/qt/song_library_drawer.cpp
        src/qt/practice_settings_popover.h
        src/qt/practice_settings_popover.cpp
        src/qt/wizard/connect_piano_wizard.h
        src/qt/wizard/connect_piano_wizard.cpp
        src/qt/wizard/audio_troubleshooter_dialog.h
        src/qt/wizard/audio_troubleshooter_dialog.cpp
        src/qt/waterfall_scene.h
        src/qt/waterfall_cpu_canvas.h
        src/qt/waterfall_cpu_canvas.cpp
        src/qt/waterfall_gpu_canvas.h
        src/qt/waterfall_gpu_canvas.cpp
        src/qt/waterfall_page.h
        src/qt/waterfall_page.cpp
        src/qt/audio_settings_dialog.h
        src/qt/audio_settings_dialog.cpp
        src/qt/plugin_editor_window.h
        src/qt/plugin_editor_window.cpp
        src/qt/plugin_manager_dialog.h
        src/qt/plugin_manager_dialog.cpp
        src/qt/velocity_curve_widget.h
        src/qt/velocity_curve_widget.cpp
        src/qt/hardware_settings_dialog.h
        src/qt/hardware_settings_dialog.cpp
        src/qt/velocity_meter_widget.h
        src/qt/main_window.h
        src/qt/main_window.cpp
        src/qt/main_window_dialogs.cpp
        src/qt/main_window_input.cpp
        src/qt/main_window_settings.cpp
        src/qt/main_qt.cpp
    )

    add_executable(PianoStudio WIN32
        ${QT_UI_SOURCES}
        resources/app_icon.rc
        resources/app_resources.qrc
    )

    target_include_directories(PianoStudio PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/qt
    )

    if(MSVC)
        target_compile_options(PianoStudio PRIVATE /utf-8 /W3 /permissive-)
    else()
        target_compile_options(PianoStudio PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()

    target_link_libraries(PianoStudio PRIVATE
        piano_core
        Qt6::Widgets
        Qt6::Svg
        Qt6::OpenGL
        Qt6::OpenGLWidgets
        shell32
        dwmapi
    )

    # Output directly into dist_qt so runtime DLLs stay cleanly organized
    set_target_properties(PianoStudio PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/dist_qt"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_SOURCE_DIR}/dist_qt"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_SOURCE_DIR}/dist_qt"
    )
endif()

# ============================================================================
# Core Engine Unit Tests (CTest + GoogleTest)
# ============================================================================
if(PIANOSTUDIO_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
