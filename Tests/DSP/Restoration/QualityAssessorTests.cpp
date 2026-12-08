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

#include "DSP/Restoration/RestorationMath.h"
#include "RestorationTestSignals.h"

#include <cmath>
#include <complex>

namespace gedit::dsp
{

class QualityAssessorTests : public juce::UnitTest
{
public:
    QualityAssessorTests() : juce::UnitTest("QualityAssessor", "GEdit") {}

    void runTest() override
    {
        using namespace restorationtests;

        for (const auto mains : {50.0, 60.0})
        {
            beginTest("Detects " + juce::String(juce::roundToInt(mains)) + " Hz hum");
            const int length = static_cast<int>(6.0 * testRate);
            auto input = makeMusicLike(2, length, 0.001, 13);
            for (int k = 1; k <= 3; ++k)
                addSine(input, mains * k, 0.01, 0.4 * k);
            const auto report = assessBuffer(input);
            expectWithinAbsoluteError(static_cast<double>(report.humFrequency), mains, 0.5);
            expectGreaterThan(static_cast<double>(report.humLevelDb), -60.0);
        }

        beginTest("No hum in a hum-free signal");
        {
            const auto report = assessBuffer(makeMusicLike(1, static_cast<int>(4.0 * testRate), 0.001, 14));
            expectLessOrEqual(report.humFrequency, 0.0f);
        }

        beginTest("Measures the clipping percentage");
        {
            const int length = static_cast<int>(3.0 * testRate);
            juce::AudioBuffer<float> input(1, length);
            input.clear();
            addSine(input, 200.0, 1.0);
            auto* x = input.getWritePointer(0);
            for (int i = 0; i < length; ++i)
                x[i] = juce::jlimit(-0.7f, 0.7f, x[i]);
            const auto report = assessBuffer(input);
            logMessage("Clipped: " + juce::String(report.clippedPercent, 1) + "% in " +
                       juce::String(report.clippedRegions) + " regions");
            // A unit sine clipped at 0.7 spends half its time on the plateaus.
            expectWithinAbsoluteError(static_cast<double>(report.clippedPercent), 50.0, 8.0);
            expectGreaterThan(report.clippedRegions, 1000);
        }

        beginTest("A 16 kHz low-pass reads as lossy; full-band noise doesn't");
        {
            const int length = static_cast<int>(5.0 * testRate);
            juce::AudioBuffer<float> input(1, length);
            input.clear();
            juce::Random random(5);
            auto* x = input.getWritePointer(0);
            // 200 partials spread up to 15.9 kHz and nothing above: an encoder's brick-wall.
            for (int p = 0; p < 200; ++p)
            {
                const auto frequency = 100.0 + 15800.0 * random.nextDouble();
                const auto step = std::polar(1.0, 2.0 * juce::MathConstants<double>::pi * frequency / testRate);
                auto phasor = std::polar(0.005, 2.0 * juce::MathConstants<double>::pi * random.nextDouble());
                for (int i = 0; i < length; ++i)
                {
                    x[i] += static_cast<float>(phasor.imag());
                    phasor *= step;
                }
            }
            const auto lossy = assessBuffer(input);
            logMessage("Band-limited: bandwidth " + juce::String(lossy.bandwidthHz, 0) + " Hz");
            expect(lossy.likelyLossy);
            expectWithinAbsoluteError(static_cast<double>(lossy.bandwidthHz), 16000.0, 1000.0);

            juce::AudioBuffer<float> noise(1, length);
            noise.clear();
            addNoise(noise, 0.1, 6);
            const auto full = assessBuffer(noise);
            expect(!full.likelyLossy);
            expectGreaterThan(static_cast<double>(full.bandwidthHz), 20000.0);
        }

        beginTest("Counts clicks per minute");
        {
            const int length = static_cast<int>(20.0 * testRate);
            auto input = makeMusicLike(1, length, 0.001, 17);
            auto* x = input.getWritePointer(0);
            juce::Random random(3);
            const int numClicks = 40; // 120 per minute
            for (int c = 0; c < numClicks; ++c)
            {
                const int start = static_cast<int>((0.25 + 0.49 * c) * testRate) + random.nextInt(1000);
                const int clickLength = 1 + random.nextInt(8);
                const auto amplitude = (random.nextBool() ? 1.0f : -1.0f) * (0.3f + 0.3f * random.nextFloat());
                for (int i = 0; i < clickLength; ++i)
                    x[start + i] += amplitude * ((i % 2) == 0 ? 1.0f : -0.5f);
            }
            const auto report = assessBuffer(input);
            logMessage("Clicks per minute: " + juce::String(report.clicksPerMinute, 1));
            expectGreaterThan(static_cast<double>(report.clicksPerMinute), 90.0);
            expectLessThan(static_cast<double>(report.clicksPerMinute), 150.0);
            expect(!report.problemRegions.empty());
            expect(!report.findings.empty());
            expectEquals(report.sourceGuess, juce::String("Vinyl"));
        }

        beginTest("Reports DC offset, stereo correlation and a score");
        {
            auto input = makeMusicLike(2, static_cast<int>(2.0 * testRate), 0.001, 19);
            for (int ch = 0; ch < 2; ++ch)
                juce::FloatVectorOperations::add(input.getWritePointer(ch), 0.05f, input.getNumSamples());
            const auto report = assessBuffer(input);
            expectWithinAbsoluteError(static_cast<double>(report.dcOffset), 0.05, 0.005);
            expectGreaterThan(static_cast<double>(report.stereoCorrelation), 0.5);
            expectGreaterOrEqual(static_cast<double>(report.overallScore), 0.0);
            expectLessOrEqual(static_cast<double>(report.overallScore), 100.0);
        }

        beginTest("Cancelling stops early and says so");
        {
            const auto input = makeMusicLike(1, static_cast<int>(10.0 * testRate), 0.001, 23);
            const auto read = [&input](juce::AudioBuffer<float>& destination, juce::int64 start, int count)
            {
                destination.copyFrom(0, 0, input, 0, static_cast<int>(start), count);
                return juce::Result::ok();
            };
            int calls = 0;
            const auto report = QualityAssessor::assess(read, input.getNumSamples(), 1, testRate,
                                                        [&calls](float) { return ++calls < 2; });
            expectEquals(calls, 2);
            expect(report.findings.back().containsIgnoreCase("cancelled"));
        }
    }
};

static QualityAssessorTests qualityAssessorTests;

} // namespace gedit::dsp
