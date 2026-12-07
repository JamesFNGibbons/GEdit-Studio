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

#include "DSP/Framework/EffectRegistry.h"
#include "Engine/ArrangementRenderer.h"

#include "../Detail/AllocationCounter.h"
#include "../Detail/SyntheticArrangement.h"

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <memory>
#include <vector>

namespace gedit::engine
{

/** Real-time code must not touch the heap (docs/CODING_STANDARDS.md section 5). These tests count
    every operator new and delete on the test thread (test::ScopedAllocationCounter) while the
    audio-thread code runs. */
class RealtimeSafetyTests : public juce::UnitTest
{
public:
    RealtimeSafetyTests() : juce::UnitTest("RealtimeSafety", "GEdit") {}

    static constexpr double rate = 48000.0;
    static constexpr int maxBlock = 512;

    void runTest() override
    {
        beginTest("The allocation counter sees allocations");
        {
            test::ScopedAllocationCounter counter;
            auto vector = std::make_unique<std::vector<int>>(100);
            vector.reset();
            counter.stop();
            expectEquals(static_cast<int>(counter.getAllocations()), 2);
            expectEquals(static_cast<int>(counter.getFrees()), 2);
        }

        beginTest("ArrangementRenderer::render neither allocates nor frees");
        {
            const auto arrangement = test::makeArrangement(32, 60.0, rate, 4, 20.0);

            // A second state of the same edit: looping, metronome, some tracks muted, a soloed one and
            // different gains, so render() ramps between them and wraps the loop.
            auto changed = std::make_shared<ArrangementSnapshot>(*arrangement.snapshot);
            changed->loop = {{8.0, 24.0}, true};
            changed->masterGain = 0.5f;
            for (size_t t = 0; t < changed->tracks.size(); ++t)
            {
                changed->tracks[t].audible = t % 3 != 0;
                changed->tracks[t].gain *= 0.7f;
                changed->tracks[t].pan = -changed->tracks[t].pan;
            }

            RenderScratch scratch;
            scratch.prepare(maxBlock, static_cast<int>(changed->tracks.size()));
            juce::AudioBuffer<float> out(2, 4 * maxBlock); // larger blocks are rendered in chunks
            std::vector<int> slots(changed->tracks.size());
            for (size_t i = 0; i < slots.size(); ++i)
                slots[i] = static_cast<int>(slots.size() - 1 - i);

            constexpr std::array<int, 5> blockSizes{512, 64, 1, 2048, 333};
            double position = 0.0;

            test::ScopedAllocationCounter counter;
            for (int block = 0; block < 400; ++block)
            {
                const auto& snapshot = (block / 25) % 2 == 0 ? *arrangement.snapshot : *changed;
                ArrangementRenderer::Options options;
                options.sampleRate = rate;
                options.metronome = block % 50 > 10;
                if (block % 3 == 0)
                    options.trackSlots = slots;

                const int numSamples = blockSizes[static_cast<size_t>(block) % blockSizes.size()];
                out.clear();
                position = ArrangementRenderer::render(snapshot, arrangement.getSources(), scratch, out, 0, numSamples,
                                                       position, options);
            }
            counter.stop(); // before expect() builds its message strings
            expectEquals(static_cast<int>(counter.getAllocations()), 0, "allocations in render()");
            expectEquals(static_cast<int>(counter.getFrees()), 0, "frees in render()");
            expect(position > 0.0);
        }

        beginTest("Every registered effect's process neither allocates nor frees");
        {
            auto& registry = dsp::EffectRegistry::instance();
            const auto descriptors = registry.getDescriptors();
            expect(!descriptors.empty());

            juce::AudioBuffer<float> buffer(2, maxBlock);
            for (const auto& descriptor : descriptors)
            {
                auto effect = registry.create(descriptor.id);
                expect(effect != nullptr, descriptor.id);
                if (effect == nullptr)
                    continue;
                effect->prepare({rate, static_cast<juce::uint32>(maxBlock), 2});

                test::ScopedAllocationCounter counter;
                for (int block = 0; block < 200; ++block)
                {
                    // Move every parameter now and then, so smoothing runs too.
                    if (block % 20 == 0)
                        for (auto& parameter : effect->parameters())
                            parameter.setNormalisedValue(static_cast<float>((block / 20) % 3) * 0.5f);

                    buffer.clear();
                    buffer.setSample(0, 0, 0.5f);
                    juce::dsp::AudioBlock<float> audioBlock(buffer);
                    effect->process(juce::dsp::ProcessContextReplacing<float>(audioBlock));
                }
                counter.stop();
                expectEquals(static_cast<int>(counter.getAllocations()), 0, descriptor.id + ": allocations");
                expectEquals(static_cast<int>(counter.getFrees()), 0, descriptor.id + ": frees");
            }
        }
    }
};

static RealtimeSafetyTests realtimeSafetyTests;

} // namespace gedit::engine
