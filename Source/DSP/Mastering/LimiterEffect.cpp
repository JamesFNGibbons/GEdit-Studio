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

#include "DSP/Framework/EffectRegistry.h"
#include "DSP/Mastering/Dynamics.h"
#include "DSP/Mastering/MasteringParameters.h"
#include "DSP/Mastering/TruePeakDetector.h"
#include "DSP/Primitives/Gain.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gedit::dsp
{

namespace limiterdetail
{

/** Minimum of the last `window` values pushed, in O(1) amortised time (a monotonic queue in a fixed ring).
    Allocates only in allocate(). Audio thread. */
class SlidingMinimum
{
public:
    void allocate(int maximumWindow)
    {
        capacity = maximumWindow + 1;
        values.assign(static_cast<size_t>(capacity), 0.0);
        indices.assign(static_cast<size_t>(capacity), 0);
    }

    void reset(int newWindow) noexcept
    {
        window = std::clamp(newWindow, 1, capacity - 1);
        head = tail = count = 0;
        counter = 0;
    }

    /** Adds a value and returns the minimum of the window ending with it. */
    double push(double value) noexcept
    {
        while (count > 0 && values[slot(previous(tail))] >= value)
        {
            tail = previous(tail);
            --count;
        }
        values[slot(tail)] = value;
        indices[slot(tail)] = counter;
        tail = next(tail);
        ++count;

        while (indices[slot(head)] <= counter - window)
        {
            head = next(head);
            --count;
        }
        ++counter;
        return values[slot(head)];
    }

private:
    int next(int position) const noexcept { return position + 1 < capacity ? position + 1 : 0; }
    int previous(int position) const noexcept { return position > 0 ? position - 1 : capacity - 1; }
    static size_t slot(int position) noexcept { return static_cast<size_t>(position); }

    std::vector<double> values;
    std::vector<std::int64_t> indices;
    int capacity = 1, window = 1, head = 0, tail = 0, count = 0;
    std::int64_t counter = 0;
};

/** Running mean of the last `length` values. Allocates only in allocate(). Audio thread. */
class MovingAverage
{
public:
    void allocate(int maximumLength) { ring.assign(static_cast<size_t>(std::max(1, maximumLength)), 0.0); }

    void reset(int newLength, double value) noexcept
    {
        length = std::clamp(newLength, 1, static_cast<int>(ring.size()));
        std::fill(ring.begin(), ring.begin() + length, value);
        sum = value * static_cast<double>(length);
        position = 0;
    }

    double push(double value) noexcept
    {
        auto& oldest = ring[static_cast<size_t>(position)];
        sum += value - oldest;
        oldest = value;
        position = position + 1 < length ? position + 1 : 0;
        return sum / static_cast<double>(length);
    }

private:
    std::vector<double> ring;
    double sum = 0.0;
    int length = 1, position = 0;
};

} // namespace limiterdetail

namespace
{
constexpr double ceilingMarginDb = 0.02;
constexpr int alignmentSamples = (TruePeakDetector::delaySamples - 1) + LimiterEffect::holdMargin; // 12
constexpr double autoReleaseAverageMs = 1000.0;
constexpr double autoReleaseFastMs = 15.0;
constexpr double autoReleaseSlowMs = 300.0;
} // namespace

struct LimiterEffect::Channel
{
    TruePeakDetector detector;
    limiterdetail::SlidingMinimum hold;
    limiterdetail::MovingAverage firstAverage, secondAverage;
    double envelopeDb = 0.0;
    dynamics::AutoRelease releaseState;
};

LimiterEffect::LimiterEffect()
    : ceiling(parameters().add("ceiling", "Ceiling", juce::NormalisableRange<float>(-12.0f, 0.0f, 0.01f), -1.0f,
                               []
                               {
                                   auto options = mastering::decibelOptions();
                                   options.unit = "dBTP";
                                   options.valueToText = [](float db) { return juce::String(db, 2) + " dBTP"; };
                                   return options;
                               }())),
      gain(parameters().add("gain", "Gain", juce::NormalisableRange<float>(0.0f, 24.0f), 0.0f,
                            mastering::decibelOptions())),
      release(parameters().add("release", "Release", mastering::skewedRange(1.0f, 1000.0f, 100.0f), 100.0f,
                               mastering::millisecondOptions())),
      autoRelease(parameters().add("auto_release", "Auto Release", mastering::choiceRange(2), 1.0f,
                                   mastering::switchOptions())),
      lookahead(parameters().add("lookahead", "Lookahead", juce::NormalisableRange<float>(1.0f, maximumLookaheadMs),
                                 2.0f, mastering::millisecondOptions())),
      link(parameters().add("link", "Stereo Link", juce::NormalisableRange<float>(0.0f, 100.0f), 100.0f,
                            mastering::percentOptions(0.0)))
{
}

LimiterEffect::~LimiterEffect() = default;

const EffectDescriptor& LimiterEffect::descriptor()
{
    static const EffectDescriptor instance{"gedit.limiter", "Limiter", "Mastering", 1};
    return instance;
}

int LimiterEffect::lookaheadSamplesFor(double sampleRate) const noexcept
{
    const auto samples = static_cast<int>(std::lround(static_cast<double>(lookahead.getValue()) * 0.001 * sampleRate));
    return std::clamp(samples, 1, std::max(1, maximumLookaheadSamples));
}

//======================================================================================================================
void LimiterEffect::prepareEffect(const juce::dsp::ProcessSpec& spec)
{
    maximumLookaheadSamples =
        std::max(1, static_cast<int>(std::ceil(static_cast<double>(maximumLookaheadMs) * 0.001 * spec.sampleRate)));

    channels.clear();
    channels.resize(static_cast<size_t>(spec.numChannels));
    for (auto& channel : channels)
    {
        channel.hold.allocate(maximumLookaheadSamples + 2 * holdMargin);
        channel.firstAverage.allocate(maximumLookaheadSamples);
        channel.secondAverage.allocate(maximumLookaheadSamples);
    }
    requirements.assign(static_cast<size_t>(spec.numChannels), 0.0);
    delayLine.setSize(static_cast<int>(spec.numChannels), maximumLookaheadSamples + alignmentSamples + 1);
    averageCoefficient = dynamics::timeCoefficient(autoReleaseAverageMs, spec.sampleRate);
    resetEffect();
}

void LimiterEffect::resetEffect()
{
    if (getProcessSpec().sampleRate > 0.0)
        configure(lookaheadSamplesFor(getProcessSpec().sampleRate));
    gainReductionDb.store(0.0f, std::memory_order_relaxed);
}

void LimiterEffect::configure(int newLookaheadSamples) noexcept
{
    lookaheadSamples = newLookaheadSamples;

    // Two moving averages whose combined kernel spans exactly the lookahead (lengths a + b - 1 = lookahead).
    const auto firstLength = (newLookaheadSamples + 1) / 2;
    const auto secondLength = newLookaheadSamples + 1 - firstLength;
    for (auto& channel : channels)
    {
        channel.detector.reset();
        channel.hold.reset(newLookaheadSamples + 2 * holdMargin);
        channel.firstAverage.reset(firstLength, 0.0);
        channel.secondAverage.reset(secondLength, 0.0);
        channel.envelopeDb = 0.0;
        channel.releaseState.reset();
    }
    delayLine.clear();
    delayWritePosition = 0;
    latencySamples.store(newLookaheadSamples + alignmentSamples, std::memory_order_relaxed);
}

//======================================================================================================================
void LimiterEffect::process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    juce::ScopedNoDenormals noDenormals;

    auto& block = context.getOutputBlock();
    const auto numSamples = static_cast<int>(block.getNumSamples());
    const auto numChannels = std::min(block.getNumChannels(), channels.size());
    const auto delaySize = delayLine.getNumSamples();
    const auto rate = getProcessSpec().sampleRate;
    if (numChannels == 0 || delaySize == 0 || rate <= 0.0)
        return;

    const auto wantedLookahead = lookaheadSamplesFor(rate);
    if (wantedLookahead != lookaheadSamples)
        configure(wantedLookahead);
    const auto delay = lookaheadSamples + alignmentSamples;

    if (context.isBypassed)
    {
        ceiling.skip(numSamples);
        gain.skip(numSamples);
        gainReductionDb.store(0.0f, std::memory_order_relaxed);
        for (int i = 0; i < numSamples; ++i)
        {
            const auto readPosition = (delayWritePosition - delay + delaySize) % delaySize;
            for (size_t channel = 0; channel < numChannels; ++channel)
            {
                auto* data = block.getChannelPointer(channel);
                auto* line = delayLine.getWritePointer(static_cast<int>(channel));
                line[delayWritePosition] = data[i];
                data[i] = line[readPosition];
            }
            delayWritePosition = (delayWritePosition + 1) % delaySize;
        }
        return;
    }

    const auto releaseCoefficient = dynamics::timeCoefficient(static_cast<double>(release.getValue()), rate);
    const auto useAutoRelease = mastering::isOn(autoRelease);
    const auto linkAmount = static_cast<double>(link.getValue()) * 0.01;
    double deepest = 0.0;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto ceilingDb = static_cast<double>(ceiling.getNextValue());
        const auto targetDb = ceilingDb - ceilingMarginDb;
        const auto ceilingGain = static_cast<float>(dynamics::dbToAmplitude(ceilingDb));
        const auto inputGain = decibelsToGain(gain.getNextValue());

        // What each channel needs for the interval it has just finished measuring, written into the delay line.
        auto worst = 0.0;
        for (size_t channel = 0; channel < numChannels; ++channel)
        {
            auto& state = channels[channel];
            const auto x = block.getChannelPointer(channel)[i] * inputGain;
            delayLine.getWritePointer(static_cast<int>(channel))[delayWritePosition] = x;
            const auto peakDb = dynamics::amplitudeToDb(static_cast<double>(state.detector.process(x)));
            const auto requirement = std::min(0.0, targetDb - peakDb);
            requirements[channel] = requirement;
            worst = std::min(worst, requirement);
        }

        const auto readPosition = (delayWritePosition - delay + delaySize) % delaySize;
        for (size_t channel = 0; channel < numChannels; ++channel)
        {
            auto& state = channels[channel];
            const auto requirement = requirements[channel] + linkAmount * (worst - requirements[channel]);
            const auto held = state.hold.push(requirement);

            // Instant down, smooth up: the envelope never rises above what is held.
            if (held < state.envelopeDb)
            {
                state.envelopeDb = held;
            }
            else
            {
                const auto coefficient = useAutoRelease
                                             ? state.releaseState.next(state.envelopeDb, averageCoefficient,
                                                                       autoReleaseFastMs, autoReleaseSlowMs, rate)
                                             : releaseCoefficient;
                state.envelopeDb = held + (state.envelopeDb - held) * coefficient;
            }

            const auto smoothedDb = state.secondAverage.push(state.firstAverage.push(state.envelopeDb));
            deepest = std::max(deepest, -smoothedDb);

            const auto delayed = delayLine.getReadPointer(static_cast<int>(channel))[readPosition];
            const auto limited = static_cast<float>(static_cast<double>(delayed) * dynamics::dbToAmplitude(smoothedDb));
            block.getChannelPointer(channel)[i] = std::clamp(limited, -ceilingGain, ceilingGain);
        }
        delayWritePosition = (delayWritePosition + 1) % delaySize;
    }

    gainReductionDb.store(static_cast<float>(deepest), std::memory_order_relaxed);
}

GEDIT_REGISTER_EFFECT(LimiterEffect);

} // namespace gedit::dsp
