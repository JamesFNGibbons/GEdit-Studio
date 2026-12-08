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

#include "DSP/Mastering/ParametricEqEffect.h"

#include "DSP/Framework/EffectRegistry.h"
#include "DSP/Mastering/MasteringParameters.h"
#include "DSP/Primitives/Gain.h"

#include <algorithm>
#include <cmath>

namespace gedit::dsp
{

namespace
{
constexpr double fallbackSampleRate = 48000.0;
constexpr double butterworthQ = 0.70710678118654752;

/** Q of each section of a Butterworth cascade of order 2, 4 and 8, lowest Q first (1 / (2 cos((2k - 1) pi / 2N))). */
constexpr std::array<std::array<double, 4>, 3> butterworthQs{{
    {{butterworthQ, 0.0, 0.0, 0.0}},
    {{0.54119610014619698, 1.3065629648763766, 0.0, 0.0}},
    {{0.50979557910415917, 0.60134488693504528, 0.89997622313641570, 2.5629154477415055}},
}};

constexpr std::array<float, ParametricEqEffect::numBands> defaultFrequencies{30.0f,   100.0f,  250.0f,  600.0f,
                                                                             1500.0f, 3500.0f, 8000.0f, 18000.0f};

ParametricEqEffect::BandType defaultType(int band) noexcept
{
    using Type = ParametricEqEffect::BandType;
    switch (band)
    {
        case 0: return Type::lowCut;
        case 1: return Type::lowShelf;
        case 6: return Type::highShelf;
        case 7: return Type::highCut;
        default: return Type::bell;
    }
}

juce::String bandName(int band) { return "Band " + juce::String(band + 1) + " "; }
} // namespace

juce::String ParametricEqEffect::bandParameterId(int band, const juce::String& name)
{
    return "band" + juce::String(band + 1) + "_" + name;
}

ParametricEqEffect::ParametricEqEffect()
    : bands(
          [this]
          {
              std::vector<BandParameters> list;
              list.reserve(numBands);
              auto& set = parameters();
              for (int band = 0; band < numBands; ++band)
              {
                  const auto name = bandName(band);
                  auto& enabledParameter = set.add(bandParameterId(band, "enabled"), name + "On",
                                                   mastering::choiceRange(2), 0.0f, mastering::switchOptions());
                  auto& typeParameter = set.add(
                      bandParameterId(band, "type"), name + "Type", mastering::choiceRange(6),
                      static_cast<float>(defaultType(band)),
                      mastering::choiceOptions({"Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch"}));
                  auto& frequencyParameter =
                      set.add(bandParameterId(band, "freq"), name + "Frequency",
                              mastering::skewedRange(10.0f, 22000.0f, 1000.0f),
                              defaultFrequencies[static_cast<size_t>(band)], mastering::frequencyOptions());
                  auto& gainParameter =
                      set.add(bandParameterId(band, "gain"), name + "Gain",
                              juce::NormalisableRange<float>(-30.0f, 30.0f), 0.0f, mastering::decibelOptions());
                  ParameterOptions qOptions;
                  qOptions.smoothing = ParameterSmoothing::multiplicative;
                  qOptions.valueToText = [](float q) { return juce::String(q, 2); };
                  auto& qParameter =
                      set.add(bandParameterId(band, "q"), name + "Q", mastering::skewedRange(0.1f, 18.0f, 1.0f),
                              static_cast<float>(butterworthQ), qOptions);
                  auto& slopeParameter =
                      set.add(bandParameterId(band, "slope"), name + "Slope", mastering::choiceRange(3), 1.0f,
                              mastering::choiceOptions({"12 dB/oct", "24 dB/oct", "48 dB/oct"}));
                  auto& modeParameter =
                      set.add(bandParameterId(band, "mode"), name + "Stereo Mode", mastering::choiceRange(3), 0.0f,
                              mastering::choiceOptions({"Stereo", "Mid", "Side"}));
                  list.push_back({enabledParameter, typeParameter, frequencyParameter, gainParameter, qParameter,
                                  slopeParameter, modeParameter});
              }
              return list;
          }()),
      output(parameters().add("output", "Output", juce::NormalisableRange<float>(-24.0f, 24.0f), 0.0f,
                              mastering::decibelOptions()))
{
}

const EffectDescriptor& ParametricEqEffect::descriptor()
{
    static const EffectDescriptor instance{"gedit.eq", "EQ", "Mastering", 1};
    return instance;
}

//======================================================================================================================
std::array<BiquadCoefficients, ParametricEqEffect::maxStages>
ParametricEqEffect::designBand(double sampleRate, BandType type, double frequency, double gainDb, double q,
                               int slopeIndex, bool enabled) noexcept
{
    std::array<BiquadCoefficients, maxStages> stages;
    stages.fill(BiquadCoefficients::identity());
    if (!enabled)
        return stages;

    switch (type)
    {
        case BandType::bell: stages[0] = BiquadCoefficients::bell(sampleRate, frequency, q, gainDb); break;
        case BandType::lowShelf: stages[0] = BiquadCoefficients::lowShelf(sampleRate, frequency, q, gainDb); break;
        case BandType::highShelf: stages[0] = BiquadCoefficients::highShelf(sampleRate, frequency, q, gainDb); break;
        case BandType::notch: stages[0] = BiquadCoefficients::notch(sampleRate, frequency, q); break;
        case BandType::lowCut:
        case BandType::highCut:
        {
            const auto slope = std::clamp(slopeIndex, 0, 2);
            const auto numSections = 1 << slope; // 1, 2 or 4 sections: 12, 24 or 48 dB/oct
            const auto& qs = butterworthQs[static_cast<size_t>(slope)];
            for (int section = 0; section < numSections; ++section)
            {
                // The user's Q scales the most resonant section, so 0.707 gives a flat Butterworth at every slope.
                auto sectionQ = qs[static_cast<size_t>(section)];
                if (section == numSections - 1)
                    sectionQ *= q / butterworthQ;
                stages[static_cast<size_t>(section)] =
                    type == BandType::lowCut ? BiquadCoefficients::highPass(sampleRate, frequency, sectionQ)
                                             : BiquadCoefficients::lowPass(sampleRate, frequency, sectionQ);
            }
            break;
        }
    }
    return stages;
}

std::array<BiquadCoefficients, ParametricEqEffect::maxStages>
ParametricEqEffect::designFromTargets(const BandParameters& band, double sampleRate) const noexcept
{
    return designBand(sampleRate, static_cast<BandType>(std::clamp(mastering::choiceIndex(band.type), 0, 5)),
                      band.frequency.getValue(), band.gain.getValue(), band.q.getValue(),
                      mastering::choiceIndex(band.slope), mastering::isOn(band.enabled));
}

float ParametricEqEffect::getBandResponseDb(int band, double frequency) const noexcept
{
    if (band < 0 || band >= numBands)
        return 0.0f;
    const auto rate = getProcessSpec().sampleRate > 0.0 ? getProcessSpec().sampleRate : fallbackSampleRate;
    double magnitude = 1.0;
    for (const auto& stage : designFromTargets(bands[static_cast<size_t>(band)], rate))
        magnitude *= stage.magnitudeAt(frequency, rate);
    return static_cast<float>(20.0 * std::log10(std::max(magnitude, 1.0e-10)));
}

float ParametricEqEffect::getResponseDb(double frequency) const noexcept
{
    auto total = output.getValue();
    for (int band = 0; band < numBands; ++band)
        total += getBandResponseDb(band, frequency);
    return total;
}

//======================================================================================================================
void ParametricEqEffect::prepareEffect(const juce::dsp::ProcessSpec& spec)
{
    const auto numChannels = static_cast<size_t>(spec.numChannels);
    for (auto& state : states)
        state.channels.assign(numChannels, {});
    frame.assign(numChannels, 0.0);
    snapBands();
}

void ParametricEqEffect::resetEffect() { snapBands(); }

void ParametricEqEffect::snapBands() noexcept
{
    const auto rate = getProcessSpec().sampleRate > 0.0 ? getProcessSpec().sampleRate : fallbackSampleRate;
    for (size_t band = 0; band < states.size(); ++band)
    {
        auto& state = states[band];
        const auto& bandParameters = bands[band];
        state.enabled = mastering::isOn(bandParameters.enabled);
        state.type = mastering::choiceIndex(bandParameters.type);
        state.slope = mastering::choiceIndex(bandParameters.slope);
        state.mode = mastering::choiceIndex(bandParameters.mode);
        state.to = designBand(rate, static_cast<BandType>(std::clamp(state.type, 0, 5)),
                              bandParameters.frequency.getCurrentValue(), bandParameters.gain.getCurrentValue(),
                              bandParameters.q.getCurrentValue(), state.slope, state.enabled);
        state.from = state.to;
        state.moving = false;
        state.activeStages = countActiveStages(state);
        for (auto& channel : state.channels)
            for (auto& section : channel)
                section.reset();
    }
    samplesUntilUpdate = 0;
    chunkPosition = 0;
}

int ParametricEqEffect::countActiveStages(const BandState& state) noexcept
{
    // Stages are filled from the front, so the count is one past the last stage that isn't identity at either end.
    const auto identity = BiquadCoefficients::identity();
    for (int stage = maxStages; stage > 0; --stage)
    {
        const auto index = static_cast<size_t>(stage - 1);
        if (!state.from[index].isSameAs(identity) || !state.to[index].isSameAs(identity))
            return stage;
    }
    return 0;
}

void ParametricEqEffect::updateCoefficients() noexcept
{
    const auto rate = getProcessSpec().sampleRate;
    for (size_t band = 0; band < states.size(); ++band)
    {
        auto& state = states[band];
        const auto& bandParameters = bands[band];

        const auto enabled = mastering::isOn(bandParameters.enabled);
        const auto type = mastering::choiceIndex(bandParameters.type);
        const auto slope = mastering::choiceIndex(bandParameters.slope);
        const auto mode = mastering::choiceIndex(bandParameters.mode);

        bandParameters.frequency.updateTarget();
        bandParameters.gain.updateTarget();
        bandParameters.q.updateTarget();
        const auto smoothing = bandParameters.frequency.isSmoothing() || bandParameters.gain.isSmoothing() ||
                               bandParameters.q.isSmoothing();

        if (mode != state.mode)
        {
            // The filter memory belongs to a different signal now (L/R vs M or S).
            state.mode = mode;
            for (auto& channel : state.channels)
                for (auto& section : channel)
                    section.reset();
        }

        if (smoothing || enabled != state.enabled || type != state.type || slope != state.slope)
        {
            // Values for the end of this chunk; the coefficients glide there from where the last chunk ended.
            const auto frequency = bandParameters.frequency.skip(chunkSize);
            const auto gain = bandParameters.gain.skip(chunkSize);
            const auto q = bandParameters.q.skip(chunkSize);
            state.enabled = enabled;
            state.type = type;
            state.slope = slope;
            state.from = state.to;
            state.to =
                designBand(rate, static_cast<BandType>(std::clamp(type, 0, 5)), frequency, gain, q, slope, enabled);
            state.moving = true;
        }
        else if (state.moving)
        {
            state.from = state.to;
            state.moving = false;
        }

        const auto wasActive = state.activeStages > 0;
        state.activeStages = countActiveStages(state);
        if (wasActive && state.activeStages == 0)
            for (auto& channel : state.channels)
                for (auto& section : channel)
                    section.reset();
    }
}

//======================================================================================================================
void ParametricEqEffect::process(const juce::dsp::ProcessContextReplacing<float>& context) noexcept
{
    juce::ScopedNoDenormals noDenormals;

    auto& block = context.getOutputBlock();
    const auto numSamples = static_cast<int>(block.getNumSamples());
    const auto numChannels = std::min(block.getNumChannels(), frame.size());

    if (context.isBypassed || numChannels == 0)
    {
        for (const auto& band : bands)
        {
            band.frequency.skip(numSamples);
            band.gain.skip(numSamples);
            band.q.skip(numSamples);
        }
        output.skip(numSamples);
        return;
    }

    int done = 0;
    while (done < numSamples)
    {
        if (samplesUntilUpdate <= 0)
        {
            updateCoefficients();
            samplesUntilUpdate = chunkSize;
            chunkPosition = 0;
        }
        const auto length = std::min(samplesUntilUpdate, numSamples - done);
        processRun(block, static_cast<size_t>(done), length, numChannels);
        done += length;
        samplesUntilUpdate -= length;
        chunkPosition += length;
    }
}

void ParametricEqEffect::processRun(juce::dsp::AudioBlock<float>& block, size_t start, int length,
                                    size_t numChannels) noexcept
{
    const auto stereo = numChannels >= 2;
    std::array<BiquadCoefficients, maxStages> current;

    output.updateTarget();
    const auto outputSmoothing = output.isSmoothing();
    const auto steadyOutputGain = static_cast<double>(decibelsToGain(output.getCurrentValue()));

    for (int i = 0; i < length; ++i)
    {
        const auto index = start + static_cast<size_t>(i);
        for (size_t channel = 0; channel < numChannels; ++channel)
            frame[channel] = static_cast<double>(block.getChannelPointer(channel)[index]);

        const auto t = static_cast<double>(chunkPosition + i + 1) / static_cast<double>(chunkSize);

        for (auto& state : states)
        {
            if (state.activeStages == 0)
                continue;

            const auto numStages = static_cast<size_t>(state.activeStages);
            for (size_t stage = 0; stage < numStages; ++stage)
                current[stage] = state.moving ? BiquadCoefficients::interpolate(state.from[stage], state.to[stage], t)
                                              : state.to[stage];

            const auto filter = [&](double x, size_t channel) noexcept
            {
                auto& sections = state.channels[channel];
                for (size_t stage = 0; stage < numStages; ++stage)
                    x = sections[stage].process(current[stage], x);
                return x;
            };

            switch (static_cast<StereoMode>(state.mode))
            {
                case StereoMode::mid:
                    if (stereo)
                    {
                        const auto mid = filter((frame[0] + frame[1]) * 0.5, 0);
                        const auto side = (frame[0] - frame[1]) * 0.5;
                        frame[0] = mid + side;
                        frame[1] = mid - side;
                    }
                    else
                    {
                        frame[0] = filter(frame[0], 0);
                    }
                    break;

                case StereoMode::side:
                    if (stereo)
                    {
                        const auto mid = (frame[0] + frame[1]) * 0.5;
                        const auto side = filter((frame[0] - frame[1]) * 0.5, 0);
                        frame[0] = mid + side;
                        frame[1] = mid - side;
                    }
                    break;

                case StereoMode::stereo:
                default:
                    for (size_t channel = 0; channel < numChannels; ++channel)
                        frame[channel] = filter(frame[channel], channel);
                    break;
            }
        }

        const auto gain =
            outputSmoothing ? static_cast<double>(decibelsToGain(output.getNextValue())) : steadyOutputGain;
        for (size_t channel = 0; channel < numChannels; ++channel)
            block.getChannelPointer(channel)[index] = static_cast<float>(frame[channel] * gain);
    }
}

GEDIT_REGISTER_EFFECT(ParametricEqEffect);

} // namespace gedit::dsp
