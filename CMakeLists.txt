cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary on macOS")

project(Loopwright VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(LOOPWRIGHT_BUILD_APP   "Build the desktop app" ON)
option(LOOPWRIGHT_BUILD_TESTS "Build the headless test runner" ON)

# JUCE and Tracktion Engine are pinned git submodules (see scripts/bootstrap.sh).
add_subdirectory(libs/JUCE)
add_subdirectory(libs/tracktion_engine/modules)

set(LOOPWRIGHT_DEFINITIONS
    JUCE_PLUGINHOST_AU=1
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_LV2=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1)

set(LOOPWRIGHT_LIBS
    tracktion::tracktion_core
    tracktion::tracktion_engine
    tracktion::tracktion_graph
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)

# Core: song model + command API. No UI, so tests and the MCP bridge can use it.
set(LOOPWRIGHT_CORE_SOURCES
    src/core/Session.cpp
    src/core/CommandApi.cpp
    src/core/Commands.cpp
    src/core/DeviceCommands.cpp
    src/core/PluginCatalog.cpp)

function(loopwright_configure target)
    target_include_directories(${target} PRIVATE src)
    target_compile_definitions(${target} PRIVATE ${LOOPWRIGHT_DEFINITIONS})
    target_link_libraries(${target} PRIVATE ${LOOPWRIGHT_LIBS})
    set_target_properties(${target} PROPERTIES C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)
    if(APPLE)
        target_compile_options(${target} PRIVATE -fno-aligned-allocation)
    endif()
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU")
        target_compile_options(${target} PRIVATE -Wno-unknown-pragmas)
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_libraries(${target} PRIVATE atomic)
    endif()
endfunction()

if(LOOPWRIGHT_BUILD_APP)
    juce_add_gui_app(Loopwright
        PRODUCT_NAME "Loopwright"
        COMPANY_NAME "Loopwright"
        BUNDLE_ID "com.loopwright.daw"
        MICROPHONE_PERMISSION_ENABLED TRUE
        MICROPHONE_PERMISSION_TEXT "Loopwright records audio from your inputs."
        PLUGINHOST_AU TRUE
        NEEDS_CURL FALSE
        NEEDS_WEB_BROWSER FALSE
        PLIST_TO_MERGE "<key>NSRemovableVolumesUsageDescription</key><string>Loopwright scans plugin folders you choose, including ones on removable drives.</string>\n<key>NSNetworkVolumesUsageDescription</key><string>Loopwright scans plugin folders you choose, including ones on network drives.</string>\n<key>NSDesktopFolderUsageDescription</key><string>Loopwright opens songs, samples and plugins you choose from your Desktop.</string>\n<key>NSDocumentsFolderUsageDescription</key><string>Loopwright saves and opens your songs in your Documents folder.</string>\n<key>NSDownloadsFolderUsageDescription</key><string>Loopwright opens songs, samples and plugins you choose from your Downloads folder.</string>")

    target_sources(Loopwright PRIVATE
        ${LOOPWRIGHT_CORE_SOURCES}
        src/Main.cpp
        src/ui/Theme.cpp
        src/ui/MainComponent.cpp
        src/ui/TransportBar.cpp
        src/ui/Appearance.cpp
        src/ui/AppearanceDialog.cpp
        src/ui/ArrangementView.cpp
        src/ui/BottomPanel.cpp
        src/ui/BrowserPanel.cpp
        src/ui/DevicePanel.cpp
        src/ui/PianoRoll.cpp
        src/ui/PluginWindow.cpp)

    loopwright_configure(Loopwright)
    target_link_libraries(Loopwright PRIVATE juce::juce_recommended_warning_flags)
endif()

if(LOOPWRIGHT_BUILD_TESTS)
    juce_add_console_app(LoopwrightTests PRODUCT_NAME "LoopwrightTests")
    target_sources(LoopwrightTests PRIVATE
        ${LOOPWRIGHT_CORE_SOURCES}
        tests/TestMain.cpp
        tests/CommandApiTests.cpp)
    loopwright_configure(LoopwrightTests)
    target_link_libraries(LoopwrightTests PRIVATE juce::juce_gui_extra)
    enable_testing()
    add_test(NAME LoopwrightTests COMMAND LoopwrightTests)
endif()
