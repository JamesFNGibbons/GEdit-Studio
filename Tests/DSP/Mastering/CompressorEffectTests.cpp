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

#include "DSP/Mastering/CompressorEffect.h"

#include "../../Detail/AllocationCounter.h"
#include "DSP/Framework/EffectRegistry.h"
#include "DSP/Mastering/Dynamics.h"
#include "MasteringTestSignals.h"

#include <cmath>

namespace gedit::dsp
{

namespace
{
constexpr double compressorRate = 48000.0;
constexpr int compressorBlock = 256;

void set(CompressorEffect& compressor, const char* id, float value)
{
    compressor.parameters().find(id)->setValue(value);
}

/** Steady-state output peak (dB) for a square wave at `levelDb` through a compressor set to -20 dB, 4:1, hard knee. */
double steadyOutputDb(double levelDb, int detectorIndex, float kneeDb = 0.0f)
{
    CompressorEffect compressor;
    set(compressor, "threshold", -20.0f);
    set(compressor, "ratio", 4.0f);
    set(compressor, "knee", kneeDb);
    set(compressor, "attack", 1.0f);
    set(compressor, "release", 50.0f);
    set(compressor, "detector", static_cast<float>(detectorIndex));
    compressor.prepare({compressorRate, compressorBlock, 2});

    const int length = static_cast<int>(compressorRate * 2.0);
    auto buffer = masteringtest::square(2, length, 480, static_cast<float>(std::pow(10.0, levelDb / 20.0)));
    masteringtest::processInBlocks(compressor, buffer, compressorBlock);
    return masteringtest::peakDb(buffer, 0, length - 24000, length);
}

double expectedStaticDb(double levelDb) { return levelDb < -20.0 ? levelDb : -20.0 + (levelDb + 20.0) / 4.0; }
} // namespace

class CompressorEffectTests : public juce::UnitTest
{
public:
    CompressorEffectTests() : juce::UnitTest("CompressorEffect", "GEdit") {}

