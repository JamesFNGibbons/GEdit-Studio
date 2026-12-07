# GEdit Studio - an open-source editor for making DJ edits.
# Copyright (C) 2026 James Gibbons
#
# Author:   James Gibbons
# Created:  2026-12-07
# Modified: 2026-12-07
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

# ---------------------------------------------------------------------------
# ONNX Runtime (MIT): runs the ai layer's neural models, on CoreML (Apple GPU / Neural Engine)
# with a CPU fallback.
#
# The official prebuilt release (pinned by SHA256) is fetched into build/_deps. Nothing from it is
# vendored into the repository. To use a local copy instead (a custom build, or another platform's
# package), configure with
#   -DGEDIT_ONNXRUNTIME_DIR=/path/to/onnxruntime-<platform>-<version>
# which must contain include/ and lib/ laid out like the official packages.
#
# The library is NOT linked. gedit_ai is compiled against the headers only (with
# ORT_API_MANUAL_INIT) and ai::Runtime loads the shared library at run time from next to the
# executable (Contents/Frameworks in the app bundle). Two reasons:
#   * the prebuilt macOS library needs macOS 14, while the app supports macOS 11 and up: linking it
#     would warn at build time and stop the whole app launching on older systems. Loaded at run
#     time, only the AI features are unavailable there;
#   * a missing or broken library becomes a reported error instead of a crash at launch.
#
# Platforms with a prebuilt library: macOS arm64 (Apple Silicon, the supported platform) and
# Linux x86_64 (CPU only; used by CI). Elsewhere the headers are still fetched so everything
# builds, and ai::Runtime reports that the AI runtime isn't available.
#
# Provides:
#   gedit_onnxruntime                  INTERFACE IMPORTED target: headers + ORT_API_MANUAL_INIT
#   gedit_bundle_onnxruntime(<target>) copies the shared library to where ai::Runtime looks for it
# See THIRD_PARTY_NOTICES.md.
# ---------------------------------------------------------------------------
include(FetchContent)

set(GEDIT_ONNXRUNTIME_VERSION "1.32.0")
set(GEDIT_ONNXRUNTIME_DIR "" CACHE PATH "Use this ONNX Runtime package instead of downloading one")

set(_gedit_ort_base_url "https://github.com/microsoft/onnxruntime/releases/download/v${GEDIT_ONNXRUNTIME_VERSION}")
set(_gedit_ort_osx_arm64_sha256 "8ddca23f532b9d4fbb279ba9b08dab6c0ac94fdc9aec2eb44a1db7049216c043")
set(_gedit_ort_linux_x64_sha256 "bb169b7e374731730d2ae406fb39de7be4b315f413a9132efe896261c31bb503")

# Which architecture the binaries are built for (CMAKE_OSX_ARCHITECTURES wins on Apple).
if(APPLE AND CMAKE_OSX_ARCHITECTURES)
    set(_gedit_ort_arch "${CMAKE_OSX_ARCHITECTURES}")
else()
    set(_gedit_ort_arch "${CMAKE_SYSTEM_PROCESSOR}")
endif()

# The file name ai::Runtime loads: the library's install name / SONAME.
if(APPLE)
    set(GEDIT_ONNXRUNTIME_LIBRARY_NAME "libonnxruntime.1.dylib")
elseif(WIN32)
    set(GEDIT_ONNXRUNTIME_LIBRARY_NAME "onnxruntime.dll")
else()
    set(GEDIT_ONNXRUNTIME_LIBRARY_NAME "libonnxruntime.so.1")
endif()

set(_gedit_ort_has_library TRUE)
if(GEDIT_ONNXRUNTIME_DIR)
    set(_gedit_ort_root "${GEDIT_ONNXRUNTIME_DIR}")
    message(STATUS "ONNX Runtime: using ${_gedit_ort_root}")
