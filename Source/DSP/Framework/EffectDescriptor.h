/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
 * Modified: 2026-12-07
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <juce_core/juce_core.h>

namespace gedit::dsp
{

/** Static facts about an effect type: what it is called, where it is listed and which version of its saved state it
    writes. Each effect type owns one instance (returned by its static `descriptor()`); EffectRegistry keeps copies.
    Immutable after construction, so any thread may read it. */
struct EffectDescriptor
{
    /** Stable identifier used in saved projects, e.g. "gedit.gain". Never change it once released. */
    juce::String id;

    /** Name shown to the user, e.g. "Gain". */
    juce::String name;

    /** Category the effect is listed under, e.g. "Utility". */
    juce::String category;

    /** Version of the saved state. Bump it when the meaning of saved parameters changes. */
    int version = 1;
};

} // namespace gedit::dsp
