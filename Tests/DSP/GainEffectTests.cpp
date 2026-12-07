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

#include "DSP/Effects/Utility/GainEffect.h"

#include "DSP/Framework/EffectChain.h"
#include "DSP/Primitives/Gain.h"

#include <cmath>
#include <cstring>

namespace gedit::dsp::effects
{

namespace
{
constexpr double sampleRate = 48000.0;
constexpr int blockSize = 256;

void process(Effect& effect, juce::AudioBuffer<float>& buffer)
{
    for (int start = 0; start < buffer.getNumSamples(); start += blockSize)
    {
        const auto length = std::min(blockSize, buffer.getNumSamples() - start);
        auto block =
            juce::dsp::AudioBlock<float>(buffer).getSubBlock(static_cast<size_t>(start), static_cast<size_t>(length));
        effect.process(juce::dsp::ProcessContextReplacing<float>(block));
    }
}

juce::AudioBuffer<float> noise(int numChannels, int numSamples)
{
    juce::Random random(1234);
    juce::AudioBuffer<float> buffer(numChannels, numSamples);
    for (int channel = 0; channel < numChannels; ++channel)
        for (int i = 0; i < numSamples; ++i)
            buffer.setSample(channel, i, random.nextFloat() * 2.0f - 1.0f);
    return buffer;
}

juce::AudioBuffer<float> constant(int numChannels, int numSamples, float value)
{
    juce::AudioBuffer<float> buffer(numChannels, numSamples);
    for (int channel = 0; channel < numChannels; ++channel)
        juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), value, numSamples);
    return buffer;
}

bool identical(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
        return false;
    for (int channel = 0; channel < a.getNumChannels(); ++channel)
        if (std::memcmp(a.getReadPointer(channel), b.getReadPointer(channel),
                        sizeof(float) * static_cast<size_t>(a.getNumSamples())) != 0)
            return false;
    return true;
}

float largestStep(const juce::AudioBuffer<float>& buffer, int channel)
{
    float largest = 0.0f;
    for (int i = 1; i < buffer.getNumSamples(); ++i)
        largest = std::max(largest, std::abs(buffer.getSample(channel, i) - buffer.getSample(channel, i - 1)));
    return largest;
}
} // namespace

class GainEffectTests : public juce::UnitTest
{
public:
    GainEffectTests() : juce::UnitTest("GainEffect", "GEdit") {}

