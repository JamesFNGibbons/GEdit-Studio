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

namespace gedit::dsp::analysis
{

/** Splits a mono signal into low, mid and high frequency bands, one sample at a time, for
    frequency-coloured waveforms (the overview's red / green / blue).

    Each crossover is a 4th-order Linkwitz-Riley filter (two cascaded 2nd-order Butterworth
    sections): low = low-pass at the low crossover, high = high-pass at the high crossover and mid =
    high-pass at the low crossover followed by low-pass at the high one. The bands are for measuring
    energy, not for resynthesis (they don't sum back to the input exactly).

    A plain value type that never allocates: prepare() it, then call process() from one thread at a
    time. All methods are real-time safe; any thread. */
class BandSplitter
{
public:
    /** Bass and kick drums sit below this: the red / green boundary. */
    static constexpr double defaultLowCrossoverHz = 200.0;
    /** Hi-hats, cymbals and air sit above this: the green / blue boundary. */
    static constexpr double defaultHighCrossoverHz = 2500.0;

    /** One sample of each band. */
    struct Bands
    {
        float low = 0.0f, mid = 0.0f, high = 0.0f;
    };

    /** Sets the crossovers (kept below Nyquist, the high one above the low one) and clears the
        filter state. Any thread. */
    void prepare(double sampleRate, double lowCrossoverHz = defaultLowCrossoverHz,
                 double highCrossoverHz = defaultHighCrossoverHz) noexcept;

    /** Clears the filter state. Any thread. */
    void reset() noexcept;

    /** Filters one input sample into the three bands. Any thread (one at a time). */
    Bands process(float input) noexcept;

    /** How late each band comes out, in samples. */
    struct Delays
    {
        double low = 0.0, mid = 0.0, high = 0.0;
    };

    /** The group delay of each band's filters in the middle of the band (geometrically), where a
        kick's, a voice's or a hi-hat's energy sits. The crossovers are minimum phase, so a band's
        energy comes out this much later than the sound that caused it (the low band about 2.4 ms with
        the default crossovers, the others a fraction of a millisecond); an analyser shifts each band
        back by its delay so the bands line up in time with the input. Valid after prepare().
        Any thread. */
    Delays getGroupDelays() const noexcept;

private:
    /** Direct form I biquad, in double precision so a low crossover stays accurate. */
    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;

        static Biquad butterworth(double sampleRate, double frequency, bool isHighPass) noexcept;
        /** Group delay in samples at `omega` radians per sample. */
        double groupDelay(double omega) const noexcept;
        void reset() noexcept { x1 = x2 = y1 = y2 = 0.0; }
        double process(double x) noexcept
        {
            const auto y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1;
            x1 = x;
            y2 = y1;
            y1 = y;
            return y;
        }
    };

    /** Two identical Butterworth sections: a Linkwitz-Riley filter. */
    struct LinkwitzRiley
    {
        Biquad first, second;

        void set(double sampleRate, double frequency, bool isHighPass) noexcept
        {
            first = second = Biquad::butterworth(sampleRate, frequency, isHighPass);
        }
        void reset() noexcept
        {
            first.reset();
            second.reset();
        }
        double process(double x) noexcept { return second.process(first.process(x)); }
        double groupDelay(double omega) const noexcept { return first.groupDelay(omega) + second.groupDelay(omega); }
    };

    LinkwitzRiley lowPass, midHighPass, midLowPass, highPass;
    double rate = 44100.0, lowCrossover = defaultLowCrossoverHz, highCrossover = defaultHighCrossoverHz;
};

} // namespace gedit::dsp::analysis
