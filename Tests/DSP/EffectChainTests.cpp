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

#include "DSP/Framework/EffectChain.h"

#include "DSP/Effects/Utility/GainEffect.h"

#include <cmath>

namespace gedit::dsp
{

namespace
{
/** Adds `amount` (default 1) to every sample and reports a configurable latency. */
class AddEffect final : public Effect
{
public:
    AddEffect() : amount(parameters().add("amount", "Amount", juce::NormalisableRange<float>(-10.0f, 10.0f), 1.0f)) {}

    static const EffectDescriptor& descriptor()
    {
        static const EffectDescriptor instance{"test.add", "Add", "Test", 1};
        return instance;
    }

    const EffectDescriptor& getDescriptor() const override { return descriptor(); }
    int getLatencySamples() const noexcept override { return latency; }
    double getTailSeconds() const noexcept override { return tail; }

    void process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept override
    {
        context.getOutputBlock().add(amount.skip(static_cast<int>(context.getOutputBlock().getNumSamples())));
    }

    Parameter& amount;
    int latency = 0;
    double tail = 0.0;
};

/** Multiplies every sample by 2. */
class MultiplyEffect final : public Effect
{
public:
    static const EffectDescriptor& descriptor()
    {
        static const EffectDescriptor instance{"test.multiply", "Multiply", "Test", 1};
        return instance;
    }

    const EffectDescriptor& getDescriptor() const override { return descriptor(); }

    void process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept override
    {
        context.getOutputBlock().multiplyBy(2.0f);
    }
};

constexpr double sampleRate = 48000.0;
constexpr int blockSize = 64;

/** Runs `numBlocks` blocks of zeros (one channel) through the chain and returns the output samples. */
std::vector<float> run(EffectChain& chain, int numBlocks)
{
    std::vector<float> output;
    juce::AudioBuffer<float> buffer(1, blockSize);
    for (int block = 0; block < numBlocks; ++block)
    {
        buffer.clear();
        juce::dsp::AudioBlock<float> audioBlock(buffer);
        chain.process(juce::dsp::ProcessContextReplacing<float>(audioBlock));
        output.insert(output.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + blockSize);
    }
    return output;
}

EffectRegistry& testRegistry()
{
    static EffectRegistry registry;
    if (!registry.contains(AddEffect::descriptor().id))
    {
        registry.registerEffect(AddEffect::descriptor(), [] { return std::make_unique<AddEffect>(); });
        registry.registerEffect(MultiplyEffect::descriptor(), [] { return std::make_unique<MultiplyEffect>(); });
        registry.registerEffect(effects::GainEffect::descriptor(),
                                [] { return std::make_unique<effects::GainEffect>(); });
    }
    return registry;
}
} // namespace

class EffectChainTests : public juce::UnitTest
{
public:
    EffectChainTests() : juce::UnitTest("EffectChain", "GEdit") {}

