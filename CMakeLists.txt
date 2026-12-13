cmake_minimum_required(VERSION 3.20)
project(PianoStudio VERSION 1.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(QT NAMES Qt6 REQUIRED COMPONENTS Widgets WidgetsPrivate Svg)
find_package(Qt6 REQUIRED COMPONENTS Widgets WidgetsPrivate Svg)

# Build open-source ElaWidgetTools directly as a static library (no extra DLL needed!)
set(ELAWIDGETTOOLS_BUILD_STATIC_LIB ON CACHE BOOL "" FORCE)
set(ELAWIDGETTOOLS_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/ElaWidgetTools-main/ElaWidgetTools)

set(CORE_SOURCES
    src/music_theory.h
    src/music_theory.cpp
    src/midi_input.h
    src/midi_input.cpp
    src/synth_engine.h
    src/synth_engine.cpp
    src/audio_engine.h
    src/audio_engine.cpp
    src/recorder.h
    src/recorder.cpp
    src/song_library.h
    src/song_library.cpp
)

set(QT_UI_SOURCES
    src/qt/theme_tokens.h
    src/qt/music_font.h
    src/qt/grand_staff_widget.h
    src/qt/grand_staff_widget.cpp
    src/qt/piano_keyboard_widget.h
    src/qt/piano_keyboard_widget.cpp
    src/qt/sight_reading_page.h
    src/qt/sight_reading_page.cpp
    src/qt/theory_guide_page.h
    src/qt/theory_guide_page.cpp
    src/qt/sheet_music_widget.h
    src/qt/sheet_music_widget.cpp
    src/qt/score_import_dialog.h
    src/qt/score_import_dialog.cpp
    src/qt/recordings_dialog.h
    src/qt/recordings_dialog.cpp
    src/qt/practice_stats_dialog.h
    src/qt/practice_stats_dialog.cpp
    src/qt/waterfall_page.h
    src/qt/waterfall_page.cpp
    src/qt/audio_settings_dialog.h
    src/qt/audio_settings_dialog.cpp
    src/qt/main_window.h
    src/qt/main_window.cpp
    src/qt/main_qt.cpp
)

add_executable(PianoStudio WIN32
    ${CORE_SOURCES}
    ${QT_UI_SOURCES}
    resources/app_icon.rc
    resources/app_resources.qrc
)

target_include_directories(PianoStudio PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/qt
)

target_compile_definitions(PianoStudio PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    ELAWIDGETTOOLS_LIBRARY
)

target_link_libraries(PianoStudio PRIVATE
    Qt6::Widgets
    Qt6::Svg
    ElaWidgetTools
    winmm
    ole32
    uuid
    advapi32
    shell32
    dwmapi
    z
)

# Output directly into dist_qt so runtime DLLs stay cleanly organized
set_target_properties(PianoStudio PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/dist_qt"
)
