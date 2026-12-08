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

#include "DSP/Mastering/LimiterEffect.h"

#include "../../Detail/AllocationCounter.h"
#include "DSP/Framework/EffectRegistry.h"
#include "MasteringTestSignals.h"

#include <cmath>
#include <numbers>

namespace gedit::dsp
{

namespace
{
constexpr int limiterBlock = 256;

void set(LimiterEffect& limiter, const char* id, float value) { limiter.parameters().find(id)->setValue(value); }
} // namespace

class LimiterEffectTests : public juce::UnitTest
{
public:
    LimiterEffectTests() : juce::UnitTest("LimiterEffect", "GEdit") {}

    void runTest() override
    {
        beginTest("Descriptor, registration, parameters and latency");
        {
            LimiterEffect limiter;
            expectEquals(limiter.getDescriptor().id, juce::String("gedit.limiter"));
            expect(EffectRegistry::instance().contains("gedit.limiter"));
            expectEquals(limiter.parameters().size(), 6);
            for (const auto* id : {"ceiling", "gain", "release", "auto_release", "lookahead", "link"})
                expect(limiter.parameters().find(id) != nullptr, id);
            expectWithinAbsoluteError(limiter.parameters().find("ceiling")->getValue(), -1.0f, 1.0e-6f);
            limiter.prepare({48000.0, limiterBlock, 2});
            expectEquals(limiter.getLatencySamples(), 96 + 12);
        }

        beginTest("Loud noise never exceeds the ceiling in true peak");
        {
            struct Case
            {
                double rate;
                float lookaheadMs, linkPercent, gainDb, ceilingDb;
                bool autoRelease;
            };
            for (const auto& c :
                 {Case{48000.0, 2.0f, 100.0f, 0.0f, -1.0f, true}, Case{48000.0, 1.0f, 0.0f, 6.0f, -1.0f, false},
                  Case{44100.0, 5.0f, 50.0f, 12.0f, -0.3f, true}, Case{96000.0, 3.0f, 100.0f, 0.0f, -6.0f, false}})
            {
                LimiterEffect limiter;
                set(limiter, "lookahead", c.lookaheadMs);
                set(limiter, "link", c.linkPercent);
                set(limiter, "gain", c.gainDb);
                set(limiter, "ceiling", c.ceilingDb);
                set(limiter, "auto_release", c.autoRelease ? 1.0f : 0.0f);
                set(limiter, "release", 20.0f);
                limiter.prepare({c.rate, limiterBlock, 2});

                auto buffer = masteringtest::noise(2, static_cast<int>(c.rate * 2.0), 4.0f, 99);
                masteringtest::processInBlocks(limiter, buffer, limiterBlock);
                const auto truePeak = masteringtest::truePeakDb(buffer);
                expect(truePeak <= static_cast<double>(c.ceilingDb) + 0.05,
                       "true peak " + juce::String(truePeak, 3) + " dB over a " + juce::String(c.ceilingDb) +
                           " dBTP ceiling");
                expect(truePeak > static_cast<double>(c.ceilingDb) - 1.0, "the limiter should reach the ceiling");
                expect(!masteringtest::hasNonFinite(buffer));
            }
        }

        beginTest("Inter-sample peaks of loud high tones are caught");
        {
            LimiterEffect limiter;
            limiter.prepare({48000.0, limiterBlock, 2});
            // fs/4 with a 45 degree phase: every sample is 0.707 of the peak, the true peak sits between them.
            auto buffer = masteringtest::sine(2, 48000, 12000.0, 2.0, 48000.0, std::numbers::pi / 4.0);
            masteringtest::processInBlocks(limiter, buffer, limiterBlock);
            expect(masteringtest::truePeakDb(buffer) <= -1.0 + 0.05);
        }

        beginTest("Quiet audio passes unchanged, delayed by exactly the reported latency");
        {
            LimiterEffect limiter;
            set(limiter, "lookahead", 3.0f);
            limiter.prepare({48000.0, limiterBlock, 1});
            const auto latency = limiter.getLatencySamples();
            expectEquals(latency, 144 + 12);

            const auto input = masteringtest::noise(1, 8192, 0.5f);
            auto output = input;
            masteringtest::processInBlocks(limiter, output, limiterBlock);
            float error = 0.0f;
            for (int i = 0; i < latency; ++i)
                error = std::max(error, std::abs(output.getSample(0, i)));
            for (int i = latency; i < 8192; ++i)
                error = std::max(error, std::abs(output.getSample(0, i) - input.getSample(0, i - latency)));
            expectWithinAbsoluteError(error, 0.0f, 0.0f);
            expectWithinAbsoluteError(limiter.getGainReductionDb(), 0.0f, 0.0f);
        }

        beginTest("A steady loud tone is turned down cleanly to the ceiling, and the reduction is reported");
        {
            LimiterEffect limiter;
            set(limiter, "ceiling", -6.0f);
            limiter.prepare({48000.0, limiterBlock, 2});
            const int length = 48000;
            auto buffer = masteringtest::sine(2, length, 1000.0, 1.0, 48000.0);
            masteringtest::processInBlocks(limiter, buffer, limiterBlock);
            expectWithinAbsoluteError(masteringtest::peakDb(buffer, 0, length / 2, length), -6.0, 0.15);
            expectWithinAbsoluteError(static_cast<double>(limiter.getGainReductionDb()), 6.0, 0.2);

            // Once settled the gain is constant: the output is a pure, scaled sine (no gain ripple).
            const auto expected = std::pow(10.0, (-6.0 - 0.02) / 20.0) / 1.0;
            double worst = 0.0;
            for (int i = length / 2; i < length; ++i)
            {
                const auto ideal = expected * std::sin(2.0 * std::numbers::pi * 1000.0 *
                                                       static_cast<double>(i - limiter.getLatencySamples()) / 48000.0);
                worst = std::max(worst, std::abs(static_cast<double>(buffer.getSample(0, i)) - ideal));
            }
            expect(worst < 0.01, "deviation from a clean sine " + juce::String(worst));
        }

        beginTest("Deterministic across instances and block sizes");
        {
            LimiterEffect first, second;
            for (auto* limiter : {&first, &second})
            {
                set(*limiter, "gain", 9.0f);
                set(*limiter, "link", 60.0f);
            }
            first.prepare({48000.0, 512, 2});
            second.prepare({48000.0, 512, 2});
            const auto input = masteringtest::noise(2, 30000, 0.9f);
            auto a = input;
            auto b = input;
            masteringtest::processInBlocks(first, a, 512);
            masteringtest::processInBlocks(second, b, 33);
            expect(masteringtest::identical(a, b));
        }

        beginTest("process() does not allocate");
        {
            LimiterEffect limiter;
            limiter.prepare({48000.0, limiterBlock, 2});
            auto buffer = masteringtest::noise(2, limiterBlock * 8, 3.0f);
            auto& lookaheadParameter = *limiter.parameters().find("lookahead");
            ::gedit::test::ScopedAllocationCounter counter;
            masteringtest::processInBlocks(limiter, buffer, limiterBlock);
            lookaheadParameter.setValue(4.0f); // re-primes, still without allocating
            masteringtest::processInBlocks(limiter, buffer, limiterBlock);
            counter.stop();
            expectEquals(static_cast<int>(counter.getAllocations()), 0);
        }
    }
};

static LimiterEffectTests limiterEffectTests;

} // namespace gedit::dsp
