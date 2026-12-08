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

#include <juce_core/juce_core.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

namespace gedit::ai
{

namespace
{
/** A linear, time-invariant fake model, symmetric between the channels. Stem s of channel c is
    gain * x[c][i] + bleed * x[1 - c][i] + echo * x[c][i - 1]. */
class FakeSeparator final : public Separator
{
public:
    struct Shape
    {
        Stem stem;
        float gain = 0.0f, bleed = 0.0f, echo = 0.0f;
    };

    explicit FakeSeparator(std::vector<Shape> stemShapes) : shapes(std::move(stemShapes)) {}

    juce::String getModelId() const override { return "fake"; }
    double getSampleRate() const override { return 44100.0; }
    std::vector<Stem> getStems() const override
    {
        std::vector<Stem> stems;
        for (const auto& shape : shapes)
            stems.push_back(shape.stem);
        return stems;
    }
    juce::String getProviderDescription() const override { return "Test"; }

    juce::Result separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                          const std::atomic<bool>* cancel, const Progress& progress) override
    {
        ++calls;
        if (cancelOnCall > 0 && calls >= cancelOnCall && cancelFlag != nullptr)
            cancelFlag->store(true);
        if (cancel != nullptr && cancel->load())
            return core::Job::cancelledResult();

        const int n = mix.getNumSamples();
        stems.clear();
        for (const auto& shape : shapes)
        {
            juce::AudioBuffer<float> out(2, n);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                {
                    const float previous = i > 0 ? mix.getSample(c, i - 1) : 0.0f;
                    out.setSample(c, i,
                                  shape.gain * mix.getSample(c, i) + shape.bleed * mix.getSample(1 - c, i) +
                                      shape.echo * previous);
                }
            stems.push_back(std::move(out));
        }
        if (progress)
        {
            progress(0.5);
            progress(1.0);
        }
        return juce::Result::ok();
    }

    std::vector<Shape> shapes;
    int calls = 0;
    int cancelOnCall = 0; // > 0: set *cancelFlag on this call
    std::atomic<bool>* cancelFlag = nullptr;
};

/** A fake model that logs "run <name>" for every pass and "destroy <name>" when it is destroyed:
    vocals and instrumental, each half the mix. */
class LoggedSeparator final : public Separator
{
public:
    LoggedSeparator(juce::String nameToUse, juce::StringArray& eventsToUse)
        : name(std::move(nameToUse)),
          events(eventsToUse)
    {
    }
    ~LoggedSeparator() override { events.add("destroy " + name); }

    juce::String getModelId() const override { return name; }
    double getSampleRate() const override { return 44100.0; }
    std::vector<Stem> getStems() const override { return {Stem::vocals, Stem::instrumental}; }
    juce::String getProviderDescription() const override { return "Test"; }

    juce::Result separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                          const std::atomic<bool>*, const Progress&) override
    {
        events.add("run " + name);
        stems.clear();
        for (int s = 0; s < 2; ++s)
        {
            juce::AudioBuffer<float> out;
            out.makeCopyOf(mix);
            out.applyGain(0.5f);
            stems.push_back(std::move(out));
        }
        return juce::Result::ok();
    }

private:
    juce::String name;
    juce::StringArray& events;
};

/** A member whose separator is made by a factory that logs "create <name>" (or fails, with
    `fail`). It declares vocals and instrumental at 44.1 kHz unless `declaredStems` is given. */
StemPipeline::Member makeFactoryMember(const juce::String& name, bool tta, juce::StringArray& events, bool fail = false,
                                       std::vector<Stem> declaredStems = {Stem::vocals, Stem::instrumental})
{
    StemPipeline::Member member;
    member.factory = [name, &events, fail](juce::Result& error) -> std::unique_ptr<Separator>
    {
        events.add("create " + name);
        if (fail)
        {
            error = juce::Result::fail("No " + name + ".");
            return nullptr;
        }
        return std::make_unique<LoggedSeparator>(name, events);
    };
    member.modelId = name;
    member.sampleRate = 44100.0;
    member.stems = std::move(declaredStems);
    member.providerDescription = "Test";
    member.testTimeAugmentation = tta;
    return member;
}