    void runTest() override
    {
        beginTest("Slots process in order and can be rearranged");
        {
            EffectChain chain;
            chain.add(std::make_unique<AddEffect>());
            chain.add(std::make_unique<MultiplyEffect>());
            chain.prepare({sampleRate, blockSize, 1});

            expectWithinAbsoluteError(run(chain, 1).back(), 2.0f, 0.0f); // (0 + 1) * 2

            chain.move(0, 1);
            expectEquals(chain.getEffect(0).getDescriptor().id, juce::String("test.multiply"));
            expectWithinAbsoluteError(run(chain, 1).back(), 1.0f, 0.0f); // 0 * 2 + 1

            chain.insert(0, std::make_unique<AddEffect>());
            expectEquals(chain.size(), 3);
            expectWithinAbsoluteError(run(chain, 1).back(), 3.0f, 0.0f); // (0 + 1) * 2 + 1

            auto removed = chain.remove(1);
            expect(removed != nullptr && removed->getDescriptor().id == "test.multiply");
            expect(chain.remove(7) == nullptr);
            expectWithinAbsoluteError(run(chain, 1).back(), 2.0f, 0.0f);

            chain.clear();
            expectEquals(chain.size(), 0);
            expectWithinAbsoluteError(run(chain, 1).back(), 0.0f, 0.0f);
        }

        beginTest("Effects added after prepare are prepared");
        {
            EffectChain chain;
            chain.prepare({sampleRate, blockSize, 2});
            auto& effect = chain.add(std::make_unique<AddEffect>());
            expectWithinAbsoluteError(effect.getProcessSpec().sampleRate, sampleRate, 0.0);
        }

        beginTest("Bypass crossfades smoothly and then skips the effect");
        {
            EffectChain chain;
            chain.add(std::make_unique<AddEffect>());
            chain.prepare({sampleRate, blockSize, 1});
            expectWithinAbsoluteError(run(chain, 1).back(), 1.0f, 0.0f);

            chain.setBypassed(0, true);
            expect(chain.isBypassed(0));
            const auto rampSamples = static_cast<int>(EffectChain::bypassRampSeconds * sampleRate);
            const auto output = run(chain, rampSamples / blockSize + 2);

            auto previous = 1.0f;
            for (const auto sample : output)
            {
                expect(sample <= previous, "bypass ramp must fall monotonically");
                expect(previous - sample <= 1.0f / static_cast<float>(rampSamples) + 1.0e-5f, "no step");
                previous = sample;
            }
            expectWithinAbsoluteError(output[static_cast<size_t>(rampSamples / 2)], 0.5f, 0.01f);
            expectWithinAbsoluteError(output.back(), 0.0f, 0.0f);

            chain.setBypassed(0, false);
            const auto restored = run(chain, rampSamples / blockSize + 2);
            expect(restored.front() < 0.01f, "un-bypass must ramp in too");
            expectWithinAbsoluteError(restored.back(), 1.0f, 0.0f);
        }

        beginTest("A slot bypassed before prepare is silent from the first sample");
        {
            EffectChain chain;
            chain.add(std::make_unique<AddEffect>());
            chain.setBypassed(0, true);
            chain.prepare({sampleRate, blockSize, 1});
            for (const auto sample : run(chain, 2))
                expectWithinAbsoluteError(sample, 0.0f, 0.0f);
        }

        beginTest("A bypassed context passes audio through");
        {
            EffectChain chain;
            chain.add(std::make_unique<AddEffect>());
            chain.prepare({sampleRate, blockSize, 1});
            juce::AudioBuffer<float> buffer(1, blockSize);
            buffer.clear();
            juce::dsp::AudioBlock<float> block(buffer);
            juce::dsp::ProcessContextReplacing<float> context(block);
            context.isBypassed = true;
            chain.process(context);
            expectWithinAbsoluteError(buffer.getMagnitude(0, blockSize), 0.0f, 0.0f);
        }

        beginTest("Latency is the sum and tail the longest of all slots");
        {
            EffectChain chain;
            expectEquals(chain.getLatencySamples(), 0);
            auto first = std::make_unique<AddEffect>();
            first->latency = 64;
            first->tail = 0.5;
            auto second = std::make_unique<AddEffect>();
            second->latency = 128;
            second->tail = 2.0;
            chain.add(std::move(first));
            chain.add(std::move(second));
            chain.setBypassed(1, true);
            expectEquals(chain.getLatencySamples(), 192);
            expectWithinAbsoluteError(chain.getTailSeconds(), 2.0, 0.0);
        }

        beginTest("Chain state round-trips through the registry");
        {
            EffectChain source;
            source.add(std::make_unique<AddEffect>()).parameters().find("amount")->setValue(3.0f);
            source.add(std::make_unique<MultiplyEffect>());
            source.add(std::make_unique<effects::GainEffect>()).parameters().find("gain")->setValue(-6.0f);
            source.setBypassed(1, true);

            const auto state = juce::ValueTree::fromXml(source.getState().toXmlString());
            expect(state.hasType(EffectChain::stateType));

            EffectChain destination;
            destination.prepare({sampleRate, blockSize, 1});
            destination.add(std::make_unique<MultiplyEffect>()); // replaced by setState
            expect(destination.setState(state, testRegistry()).wasOk());

            expectEquals(destination.size(), 3);
            expectEquals(destination.getEffect(0).getDescriptor().id, juce::String("test.add"));
            expectEquals(destination.getEffect(1).getDescriptor().id, juce::String("test.multiply"));
            expectEquals(destination.getEffect(2).getDescriptor().id, juce::String("gedit.gain"));
            expect(!destination.isBypassed(0) && destination.isBypassed(1) && !destination.isBypassed(2));
            expectWithinAbsoluteError(destination.getEffect(0).parameters().find("amount")->getValue(), 3.0f, 0.0f);
            expectWithinAbsoluteError(destination.getEffect(2).parameters().find("gain")->getValue(), -6.0f, 1.0e-6f);
            expectWithinAbsoluteError(destination.getEffect(2).getProcessSpec().sampleRate, sampleRate, 0.0);

            // (0 + 3), multiply bypassed, -6 dB
            expectWithinAbsoluteError(run(destination, 1).back(), 3.0f * std::pow(10.0f, -6.0f / 20.0f), 1.0e-5f);
        }

        beginTest("Unknown effects are left out with an error; a wrong tree changes nothing");
        {
            auto state = juce::ValueTree(EffectChain::stateType);
            for (const auto* id : {"test.add", "gedit.fromTheFuture", "test.multiply"})
            {
                juce::ValueTree slot("Slot", {{"bypassed", false}});
                slot.appendChild(juce::ValueTree(Effect::stateType, {{"type", id}, {"version", 1}}), nullptr);
                state.appendChild(slot, nullptr);
            }

            EffectChain chain;
            const auto result = chain.setState(state, testRegistry());
            expect(result.failed());
            expect(result.getErrorMessage().contains("gedit.fromTheFuture"));
            expectEquals(chain.size(), 2);

            expect(chain.setState(juce::ValueTree("Nope"), testRegistry()).failed());
            expectEquals(chain.size(), 2);
        }
    }
};

static EffectChainTests effectChainTests;

} // namespace gedit::dsp