    void runTest() override
    {
        beginTest("Descriptor, registration and parameters");
        {
            CompressorEffect compressor;
            expectEquals(compressor.getDescriptor().id, juce::String("gedit.compressor"));
            expect(EffectRegistry::instance().contains("gedit.compressor"));
            expectEquals(compressor.parameters().size(), 13);
            for (const auto* id : {"threshold", "ratio", "knee", "attack", "release", "auto_release", "makeup",
                                   "auto_makeup", "mix", "lookahead", "link", "detector", "sc_hpf"})
                expect(compressor.parameters().find(id) != nullptr, id);
            expectEquals(compressor.parameters().find("sc_hpf")->getText(), juce::String("Off"));
            expectEquals(compressor.parameters().find("ratio")->getText(), juce::String("4.0:1"));
        }

        beginTest("Static curve: steady-state output against threshold and ratio (peak and RMS detectors)");
        {
            for (int detectorIndex = 0; detectorIndex < 2; ++detectorIndex)
                for (const auto level : {-40.0, -30.0, -20.0, -10.0, -3.0, 0.0})
                    expectWithinAbsoluteError(steadyOutputDb(level, detectorIndex), expectedStaticDb(level), 0.5);
        }

        beginTest("Soft knee joins the two slopes");
        {
            // At the threshold, a 12 dB knee takes away (1 - 1/4) * 6^2 / (2 * 12) = 1.125 dB.
            expectWithinAbsoluteError(dynamics::compressorGainDb(-20.0, -20.0, 4.0, 12.0), -1.125, 1.0e-9);
            expectWithinAbsoluteError(dynamics::compressorGainDb(-26.0, -20.0, 4.0, 12.0), 0.0, 1.0e-9);
            expectWithinAbsoluteError(dynamics::compressorGainDb(-14.0, -20.0, 4.0, 12.0), -4.5, 1.0e-9);
            expectWithinAbsoluteError(dynamics::compressorGainDb(0.0, -20.0, 4.0, 12.0), -15.0, 1.0e-9);
            expectWithinAbsoluteError(steadyOutputDb(-20.0, 0, 12.0f), -21.125, 0.5);
        }

        beginTest("Gain reduction is readable for metering");
        {
            CompressorEffect compressor;
            set(compressor, "threshold", -20.0f);
            set(compressor, "knee", 0.0f);
            set(compressor, "attack", 1.0f);
            compressor.prepare({compressorRate, compressorBlock, 2});
            auto buffer = masteringtest::square(2, 48000, 480, 1.0f);
            masteringtest::processInBlocks(compressor, buffer, compressorBlock);
            expectWithinAbsoluteError(static_cast<double>(compressor.getGainReductionDb()), 15.0, 0.5);
        }

        beginTest("Ratio 1:1 and silence are left alone");
        {
            CompressorEffect compressor;
            set(compressor, "ratio", 1.0f);
            compressor.prepare({compressorRate, compressorBlock, 2});
            const auto input = masteringtest::noise(2, 8192, 0.9f);
            auto output = input;
            masteringtest::processInBlocks(compressor, output, compressorBlock);
            expect(masteringtest::identical(input, output));

            CompressorEffect other;
            other.prepare({compressorRate, compressorBlock, 2});
            juce::AudioBuffer<float> silence(2, 4096);
            silence.clear();
            masteringtest::processInBlocks(other, silence, compressorBlock);
            expectWithinAbsoluteError(silence.getMagnitude(0, 4096), 0.0f, 0.0f);
        }

        beginTest("Auto makeup adds half the reduction at 0 dBFS");
        {
            CompressorEffect compressor;
            set(compressor, "threshold", -20.0f);
            set(compressor, "knee", 0.0f);
            set(compressor, "auto_makeup", 1.0f);
            compressor.prepare({compressorRate, compressorBlock, 2});
            const int length = 48000;
            auto buffer = masteringtest::square(2, length, 480, static_cast<float>(std::pow(10.0, -30.0 / 20.0)));
            masteringtest::processInBlocks(compressor, buffer, compressorBlock);
            expectWithinAbsoluteError(masteringtest::peakDb(buffer, 0, length / 2, length), -30.0 + 7.5, 0.1);
        }

        beginTest("Lookahead is reported as latency and delays the audio by exactly that");
        {
            CompressorEffect compressor;
            set(compressor, "lookahead", 5.0f);
            compressor.prepare({compressorRate, compressorBlock, 1});
            expectEquals(compressor.getLatencySamples(), 240);
            juce::AudioBuffer<float> buffer(1, 1024);
            buffer.clear();
            buffer.setSample(0, 10, 0.01f); // quiet: no compression
            masteringtest::processInBlocks(compressor, buffer, compressorBlock);
            int loudest = 0;
            for (int i = 0; i < 1024; ++i)
                if (std::abs(buffer.getSample(0, i)) > std::abs(buffer.getSample(0, loudest)))
                    loudest = i;
            expectEquals(loudest, 10 + 240);
            expectWithinAbsoluteError(buffer.getSample(0, 250), 0.01f, 1.0e-6f);
        }

        beginTest("Mix at 0 % is the time-aligned dry signal");
        {
            CompressorEffect compressor;
            set(compressor, "threshold", -40.0f);
            set(compressor, "mix", 0.0f);
            set(compressor, "lookahead", 2.0f);
            compressor.prepare({compressorRate, compressorBlock, 2});
            const auto latency = compressor.getLatencySamples();
            const auto input = masteringtest::noise(2, 8192, 0.9f);
            auto output = input;
            masteringtest::processInBlocks(compressor, output, compressorBlock);
            bool aligned = true;
            for (int channel = 0; channel < 2; ++channel)
                for (int i = latency; i < 8192; ++i)
                    aligned = aligned &&
                              std::abs(output.getSample(channel, i) - input.getSample(channel, i - latency)) < 1.0e-6f;
            expect(aligned);
        }

        beginTest("The side-chain high-pass stops bass from driving the compressor");
        {
            auto reductionFor = [](float filterHz)
            {
                CompressorEffect compressor;
                set(compressor, "threshold", -20.0f);
                set(compressor, "sc_hpf", filterHz);
                compressor.prepare({compressorRate, compressorBlock, 2});
                auto buffer = masteringtest::sine(2, 48000, 30.0, 0.9, compressorRate);
                masteringtest::processInBlocks(compressor, buffer, compressorBlock);
                return compressor.getGainReductionDb();
            };
            expect(reductionFor(0.0f) > 10.0f);
            expect(reductionFor(400.0f) < reductionFor(0.0f) - 8.0f);
        }

        beginTest("Deterministic across instances and block sizes");
        {
            auto configure = [](CompressorEffect& compressor)
            {
                set(compressor, "threshold", -30.0f);
                set(compressor, "auto_release", 1.0f);
                set(compressor, "detector", 1.0f);
                set(compressor, "link", 50.0f);
                set(compressor, "lookahead", 3.0f);
                set(compressor, "sc_hpf", 80.0f);
                set(compressor, "mix", 70.0f);
            };
            CompressorEffect first, second;
            configure(first);
            configure(second);
            first.prepare({compressorRate, 512, 2});
            second.prepare({compressorRate, 512, 2});
            const auto input = masteringtest::noise(2, 30000, 0.8f);
            auto a = input;
            auto b = input;
            masteringtest::processInBlocks(first, a, 512);
            masteringtest::processInBlocks(second, b, 61);
            expect(masteringtest::identical(a, b));
            expect(!masteringtest::hasNonFinite(a));
        }

        beginTest("process() does not allocate");
        {
            CompressorEffect compressor;
            set(compressor, "auto_release", 1.0f);
            set(compressor, "lookahead", 4.0f);
            set(compressor, "sc_hpf", 100.0f);
            compressor.prepare({compressorRate, compressorBlock, 2});
            auto buffer = masteringtest::noise(2, compressorBlock * 8, 0.9f);
            auto& thresholdParameter = *compressor.parameters().find("threshold");
            ::gedit::test::ScopedAllocationCounter counter;
            thresholdParameter.setValue(-35.0f);
            masteringtest::processInBlocks(compressor, buffer, compressorBlock);
            counter.stop();
            expectEquals(static_cast<int>(counter.getAllocations()), 0);
        }
    }
};

static CompressorEffectTests compressorEffectTests;

} // namespace gedit::dsp