juce::AudioBuffer<float> makeNoise(int length, juce::int64 seed)
{
    juce::Random random(seed);
    juce::AudioBuffer<float> buffer(2, length);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < length; ++i)
            buffer.setSample(c, i, random.nextFloat() * 2.0f - 1.0f);
    return buffer;
}

StemPipeline::Member makeMember(std::vector<FakeSeparator::Shape> shapes, bool tta,
                                std::vector<std::pair<Stem, float>> weights = {})
{
    StemPipeline::Member member;
    member.separator = std::make_unique<FakeSeparator>(std::move(shapes));
    member.testTimeAugmentation = tta;
    member.weights = std::move(weights);
    return member;
}

/** The largest |a - b| over every sample. */
double maxDifference(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    double worst = 0.0;
    for (int c = 0; c < a.getNumChannels(); ++c)
        for (int i = 0; i < a.getNumSamples(); ++i)
            worst = std::max(worst,
                             std::abs(static_cast<double>(a.getSample(c, i)) - static_cast<double>(b.getSample(c, i))));
    return worst;
}

/** `mix` scaled by `gain`. */
juce::AudioBuffer<float> scaled(const juce::AudioBuffer<float>& mix, float gain)
{
    juce::AudioBuffer<float> out;
    out.makeCopyOf(mix);
    out.applyGain(gain);
    return out;
}
} // namespace

class StemPipelineTests : public juce::UnitTest
{
public:
    StemPipelineTests() : juce::UnitTest("StemPipeline", "GEdit") {}