    void runTest() override
    {
        beginTest("Descriptor and parameters");
        {
            GainEffect effect;
            expectEquals(effect.getDescriptor().id, juce::String("gedit.gain"));
            expectEquals(effect.getDescriptor().category, juce::String("Utility"));
            expectEquals(effect.getDescriptor().version, 1);
            expectEquals(effect.parameters().size(), 2);
            expect(effect.parameters().find("gain") != nullptr && effect.parameters().find("pan") != nullptr);
            expectEquals(effect.parameters().find("gain")->toText(-60.0f), juce::String("-inf dB"));
            expectEquals(effect.parameters().find("gain")->toText(-6.0f), juce::String("-6.0 dB"));

            auto& pan = *effect.parameters().find("pan");
            expectEquals(pan.toText(0.0f), juce::String("C"));
            expectEquals(pan.toText(-0.5f), juce::String("50L"));
            expectEquals(pan.toText(1.0f), juce::String("100R"));
            expectWithinAbsoluteError(pan.fromText("25L"), -0.25f, 1.0e-6f);
            expectWithinAbsoluteError(pan.fromText("r"), 1.0f, 0.0f);
            expectWithinAbsoluteError(pan.fromText("C"), 0.0f, 0.0f);
        }

        beginTest("Silence in, silence out");
        {
            GainEffect effect;
            effect.parameters().find("gain")->setValue(24.0f);
            effect.prepare({sampleRate, blockSize, 2});
            effect.parameters().find("pan")->setValue(-0.7f);
            auto buffer = constant(2, 4096, 0.0f);
            process(effect, buffer);
            expectWithinAbsoluteError(buffer.getMagnitude(0, buffer.getNumSamples()), 0.0f, 0.0f);
        }

        beginTest("0 dB at centre is a bit-exact passthrough once settled");
        {
            GainEffect effect;
            effect.prepare({sampleRate, blockSize, 2});
            effect.parameters().find("gain")->setValue(-12.0f);
            auto settle = constant(2, 8192, 1.0f);
            process(effect, settle); // ramp down
            effect.parameters().find("gain")->setValue(0.0f);
            process(effect, settle); // and back up

            const auto input = noise(2, 4096);
            auto output = input;
            process(effect, output);
            expect(identical(input, output));

            auto mono = noise(1, 1000);
            const auto monoInput = mono;
            process(effect, mono);
            expect(identical(monoInput, mono));
        }

        beginTest("-6 dB scales by about 0.501");
        {
            GainEffect effect;
            effect.parameters().find("gain")->setValue(-6.0f);
            effect.prepare({sampleRate, blockSize, 2});
            auto buffer = constant(2, 1024, 1.0f);
            process(effect, buffer);
            expectWithinAbsoluteError(buffer.getSample(0, 0), 0.501187f, 1.0e-5f);
            expectWithinAbsoluteError(buffer.getSample(1, 1023), 0.501187f, 1.0e-5f);
        }

        beginTest("The bottom of the gain range is silence");
        {
            GainEffect effect;
            effect.parameters().find("gain")->setValue(GainEffect::minimumGainDb);
            effect.prepare({sampleRate, blockSize, 1});
            auto buffer = noise(1, 512);
            process(effect, buffer);
            expectWithinAbsoluteError(buffer.getMagnitude(0, 512), 0.0f, 0.0f);
        }

        beginTest("Gain changes ramp without zipper steps");
        {
            GainEffect effect;
            effect.prepare({sampleRate, blockSize, 1});
            auto& gain = *effect.parameters().find("gain");

            auto buffer = constant(1, 8192, 1.0f);
            gain.setValue(-24.0f);
            process(effect, buffer);
            expect(buffer.getSample(0, 0) > 0.99f, "the change must not jump");
            expect(largestStep(buffer, 0) < 0.002f, "steps must stay small: " + juce::String(largestStep(buffer, 0)));
            expectWithinAbsoluteError(buffer.getSample(0, 8191), decibelsToGain(-24.0f), 1.0e-6f);

            // A ramp interrupted mid-block keeps going from where it was.
            buffer = constant(1, 8192, 1.0f);
            gain.setValue(0.0f);
            process(effect, buffer);
            expect(largestStep(buffer, 0) < 0.002f);
            expectWithinAbsoluteError(buffer.getSample(0, 8191), 1.0f, 0.0f);
        }

        beginTest("Pan changes ramp without zipper steps");
        {
            GainEffect effect;
            effect.prepare({sampleRate, blockSize, 2});
            auto buffer = constant(2, 8192, 1.0f);
            effect.parameters().find("pan")->setValue(1.0f);
            process(effect, buffer);
            expect(largestStep(buffer, 0) < 0.002f);
            expectWithinAbsoluteError(buffer.getSample(0, 8191), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError(buffer.getSample(1, 8191), 1.0f, 0.0f);
        }

        beginTest("Hard left silences the right channel; mono ignores pan");
        {
            GainEffect effect;
            effect.parameters().find("pan")->setValue(-1.0f);
            effect.prepare({sampleRate, blockSize, 2});
            const auto input = noise(2, 1024);
            auto output = input;
            process(effect, output);
            expectWithinAbsoluteError(output.getMagnitude(1, 0, 1024), 0.0f, 1.0e-6f);
            for (int i = 0; i < 1024; ++i)
                expectWithinAbsoluteError(output.getSample(0, i), input.getSample(0, i), 0.0f);

            auto mono = noise(1, 512);
            const auto monoInput = mono;
            process(effect, mono);
            expect(identical(monoInput, mono));
        }

        beginTest("Bypass leaves audio untouched");
        {
            EffectChain chain;
            chain.add(std::make_unique<GainEffect>()).parameters().find("gain")->setValue(-20.0f);
            chain.setBypassed(0, true);
            chain.prepare({sampleRate, blockSize, 2});
            const auto input = noise(2, blockSize);
            auto output = input;
            juce::dsp::AudioBlock<float> block(output);
            chain.process(juce::dsp::ProcessContextReplacing<float>(block));
            expect(identical(input, output));

            GainEffect effect;
            effect.parameters().find("gain")->setValue(-20.0f);
            effect.prepare({sampleRate, blockSize, 2});
            output = input;
            juce::dsp::AudioBlock<float> effectBlock(output);
            juce::dsp::ProcessContextReplacing<float> context(effectBlock);
            context.isBypassed = true;
            effect.process(context);
            expect(identical(input, output));
        }

        beginTest("State round-trip");
        {
            GainEffect source;
            source.parameters().find("gain")->setValue(-3.5f);
            source.parameters().find("pan")->setValue(0.25f);
            const auto state = juce::ValueTree::fromXml(source.getState().toXmlString());

            GainEffect destination;
            expect(destination.setState(state).wasOk());
            expectWithinAbsoluteError(destination.parameters().find("gain")->getValue(), -3.5f, 1.0e-6f);
            expectWithinAbsoluteError(destination.parameters().find("pan")->getValue(), 0.25f, 1.0e-6f);
        }
    }
};

static GainEffectTests gainEffectTests;

} // namespace gedit::dsp::effects
