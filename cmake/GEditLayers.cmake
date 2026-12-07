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

# gedit_add_layer(<name>
#     DIR <folder under Source/>
#     [DEPENDS <lower layer names>...]
#     [JUCE_MODULES <juce module targets>...])
#
# Creates the INTERFACE library `gedit_<name>` holding every .cpp under Source/<DIR>. Layers are
# INTERFACE libraries so each final binary (app, tests) compiles the JUCE modules exactly once.
# A layer may only depend on layers below it; tools/check_sources.py enforces the same rule on
# #include lines (see docs/CODING_STANDARDS.md).
function(gedit_add_layer name)
    cmake_parse_arguments(LAYER "" "DIR" "DEPENDS;JUCE_MODULES" ${ARGN})

    set(target gedit_${name})
    add_library(${target} INTERFACE)

    file(GLOB_RECURSE layer_sources CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/Source/${LAYER_DIR}/*.cpp)
    target_sources(${target} INTERFACE ${layer_sources})
    target_include_directories(${target} INTERFACE ${PROJECT_SOURCE_DIR}/Source)

    foreach(dep IN LISTS LAYER_DEPENDS)
        target_link_libraries(${target} INTERFACE gedit_${dep})
    endforeach()

    target_link_libraries(${target} INTERFACE ${LAYER_JUCE_MODULES})
endfunction()
