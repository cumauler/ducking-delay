cmake_minimum_required(VERSION 3.22)

# Link the MSVC runtime statically so the Windows build needs no redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")

project(DuckingDelay VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(DD_BUILD_PLUGIN "Build the VST3 / Standalone plug-in (downloads JUCE)" ON)
set(DD_JUCE_PATH "" CACHE PATH "Use a local JUCE checkout instead of downloading it")

# ---------------------------------------------------------------------------
# DSP core: header-only, no dependencies
# ---------------------------------------------------------------------------
add_library(dd_dsp INTERFACE)
target_include_directories(dd_dsp INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src)

function(dd_strict target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
endfunction()

# ---------------------------------------------------------------------------
# Offline tools: tests, processor-load benchmark, demo renderer
# ---------------------------------------------------------------------------
add_executable(dd_tests tests/dsp_tests.cpp)
add_executable(dd_bench tools/bench.cpp)
add_executable(dd_render tools/render_demo.cpp)
foreach(t dd_tests dd_bench dd_render)
    target_link_libraries(${t} PRIVATE dd_dsp)
    dd_strict(${t})
endforeach()

enable_testing()
add_test(NAME dsp COMMAND dd_tests)

# ---------------------------------------------------------------------------
# Plug-in
# ---------------------------------------------------------------------------
if(DD_BUILD_PLUGIN)
    if(DD_JUCE_PATH)
        add_subdirectory(${DD_JUCE_PATH} ${CMAKE_BINARY_DIR}/juce EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(juce
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 9.0.7
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(juce)
    endif()

    juce_add_plugin(DuckingDelay
        COMPANY_NAME "cumauler"
        BUNDLE_ID "com.cumauler.duckingdelay"
        PLUGIN_MANUFACTURER_CODE Cmlr
        PLUGIN_CODE Dkdl
        FORMATS VST3 Standalone
        PRODUCT_NAME "Ducking Delay"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        VST3_CATEGORIES Fx Delay
        COPY_PLUGIN_AFTER_BUILD FALSE
        NEEDS_WEB_BROWSER FALSE
        NEEDS_CURL FALSE)

    target_sources(DuckingDelay PRIVATE
        src/plugin/PluginProcessor.cpp
        src/plugin/PluginProcessor.h
        src/plugin/PluginEditor.cpp
        src/plugin/PluginEditor.h)

    target_compile_definitions(DuckingDelay PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0)

    target_link_libraries(DuckingDelay
        PRIVATE
            dd_dsp
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()
