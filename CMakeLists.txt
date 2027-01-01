cmake_minimum_required(VERSION 3.24)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # no VC++ redistributable needed
set(DLS_VERSION 0.1.0 CACHE STRING "Version shown by the plugin")
project(DrumLoopSplitter VERSION ${DLS_VERSION} LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(DLS_JUCE_DIR "" CACHE PATH "Local JUCE checkout (fetched from GitHub when empty)")
if(DLS_JUCE_DIR)
    add_subdirectory(${DLS_JUCE_DIR} juce EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(DrumLoopSplitter
    PRODUCT_NAME "Drum Loop Splitter"
    COMPANY_NAME "DrumLoopSplitter"
    BUNDLE_ID com.drumloopsplitter.plugin
    PLUGIN_MANUFACTURER_CODE Dlsp
    PLUGIN_CODE Dls1
    FORMATS VST3 Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    VST3_CATEGORIES Instrument Drum Sampler
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(DlsAssets SOURCES assets/Inter-Regular.ttf assets/Inter-SemiBold.ttf)

target_sources(DrumLoopSplitter PRIVATE
    src/core/Analysis.cpp src/Kit.cpp src/PluginProcessor.cpp src/PluginEditor.cpp src/LoopBrowser.cpp)
if(WIN32)
    # Microsoft's browser component, for the Looperman page. Linked statically, so no extra DLL ships.
    include(FetchContent)
    FetchContent_Declare(webview2 URL https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.4443.33/microsoft.web.webview2.1.0.4443.33.nupkg
        URL_HASH SHA256=a570cb0767db31c525040c4f889aa32cedbd71ff92d5fc2e0e98b85f9530d44b DOWNLOAD_NAME webview2.zip)
    FetchContent_MakeAvailable(webview2)
    target_include_directories(DrumLoopSplitter PRIVATE ${webview2_SOURCE_DIR}/build/native/include)
    target_link_libraries(DrumLoopSplitter PUBLIC ${webview2_SOURCE_DIR}/build/native/x64/WebView2LoaderStatic.lib version.lib)
endif()
target_include_directories(DrumLoopSplitter PUBLIC src)
target_compile_definitions(DrumLoopSplitter PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_MODAL_LOOPS_PERMITTED=0)
target_link_libraries(DrumLoopSplitter
    PRIVATE DlsAssets juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
if(NOT MSVC)
    target_compile_options(DrumLoopSplitter PRIVATE -Wall -Wextra)
endif()

# Loads the built VST3 the way a DAW does and reads the piano roll names back.
juce_add_console_app(DlsHostCheck PRODUCT_NAME "DlsHostCheck")
target_sources(DlsHostCheck PRIVATE tools/check/Host.cpp)
target_compile_definitions(DlsHostCheck PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(DlsHostCheck PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)

# Headless helper: runs the self test and renders the real editor to a PNG.
juce_add_console_app(DlsCheck PRODUCT_NAME "DlsCheck")
target_sources(DlsCheck PRIVATE tools/check/Main.cpp tools/check/Browser.cpp)
target_include_directories(DlsCheck PRIVATE src $<TARGET_PROPERTY:DrumLoopSplitter,INCLUDE_DIRECTORIES>)
target_compile_definitions(DlsCheck PRIVATE $<TARGET_PROPERTY:DrumLoopSplitter,COMPILE_DEFINITIONS>)
target_link_libraries(DlsCheck PRIVATE DrumLoopSplitter DlsAssets)
