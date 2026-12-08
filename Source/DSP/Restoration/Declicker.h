/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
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

#include "DSP/Restoration/ClickDetector.h"
#include "DSP/Restoration/RestorationStage.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <utility>
#include <vector>

namespace gedit::dsp
{

/** De-click and de-pop. Each channel is scanned with the AR excitation detector (ClickDetector) and
    every click is replaced by least-squares AR interpolation (Godsill and Rayner):
    - clicks (up to about 3 ms) with an order of 2 * length + 8 (16..64),
    - pops (3 to 20 ms) with a long model (order 100 at 44.1 kHz) fitted on the surrounding 10 ms
      or more, which band-limits the fill to what the music around it holds.
    Two detect-and-repair passes: the second refits on repaired audio and catches clicks the first
    pass's models were too polluted to see.

    `strength` (0..1) sets the sensitivity: the threshold goes from 9 robust standard deviations of
    the excitation (0) to 4 (1). With preserveTransients, a cluster followed by a sustained level
    rise is a musical onset and is left alone.

    Blocks of 0.25 s with 0.1 s of restored history and 0.1 s of lookahead. Worker thread. */
class Declicker : public RestorationStage
{
public:
    Declicker(float strength, bool preserveTransients, double sampleRate, int numChannelsToUse);
    ~Declicker() override;

    /** Clicks repaired so far (counted per channel). */
    int getNumRepaired() const noexcept { return numRepaired; }

    /** Repairs that fell back to a straight line instead of AR interpolation. */
    int getNumFallbacks() const noexcept { return detector.getNumFallbacks(); }

    /** The repaired regions [start, end) in this stage's input stream positions (the first
        maxStoredRegions of them). */
    const std::vector<std::pair<juce::int64, juce::int64>>& getRepairedRegions() const noexcept
    {
        return repairedRegions;
    }

    static constexpr size_t maxStoredRegions = 100000;

protected:
    void processBlock(float* const* work, float* const* out) override;

private:
    ClickDetector detector;
    ClickRepairOptions options;
    int numRepaired = 0;
    std::vector<ClickRegion> repairedThisBlock;
    std::vector<std::pair<juce::int64, juce::int64>> repairedRegions;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Declicker)
};

} // namespace gedit::dsp
