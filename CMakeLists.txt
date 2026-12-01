cmake_minimum_required(VERSION 3.22)

# Must come before project(): universal binary (Apple Silicon + Intel).
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Mac architectures")

project(IRVerb VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# JUCE
#   Local:  cmake -B build -DJUCE_DIR=/path/to/JUCE
#   CI:     JUCE is downloaded automatically (pinned to 8.0.9)
# ---------------------------------------------------------------------------
set(JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout (optional)")

if(JUCE_DIR AND EXISTS "${JUCE_DIR}/CMakeLists.txt")
    add_subdirectory("${JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.9
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ---------------------------------------------------------------------------
# AAX (Pro Tools): pass -DAAX_SDK_PATH=/path/to/aax-sdk once you have it.
# ---------------------------------------------------------------------------
set(AAX_SDK_PATH "" CACHE PATH "Path to the Avid AAX SDK (optional)")
set(IRVERB_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND IRVERB_FORMATS AU)
endif()
if(AAX_SDK_PATH AND EXISTS "${AAX_SDK_PATH}")
    juce_set_aax_sdk_path("${AAX_SDK_PATH}")
    list(APPEND IRVERB_FORMATS AAX)
endif()

option(IRVERB_COPY_AFTER_BUILD "Install the plugin into the system plugin folders after building" ON)

juce_add_plugin(IRVerb
    COMPANY_NAME                "Carol Li"
    BUNDLE_ID                   "com.carolli.irverb"
    PLUGIN_MANUFACTURER_CODE    Cyli
    PLUGIN_CODE                 Irvb
    FORMATS                     ${IRVERB_FORMATS}
    PRODUCT_NAME                "IRVerb"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    AU_MAIN_TYPE                kAudioUnitType_Effect
    VST3_CATEGORIES             Fx Reverb
    AAX_CATEGORY                AAX_ePlugInCategory_Reverb
    COPY_PLUGIN_AFTER_BUILD     ${IRVERB_COPY_AFTER_BUILD})

set(IRVERB_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/OfflineRenderer.cpp
    Source/SourcePlayerPanel.cpp)

target_sources(IRVerb PRIVATE ${IRVERB_SOURCES})

target_compile_definitions(IRVerb PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(IRVerb
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Headless tests: compile the same processor into a console app.
# ---------------------------------------------------------------------------
option(IRVERB_BUILD_TESTS "Build the IRVerb test runner" ON)
if(IRVERB_BUILD_TESTS)
    juce_add_console_app(IRVerbTests PRODUCT_NAME "IRVerbTests")
    target_sources(IRVerbTests PRIVATE tests/Tests.cpp ${IRVERB_SOURCES})
    target_include_directories(IRVerbTests PRIVATE Source)
    target_compile_definitions(IRVerbTests PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 IRVERB_TESTS=1)
    target_link_libraries(IRVerbTests PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags)
endif()
