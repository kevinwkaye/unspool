cmake_minimum_required(VERSION 3.22)

project(Unspool VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# JUCE: use a local copy if you have one (-DUNSPOOL_JUCE_PATH=...),
# otherwise download JUCE 8 automatically.
# ---------------------------------------------------------------------------
set(UNSPOOL_JUCE_PATH "" CACHE PATH "Path to a local JUCE checkout (optional)")
option(UNSPOOL_BUILD_PLUGIN "Build the plugin (needs JUCE)" ON)
option(UNSPOOL_BUILD_TESTS "Build the offline render test" ON)

if(UNSPOOL_BUILD_PLUGIN)
    if(UNSPOOL_JUCE_PATH)
        add_subdirectory(${UNSPOOL_JUCE_PATH} JUCE)
    else()
        include(FetchContent)
        FetchContent_Declare(
            JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.4
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(JUCE)
    endif()

    set(UNSPOOL_FORMATS VST3 Standalone)
    if(UNIX AND NOT APPLE)
        # LV2 as well on Linux, for Pi pedalboard hosts
        list(APPEND UNSPOOL_FORMATS LV2)
    endif()

    juce_add_plugin(Unspool
        COMPANY_NAME "Kevin Kaye"
        BUNDLE_ID "uk.kevinkaye.unspool"
        PLUGIN_MANUFACTURER_CODE Kkay
        PLUGIN_CODE Unsp
        FORMATS ${UNSPOOL_FORMATS}
        PRODUCT_NAME "Unspool"
        DESCRIPTION "A tape machine you can wear out while you play"
        LV2URI "https://github.com/kevinwkaye/unspool"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx Delay Modulation)

    juce_add_binary_data(UnspoolData SOURCES Resources/RobotoCondensed-Bold.ttf)

    target_sources(Unspool PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/PedalControl.cpp
        Source/Keeper.cpp)

    target_include_directories(Unspool PRIVATE Source Source/engine)

    target_compile_definitions(Unspool PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

    target_link_libraries(Unspool
        PRIVATE
            UnspoolData
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()

# Panel snapshots for checking the layout (not part of the release build)
option(UNSPOOL_BUILD_SNAPSHOT "Build the panel snapshot tool" OFF)
if(UNSPOOL_BUILD_PLUGIN AND UNSPOOL_BUILD_SNAPSHOT)
    juce_add_console_app(UnspoolSnapshot PRODUCT_NAME "Unspool Snapshot")
    target_sources(UnspoolSnapshot PRIVATE Tests/Snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/PedalControl.cpp Source/Keeper.cpp)
    target_include_directories(UnspoolSnapshot PRIVATE Source Source/engine)
    target_compile_definitions(UnspoolSnapshot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(UnspoolSnapshot PRIVATE UnspoolData juce::juce_audio_utils juce::juce_dsp)
endif()

# ---------------------------------------------------------------------------
# Offline engine test (no JUCE needed): levels, wobble, clicks, every trick, loops,
# the synth, runaway tails, stability and CPU, written to test-results.md
# ---------------------------------------------------------------------------
if(UNSPOOL_BUILD_TESTS)
    add_executable(unspool_render_test Tests/RenderTest.cpp)
    target_include_directories(unspool_render_test PRIVATE Source/engine)
    if(NOT MSVC)
        target_compile_options(unspool_render_test PRIVATE -O2)
    endif()
endif()
