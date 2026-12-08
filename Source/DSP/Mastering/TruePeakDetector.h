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

#include <algorithm>
#include <array>
#include <cmath>

namespace gedit::dsp
{

/** One channel of an ITU-R BS.1770-4 Annex 2 true-peak estimator: 4x oversampling with the 48-tap polyphase
    interpolation FIR from the recommendation (4 phases of 12 taps).

    Every call to process() takes the next input sample x[n] and returns the largest magnitude found on the interval
    between x[n - delaySamples] and x[n - delaySamples + 1]: both of those samples and the four interpolated points
    between them (the FIR's group delay puts its phases at n - 5.875, n - 5.625, n - 5.375 and n - 5.125). The running
    maximum of the result is the BS.1770 true peak (the recommendation's 12.04 dB input attenuation is only needed
    for fixed-point and is omitted).

    A small value type owned by its user (meter, limiter). Real-time safe; one thread at a time. */
class TruePeakDetector
{
public:
    /** How far behind the newest input the interval reported by process() starts, in samples. */
    static constexpr int delaySamples = 6;

    /** Taps per polyphase branch. */
    static constexpr int tapsPerPhase = 12;

    /** Clears the history (as if preceded by silence). */
    void reset() noexcept
    {
        history.fill(0.0f);
        position = 0;
    }

    /** Takes the next sample and returns the peak magnitude of the interval [n - 6, n - 5] (see the class notes). */
    float process(float x) noexcept
    {
        // Doubled ring buffer: the 12 newest samples are always contiguous at [position + 1, position + 12], oldest
        // first, so the newest is at position + 12 and x[n - j] at position + 12 - j.
        position = position + 1 < tapsPerPhase ? position + 1 : 0;
        history[static_cast<size_t>(position)] = x;
        history[static_cast<size_t>(position + tapsPerPhase)] = x;
        const auto* newest = history.data() + position + tapsPerPhase;

        auto peak = std::max(std::abs(newest[-delaySamples]), std::abs(newest[-(delaySamples - 1)]));
        for (const auto& phase : coefficients)
        {
            float sum = 0.0f;
            for (int j = 0; j < tapsPerPhase; ++j)
                sum += phase[static_cast<size_t>(j)] * newest[-j];
            peak = std::max(peak, std::abs(sum));
        }
        return peak;
    }

private:
    /** BS.1770-4 Annex 2, Table 1, as 4 phases of 12 taps (phase k holds taps k, k + 4, ... k + 44). */
    static constexpr std::array<std::array<float, tapsPerPhase>, 4> coefficients{{
        {{0.0017089843750f, 0.0109863281250f, -0.0196533203125f, 0.0332031250000f, -0.0594482421875f, 0.1373291015625f,
          0.9721679687500f, -0.1022949218750f, 0.0476074218750f, -0.0266113281250f, 0.0148925781250f,
          -0.0083007812500f}},
        {{-0.0291748046875f, 0.0292968750000f, -0.0517578125000f, 0.0891113281250f, -0.1665039062500f, 0.4650878906250f,
          0.7797851562500f, -0.2003173828125f, 0.1015625000000f, -0.0582275390625f, 0.0330810546875f,
          -0.0189208984375f}},
        {{-0.0189208984375f, 0.0330810546875f, -0.0582275390625f, 0.1015625000000f, -0.2003173828125f, 0.7797851562500f,
          0.4650878906250f, -0.1665039062500f, 0.0891113281250f, -0.0517578125000f, 0.0292968750000f,
          -0.0291748046875f}},
        {{-0.0083007812500f, 0.0148925781250f, -0.0266113281250f, 0.0476074218750f, -0.1022949218750f, 0.9721679687500f,
          0.1373291015625f, -0.0594482421875f, 0.0332031250000f, -0.0196533203125f, 0.0109863281250f,
          0.0017089843750f}},
    }};

    std::array<float, 2 * tapsPerPhase> history{};
    int position = 0;
};

} // namespace gedit::dsp