    void runTest() override
    {
        const int length = 4000;
        const auto mix = makeNoise(length, 7);

        beginTest("TTA with a linear model equals a single pass, and progress runs 0 to 1");
        {
            const std::vector<FakeSeparator::Shape> shapes = {{Stem::vocals, 0.3f, 0.1f, 0.05f},
                                                              {Stem::instrumental, 0.6f, -0.2f, 0.1f}};
            FakeSeparator single(shapes);
            std::vector<juce::AudioBuffer<float>> expected;
            expect(single.separate(mix, expected, nullptr, {}).wasOk());

            std::vector<StemPipeline::Member> members;
            members.push_back(makeMember(shapes, true));
            auto* fake = static_cast<FakeSeparator*>(members.front().separator.get());
            StemPipeline pipeline(std::move(members), {Stem::vocals});
            expectEquals(pipeline.getNumPasses(), 3);
            expect(pipeline.getModelId().contains("+tta"));

            std::vector<double> reported;
            std::vector<juce::AudioBuffer<float>> stems;
            expect(pipeline.separate(mix, stems, nullptr, [&reported](double p) { reported.push_back(p); }).wasOk());
            expectEquals(fake->calls, 3);
            expectEquals(static_cast<int>(stems.size()), 1);
            expectEquals(stems[0].getNumSamples(), length);
            expectLessThan(maxDifference(stems[0], expected[0]), 1.0e-6);

            expect(!reported.empty());
            bool rising = true;
            for (size_t i = 1; i < reported.size(); ++i)
                rising = rising && reported[i] >= reported[i - 1];
            expect(rising);
            expectEquals(reported.back(), 1.0);
        }

        beginTest("The ensemble is the weighted average of the members");
        {
            std::vector<StemPipeline::Member> members;
            members.push_back(makeMember({{Stem::vocals, 0.2f}}, false));
            members.push_back(makeMember({{Stem::vocals, 0.6f}}, false, {{Stem::vocals, 3.0f}}));
            members.push_back(makeMember({{Stem::vocals, 0.9f}}, false, {{Stem::vocals, 0.0f}})); // left out
            StemPipeline pipeline(std::move(members), {Stem::vocals});

            std::vector<juce::AudioBuffer<float>> stems;
            expect(pipeline.separate(mix, stems, nullptr, {}).wasOk());
            expectEquals(static_cast<int>(stems.size()), 1);
            // (0.2 * 1 + 0.6 * 3) / 4 = 0.5
            expectLessThan(maxDifference(stems[0], scaled(mix, 0.5f)), 1.0e-6);
        }

        beginTest("The instrumental is derived as mix - vocals, and unknown stems fail cleanly");
        {
            std::vector<StemPipeline::Member> members;
            members.push_back(makeMember({{Stem::vocals, 0.25f}}, true));
            StemPipeline pipeline(std::move(members), {Stem::instrumental, Stem::vocals});
            const auto order = pipeline.getStems();
            expect(order.size() == 2 && order[0] == Stem::instrumental && order[1] == Stem::vocals);

            std::vector<juce::AudioBuffer<float>> stems;
            expect(pipeline.separate(mix, stems, nullptr, {}).wasOk());
            expectEquals(static_cast<int>(stems.size()), 2);
            expectLessThan(maxDifference(stems[0], scaled(mix, 0.75f)), 1.0e-6);
            expectLessThan(maxDifference(stems[1], scaled(mix, 0.25f)), 1.0e-6);

            std::vector<StemPipeline::Member> drumless;
            drumless.push_back(makeMember({{Stem::vocals, 0.25f}}, false));
            auto* fake = static_cast<FakeSeparator*>(drumless.front().separator.get());
            StemPipeline wantsDrums(std::move(drumless), {Stem::vocals, Stem::drums});
            const auto result = wantsDrums.separate(mix, stems, nullptr, {});
            expect(result.failed());
            expect(!core::Job::isCancelledResult(result));
            expect(stems.empty());
            expectEquals(fake->calls, 0);
        }

        beginTest("A full set of stems sums exactly to the mix");
        {
            std::vector<StemPipeline::Member> members;
            members.push_back(makeMember({{Stem::vocals, 0.1f, 0.05f},
                                          {Stem::drums, 0.2f, 0.0f, 0.1f},
                                          {Stem::bass, 0.3f},
                                          {Stem::other, 0.15f, -0.05f}},
                                         true));
            StemPipeline pipeline(std::move(members));
            const auto order = pipeline.getStems();
            expectEquals(static_cast<int>(order.size()), 4);

            std::vector<juce::AudioBuffer<float>> stems;
            expect(pipeline.separate(mix, stems, nullptr, {}).wasOk());
            expectEquals(static_cast<int>(stems.size()), 4);
            expectLessThan(sumError(mix, stems), 1.0e-6);

            // Two-stem mode: the residual goes to the instrumental.
            std::vector<StemPipeline::Member> pair;
            pair.push_back(makeMember({{Stem::vocals, 0.3f, 0.1f}, {Stem::instrumental, 0.5f, 0.0f, 0.2f}}, false));
            StemPipeline twoStem(std::move(pair));
            expect(twoStem.separate(mix, stems, nullptr, {}).wasOk());
            expectEquals(static_cast<int>(stems.size()), 2);
            expectLessThan(sumError(mix, stems), 1.0e-6);
            // The vocals are left alone.
            FakeSeparator vocalsOnly({{Stem::vocals, 0.3f, 0.1f}});
            std::vector<juce::AudioBuffer<float>> reference;
            expect(vocalsOnly.separate(mix, reference, nullptr, {}).wasOk());
            expectLessThan(maxDifference(stems[0], reference[0]), 1.0e-6);
        }

        beginTest("Cancelling stops between passes");
        {
            std::atomic<bool> cancel{false};
            std::vector<StemPipeline::Member> members;
            members.push_back(makeMember({{Stem::vocals, 0.5f}, {Stem::instrumental, 0.5f}}, true));
            members.push_back(makeMember({{Stem::vocals, 0.5f}, {Stem::instrumental, 0.5f}}, true));
            auto* first = static_cast<FakeSeparator*>(members[0].separator.get());
            auto* second = static_cast<FakeSeparator*>(members[1].separator.get());
            first->cancelOnCall = 2;
            first->cancelFlag = &cancel;
            StemPipeline pipeline(std::move(members));

            std::vector<juce::AudioBuffer<float>> stems;
            const auto result = pipeline.separate(mix, stems, &cancel, {});
            expect(core::Job::isCancelledResult(result));
            expect(stems.empty());
            expectEquals(first->calls, 2);
            expectEquals(second->calls, 0);

            // Already cancelled: no pass runs.
            std::vector<StemPipeline::Member> more;
            more.push_back(makeMember({{Stem::vocals, 0.5f}}, false));
            auto* idle = static_cast<FakeSeparator*>(more.front().separator.get());
            StemPipeline cancelled(std::move(more));
            expect(core::Job::isCancelledResult(cancelled.separate(mix, stems, &cancel, {})));
            expectEquals(idle->calls, 0);
        }

        beginTest("Factory members are created just before their passes and destroyed before the next");
        {
            juce::StringArray events;
            std::vector<StemPipeline::Member> members;
            members.push_back(makeFactoryMember("A", false, events));
            members.push_back(makeFactoryMember("B", true, events));
            StemPipeline pipeline(std::move(members));

            // Everything is known from the declarations; nothing is created yet.
            expect(events.isEmpty());
            expect(pipeline.getStems() == std::vector<Stem>{Stem::vocals, Stem::instrumental});
            expectWithinAbsoluteError(pipeline.getSampleRate(), 44100.0, 1.0e-9);
            expectEquals(pipeline.getModelId(), juce::String("pipeline[A,B+tta]"));
            expectEquals(pipeline.getProviderDescription(), juce::String("Test"));
            expectEquals(pipeline.getNumPasses(), 4);

            std::vector<juce::AudioBuffer<float>> stems;
            expect(pipeline.separate(mix, stems, nullptr, {}).wasOk());
            expectEquals(events.joinIntoString(", "),
                         juce::String("create A, run A, destroy A, create B, run B, run B, run B, destroy B"));
            expectEquals(static_cast<int>(stems.size()), 2);
            if (stems.size() == 2)
            {
                expect(maxDifference(stems[0], scaled(mix, 0.5f)) < 1.0e-5);
                expect(sumError(mix, stems) < 1.0e-5);
            }
        }

        beginTest("A factory member that fails, or isn't what it declared, stops the pipeline cleanly");
        {
            juce::StringArray events;
            std::vector<StemPipeline::Member> members;
            members.push_back(makeFactoryMember("A", false, events));
            members.push_back(makeFactoryMember("B", false, events, true));
            members.push_back(makeFactoryMember("C", false, events));
            StemPipeline failing(std::move(members));

            std::vector<juce::AudioBuffer<float>> stems;
            const auto result = failing.separate(mix, stems, nullptr, {});
            expect(result.failed());
            expectEquals(result.getErrorMessage(), juce::String("No B."));
            expect(stems.empty());
            expectEquals(events.joinIntoString(", "), juce::String("create A, run A, destroy A, create B"));

            events.clear();
            std::vector<StemPipeline::Member> mismatched;
            mismatched.push_back(makeFactoryMember("D", false, events, false, {Stem::vocals}));
            StemPipeline wrong(std::move(mismatched), {Stem::vocals});
            expect(wrong.separate(mix, stems, nullptr, {}).failed());
            expectEquals(events.joinIntoString(", "), juce::String("create D, destroy D"));
        }
    }

private:
    /** The largest |mix - sum(stems)|. */
    static double sumError(const juce::AudioBuffer<float>& mix, const std::vector<juce::AudioBuffer<float>>& stems)
    {
        double worst = 0.0;
        for (int c = 0; c < mix.getNumChannels(); ++c)
            for (int i = 0; i < mix.getNumSamples(); ++i)
            {
                double sum = 0.0;
                for (const auto& stem : stems)
                    sum += static_cast<double>(stem.getSample(c, i));
                worst = std::max(worst, std::abs(static_cast<double>(mix.getSample(c, i)) - sum));
            }
        return worst;
    }
};

static StemPipelineTests stemPipelineTests;

} // namespace gedit::ai
