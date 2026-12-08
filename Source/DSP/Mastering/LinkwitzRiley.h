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

#include "DSP/Mastering/Biquad.h"

#include <array>

namespace gedit::dsp
{

/** Coefficients of a 4th-order Linkwitz-Riley crossover at one frequency: low and high outputs are each two cascaded
    Butterworth (Q = 1/sqrt 2) sections, and their sum equals the matching 2nd-order all-pass, so the bands add back
    with a flat magnitude. allPass applies that same phase to a signal that skipped the split (used to keep the low
    band of a three-band split in phase with the two upper bands). Plain value type; real-time safe; any thread. */
struct LinkwitzRiley4
{
    BiquadCoefficients lowPass = BiquadCoefficients::identity();
    BiquadCoefficients highPass = BiquadCoefficients::identity();
    BiquadCoefficients allPass = BiquadCoefficients::identity();

    /** Sets the crossover frequency. */
    void setFrequency(double sampleRate, double frequency) noexcept
    {
        constexpr double q = 0.70710678118654752;
        lowPass = BiquadCoefficients::lowPass(sampleRate, frequency, q);
        highPass = BiquadCoefficients::highPass(sampleRate, frequency, q);
        allPass = BiquadCoefficients::allPass(sampleRate, frequency, q);
    }
};

/** One channel's memory for a LinkwitzRiley4 split (plus the separate all-pass). Audio thread. */
struct LinkwitzRiley4State
{
    std::array<BiquadState, 2> low{}, high{};
    BiquadState allPass{};

    /** Splits `x` into its low and high parts. */
    void split(const LinkwitzRiley4& crossover, double x, double& lowOut, double& highOut) noexcept
    {
        lowOut = low[1].process(crossover.lowPass, low[0].process(crossover.lowPass, x));
        highOut = high[1].process(crossover.highPass, high[0].process(crossover.highPass, x));
    }

    /** Only the high part (a 24 dB/oct high-pass). */
    double highOnly(const LinkwitzRiley4& crossover, double x) noexcept
    {
        return high[1].process(crossover.highPass, high[0].process(crossover.highPass, x));
    }

    /** Passes `x` through the crossover's all-pass. */
    double phaseMatch(const LinkwitzRiley4& crossover, double x) noexcept
    {
        return allPass.process(crossover.allPass, x);
    }

    void reset() noexcept
    {
        for (auto& section : low)
            section.reset();
        for (auto& section : high)
            section.reset();
        allPass.reset();
    }
};

} // namespace gedit::dsp
