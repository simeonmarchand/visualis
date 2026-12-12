cmake_minimum_required(VERSION 3.21)
project(visualis VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Private API, which ADR 0001 accepts in two places: QRhi (GuiPrivate) in app/video/videoengine.cpp,
# and QZipReader/QZipWriter (CorePrivate) in core/deck/deckfonts.cpp and tests/syntheticdeck.h.
set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core CorePrivate Gui GuiPrivate Quick QuickControls2 Multimedia Network Sql)
qt_standard_project_setup(REQUIRES 6.8)

# Defaults to OFF so that building the app does not also build every test program.
option(VISUALIS_BUILD_TESTS "Build the Qt Test suite in tests/" OFF)

add_subdirectory(core)
add_subdirectory(app)
if(VISUALIS_BUILD_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    enable_testing()
    add_subdirectory(tests)
endif()
add_subdirectory(tools)

# spikes/ are throwaway prototypes with their own builds; they're not part of the app.
