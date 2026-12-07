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

#include "IO/Detail/Resample.h"

#include "TestHelpers.h"

#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace gedit::io::detail
{

class ResampleTests : public juce::UnitTest
{
public:
    ResampleTests() : juce::UnitTest("Resample", "GEdit") {}

    void runTest() override
    {
        beginTest("Resampled length rounds up and rejects bad input");
        {
            expect(getResampledLength(44100, 44100.0, 48000.0) == 48000);
            expect(getResampledLength(1, 48000.0, 44100.0) == 1);
            expect(getResampledLength(0, 44100.0, 48000.0) == 0);
            expect(!getResampledLength(100, 0.0, 48000.0).has_value());
            expect(!getResampledLength(100, 44100.0, -1.0).has_value());
            expect(!getResampledLength(std::numeric_limits<int>::max() / 4, 8000.0, 384000.0).has_value());
        }

        beginTest("Chunked resampling matches a single interpolator pass exactly");
        {
            // Long enough to span several chunks, with a length that isn't a multiple of one.
            const auto input = makeSines({440.0, 3000.0}, 150001, 44100.0);
            for (const auto [from, to] : {std::pair{44100.0, 48000.0}, std::pair{48000.0, 44100.0},
                                          std::pair{44100.0, 96000.0}, std::pair{96000.0, 44100.0}})
            {
                juce::AudioBuffer<float> chunked;
                expect(resample(input, from, to, chunked));
                const auto reference = referenceResample(input, from, to);

                expectEquals(chunked.getNumChannels(), reference.getNumChannels());
                expectEquals(chunked.getNumSamples(), reference.getNumSamples());
                for (int ch = 0; ch < 2; ++ch)
                    expectLessOrEqual(maxDifference(chunked, ch, reference, ch, chunked.getNumSamples()), 0.0f);
            }
        }

        beginTest("A set cancel flag stops resampling");
        {
            const auto input = makeSines({440.0}, 1000, 44100.0);
            const std::atomic<bool> cancel{true};
            juce::AudioBuffer<float> output;
            expect(!resample(input, 44100.0, 48000.0, output, &cancel));
        }
    }

private:
    /** The original single-pass algorithm from AudioEngine's decodeFile, kept here as the reference
        the chunked version must reproduce bit for bit. */
    static juce::AudioBuffer<float> referenceResample(const juce::AudioBuffer<float>& in, double fileRate,
                                                      double targetRate)
    {
        const auto len = in.getNumSamples();
        const auto ratio = fileRate / targetRate;
        const auto outLen = static_cast<int>(std::ceil(static_cast<double>(len) / ratio));
        const auto latency = static_cast<int>(std::lround(juce::LagrangeInterpolator::getBaseLatency() / ratio));

        juce::AudioBuffer<float> out(in.getNumChannels(), outLen);
        std::vector<float> temp(static_cast<size_t>(outLen + latency));
        for (int ch = 0; ch < in.getNumChannels(); ++ch)
        {
            juce::LagrangeInterpolator interpolator;
            interpolator.process(ratio, in.getReadPointer(ch), temp.data(), outLen + latency, len, 0);
            out.copyFrom(ch, 0, temp.data() + latency, outLen);
        }
        return out;
    }
};

static ResampleTests resampleTests;

} // namespace gedit::io::detail
