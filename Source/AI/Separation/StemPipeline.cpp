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

#include "AI/Separation/StemPipeline.h"

#include "Core/Jobs/Job.h"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <utility>

namespace gedit::ai
{

namespace
{
/** The three test-time augmentation passes, in the order they run. */
enum class Pass
{
    original, // the mix as it is
    inverted, // polarity inverted; the output is inverted back
    swapped   // left and right swapped; the output is swapped back
};

bool contains(const std::vector<Stem>& stems, Stem stem)
{
    return std::find(stems.begin(), stems.end(), stem) != stems.end();
}

size_t indexOf(const std::vector<Stem>& stems, Stem stem)
{
    return static_cast<size_t>(std::find(stems.begin(), stems.end(), stem) - stems.begin());
}

/** Adds mix - sum(stems[set]) to stems[target] (which is one of the set), so the set sums to the mix. The
    sum is taken in double so the residual is exact to float rounding. */
void addResidual(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                 const std::vector<size_t>& set, size_t target)
{
    const int numSamples = mix.getNumSamples();
    std::vector<const float*> sources(set.size());
    for (int channel = 0; channel < mix.getNumChannels(); ++channel)
    {
        for (size_t k = 0; k < set.size(); ++k)
            sources[k] = stems[set[k]].getReadPointer(channel);
        const float* mixSamples = mix.getReadPointer(channel);
        float* targetSamples = stems[target].getWritePointer(channel);

        for (int i = 0; i < numSamples; ++i)
        {
            double sum = 0.0;
            for (const float* source : sources)
                sum += static_cast<double>(source[i]);
            const double residual = static_cast<double>(mixSamples[i]) - sum;
            targetSamples[i] = static_cast<float>(static_cast<double>(targetSamples[i]) + residual);
        }
    }
}
} // namespace

float StemPipeline::Member::getWeight(Stem stem) const
{
    for (const auto& [weightedStem, weight] : weights)
        if (weightedStem == stem)
            return weight;
    return 1.0f;
}

StemPipeline::StemPipeline(std::vector<Member> pipelineMembers, std::vector<Stem> wantedStems,
                           juce::String pipelineModelId)
    : members(std::move(pipelineMembers)),
      modelId(std::move(pipelineModelId))
{
    for (const auto stem : wantedStems)
        if (!contains(outputs, stem))
            outputs.push_back(stem);

    if (outputs.empty())
        for (const auto& member : members)
            if (member.separator != nullptr)
                for (const auto stem : member.separator->getStems())
                    if (!contains(outputs, stem))
                        outputs.push_back(stem);

    if (modelId.isEmpty())
    {
        juce::StringArray parts;
        for (const auto& member : members)
        {
            if (member.separator == nullptr)
                continue;
            auto part = member.separator->getModelId();
            if (member.testTimeAugmentation)
                part << "+tta";
            for (const auto& [stem, weight] : member.weights)
                part << ":" << getStemName(stem).toLowerCase() << "=" << juce::String(weight);
            parts.add(part);
        }
        modelId = "pipeline[" + parts.joinIntoString(",") + "]";
    }
}

double StemPipeline::getSampleRate() const
{
    for (const auto& member : members)
        if (member.separator != nullptr)
            return member.separator->getSampleRate();
    return 44100.0;
}

juce::String StemPipeline::getProviderDescription() const
{
    for (const auto& member : members)
        if (member.separator != nullptr)
            return member.separator->getProviderDescription();
    return "None";
}

int StemPipeline::getNumPasses() const
{
    int passes = 0;
    for (const auto& member : members)
        if (member.separator != nullptr)
            passes += member.testTimeAugmentation ? 3 : 1;
    return passes;
}

bool StemPipeline::isProduced(Stem stem) const
{
    for (const auto& member : members)
        if (member.separator != nullptr && member.getWeight(stem) > 0.0f &&
            contains(member.separator->getStems(), stem))
            return true;
    return false;
}

juce::Result StemPipeline::separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                                    const std::atomic<bool>* cancel, const Progress& progress)
{
    const auto isCancelled = [cancel] { return cancel != nullptr && cancel->load(); };
    stems.clear();

    // Check everything before any work.
    if (members.empty())
        return juce::Result::fail("The stem pipeline has no models.");
    const double rate = getSampleRate();
    for (const auto& member : members)
    {
        if (member.separator == nullptr)
            return juce::Result::fail("The stem pipeline has an empty model slot.");
        if (!juce::approximatelyEqual(member.separator->getSampleRate(), rate))
            return juce::Result::fail("The stem pipeline's models run at different sample rates.");
    }
    if (mix.getNumChannels() != 2)
        return juce::Result::fail("Stem separation needs a two-channel mix.");

    // The stems the members' passes are accumulated into: every wanted stem a member produces, plus
    // the vocals when the instrumental is derived from them.
    std::vector<Stem> accumulated;
    bool deriveInstrumental = false;
    for (const auto stem : outputs)
    {
        if (isProduced(stem))
            accumulated.push_back(stem);
        else if (stem == Stem::instrumental && isProduced(Stem::vocals))
            deriveInstrumental = true;
        else
            return juce::Result::fail("The stem pipeline can't separate " + getStemName(stem) + ".");
    }
    if (deriveInstrumental && !contains(accumulated, Stem::vocals))
        accumulated.push_back(Stem::vocals);

    const int numSamples = mix.getNumSamples();
    std::vector<juce::AudioBuffer<float>> sums(accumulated.size());
    for (auto& sum : sums)
    {
        sum.setSize(2, numSamples);
        sum.clear();
    }
    std::vector<double> totalWeights(accumulated.size(), 0.0);

    // Pass by pass, straight into `sums`. `transformed` is the one temporary copy of the mix.
    const int numPasses = getNumPasses();
    int passIndex = 0;
    juce::AudioBuffer<float> transformed;
    std::vector<juce::AudioBuffer<float>> passStems;

    for (const auto& member : members)
    {
        const auto produced = member.separator->getStems();
        const int memberPasses = member.testTimeAugmentation ? 3 : 1;

        for (int p = 0; p < memberPasses; ++p)
        {
            if (isCancelled())
                return core::Job::cancelledResult();

            const auto pass = static_cast<Pass>(p);
            const juce::AudioBuffer<float>* input = &mix;
            if (pass != Pass::original)
            {
                transformed.setSize(2, numSamples, false, false, true);
                for (int channel = 0; channel < 2; ++channel)
                {
                    if (pass == Pass::inverted)
                        juce::FloatVectorOperations::negate(transformed.getWritePointer(channel),
                                                            mix.getReadPointer(channel), numSamples);
                    else
                        juce::FloatVectorOperations::copy(transformed.getWritePointer(channel),
                                                          mix.getReadPointer(1 - channel), numSamples);
                }
                input = &transformed;
            }

            const int firstPass = passIndex;
            Progress passProgress;
            if (progress)
                passProgress = [&progress, firstPass, numPasses](double proportion)
                {
                    progress((static_cast<double>(firstPass) + juce::jlimit(0.0, 1.0, proportion)) /
                             static_cast<double>(numPasses));
                };

            passStems.clear();
            if (const auto ran = member.separator->separate(*input, passStems, cancel, passProgress); ran.failed())
                return isCancelled() ? core::Job::cancelledResult() : ran;
            if (passStems.size() != produced.size())
                return juce::Result::fail("A separation model returned the wrong number of stems.");

            const double passShare = 1.0 / static_cast<double>(memberPasses);
            for (size_t s = 0; s < produced.size(); ++s)
            {
                const auto stem = produced[s];
                const float weight = member.getWeight(stem);
                if (weight <= 0.0f || !contains(accumulated, stem))
                    continue;

                const auto& out = passStems[s];
                if (out.getNumChannels() != 2 || out.getNumSamples() != numSamples)
                    return juce::Result::fail("A separation model returned a stem of the wrong length.");

                const auto index = indexOf(accumulated, stem);
                const auto gain =
                    static_cast<float>(static_cast<double>(weight) * passShare * (pass == Pass::inverted ? -1.0 : 1.0));
                for (int channel = 0; channel < 2; ++channel)
                {
                    const int from = pass == Pass::swapped ? 1 - channel : channel;
                    juce::FloatVectorOperations::addWithMultiply(sums[index].getWritePointer(channel),
                                                                 out.getReadPointer(from), gain, numSamples);
                }
                totalWeights[index] += static_cast<double>(weight) * passShare;
            }

            ++passIndex;
        }
    }
    passStems.clear();
    transformed.setSize(0, 0);

    if (isCancelled())
        return core::Job::cancelledResult();

    // Weighted average.
    for (size_t i = 0; i < sums.size(); ++i)
        if (totalWeights[i] > 0.0 && !juce::approximatelyEqual(totalWeights[i], 1.0))
            sums[i].applyGain(static_cast<float>(1.0 / totalWeights[i]));

    // Derived instrumental: mix - vocals.
    juce::AudioBuffer<float> derived;
    if (deriveInstrumental)
    {
        const auto& vocals = sums[indexOf(accumulated, Stem::vocals)];
        derived.setSize(2, numSamples);
        for (int channel = 0; channel < 2; ++channel)
            juce::FloatVectorOperations::subtract(derived.getWritePointer(channel), mix.getReadPointer(channel),
                                                  vocals.getReadPointer(channel), numSamples);
    }

    stems.resize(outputs.size());
    for (size_t o = 0; o < outputs.size(); ++o)
        stems[o] = outputs[o] == Stem::instrumental && deriveInstrumental
                       ? std::move(derived)
                       : std::move(sums[indexOf(accumulated, outputs[o])]);

    // Null sum over each full set the outputs hold.
    if (contains(outputs, Stem::vocals) && contains(outputs, Stem::instrumental))
        addResidual(mix, stems, {indexOf(outputs, Stem::vocals), indexOf(outputs, Stem::instrumental)},
                    indexOf(outputs, Stem::instrumental));

    if (contains(outputs, Stem::vocals) && contains(outputs, Stem::drums) && contains(outputs, Stem::bass) &&
        contains(outputs, Stem::other))
    {
        std::vector<size_t> set;
        for (const auto stem : {Stem::vocals, Stem::drums, Stem::bass, Stem::guitar, Stem::piano, Stem::other})
            if (contains(outputs, stem))
                set.push_back(indexOf(outputs, stem));
        addResidual(mix, stems, set, indexOf(outputs, Stem::other));
    }

    if (progress)
        progress(1.0);
    return juce::Result::ok();
}

} // namespace gedit::ai
