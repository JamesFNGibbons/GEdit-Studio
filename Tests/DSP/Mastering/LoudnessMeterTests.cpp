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

#include "DSP/Mastering/LoudnessMeter.h"

#include "../../Detail/AllocationCounter.h"
#include "MasteringTestSignals.h"

#include <cmath>
#include <initializer_list>
#include <numbers>
#include <utility>

namespace gedit::dsp
{

namespace
{
constexpr double meterRate = 48000.0;
constexpr int meterBlock = 1000;

/** One part of an EBU test signal: a stereo 1 kHz sine at `levelDb` dBFS (peak, both channels) for `seconds`. */
struct Segment
{
    double levelDb;
    double seconds;
};

/** Feeds the segments, back to back with a continuous phase, through a freshly prepared meter. */
LoudnessMeter::Reading measure(std::initializer_list<Segment> segments, double rate = meterRate)
{
    LoudnessMeter meter;
    meter.prepare(rate, meterBlock, 2);
    juce::AudioBuffer<float> chunk(2, meterBlock);
    std::int64_t sampleIndex = 0;
    for (const auto& segment : segments)
    {
        const auto amplitude = std::pow(10.0, segment.levelDb / 20.0);
        auto remaining = static_cast<std::int64_t>(std::llround(segment.seconds * rate));
        while (remaining > 0)
        {
            const auto length = static_cast<int>(std::min<std::int64_t>(remaining, meterBlock));
            for (int i = 0; i < length; ++i)
            {
                const auto t = static_cast<double>(sampleIndex + i) / rate;
                const auto value = static_cast<float>(amplitude * std::sin(2.0 * std::numbers::pi * 1000.0 * t));
                chunk.setSample(0, i, value);
                chunk.setSample(1, i, value);
            }
            meter.process(chunk, length);
            sampleIndex += length;
            remaining -= length;
        }
    }
    return meter.getReading();
}

/** True peak reading (dBTP) of one second of a stereo sine, faded in over 20 ms. The fade matters: a tone that
    starts abruptly (e.g. at 0.92 of its peak) is a step, and a band-limited step genuinely overshoots between
    samples by up to about 9 %, which would make the true peak read higher than the tone's own peak. */
double truePeakOf(double frequency, double phase, double levelDb)
{
    LoudnessMeter meter;
    meter.prepare(meterRate, meterBlock, 2);
    auto signal = masteringtest::sine(2, 48000, frequency, std::pow(10.0, levelDb / 20.0), meterRate, phase);
    constexpr int fadeLength = 960;
    for (int i = 0; i < fadeLength; ++i)
    {
        const auto fade = static_cast<float>(
            0.5 - 0.5 * std::cos(std::numbers::pi * static_cast<double>(i) / static_cast<double>(fadeLength)));
        for (int channel = 0; channel < 2; ++channel)
            signal.setSample(channel, i, signal.getSample(channel, i) * fade);
    }
    meter.process(signal, signal.getNumSamples());
    return static_cast<double>(meter.getReading().truePeakDb);
}
} // namespace

class LoudnessMeterTests : public juce::UnitTest
{
public:
    LoudnessMeterTests() : juce::UnitTest("LoudnessMeter", "GEdit") {}

