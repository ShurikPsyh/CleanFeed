# CleanFeed VST3 + AU Plugin - CMake Build
#
# Requires: JUCE 8.0.12+ (https://github.com/juce-framework/juce)
#           CMake 3.22+

cmake_minimum_required(VERSION 3.22)
project(CleanFeed VERSION 3.9.18 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "macOS deployment target")
endif()

# ---------------------------------------------------------------------------
# JUCE integration
# ---------------------------------------------------------------------------
if(NOT JUCE_PATH)
    message(FATAL_ERROR "JUCE_PATH not set. Point it to your JUCE installation.\n"
                        "  cmake -B Build -DJUCE_PATH=/path/to/juce")
endif()

# Windows passes native back-slash paths; normalise before any EXISTS/include.
file(TO_CMAKE_PATH "${JUCE_PATH}" JUCE_PATH)
if(NOT EXISTS "${JUCE_PATH}/modules/juce_core/juce_core.h")
    message(FATAL_ERROR "JUCE not found at '${JUCE_PATH}'. "
                        "Expected modules/juce_core/juce_core.h there.")
endif()

list(APPEND CMAKE_MODULE_PATH "${JUCE_PATH}/cmake")
if(EXISTS "${JUCE_PATH}/cmake/JUCEUtils.cmake")
    include("${JUCE_PATH}/cmake/JUCEUtils.cmake")
else()
    add_subdirectory("${JUCE_PATH}" "${CMAKE_BINARY_DIR}/JUCE")
endif()

# ---------------------------------------------------------------------------
# Sources
# ---------------------------------------------------------------------------
set(PLUGIN_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/DSP/FeedbackSuppressor.h
)

# ==========================================================================
# Plugin target: VST3 everywhere, AU additionally on macOS
# ==========================================================================
if(APPLE)
    set(PLUGIN_FORMATS VST3 AU)
else()
    set(PLUGIN_FORMATS VST3)
endif()
juce_add_plugin(CleanFeed
    COMPANY_NAME              "Shorokhov Audio"
    COMPANY_WEBSITE           ""
    COMPANY_EMAIL             ""
    PLUGIN_MANUFACTURER_CODE  Shrk
    PLUGIN_CODE               ClnF
    PRODUCT_NAME              "CleanFeed"
    BUNDLE_ID                 "com.shorokhov.cleanfeed"
    VST3_CATEGORIES           Fx Restoration
    DESCRIPTION               "Intelligent Feedback Suppressor + De-Reverb + De-Noise"
    FORMATS                   ${PLUGIN_FORMATS}
    IS_SYNTH                  FALSE
    NEEDS_MIDI_INPUT          FALSE
    NEEDS_MIDI_OUTPUT         FALSE
    IS_MIDI_EFFECT            FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD   FALSE
)

target_sources(CleanFeed PRIVATE ${PLUGIN_SOURCES})

if(APPLE)
    # drop local symbols — ~18 % smaller binaries, no runtime cost
    target_link_options(CleanFeed PRIVATE "-Wl,-x")
endif()

# Trim local symbols after link (≈18 % smaller bundles) and re-sign ad-hoc.
if(APPLE)
    foreach(tgt CleanFeed_VST3 CleanFeed_AU)
        if(TARGET ${tgt})
            add_custom_command(TARGET ${tgt} POST_BUILD
                COMMAND strip -x "$<TARGET_FILE:${tgt}>"
                COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:${tgt}>"
                VERBATIM)
        endif()
    endforeach()
endif()

target_compile_definitions(CleanFeed PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
)

target_link_libraries(CleanFeed
    PRIVATE
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
)

# ==========================================================================
# Install rules
# ==========================================================================
include(GNUInstallDirs)

if(APPLE)
    install(TARGETS CleanFeed
            BUNDLE DESTINATION "/Library/Audio/Plug-Ins/VST3"
            COMPONENT VST3)
endif()

message(STATUS "=== CleanFeed Build ===")
message(STATUS "JUCE:     ${JUCE_PATH}")
message(STATUS "Formats:  VST3 + AU")
message(STATUS "=======================")
# ==========================================================================
# Dev tool: off-screen UI screenshot (macOS/Linux/Windows)
# ==========================================================================
juce_add_console_app(CleanFeedShot PRODUCT_NAME "CleanFeedShot")
target_sources(CleanFeedShot PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    tools/screenshot.cpp)
target_include_directories(CleanFeedShot PRIVATE Source)
target_compile_definitions(CleanFeedShot PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1)
target_link_libraries(CleanFeedShot PRIVATE
    juce::juce_audio_processors
    juce::juce_gui_basics
    juce::juce_recommended_config_flags)
