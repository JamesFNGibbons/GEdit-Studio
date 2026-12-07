cmake_minimum_required(VERSION 3.22)

project(GEditStudio VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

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

# ---------------------------------------------------------------------------
# Core: model + audio engine, shared by the app and the tests.
# An INTERFACE library so each consumer compiles JUCE modules exactly once.
# ---------------------------------------------------------------------------
add_library(gedit_core INTERFACE)

# Sources are globbed so new files are picked up on the next build without editing this file.
file(GLOB_RECURSE GEDIT_CORE_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/Model/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/Audio/*.cpp
)
target_sources(gedit_core INTERFACE ${GEDIT_CORE_SOURCES})

target_include_directories(gedit_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/Source)

target_compile_definitions(gedit_core INTERFACE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
)

target_link_libraries(gedit_core INTERFACE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_audio_devices
    juce::juce_gui_extra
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

file(GLOB_RECURSE GEDIT_APP_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/App/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/UI/*.cpp
)
target_sources(GEditStudio PRIVATE ${GEDIT_APP_SOURCES})

target_compile_definitions(GEditStudio PRIVATE
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:GEditStudio,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:GEditStudio,JUCE_VERSION>"
)

target_link_libraries(GEditStudio
    PRIVATE
        gedit_core
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# ---------------------------------------------------------------------------
# Tests (JUCE UnitTest runner)
# ---------------------------------------------------------------------------
if(GEDIT_BUILD_TESTS)
    enable_testing()

    juce_add_console_app(GEditTests PRODUCT_NAME "GEditTests")

    file(GLOB GEDIT_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Tests/*.cpp)
    target_sources(GEditTests PRIVATE ${GEDIT_TEST_SOURCES})

    target_link_libraries(GEditTests
        PRIVATE
            gedit_core
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags
    )

    add_test(NAME GEditTests COMMAND GEditTests)
endif()