else()
    if(APPLE AND _gedit_ort_arch STREQUAL "arm64")
        set(_gedit_ort_package "onnxruntime-osx-arm64-${GEDIT_ONNXRUNTIME_VERSION}")
        set(_gedit_ort_sha256 "${_gedit_ort_osx_arm64_sha256}")
    elseif(UNIX AND NOT APPLE AND _gedit_ort_arch MATCHES "^(x86_64|AMD64|amd64)$")
        set(_gedit_ort_package "onnxruntime-linux-x64-${GEDIT_ONNXRUNTIME_VERSION}")
        set(_gedit_ort_sha256 "${_gedit_ort_linux_x64_sha256}")
    else()
        # No prebuilt library for this platform in this release (e.g. Intel Macs or universal
        # builds): fetch a package for its headers only.
        set(_gedit_ort_has_library FALSE)
        if(APPLE)
            set(_gedit_ort_package "onnxruntime-osx-arm64-${GEDIT_ONNXRUNTIME_VERSION}")
            set(_gedit_ort_sha256 "${_gedit_ort_osx_arm64_sha256}")
        else()
            set(_gedit_ort_package "onnxruntime-linux-x64-${GEDIT_ONNXRUNTIME_VERSION}")
            set(_gedit_ort_sha256 "${_gedit_ort_linux_x64_sha256}")
        endif()
        message(WARNING "ONNX Runtime: no prebuilt library for ${CMAKE_SYSTEM_NAME} ${_gedit_ort_arch}; "
                        "AI features will be unavailable. Set GEDIT_ONNXRUNTIME_DIR to a local build to enable them.")
    endif()

    FetchContent_Declare(
        onnxruntime
        URL      ${_gedit_ort_base_url}/${_gedit_ort_package}.tgz
        URL_HASH SHA256=${_gedit_ort_sha256}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    # The package has no CMakeLists.txt, so this only downloads and unpacks it.
    FetchContent_MakeAvailable(onnxruntime)
    set(_gedit_ort_root "${onnxruntime_SOURCE_DIR}")
endif()

if(NOT EXISTS "${_gedit_ort_root}/include/onnxruntime_cxx_api.h")
    message(FATAL_ERROR "ONNX Runtime: ${_gedit_ort_root}/include/onnxruntime_cxx_api.h not found")
endif()

set(GEDIT_ONNXRUNTIME_LIBRARY "")
if(_gedit_ort_has_library)
    set(GEDIT_ONNXRUNTIME_LIBRARY "${_gedit_ort_root}/lib/${GEDIT_ONNXRUNTIME_LIBRARY_NAME}")
    if(NOT EXISTS "${GEDIT_ONNXRUNTIME_LIBRARY}")
        message(FATAL_ERROR "ONNX Runtime: ${GEDIT_ONNXRUNTIME_LIBRARY} not found")
    endif()
endif()

# Headers only. Imported include directories are SYSTEM, so our warning flags don't apply to them.
add_library(gedit_onnxruntime INTERFACE IMPORTED GLOBAL)
set_target_properties(gedit_onnxruntime PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${_gedit_ort_root}/include"
    INTERFACE_COMPILE_DEFINITIONS
        "ORT_API_MANUAL_INIT;GEDIT_ONNXRUNTIME_LIBRARY_NAME=\"${GEDIT_ONNXRUNTIME_LIBRARY_NAME}\";GEDIT_ONNXRUNTIME_VERSION=\"${GEDIT_ONNXRUNTIME_VERSION}\"")

# gedit_bundle_onnxruntime(<target>)
# After <target> builds, copies the ONNX Runtime library to where ai::Runtime looks for it:
# Contents/Frameworks for an app bundle, otherwise the executable's own folder. Does nothing on
# platforms without a prebuilt library.
function(gedit_bundle_onnxruntime target)
    if(NOT GEDIT_ONNXRUNTIME_LIBRARY)
        return()
    endif()

    get_target_property(is_bundle ${target} MACOSX_BUNDLE)
    if(APPLE AND is_bundle)
        set(destination "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Frameworks")
    else()
        set(destination "$<TARGET_FILE_DIR:${target}>")
    endif()

    # `copy` follows the versioned symlink, so the real library lands under its install name.
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${destination}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${GEDIT_ONNXRUNTIME_LIBRARY}"
                "${destination}/${GEDIT_ONNXRUNTIME_LIBRARY_NAME}"
        COMMENT "Copying ONNX Runtime next to ${target}"
        VERBATIM)
endfunction()
