# Build and test tooling, never part of the app bundle.

# Builds bibles.sqlite from the eBible.org downloads (app/CMakeLists.txt runs it).
add_executable(bible-build bible-build/main.cpp)
target_link_libraries(bible-build PRIVATE Qt6::Core Qt6::Sql visualis_core)

if(APPLE)
    # A software display for hot-plug tests without monitors (scripts/hotplug-test.sh).
    # Uses CGVirtualDisplay, an undocumented macOS API.
    enable_language(OBJC)
    add_executable(virtual-display virtual-display.m)
    target_compile_options(virtual-display PRIVATE -fobjc-arc)
    target_link_libraries(virtual-display PRIVATE "-framework Foundation" "-framework CoreGraphics")
endif()
