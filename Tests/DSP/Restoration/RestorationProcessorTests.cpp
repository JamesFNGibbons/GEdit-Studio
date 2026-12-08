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

#include "DSP/Restoration/Restoration.h"

#include "RestorationTestSignals.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gedit::dsp
{

class RestorationProcessorTests : public juce::UnitTest
{
public:
    RestorationProcessorTests() : juce::UnitTest("RestorationProcessor", "GEdit") {}

    static RestorationSettings everything()
    {
        RestorationSettings settings;
        for (auto* module :
             {&settings.declip, &settings.declick, &settings.decrackle, &settings.dehum, &settings.dehiss})
        {
            module->enabled = true;
            module->strength = 0.6f;
        }
        return settings;
    }

    static bool identical(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
            return false;
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
            if (std::memcmp(a.getReadPointer(ch), b.getReadPointer(ch),
                            static_cast<size_t>(a.getNumSamples()) * sizeof(float)) != 0)
                return false;
        return true;
    }

    /** Music-like stereo with clicks, a clipped peak region, hum and hiss: something for every module. */
    static juce::AudioBuffer<float> makeDamaged(int length)
    {
        using namespace restorationtests;
        auto buffer = makeMusicLike(2, length, 0.003, 31);
        addSine(buffer, 50.0, 0.01);
        juce::Random random(8);
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* x = buffer.getWritePointer(ch);
            for (int c = 0; c < 30; ++c)
            {
                const int at = 1000 + random.nextInt(length - 2000);
                x[at] += random.nextBool() ? 0.5f : -0.5f;
            }
            for (int i = 0; i < length; ++i)
                x[i] = juce::jlimit(-0.4f, 0.4f, x[i]);
        }
        return buffer;
    }

    void runTest() override
    {
        using namespace restorationtests;

        beginTest("Latency is compensated internally");
        {
            RestorationProcessor processor(everything(), testRate, 2);
            expectEquals(processor.getLatencySamples(), 0);
        }

        beginTest("Streaming in different block sizes gives bit-identical output");
        {
            const auto input = makeDamaged(static_cast<int>(3.0 * testRate));
            const auto settings = everything();
            juce::AudioBuffer<float> reference, other;
            RestorationProcessor::Stats stats;
            expect(render(settings, input, reference, 65536, false, &stats).wasOk());
            logMessage("Clicks " + juce::String(stats.clicksRepaired) + ", clipped runs " +
                       juce::String(stats.clippedRunsRepaired) + ", headroom " + juce::String(stats.headroomDb, 2) +
                       " dB, hum " + juce::String(stats.humFrequency, 2) + " Hz");
            for (const int blockSize : {1000, 4097, 30000})
            {
                expect(render(settings, input, other, blockSize).wasOk());
                expect(identical(reference, other), "block size " + juce::String(blockSize));
            }

            juce::AudioBuffer<float> region(input);
            RestorationProcessor processor(settings, testRate, 2);
            expect(processor.processRegion(region).wasOk());
            expect(identical(reference, region), "processRegion");
        }

        beginTest("Cancelling stops the render");
        {
            const auto input = makeDamaged(static_cast<int>(4.0 * testRate));
            RestorationSettings settings;
            settings.declick.enabled = true;
            RestorationProcessor processor(settings, testRate, 2);
            processor.setBlockSize(8192);
            juce::int64 written = 0;
            const auto read = [&input](juce::AudioBuffer<float>& destination, juce::int64 start, int count)
            {
                for (int ch = 0; ch < 2; ++ch)
                    destination.copyFrom(ch, 0, input, ch, static_cast<int>(start), count);
                return juce::Result::ok();
            };
            const auto write = [&written](const juce::AudioBuffer<float>&, juce::int64, int count)
            {
                written += count;
                return juce::Result::ok();
            };
            int calls = 0;
            const auto result =
                processor.process(read, write, input.getNumSamples(), [&calls](float) { return ++calls < 5; });
            expect(result.failed());
            expectEquals(calls, 5);
            expectLessThan(written, static_cast<juce::int64>(input.getNumSamples()));
        }

        beginTest("The difference output is input minus output");
        {
            const auto input = makeDamaged(static_cast<int>(2.0 * testRate));
            RestorationSettings settings;
            settings.declick.enabled = true;
            settings.dehiss.enabled = true;
            settings.decrackle.enabled = true;
            juce::AudioBuffer<float> restored, difference;
            expect(render(settings, input, restored).wasOk());
            expect(render(settings, input, difference, 65536, true).wasOk());
            double worst = 0.0;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < input.getNumSamples(); ++i)
                {
                    const auto expected = input.getSample(ch, i) - restored.getSample(ch, i);
                    worst = std::max(worst, static_cast<double>(std::abs(expected - difference.getSample(ch, i))));
                }
            expectLessThan(worst, 1.0e-6);
            expectGreaterThan(static_cast<double>(difference.getMagnitude(0, input.getNumSamples())), 1.0e-3);
        }

        beginTest("Silence in gives silence out");
        {
            juce::AudioBuffer<float> silent(2, static_cast<int>(3.0 * testRate));
            silent.clear();
            juce::AudioBuffer<float> output;
            expect(render(everything(), silent, output).wasOk());
            expectLessOrEqual(output.getMagnitude(0, output.getNumSamples()), 0.0f);
        }

        beginTest("Declipping lowers the output to keep restored peaks below full scale");
        {
            const int length = static_cast<int>(2.0 * testRate);
            juce::AudioBuffer<float> input(1, length);
            input.clear();
            addSine(input, 200.0, 1.6);
            auto* x = input.getWritePointer(0);
            for (int i = 0; i < length; ++i)
                x[i] = juce::jlimit(-1.0f, 1.0f, x[i]);
            RestorationSettings settings;
            settings.declip.enabled = true;
            juce::AudioBuffer<float> output;
            RestorationProcessor::Stats stats;
            expect(render(settings, input, output, 65536, false, &stats).wasOk());
            expectLessThan(static_cast<double>(stats.headroomDb), -1.0);
            expectLessThan(static_cast<double>(output.getMagnitude(0, length)), 1.0);
            expectGreaterThan(stats.clippedRunsRepaired, 100);
        }

        beginTest("Output trim is applied");
        {
            const auto input = makeMusicLike(1, 20000);
            RestorationSettings settings;
            settings.outputTrimDb = -6.0f;
            juce::AudioBuffer<float> output;
            expect(render(settings, input, output).wasOk());
            expectWithinAbsoluteError(static_cast<double>(output.getSample(0, 1234)),
                                      static_cast<double>(input.getSample(0, 1234)) * 0.501187, 1.0e-5);
        }
    }
};

static RestorationProcessorTests restorationProcessorTests;

} // namespace gedit::dsp
