# GEdit Studio - an open-source editor for making DJ edits.
# Copyright (C) 2026 James Gibbons
#
# Author:   James Gibbons
# Created:  2026-12-08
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

# ---------------------------------------------------------------------------
# Rubber Band Library 4.0.0 (GPL-2.0-or-later): time-stretching and pitch-shifting for warped and
# transposed clips (dsp::Stretcher).
#
# The official release tarball is fetched (pinned by SHA256) into build/_deps and its single-file
# build, single/RubberBandSingle.cpp, is compiled here as the static library `gedit_rubberband`.
# That file uses Rubber Band's built-in resampler, and on Apple platforms the vDSP FFT (so it
# needs the Accelerate framework). Nothing from Rubber Band is vendored into the repository. To
# build from a local copy instead, configure with
#   -DFETCHCONTENT_SOURCE_DIR_RUBBERBAND=/path/to/rubberband-4.0.0
#
# Its headers are SYSTEM includes and its own warnings are silenced: it isn't our code, and our
# zero-warning build must not depend on it. See THIRD_PARTY_NOTICES.md.
# ---------------------------------------------------------------------------
include(FetchContent)

FetchContent_Declare(
    rubberband
    URL      https://breakfastquay.com/files/releases/rubberband-4.0.0.tar.bz2
    URL_HASH SHA256=af050313ee63bc18b35b2e064e5dce05b276aaf6d1aa2b8a82ced1fe2f8028e9
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
# Rubber Band builds with Meson and has no CMakeLists.txt, so this only downloads and unpacks it.
FetchContent_MakeAvailable(rubberband)

add_library(gedit_rubberband STATIC ${rubberband_SOURCE_DIR}/single/RubberBandSingle.cpp)
set_target_properties(gedit_rubberband PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON)
# SYSTEM: Rubber Band's headers are third-party, so our strict warning flags don't apply to them.
# Code includes <rubberband/RubberBandStretcher.h>.
target_include_directories(gedit_rubberband SYSTEM PUBLIC ${rubberband_SOURCE_DIR})
target_compile_options(gedit_rubberband PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W0,-w>)
target_compile_definitions(gedit_rubberband PRIVATE $<$<CXX_COMPILER_ID:MSVC>:_USE_MATH_DEFINES NOMINMAX>)

if(APPLE)
    target_link_libraries(gedit_rubberband PUBLIC "-framework Accelerate")
elseif(UNIX)
    target_link_libraries(gedit_rubberband PRIVATE m)
endif()
