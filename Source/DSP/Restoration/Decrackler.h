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

#include <vector>

namespace gedit::dsp
{

/** De-crackle: the dense, tiny clicks of surface noise. Two steps per channel:
    1. The AR excitation detector (ClickDetector) at a higher sensitivity than the declicker (4.5 to
       3 robust standard deviations as strength goes 0.5 to 1) with short gaps (up to 1 ms), each
       filled by a short LSAR interpolation.
    2. An excitation limiter, the residual-domain smoother: the AR excitation e[n] of the repaired
       audio is computed per frame, and where |e[n]| exceeds c robust standard deviations
       (c = 4.5 - 2 * strength) only the excess is subtracted from x[n]. This trims crackle too
       small to detect as clicks while leaving the sample's predictable part (the music) alone.
       With preserveTransients, an outlier is only touched when it is isolated: if the excitation
       around it is elevated too (a drum attack, a consonant), it is left as it is, so transients
       keep their edge.

    Blocks of 0.25 s with 0.05 s of restored history and 0.05 s of lookahead. Worker thread. */
class Decrackler : public RestorationStage
{
public:
    Decrackler(float strength, bool preserveTransients, double sampleRate, int numChannelsToUse);
    ~Decrackler() override;

    /** Crackles interpolated so far (step 1, per channel). */
    int getNumRepaired() const noexcept { return numRepaired; }

    /** Samples the excitation limiter changed so far (step 2). */
    juce::int64 getNumLimited() const noexcept { return numLimited; }

protected:
    void processBlock(float* const* work, float* const* out) override;

private:
    void limitExcitation(float* x, int length, int begin, int end);

    ClickDetector detector;
    ClickRepairOptions options;
    bool keepTransients;
    double limitInSigmas;
    int limiterOrder, limiterFrame, isolationSpan;
    int numRepaired = 0;
    juce::int64 numLimited = 0;
    std::vector<ClickRegion> repairedThisBlock;
    std::vector<double> autocorrelation, coefficients, excitation, magnitudes;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Decrackler)
};

} // namespace gedit::dsp
