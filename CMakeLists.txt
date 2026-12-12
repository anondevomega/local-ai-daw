cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary on macOS")

project(Nova VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(NOVA_BUILD_APP   "Build the desktop app" ON)
option(NOVA_BUILD_TESTS "Build the headless test runner" ON)

# JUCE and Tracktion Engine are pinned git submodules (see scripts/bootstrap.sh).
add_subdirectory(libs/JUCE)
add_subdirectory(libs/tracktion_engine/modules)

set(NOVA_DEFINITIONS
    JUCE_PLUGINHOST_AU=1
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_LV2=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1)

set(NOVA_LIBS
    tracktion::tracktion_core
    tracktion::tracktion_engine
    tracktion::tracktion_graph
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)

# Core: song model + command API. No UI, so tests and the MCP bridge can use it.
set(NOVA_CORE_SOURCES
    src/core/Session.cpp
    src/core/CommandApi.cpp
    src/core/Commands.cpp
    src/core/DeviceCommands.cpp
    src/core/MixCommands.cpp
    src/core/SessionCommands.cpp
    src/core/AudioCommands.cpp
    src/core/AutomationCommands.cpp
    src/core/PluginCatalog.cpp
    src/core/ControlServer.cpp
    src/core/PluginScanService.cpp
    src/core/PluginClassifier.cpp
    src/core/AifcAudioFormat.cpp)

function(nova_configure target)
    target_include_directories(${target} PRIVATE src)
    target_compile_definitions(${target} PRIVATE ${NOVA_DEFINITIONS})
    target_link_libraries(${target} PRIVATE ${NOVA_LIBS})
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

if(NOVA_BUILD_APP)
    juce_add_gui_app(Nova
        PRODUCT_NAME "Nova"
        DOCUMENT_EXTENSIONS novasong lwsong
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/nova-icon.png"
        COMPANY_NAME "Nova"
        BUNDLE_ID "com.nova.daw"
        MICROPHONE_PERMISSION_ENABLED TRUE
        MICROPHONE_PERMISSION_TEXT "Nova records audio from your inputs."
        PLUGINHOST_AU TRUE
        NEEDS_CURL FALSE
        NEEDS_WEB_BROWSER FALSE)

    target_sources(Nova PRIVATE
        ${NOVA_CORE_SOURCES}
        src/Main.cpp
        src/ui/Theme.cpp
        src/ui/MainComponent.cpp
        src/ui/TransportBar.cpp
        src/ui/Appearance.cpp
        src/ui/AppearanceDialog.cpp
        src/ui/ArrangementView.cpp
        src/ui/SessionView.cpp
        src/ui/BottomPanel.cpp
        src/ui/BrowserPanel.cpp
        src/ui/DevicePanel.cpp
        src/ui/PianoRoll.cpp
        src/ui/PluginWindow.cpp)

    nova_configure(Nova)
    target_link_libraries(Nova PRIVATE juce::juce_recommended_warning_flags)
endif()

# nova-mcp: stdio MCP server for Claude Desktop, forwards to the running app. Needs only juce_core.
juce_add_console_app(NovaMcp PRODUCT_NAME "nova-mcp")
# PRODUCT_NAME only reaches Xcode builds; OUTPUT_NAME makes Makefile/Ninja builds produce the same file name.
set_target_properties(NovaMcp PROPERTIES OUTPUT_NAME "nova-mcp")
target_sources(NovaMcp PRIVATE tools/NovaMcp.cpp)
target_compile_definitions(NovaMcp PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(NovaMcp PRIVATE juce::juce_core juce::juce_recommended_config_flags)

# nova-scan: tests a single plugin file in its own process (see tools/NovaScan.cpp).
juce_add_console_app(NovaScan PRODUCT_NAME "nova-scan")
set_target_properties(NovaScan PROPERTIES OUTPUT_NAME "nova-scan")
target_sources(NovaScan PRIVATE tools/NovaScan.cpp)
target_compile_definitions(NovaScan PRIVATE ${NOVA_DEFINITIONS})
target_link_libraries(NovaScan PRIVATE juce::juce_audio_processors_headless juce::juce_events juce::juce_recommended_config_flags)

if(NOVA_BUILD_TESTS)
    juce_add_console_app(NovaTests PRODUCT_NAME "NovaTests")
    target_sources(NovaTests PRIVATE
        ${NOVA_CORE_SOURCES}
        tests/TestMain.cpp
        tests/CommandApiTests.cpp)
    nova_configure(NovaTests)
    target_link_libraries(NovaTests PRIVATE juce::juce_gui_extra)
    enable_testing()
    add_test(NAME NovaTests COMMAND NovaTests)
endif()
