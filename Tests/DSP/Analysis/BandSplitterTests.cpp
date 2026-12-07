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

#include "DSP/Analysis/BandSplitter.h"

#include <cmath>

namespace gedit::dsp::analysis
{

class BandSplitterTests : public juce::UnitTest
{
public:
    BandSplitterTests() : juce::UnitTest("BandSplitter", "GEdit") {}

    void runTest() override
    {
        constexpr double rate = 44100.0;

        beginTest("Each band passes its own range and rejects the others");
        {
            // {frequency, expected dominant band (0 low, 1 mid, 2 high)}
            const std::pair<double, int> cases[] = {{50.0, 0}, {80.0, 0}, {1000.0, 1}, {8000.0, 2}, {12000.0, 2}};
            for (const auto& [frequency, band] : cases)
            {
                const auto rms = bandRms(rate, frequency);
                const auto inputRms = 1.0 / std::sqrt(2.0);
                expectWithinAbsoluteError(rms[static_cast<size_t>(band)], inputRms, inputRms * 0.12,
                                          juce::String(frequency) + " Hz in its own band");
                for (size_t other = 0; other < 3; ++other)
                    if (static_cast<int>(other) != band)
                        expectLessThan(rms[other], inputRms * 0.15,
                                       juce::String(frequency) + " Hz leaking into band " + juce::String(other));
            }
        }

        beginTest("At a crossover both neighbouring bands are 6 dB down (Linkwitz-Riley)");
        {
            const auto inputRms = 1.0 / std::sqrt(2.0);
            const auto atLow = bandRms(rate, BandSplitter::defaultLowCrossoverHz);
            expectWithinAbsoluteError(atLow[0], inputRms * 0.5, inputRms * 0.06);
            expectWithinAbsoluteError(atLow[1], inputRms * 0.5, inputRms * 0.08);

            const auto atHigh = bandRms(rate, BandSplitter::defaultHighCrossoverHz);
            expectWithinAbsoluteError(atHigh[2], inputRms * 0.5, inputRms * 0.06);
            expectWithinAbsoluteError(atHigh[1], inputRms * 0.5, inputRms * 0.08);
        }

        beginTest("Silence in, silence out; reset clears the filters");
        {
            BandSplitter splitter;
            splitter.prepare(rate);
            for (int i = 0; i < 1000; ++i)
            {
                const auto b = splitter.process(0.0f);
                expect(juce::exactlyEqual(b.low, 0.0f) && juce::exactlyEqual(b.mid, 0.0f) &&
                       juce::exactlyEqual(b.high, 0.0f));
            }

            splitter.process(1.0f); // ring the filters
            splitter.reset();
            const auto b = splitter.process(0.0f);
            expect(juce::exactlyEqual(b.low, 0.0f) && juce::exactlyEqual(b.mid, 0.0f) &&
                   juce::exactlyEqual(b.high, 0.0f));
        }

        beginTest("Crossovers beyond Nyquist are clamped, so the filters stay stable");
        {
            BandSplitter splitter;
            splitter.prepare(8000.0, 3000.0, 20000.0);
            double energy = 0.0;
            for (int i = 0; i < 8000; ++i)
            {
                const auto b = splitter.process(i == 0 ? 1.0f : 0.0f);
                energy += b.low * b.low + b.mid * b.mid + b.high * b.high;
            }
            expect(std::isfinite(energy) && energy < 10.0);
        }

        beginTest("Group delays: the low band lags by about 2.4 ms, the others by much less");
        {
            for (const auto r : {44100.0, 48000.0, 96000.0})
            {
                BandSplitter splitter;
                splitter.prepare(r);
                const auto delays = splitter.getGroupDelays();
                const auto ms = [r](double samples) { return samples / r * 1000.0; };
                logMessage(juce::String(r) + " Hz: low " + juce::String(ms(delays.low), 3) + " ms, mid " +
                           juce::String(ms(delays.mid), 3) + " ms, high " + juce::String(ms(delays.high), 3) + " ms");
                // A 4th-order Linkwitz-Riley low-pass at 200 Hz: sqrt(2) / (pi * 200) = 2.25 ms at DC, rising
                // towards the crossover.
                expect(ms(delays.low) > 2.2 && ms(delays.low) < 2.8);
                expect(ms(delays.mid) > 0.0 && ms(delays.mid) < 0.6);
                expect(ms(delays.high) > 0.0 && ms(delays.high) < 0.2);
            }
        }
    }

private:
    /** RMS of each band for a full-scale sine, after the filters settle. */
    static std::array<double, 3> bandRms(double rate, double frequency)
    {
        BandSplitter splitter;
        splitter.prepare(rate);
        const int settle = static_cast<int>(rate * 0.2), measure = static_cast<int>(rate * 0.5);
        std::array<double, 3> sums{};
        for (int i = 0; i < settle + measure; ++i)
        {
            const auto x = static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * frequency * i / rate));
            const auto b = splitter.process(x);
            if (i >= settle)
            {
                sums[0] += b.low * b.low;
                sums[1] += b.mid * b.mid;
                sums[2] += b.high * b.high;
            }
        }
        for (auto& s : sums)
            s = std::sqrt(s / measure);
        return sums;
    }
};

static BandSplitterTests bandSplitterTests;

} // namespace gedit::dsp::analysis
