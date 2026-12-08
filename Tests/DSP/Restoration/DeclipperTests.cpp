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

#include "DSP/Restoration/Declipper.h"

#include "DSP/Restoration/Restoration.h"
#include "RestorationTestSignals.h"

#include <algorithm>

namespace gedit::dsp
{

class DeclipperTests : public juce::UnitTest
{
public:
    DeclipperTests() : juce::UnitTest("Declipper", "GEdit") {}

    void runTest() override
    {
        using namespace restorationtests;

        beginTest("Reconstructs a sine clipped at 0.7 with 15 dB less error than the clipped version");
        {
            const int length = static_cast<int>(2.0 * testRate);
            juce::AudioBuffer<float> clean(1, length);
            clean.clear();
            addSine(clean, 200.0, 1.0);
            juce::AudioBuffer<float> clipped(clean);
            auto* x = clipped.getWritePointer(0);
            for (int i = 0; i < length; ++i)
                x[i] = juce::jlimit(-0.7f, 0.7f, x[i]);

            ClipLevelScanner scanner(1);
            scanner.addBlock(clipped.getArrayOfReadPointers(), length);
            expect(Declipper::mayBeClipped(scanner.getLevels()));

            Declipper declipper(0.5f, scanner.getLevels(), testRate, 1);
            const int latency = declipper.getLatencySamples();
            juce::AudioBuffer<float> stream(1, length + latency);
            stream.clear();
            stream.copyFrom(0, 0, clipped, 0, 0, length);
            // Odd call sizes on purpose: the result must not depend on them.
            for (int position = 0; position < stream.getNumSamples(); position += 3001)
            {
                const int count = std::min(3001, stream.getNumSamples() - position);
                float* channel = stream.getWritePointer(0, position);
                declipper.process(&channel, count);
            }
            juce::AudioBuffer<float> restored(1, length);
            restored.copyFrom(0, 0, stream, 0, latency, length);

            expectGreaterThan(declipper.getNumRunsRepaired(), 100);
            const int start = static_cast<int>(0.3 * testRate);
            const int span = length - 2 * start;
            const auto before = errorEnergy(clean, clipped, 0, start, span);
            const auto after = errorEnergy(clean, restored, 0, start, span);
            logMessage("Clipping error " + juce::String(toDb(before / std::max(after, 1.0e-20)), 1) + " dB lower");
            expectGreaterOrEqual(toDb(before / std::max(after, 1.0e-20)), 15.0);
            expectGreaterThan(static_cast<double>(restored.getMagnitude(0, start, span)), 0.9);
        }

        beginTest("Unclipped audio is left alone");
        {
            const int length = static_cast<int>(1.0 * testRate);
            const auto music = makeMusicLike(1, length, 0.001, 9);
            RestorationSettings settings;
            settings.declip.enabled = true;
            juce::AudioBuffer<float> output;
            RestorationProcessor::Stats stats;
            expect(render(settings, music, output, 65536, false, &stats).wasOk());
            const auto signal = energyOf(music, 0, 0, length);
            expectGreaterThan(toDb(signal / std::max(1.0e-20, errorEnergy(music, output, 0, 0, length))), 40.0);
        }
    }
};

static DeclipperTests declipperTests;

} // namespace gedit::dsp