    void runTest() override
    {
        beginTest("Silence reads minus infinity (-100)");
        {
            LoudnessMeter meter;
            meter.prepare(meterRate, 512, 2);
            juce::AudioBuffer<float> silence(2, 48000 * 4);
            silence.clear();
            meter.process(silence, silence.getNumSamples());
            const auto reading = meter.getReading();
            expectWithinAbsoluteError(reading.momentaryLufs, -100.0f, 0.0f);
            expectWithinAbsoluteError(reading.shortTermLufs, -100.0f, 0.0f);
            expectWithinAbsoluteError(reading.integratedLufs, -100.0f, 0.0f);
            expectWithinAbsoluteError(reading.truePeakDb, -100.0f, 0.0f);
            expectWithinAbsoluteError(reading.loudnessRange, 0.0f, 0.0f);
        }

        beginTest("EBU Tech 3341 cases 1 and 2: steady 1 kHz tones read their level for M, S and I");
        {
            for (const auto level : {-23.0, -33.0})
            {
                const auto reading = measure({{level, 20.0}});
                expectWithinAbsoluteError(static_cast<double>(reading.momentaryLufs), level, 0.1);
                expectWithinAbsoluteError(static_cast<double>(reading.shortTermLufs), level, 0.1);
                expectWithinAbsoluteError(static_cast<double>(reading.integratedLufs), level, 0.1);
            }
            // The same at 44.1 kHz (the K-weighting is designed per rate).
            const auto reading = measure({{-23.0, 20.0}}, 44100.0);
            expectWithinAbsoluteError(static_cast<double>(reading.integratedLufs), -23.0, 0.1);
        }

        beginTest("EBU Tech 3341 cases 3 to 5: gating");
        {
            // Quieter parts fall under the relative gate.
            expectWithinAbsoluteError(
                static_cast<double>(measure({{-36.0, 10.0}, {-23.0, 60.0}, {-36.0, 10.0}}).integratedLufs), -23.0, 0.1);
            // Very quiet parts fall under the absolute gate too.
            expectWithinAbsoluteError(
                static_cast<double>(measure({{-72.0, 10.0}, {-36.0, 10.0}, {-23.0, 60.0}, {-36.0, 10.0}, {-72.0, 10.0}})
                                        .integratedLufs),
                -23.0, 0.1);
            // Parts above the relative gate are averaged by energy.
            expectWithinAbsoluteError(
                static_cast<double>(measure({{-26.0, 20.0}, {-20.0, 20.1}, {-26.0, 20.0}}).integratedLufs), -23.0, 0.1);
        }

        beginTest("EBU Tech 3342 cases 1 to 4: loudness range");
        {
            expectWithinAbsoluteError(static_cast<double>(measure({{-20.0, 20.0}, {-30.0, 20.0}}).loudnessRange), 10.0,
                                      1.0);
            expectWithinAbsoluteError(static_cast<double>(measure({{-20.0, 20.0}, {-15.0, 20.0}}).loudnessRange), 5.0,
                                      1.0);
            expectWithinAbsoluteError(static_cast<double>(measure({{-40.0, 20.0}, {-20.0, 20.0}}).loudnessRange), 20.0,
                                      1.0);
            expectWithinAbsoluteError(
                static_cast<double>(
                    measure({{-50.0, 20.0}, {-35.0, 20.0}, {-20.0, 20.0}, {-35.0, 20.0}, {-50.0, 20.0}}).loudnessRange),
                15.0, 1.0);
        }

        beginTest("EBU Tech 3341 cases 15 to 23 style: inter-sample true peaks within 0.3 dB");
        {
            using std::numbers::pi;
            // Peaks placed exactly half-way between samples, at fs/4, fs/6 and fs/8.
            expectWithinAbsoluteError(truePeakOf(12000.0, pi / 4.0, -6.0), -6.0, 0.3);
            expectWithinAbsoluteError(truePeakOf(8000.0, pi / 3.0, -6.0), -6.0, 0.3);
            expectWithinAbsoluteError(truePeakOf(6000.0, 3.0 * pi / 8.0, -6.0), -6.0, 0.3);
            // Peaks on samples.
            expectWithinAbsoluteError(truePeakOf(12000.0, 0.0, -6.0), -6.0, 0.3);
            // Over full scale.
            expectWithinAbsoluteError(truePeakOf(12000.0, pi / 4.0, 3.0), 3.0, 0.3);
            expectWithinAbsoluteError(truePeakOf(8000.0, pi / 3.0, 0.0), 0.0, 0.3);

            // The sample peak misses the inter-sample peak by 3 dB at fs/4 and 45 degrees.
            LoudnessMeter meter;
            meter.prepare(meterRate, meterBlock, 2);
            const auto signal = masteringtest::sine(2, 4800, 12000.0, 0.5, meterRate, pi / 4.0);
            meter.process(signal, signal.getNumSamples());
            expectWithinAbsoluteError(static_cast<double>(meter.getReading().samplePeakDb), -6.02 - 3.01, 0.05);
        }

        beginTest("reset() starts every measurement again");
        {
            LoudnessMeter meter;
            meter.prepare(meterRate, meterBlock, 2);
            const auto loud = masteringtest::sine(2, 48000 * 4, 1000.0, 0.5, meterRate);
            meter.process(loud, loud.getNumSamples());
            expect(meter.getReading().integratedLufs > -10.0f);
            meter.reset();
            const auto reading = meter.getReading();
            expectWithinAbsoluteError(reading.integratedLufs, -100.0f, 0.0f);
            expectWithinAbsoluteError(reading.truePeakDb, -100.0f, 0.0f);
        }

        beginTest("process() does not allocate");
        {
            LoudnessMeter meter;
            meter.prepare(meterRate, meterBlock, 2);
            const auto signal = masteringtest::noise(2, 48000 * 4, 0.5f);
            ::gedit::test::ScopedAllocationCounter counter;
            meter.process(signal, signal.getNumSamples());
            counter.stop();
            expectEquals(static_cast<int>(counter.getAllocations()), 0);
            expect(meter.getReading().loudnessRange >= 0.0f);
        }
    }
};

static LoudnessMeterTests loudnessMeterTests;

} // namespace gedit::dsp
