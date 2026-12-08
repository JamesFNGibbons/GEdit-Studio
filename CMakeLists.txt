# GEdit Studio - an open-source editor for making DJ edits.
# Copyright (C) 2026 James Gibbons
#
# Author:   James Gibbons
# Created:  2026-12-07
# Modified: 2026-12-08
#
# This program is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
# even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License along with this program.
# If not, see <https://www.gnu.org/licenses/>.
#
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.22)

project(GEditStudio VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "Minimum macOS version")

option(GEDIT_BUILD_TESTS "Build the unit test runner" ON)
set(GEDIT_JUCE_TAG "9.0.7" CACHE STRING "JUCE git tag to fetch")

# ---------------------------------------------------------------------------
# JUCE
# Fetched automatically. To use a local checkout instead, configure with
#   -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE
# ---------------------------------------------------------------------------
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        ${GEDIT_JUCE_TAG}
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(JUCE)

# libmp3lame, for MP3 export (see cmake/Lame.cmake and THIRD_PARTY_NOTICES.md).
include(cmake/Lame.cmake)

# ONNX Runtime, for the ai layer's neural models (see cmake/OnnxRuntime.cmake and THIRD_PARTY_NOTICES.md).
include(cmake/OnnxRuntime.cmake)

# Rubber Band, for time-stretching and pitch-shifting clips (see cmake/RubberBand.cmake and THIRD_PARTY_NOTICES.md).
include(cmake/RubberBand.cmake)

# ---------------------------------------------------------------------------
# Layers, lowest first. Each may only use the layers listed in its DEPENDS.
# See docs/CODING_STANDARDS.md for what belongs in each.
# ---------------------------------------------------------------------------
include(cmake/GEditLayers.cmake)

gedit_add_layer(core   DIR Core
    JUCE_MODULES juce::juce_core juce::juce_events juce::juce_data_structures)
gedit_add_layer(model  DIR Model  DEPENDS core)
gedit_add_layer(dsp    DIR DSP    DEPENDS core
    JUCE_MODULES juce::juce_audio_basics juce::juce_dsp)
target_link_libraries(gedit_dsp INTERFACE gedit_rubberband)
gedit_add_layer(io     DIR IO     DEPENDS core model dsp
    JUCE_MODULES juce::juce_audio_formats juce::juce_cryptography)
target_link_libraries(gedit_io INTERFACE gedit_lame)
gedit_add_layer(ai     DIR AI     DEPENDS core model dsp io)
target_link_libraries(gedit_ai INTERFACE gedit_onnxruntime)
gedit_add_layer(engine DIR Engine DEPENDS core model dsp io ai
    JUCE_MODULES juce::juce_audio_devices juce::juce_audio_utils)
gedit_add_layer(ui     DIR UI     DEPENDS core model dsp io ai engine
    JUCE_MODULES juce::juce_gui_basics juce::juce_gui_extra)

target_compile_definitions(gedit_core INTERFACE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
)

# ---------------------------------------------------------------------------
# Application
# ---------------------------------------------------------------------------
juce_add_gui_app(GEditStudio
    PRODUCT_NAME "GEdit Studio"
    COMPANY_NAME "GEdit Studio"
    BUNDLE_ID    "com.geditstudio.app"
    VERSION      ${PROJECT_VERSION}
)

file(GLOB_RECURSE GEDIT_APP_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Source/App/*.cpp)
target_sources(GEditStudio PRIVATE ${GEDIT_APP_SOURCES})

target_compile_definitions(GEditStudio PRIVATE
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:GEditStudio,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:GEditStudio,JUCE_VERSION>"
)

target_link_libraries(GEditStudio
    PRIVATE
        gedit_ui
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# ONNX Runtime is loaded at run time from Contents/Frameworks (see cmake/OnnxRuntime.cmake).
gedit_bundle_onnxruntime(GEditStudio)

# ---------------------------------------------------------------------------
# Tests (JUCE UnitTest runner)
# ---------------------------------------------------------------------------
if(GEDIT_BUILD_TESTS)
    enable_testing()

    juce_add_console_app(GEditTests PRODUCT_NAME "GEditTests")

    file(GLOB_RECURSE GEDIT_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/*.cpp)
    target_sources(GEditTests PRIVATE ${GEDIT_TEST_SOURCES})
    # The tests don't link the whole ui layer (it would compile every view into the runner);
    # UI classes with logic worth testing are added one by one.
    file(GLOB GEDIT_TESTED_UI_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Source/UI/Sections/*.cpp)
    target_sources(GEditTests PRIVATE ${GEDIT_TESTED_UI_SOURCES})
    target_sources(GEditTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source/UI/Settings/SettingsPageList.cpp)
    file(GLOB GEDIT_TESTED_DEVICE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Source/UI/Devices/*.cpp)
    target_sources(GEditTests PRIVATE ${GEDIT_TESTED_DEVICE_SOURCES}
                                      ${CMAKE_CURRENT_SOURCE_DIR}/Source/UI/Master/EqEditor.cpp
                                      ${CMAKE_CURRENT_SOURCE_DIR}/Source/UI/Master/MasterKnob.cpp
                                      ${CMAKE_CURRENT_SOURCE_DIR}/Source/UI/Master/MasteringControls.cpp
                                      ${CMAKE_CURRENT_SOURCE_DIR}/Source/UI/Master/LoudnessWidgets.cpp
                                      ${CMAKE_CURRENT_SOURCE_DIR}/Source/UI/Widgets/ToggleTextButton.cpp)

    target_link_libraries(GEditTests
        PRIVATE
            gedit_engine
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags
    )

    # ...and from the folder the test runner is in.
    gedit_bundle_onnxruntime(GEditTests)

    add_test(NAME GEditTests COMMAND GEditTests)

    # Licence headers, layering and namespaces (docs/CODING_STANDARDS.md).
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME SourceStandards
                 COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/check_sources.py ${PROJECT_SOURCE_DIR})
    endif()
endif()
