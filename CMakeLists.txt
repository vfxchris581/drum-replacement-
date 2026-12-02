cmake_minimum_required(VERSION 3.22)

# Universal (Apple Silicon + Intel) macOS build, runs on macOS 11+
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
# Static MSVC runtime: no VC++ redistributable needed on user machines
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(DrumReplacer VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(DRE_CORE_ONLY "Build only the JUCE-free core + tests (no plugin)" OFF)
option(DRE_BUILD_TESTS "Build the test programs" ON)

# ---- Core DSP library (no JUCE) ---------------------------------------------------
add_library(dre_core STATIC
    DSP/Biquad.h DSP/SpscQueue.h DSP/Resampler.h DSP/Resampler.cpp
    DetectionEngine/HitDetector.h DetectionEngine/HitDetector.cpp
    DetectionEngine/Analysis.h DetectionEngine/Analysis.cpp
    SampleEngine/WavIO.h SampleEngine/WavIO.cpp
    SampleEngine/Sample.h SampleEngine/Sample.cpp
    SampleEngine/DrumSynth.h SampleEngine/DrumSynth.cpp
    SampleEngine/ReplacerEngine.h SampleEngine/ReplacerEngine.cpp
    SampleEngine/Offline.h SampleEngine/Offline.cpp
    TCI/TciDecoder.h TCI/TciDecoder.cpp
    TCI/TciLoader.h TCI/TciLoader.cpp
    Presets/FactoryPresets.h Presets/FactoryPresets.cpp)
target_include_directories(dre_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(dre_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(dre_core PRIVATE /W4 /wd4244 /wd4267 /wd4100)
else()
    target_compile_options(dre_core PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare)
endif()

# ---- Core tests ------------------------------------------------------------------------
if(DRE_BUILD_TESTS)
    enable_testing()
    add_executable(dre_tests
        Tests/TestMain.cpp Tests/TestFramework.h Tests/TestSignals.h
        Tests/DetectionTests.cpp Tests/EngineTests.cpp Tests/SampleTests.cpp)
    target_link_libraries(dre_tests PRIVATE dre_core)
    add_test(NAME core COMMAND dre_tests)

    add_executable(make_test_recordings Tests/MakeTestRecordings.cpp Tests/TestSignals.h)
    target_link_libraries(make_test_recordings PRIVATE dre_core)

    find_package(ZLIB QUIET)
    if(ZLIB_FOUND)
        add_executable(tci_parity_test Tests/tci_parity_test.cpp)
        target_include_directories(tci_parity_test PRIVATE TCI)
        target_link_libraries(tci_parity_test PRIVATE dre_core ZLIB::ZLIB)
        add_executable(tci_load_test Tests/TciLoadTest.cpp)
        target_link_libraries(tci_load_test PRIVATE dre_core ZLIB::ZLIB)
    endif()
endif()

if(DRE_CORE_ONLY)
    return()
endif()

# ---- JUCE --------------------------------------------------------------------------------
set(JUCE_SOURCE_DIR "" CACHE PATH "Use a local JUCE checkout instead of downloading it")
if(JUCE_SOURCE_DIR)
    add_subdirectory(${JUCE_SOURCE_DIR} JUCE EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(DrumReplacer
    PRODUCT_NAME "Drum Replacer"
    COMPANY_NAME "vfxchris581"
    COMPANY_WEBSITE "https://github.com/vfxchris581/drum-replacement-"
    BUNDLE_ID com.vfxchris581.drumreplacer
    PLUGIN_MANUFACTURER_CODE Vfxc
    PLUGIN_CODE Drmr
    FORMATS VST3 Standalone
    VST3_CATEGORIES Fx Drum
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    ICON_BIG ${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon.png
    VERSION ${PROJECT_VERSION})

target_sources(DrumReplacer PRIVATE
    Source/PluginProcessor.h Source/PluginProcessor.cpp
    Source/PluginEditor.h Source/PluginEditor.cpp
    Source/Parameters.h Source/Parameters.cpp
    Source/LayerModel.h Source/LayerModel.cpp
    Source/PresetManager.h Source/PresetManager.cpp
    UI/LookAndFeel.h UI/LookAndFeel.cpp
    UI/WaveformView.h UI/WaveformView.cpp
    UI/LayerPanel.h UI/LayerPanel.cpp
    UI/BrowserPanel.h UI/BrowserPanel.cpp
    UI/OfflineEditor.h UI/OfflineEditor.cpp
    UI/Widgets.h)

target_compile_definitions(DrumReplacer PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_MODAL_LOOPS_PERMITTED=0)

# Minimal Linux build (no X11 extension / ALSA headers) used to compile and run the
# headless plugin tests on build servers without GUI development packages.
option(DRE_LINUX_MINIMAL "Disable optional X11 extensions and ALSA (Linux CI only)" OFF)
if(DRE_LINUX_MINIMAL)
    target_compile_definitions(DrumReplacer PUBLIC JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XSHM=0
        JUCE_USE_XRENDER=0 JUCE_USE_XCURSOR=0 JUCE_ALSA=0 JUCE_JACK=0)
endif()

target_link_libraries(DrumReplacer
    PRIVATE
        dre_core
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Headless plugin test (state, presets, automation, processing through the real processor)
if(DRE_BUILD_TESTS)
    juce_add_console_app(PluginTests PRODUCT_NAME "PluginTests")
    target_sources(PluginTests PRIVATE Tests/PluginTests.cpp)
    # reuse the plugin's exact JUCE configuration (module headers + config macros)
    target_include_directories(PluginTests PRIVATE $<TARGET_PROPERTY:DrumReplacer,INCLUDE_DIRECTORIES>)
    target_compile_definitions(PluginTests PRIVATE $<TARGET_PROPERTY:DrumReplacer,COMPILE_DEFINITIONS>)
    target_link_libraries(PluginTests PRIVATE DrumReplacer dre_core juce::juce_recommended_config_flags)
    add_test(NAME plugin COMMAND PluginTests)
endif()
