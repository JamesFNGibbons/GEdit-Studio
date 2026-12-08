/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

/** Adds mix - sum(stems[set]) to stems[target] (which is one of the set), so the set sums to the mix, over
    `numSamples` samples: samples [0, numSamples) of the stems against [mixStart, mixStart + numSamples) of
    the mix. The sum is taken in double so the residual is exact to float rounding. */
void addResidual(const juce::AudioBuffer<float>& mix, int mixStart, std::vector<juce::AudioBuffer<float>>& stems,
                 const std::vector<size_t>& set, size_t target, int numSamples)
{
    std::vector<const float*> sources(set.size());
    for (int channel = 0; channel < mix.getNumChannels(); ++channel)
    {
        for (size_t k = 0; k < set.size(); ++k)
            sources[k] = stems[set[k]].getReadPointer(channel);
        const float* mixSamples = mix.getReadPointer(channel) + mixStart;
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

juce::String StemPipeline::Member::getModelId() const
{
    return separator != nullptr ? separator->getModelId() : modelId;
}

double StemPipeline::Member::getSampleRate() const
{
    return separator != nullptr ? separator->getSampleRate() : sampleRate;
}

std::vector<Stem> StemPipeline::Member::getStems() const
{
    return separator != nullptr ? separator->getStems() : stems;
}

juce::String StemPipeline::Member::getProviderDescription() const
{
    return separator != nullptr ? separator->getProviderDescription() : providerDescription;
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
            if (!member.isEmpty())
                for (const auto stem : member.getStems())
                    if (!contains(outputs, stem))
                        outputs.push_back(stem);

    if (modelId.isEmpty())
    {
        juce::StringArray parts;
        for (const auto& member : members)
        {
            if (member.isEmpty())
                continue;
            auto part = member.getModelId();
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
        if (!member.isEmpty())
            return member.getSampleRate();
    return 44100.0;
}

juce::String StemPipeline::getProviderDescription() const
{
    for (const auto& member : members)
        if (!member.isEmpty())
            return member.getProviderDescription();
    return "None";
}

int StemPipeline::getNumPasses() const
{
    int passes = 0;
    for (const auto& member : members)
        if (!member.isEmpty())
            passes += member.testTimeAugmentation ? 3 : 1;
    return passes;
}

bool StemPipeline::isProduced(Stem stem) const
{
    for (const auto& member : members)
        if (!member.isEmpty() && member.getWeight(stem) > 0.0f && contains(member.getStems(), stem))
            return true;
    return false;
}

juce::Result StemPipeline::checkMembers() const
{
    if (members.empty())
        return juce::Result::fail("The stem pipeline has no models.");
    const double rate = getSampleRate();
    for (const auto& member : members)
    {
        if (member.isEmpty())
            return juce::Result::fail("The stem pipeline has an empty model slot.");
        if (!juce::approximatelyEqual(member.getSampleRate(), rate))
            return juce::Result::fail("The stem pipeline's models run at different sample rates.");
    }
    return juce::Result::ok();
}

juce::Result StemPipeline::separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                                    const std::atomic<bool>* cancel, const Progress& progress)
{
    stems.clear();

    // Check everything before any work.
    if (const auto checked = checkMembers(); checked.failed())
        return checked;
    if (mix.getNumChannels() != 2)
        return juce::Result::fail("Stem separation needs a two-channel mix.");

    const int numSamples = mix.getNumSamples();
    std::vector<juce::AudioBuffer<float>> result(outputs.size(), juce::AudioBuffer<float>(2, numSamples));
    int readPosition = 0, writePosition = 0;
    const auto readMix = [&mix, &readPosition, numSamples](juce::AudioBuffer<float>& dest, int destStart, int count)
    {
        const auto available = juce::jlimit(0, count, numSamples - readPosition);
        for (int channel = 0; channel < 2; ++channel)
        {
            if (available > 0)
                dest.copyFrom(channel, destStart, mix, channel, readPosition, available);
            if (available < count)
                dest.clear(channel, destStart + available, count - available);
        }
        readPosition += available;
        return juce::Result::ok();
    };
    const auto writeStems =
        [&result, &writePosition, numSamples](const std::vector<juce::AudioBuffer<float>>& blocks, int start, int count)
    {
        if (count > numSamples - writePosition || blocks.size() != result.size())
            return juce::Result::fail("The stem pipeline produced the wrong amount of audio.");
        for (size_t s = 0; s < result.size(); ++s)
            for (int channel = 0; channel < 2; ++channel)
                result[s].copyFrom(channel, writePosition, blocks[s], channel, start, count);
        writePosition += count;
        return juce::Result::ok();
    };

    if (const auto ran = separateStream(numSamples, readMix, writeStems, cancel, progress); ran.failed())
        return ran;
    stems = std::move(result);
    return juce::Result::ok();
}

juce::Result StemPipeline::separateStream(int numSamples, const MixReader& readMix, const StemWriter& writeStems,
                                          const std::atomic<bool>* cancel, const Progress& progress)
{
    const auto isCancelled = [cancel] { return cancel != nullptr && cancel->load(); };

    // Check everything before any work.
    if (const auto checked = checkMembers(); checked.failed())
        return checked;
    if (numSamples < 0 || !readMix || !writeStems)
        return juce::Result::fail("The separation was set up wrongly.");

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

    // Every pass needs the mix, so it is read once and kept, with the accumulated stems. The passes'
    // own outputs stream straight into `sums`, and the results stream out in blocks.
    juce::AudioBuffer<float> mix(2, numSamples);
    mix.clear();
    if (numSamples > 0)
        if (const auto loaded = readMix(mix, 0, numSamples); loaded.failed())
            return loaded;

    std::vector<juce::AudioBuffer<float>> sums(accumulated.size());
    for (auto& sum : sums)
    {
        sum.setSize(2, numSamples);
        sum.clear();
    }
    std::vector<double> totalWeights(accumulated.size(), 0.0);

    // Pass by pass, straight into `sums`. A transformed pass reads the mix through its transform.
    const int numPasses = getNumPasses();
    const int numMembers = getNumMembers();
    int passIndex = 0;

    for (int memberIndex = 0; memberIndex < numMembers; ++memberIndex)
    {
        const auto& member = members[static_cast<size_t>(memberIndex)];
        if (isCancelled())
            return core::Job::cancelledResult();
        if (memberListener)
            memberListener(memberIndex, numMembers);

        // A factory member is created now, just before its passes, and `loaded` destroys it at the
        // end of this iteration, before the next member is created: one model in memory at a time.
        std::unique_ptr<Separator> loaded;
        Separator* separator = member.separator.get();
        if (separator == nullptr)
        {
            auto created = juce::Result::ok();
            loaded = member.factory(created);
            if (loaded == nullptr)
            {
                if (isCancelled())
                    return core::Job::cancelledResult();
                return created.failed()
                           ? created
                           : juce::Result::fail("The " + member.modelId + " separation model couldn't be loaded.");
            }
            if (!juce::approximatelyEqual(loaded->getSampleRate(), member.sampleRate) ||
                loaded->getStems() != member.stems)
                return juce::Result::fail("The " + member.modelId +
                                          " separation model doesn't have the sample rate or stems expected of it.");
            separator = loaded.get();
        }

        const auto produced = separator->getStems();
        const int memberPasses = member.testTimeAugmentation ? 3 : 1;
        const double passShare = 1.0 / static_cast<double>(memberPasses);

        for (int p = 0; p < memberPasses; ++p)
        {
            if (isCancelled())
                return core::Job::cancelledResult();

            const auto pass = static_cast<Pass>(p);
            const bool isDraft = draftWriter && memberIndex == 0 && pass == Pass::original;
            int readPosition = 0, writePosition = 0;

            const auto readPass =
                [&mix, &readPosition, numSamples, pass](juce::AudioBuffer<float>& dest, int destStart, int count)
            {
                const auto available = juce::jlimit(0, count, numSamples - readPosition);
                for (int channel = 0; channel < 2; ++channel)
                {
                    auto* out = dest.getWritePointer(channel) + destStart;
                    if (available > 0)
                    {
                        if (pass == Pass::inverted)
                            juce::FloatVectorOperations::negate(out, mix.getReadPointer(channel) + readPosition,
                                                                available);
                        else
                            juce::FloatVectorOperations::copy(
                                out, mix.getReadPointer(pass == Pass::swapped ? 1 - channel : channel) + readPosition,
                                available);
                    }
                    if (available < count)
                        juce::FloatVectorOperations::clear(out + available, count - available);
                }
                readPosition += available;
                return juce::Result::ok();
            };

            const auto writePass = [&](const std::vector<juce::AudioBuffer<float>>& passStems, int start,
                                       int count) -> juce::Result
            {
                if (passStems.size() != produced.size())
                    return juce::Result::fail("A separation model returned the wrong number of stems.");
                if (count <= 0)
                    return juce::Result::ok();
                if (count > numSamples - writePosition)
                    return juce::Result::fail("A separation model returned a stem of the wrong length.");

                for (size_t s = 0; s < produced.size(); ++s)
                {
                    const auto stem = produced[s];
                    const float weight = member.getWeight(stem);
                    if (weight <= 0.0f || !contains(accumulated, stem))
                        continue;

                    const auto& out = passStems[s];
                    if (out.getNumChannels() != 2 || start < 0 || start + count > out.getNumSamples())
                        return juce::Result::fail("A separation model returned a stem of the wrong length.");

                    const auto index = indexOf(accumulated, stem);
                    const auto gain = static_cast<float>(static_cast<double>(weight) * passShare *
                                                         (pass == Pass::inverted ? -1.0 : 1.0));
                    for (int channel = 0; channel < 2; ++channel)
                    {
                        const int from = pass == Pass::swapped ? 1 - channel : channel;
                        juce::FloatVectorOperations::addWithMultiply(sums[index].getWritePointer(channel) +
                                                                         writePosition,
                                                                     out.getReadPointer(from) + start, gain, count);
                    }
                }

                // The untransformed first pass of the first member, out as it comes: the draft.
                if (isDraft)
                {
                    for (const auto& out : passStems)
                        if (out.getNumChannels() != 2 || start < 0 || start + count > out.getNumSamples())
                            return juce::Result::fail("A separation model returned a stem of the wrong length.");
                    if (const auto drafted = draftWriter(produced, passStems, start, count); drafted.failed())
                        return drafted;
                }

                writePosition += count;
                return juce::Result::ok();
            };

            const int firstPass = passIndex;
            Progress passProgress;
            if (progress)
                passProgress = [&progress, firstPass, numPasses](double proportion)
                {
                    progress((static_cast<double>(firstPass) + juce::jlimit(0.0, 1.0, proportion)) /
                             static_cast<double>(numPasses));
                };

            if (const auto ran = separator->separateStream(numSamples, readPass, writePass, cancel, passProgress);
                ran.failed())
                return isCancelled() ? core::Job::cancelledResult() : ran;
            if (writePosition != numSamples)
                return juce::Result::fail("A separation model returned a stem of the wrong length.");

            for (const auto stem : produced)
            {
                const float weight = member.getWeight(stem);
                if (weight > 0.0f && contains(accumulated, stem))
                    totalWeights[indexOf(accumulated, stem)] += static_cast<double>(weight) * passShare;
            }

            ++passIndex;
        }
    }

    if (isCancelled())
        return core::Job::cancelledResult();

    // Weighted average.
    for (size_t i = 0; i < sums.size(); ++i)
        if (totalWeights[i] > 0.0 && !juce::approximatelyEqual(totalWeights[i], 1.0))
            sums[i].applyGain(static_cast<float>(1.0 / totalWeights[i]));

    // The null-sum sets the outputs hold: {vocals, instrumental} with the residual in the
    // instrumental, and {vocals, drums, bass, (guitar, piano,) other} with it in other.
    std::vector<std::pair<std::vector<size_t>, size_t>> nullSets;
    if (contains(outputs, Stem::vocals) && contains(outputs, Stem::instrumental))
        nullSets.push_back({{indexOf(outputs, Stem::vocals), indexOf(outputs, Stem::instrumental)},
                            indexOf(outputs, Stem::instrumental)});
    if (contains(outputs, Stem::vocals) && contains(outputs, Stem::drums) && contains(outputs, Stem::bass) &&
        contains(outputs, Stem::other))
    {
        std::vector<size_t> set;
        for (const auto stem : {Stem::vocals, Stem::drums, Stem::bass, Stem::guitar, Stem::piano, Stem::other})
            if (contains(outputs, stem))
                set.push_back(indexOf(outputs, stem));
        nullSets.push_back({set, indexOf(outputs, Stem::other)});
    }

    // Out in blocks: the averaged stems, the derived instrumental (mix - vocals) and the null sums.
    constexpr int blockSize = 65536;
    std::vector<juce::AudioBuffer<float>> blocks(outputs.size(),
                                                 juce::AudioBuffer<float>(2, juce::jmin(blockSize, numSamples)));
    for (int start = 0; start < numSamples; start += blockSize)
    {
        if (isCancelled())
            return core::Job::cancelledResult();

        const int count = juce::jmin(blockSize, numSamples - start);
        for (size_t o = 0; o < outputs.size(); ++o)
            for (int channel = 0; channel < 2; ++channel)
            {
                auto* out = blocks[o].getWritePointer(channel);
                if (outputs[o] == Stem::instrumental && deriveInstrumental)
                    juce::FloatVectorOperations::subtract(
                        out, mix.getReadPointer(channel) + start,
                        sums[indexOf(accumulated, Stem::vocals)].getReadPointer(channel) + start, count);
                else
                    juce::FloatVectorOperations::copy(
                        out, sums[indexOf(accumulated, outputs[o])].getReadPointer(channel) + start, count);
            }

        for (const auto& [set, target] : nullSets)
            addResidual(mix, start, blocks, set, target, count);

        if (const auto written = writeStems(blocks, 0, count); written.failed())
            return written;
    }

    if (progress)
        progress(1.0);
    return juce::Result::ok();
}

} // namespace gedit::ai
