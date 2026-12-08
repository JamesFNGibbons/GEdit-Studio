/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
 * Modified: 2026-12-08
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

#include "Clip.h"
#include "EffectChainState.h"

#include <juce_graphics/juce_graphics.h>

#include <vector>

namespace gedit::model
{

/** A track's mixer settings. */
struct TrackMix
{
    static constexpr float minVolumeDb = -70.0f; ///< at or below this the track is silent
    static constexpr float maxVolumeDb = 6.0f;

    float volumeDb = 0.0f;
    float pan = 0.0f; ///< -1 (left) .. +1 (right)
    bool muted = false;
    bool soloed = false;

    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
    bool operator==(const TrackMix&) const = default;
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE
};

/** The master channel's mixer settings: applied to the sum of every track. */
struct MasterMix
{
    float volumeDb = 0.0f; ///< TrackMix::minVolumeDb .. TrackMix::maxVolumeDb; at the minimum the output is silent
    /** The master device chain: processed after the track mix and the master volume. */
    EffectChainState devices;
    /** The A/B switch: true plays the mix without the master chain ("Original"). Saved with the
        project, and exports follow it. */
    bool chainBypassed = false;

    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
    bool operator==(const MasterMix&) const = default;
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE
};

/** An audio track: clips on the timeline (sorted by start, never overlapping) and mixer settings. */
struct Track
{
    juce::Uuid id;
    juce::String name;
    juce::Colour colour;
    std::vector<Clip> clips;
    TrackMix mix;
    /** The track's devices, processed pre-fader: after the clips, before volume and pan. */
    EffectChainState devices;

    bool operator==(const Track&) const = default;
};

} // namespace gedit::model
