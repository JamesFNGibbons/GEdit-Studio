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

#include "Engine/StemPreview.h"

#include "AI/Separation/Separator.h"
#include "AI/Separation/StemPipeline.h"
#include "Engine/StemSeparationJob.h"
#include "IO/AudioDecoder.h"
#include "IO/AudioExportSettings.h"
#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"

#include "../IO/Detail/TestHelpers.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

namespace gedit::engine
{

namespace
{
/** Vocals = 0.3 x the mix, instrumental = 0.7 x, at 44.1 kHz (the separator's default
    separateStream writes them in blocks). */
class ScalingSeparator final : public ai::Separator
{
public:
    juce::String getModelId() const override { return "scaling"; }
    double getSampleRate() const override { return 44100.0; }
    std::vector<ai::Stem> getStems() const override { return {ai::Stem::vocals, ai::Stem::instrumental}; }
    juce::String getProviderDescription() const override { return "Test"; }

    juce::Result separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                          const std::atomic<bool>*, const Progress&) override
    {
        stems.assign(2, {});
        stems[0].makeCopyOf(mix);
        stems[0].applyGain(0.3f);
        stems[1].makeCopyOf(mix);
        stems[1].applyGain(0.7f);
        return juce::Result::ok();
    }
};

/** Each stem is the mix times its gain, at 44.1 kHz: a stand-in for one model of Ultra's pipeline. */
class GainSeparator final : public ai::Separator
{
public:
    GainSeparator(juce::String idToUse, std::vector<std::pair<ai::Stem, float>> gainsToUse)
        : id(std::move(idToUse)),
          gains(std::move(gainsToUse))
    {
    }

    juce::String getModelId() const override { return id; }
    double getSampleRate() const override { return 44100.0; }
    std::vector<ai::Stem> getStems() const override
    {
        std::vector<ai::Stem> made;
        for (const auto& entry : gains)
            made.push_back(entry.first);
        return made;
    }
    juce::String getProviderDescription() const override { return "Test"; }

    juce::Result separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                          const std::atomic<bool>*, const Progress&) override
    {
        stems.assign(gains.size(), {});
        for (size_t s = 0; s < gains.size(); ++s)
        {
            stems[s].makeCopyOf(mix);
            stems[s].applyGain(gains[s].second);
        }
        return juce::Result::ok();
    }

private:
    juce::String id;
    std::vector<std::pair<ai::Stem, float>> gains;
};

/** Passes everything on to a StemPreview, noting the order of events (repeats collapsed) and keeping
    a copy of every draft. */
class RecordingObserver final : public StemSeparationObserver
{
public:
    explicit RecordingObserver(std::shared_ptr<StemPreview> previewToUse) : preview(std::move(previewToUse)) {}

    void separationStarted(const std::vector<ai::Stem>& started, int length, double sampleRate) override
    {
        note("started");
        drafts.assign(started.size(), juce::AudioBuffer<float>(2, length));
        for (auto& draft : drafts)
            draft.clear();
        draftSamples.assign(started.size(), 0);
        preview->separationStarted(started, length, sampleRate);
    }
    void stemWritten(size_t index, const juce::AudioBuffer<float>& audio, int startSample, int numSamples) override
    {
        note("final");
        preview->stemWritten(index, audio, startSample, numSamples);
    }
    void stemRangeWritten(size_t index, const juce::AudioBuffer<float>& audio, int startSample, juce::int64 position,
                          int numSamples) override
    {
        note("final");
        preview->stemRangeWritten(index, audio, startSample, position, numSamples);
    }
    void phaseChanged(ai::SeparationPhase phase, bool onGpu) override { preview->phaseChanged(phase, onGpu); }
    void separationRestarted() override
    {
        note("restarted");
        preview->separationRestarted();
    }
    void passChanged(int pass, int numPasses) override
    {
        note("pass " + juce::String(pass) + "/" + juce::String(numPasses));
        preview->passChanged(pass, numPasses);
    }
    void draftWritten(size_t index, const juce::AudioBuffer<float>& audio, int startSample, int numSamples) override
    {
        note("draft");
        if (index < drafts.size())
        {
            const auto at = draftSamples[index];
            const auto count = juce::jmin(numSamples, drafts[index].getNumSamples() - at);
            for (int c = 0; c < 2 && count > 0; ++c)
                drafts[index].copyFrom(c, at, audio, c, startSample, count);
            draftSamples[index] += numSamples;
        }
        preview->draftWritten(index, audio, startSample, numSamples);
    }

    std::shared_ptr<StemPreview> preview;
    juce::StringArray events;
    std::vector<juce::AudioBuffer<float>> drafts; // by stem, as drafted
    std::vector<int> draftSamples;                // by stem

private:
    void note(const juce::String& event)
    {
        if (events.isEmpty() || events[events.size() - 1] != event)
            events.add(event);
    }
};

/** Brute force: the min and max of both channels over every samplesPerPeak samples of `audio`. */
std::vector<StemPreview::Peak> referencePeaks(const juce::AudioBuffer<float>& audio, int length)
{
    std::vector<StemPreview::Peak> peaks;
    for (int start = 0; start < length; start += StemPreview::samplesPerPeak)
    {
        const auto end = std::min(length, start + StemPreview::samplesPerPeak);
        StemPreview::Peak peak{audio.getSample(0, start), audio.getSample(0, start)};
        for (int c = 0; c < audio.getNumChannels(); ++c)
            for (int i = start; i < end; ++i)
            {
                peak.minimum = std::min(peak.minimum, audio.getSample(c, i));
                peak.maximum = std::max(peak.maximum, audio.getSample(c, i));
            }
        peaks.push_back(peak);
    }
    return peaks;
}

/** Noise with a slow swell, so neighbouring peaks differ. */
juce::AudioBuffer<float> makeAudio(int length, juce::int64 seed)
{
    juce::AudioBuffer<float> audio(2, length);
    juce::Random random(seed);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < length; ++i)
            audio.setSample(
                c, i, (random.nextFloat() * 2.0f - 1.0f) * (0.2f + 0.8f * static_cast<float>(i % 3000) / 3000.0f));
    return audio;
}

bool samePeak(const StemPreview::Peak& a, const StemPreview::Peak& b)
{
    return juce::exactlyEqual(a.minimum, b.minimum) && juce::exactlyEqual(a.maximum, b.maximum);
}
} // namespace

class StemPreviewTests : public juce::UnitTest
{
public:
    StemPreviewTests() : juce::UnitTest("StemPreview", "GEdit") {}

    void runTest() override
    {
        const std::vector<ai::Stem> stems{ai::Stem::vocals, ai::Stem::drums};

        beginTest("Nothing is ready before the separation starts");
        {
            StemPreview preview(stems, {});
            expect(!preview.hasStarted());
            expectEquals(static_cast<int>(preview.getNumStems()), 2);
            expectEquals(preview.getNumPeaks(), 0);
            expectEquals(preview.getNumPeaksReady(0), 0);
            expectEquals(static_cast<int>(preview.getNumSamplesReady(1)), 0);
            expect(preview.createAudition(0) == nullptr);
            expect(!preview.isComplete());

            juce::AudioBuffer<float> audio(2, 100);
            audio.clear();
            preview.stemWritten(0, audio, 0, 100); // ignored
            expectEquals(static_cast<int>(preview.getNumSamplesReady(0)), 0);
        }

        beginTest("Peaks are the min and max of both channels per block, however the audio arrives");
        {
            const int length = 10 * StemPreview::samplesPerPeak + 77; // a short last peak
            const auto audio = makeAudio(length, 1);
            const auto expected = referencePeaks(audio, length);

            StemPreview preview(stems, {});
            preview.separationStarted(stems, length, 48000.0);
            expect(preview.hasStarted());
            expectEquals(preview.getLength(), static_cast<juce::int64>(length));
            expectEquals(preview.getSampleRate(), 48000.0);
            expectEquals(preview.getNumPeaks(), static_cast<int>(expected.size()));

            juce::Random random(2);
            for (int start = 0; start < length;)
            {
                const auto count = std::min(length - start, 1 + random.nextInt(1500));
                preview.stemWritten(0, audio, start, count);
                start += count;
                expectEquals(preview.getNumSamplesReady(0), static_cast<juce::int64>(start));
                expectEquals(preview.getNumPeaksReady(0),
                             start == length ? static_cast<int>(expected.size()) : start / StemPreview::samplesPerPeak);
            }

            int wrong = 0;
            for (int p = 0; p < preview.getNumPeaksReady(0); ++p)
                if (!samePeak(preview.getPeak(0, p), expected[static_cast<size_t>(p)]))
                    ++wrong;
            expectEquals(wrong, 0);

            // The other stem is untouched, and samples past the length are ignored.
            expectEquals(preview.getNumPeaksReady(1), 0);
            expect(!preview.isComplete());
            preview.stemWritten(0, audio, 0, 10);
            expectEquals(preview.getNumSamplesReady(0), static_cast<juce::int64>(length));
        }

        beginTest("A reader on another thread sees counts only grow, and every ready peak final");
        {
            const int length = 400 * StemPreview::samplesPerPeak + 5;
            const auto audio = makeAudio(length, 3);
            const auto expected = referencePeaks(audio, length);

            StemPreview preview(stems, {});
            std::atomic<int> backwards{0}, wrong{0}, looks{0};
            std::atomic<bool> writerDone{false};

            std::thread reader(
                [&]
                {
                    int lastPeaks = 0;
                    juce::int64 lastSamples = 0;
                    while (true)
                    {
                        const bool finished = writerDone.load();
                        if (preview.hasStarted())
                        {
                            // Peaks first: their samples are published before them.
                            const auto peaks = preview.getNumPeaksReady(1);
                            const auto samples = preview.getNumSamplesReady(1);
                            if (peaks < lastPeaks || samples < lastSamples)
                                ++backwards;
                            // Peaks never run ahead of the samples they summarise.
                            if (static_cast<juce::int64>(peaks) * StemPreview::samplesPerPeak >
                                samples + StemPreview::samplesPerPeak - 1)
                                ++wrong;
                            for (int p = lastPeaks; p < peaks; ++p)
                                if (!samePeak(preview.getPeak(1, p), expected[static_cast<size_t>(p)]))
                                    ++wrong;
                            lastPeaks = std::max(lastPeaks, peaks);
                            lastSamples = std::max(lastSamples, samples);
                            ++looks;
                        }
                        if (finished)
                            break;
                    }
                });

            preview.separationStarted(stems, length, 44100.0);
            juce::Random random(4);
            for (int start = 0; start < length;)
            {
                const auto count = std::min(length - start, 1 + random.nextInt(4000));
                preview.stemWritten(1, audio, start, count);
                start += count;
            }
            writerDone = true;
            reader.join();

            expectEquals(backwards.load(), 0);
            expectEquals(wrong.load(), 0);
            expectGreaterThan(looks.load(), 0);
            expectEquals(preview.getNumPeaksReady(1), static_cast<int>(expected.size()));
        }

        beginTest("Through a separation: peaks and audition audio match the stem files exactly");
        {
            io::TestDirectory folder;
            io::AudioFormats formats;
            const double rate = 44100.0;
            const int length = 3 * 65536 + 999;
            const auto source = folder.getChild("mix.wav");
            {
                io::AudioExportSettings settings;
                settings.bitDepth = 32;
                const auto written = io::AudioFileWriter(formats).write(io::makeSines({220.0, 3000.0}, length, rate),
                                                                        rate, settings, source);
                expect(written.wasOk(), written.getErrorMessage());
            }

            const std::vector<ai::Stem> wanted{ai::Stem::instrumental, ai::Stem::vocals};
            auto preview = std::make_shared<StemPreview>(wanted, folder.getChild("Spools"));

            StemSeparationOptions options;
            options.cacheFolder = folder.getChild("Stems");
            options.modelId = "scaling";
            options.makeSeparator = [](ai::StemQuality, std::unique_ptr<ai::Separator>& separator)
            {
                separator = std::make_unique<ScalingSeparator>();
                return juce::Result::ok();
            };
            options.observer = preview;

            core::JobContext context;
            const auto result = StemSeparationJob::separate({source, ai::StemQuality::fast, wanted}, options, context);
            expect(result.result.wasOk(), result.result.getErrorMessage());
            expect(preview->isComplete());
            expectEquals(preview->getLength(), static_cast<juce::int64>(length));

            for (size_t s = 0; s < wanted.size() && s < result.stems.size(); ++s)
            {
                io::DecodedAudio stem;
                expect(io::AudioDecoder(formats).decode(result.stems[s].file, 0.0, stem).wasOk());
                if (stem.buffer.getNumSamples() != length)
                {
                    expectEquals(stem.buffer.getNumSamples(), length);
                    continue;
                }

                const auto expected = referencePeaks(stem.buffer, length);
                expectEquals(preview->getNumPeaksReady(s), static_cast<int>(expected.size()));
                int wrongPeaks = 0;
                for (int p = 0; p < preview->getNumPeaksReady(s); ++p)
                    if (!samePeak(preview->getPeak(s, p), expected[static_cast<size_t>(p)]))
                        ++wrongPeaks;
                expectEquals(wrongPeaks, 0);

                // The audition plays exactly the stem.
                expectEquals(preview->getNumSamplesAudible(s), static_cast<juce::int64>(length));
                auto audition = preview->createAudition(s);
                expect(audition != nullptr);
                if (audition == nullptr)
                    continue;
                expectEquals(audition->getTotalLength(), static_cast<juce::int64>(length));
                audition->prepareToPlay(1000, rate);
                juce::AudioBuffer<float> block(2, 1000);
                int wrongSamples = 0;
                for (int start = 0; start < length; start += 1000)
                {
                    audition->getNextAudioBlock(juce::AudioSourceChannelInfo(&block, 0, 1000));
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < 1000; ++i)
                        {
                            const auto want = start + i < length ? stem.buffer.getSample(c, start + i) : 0.0f;
                            if (!juce::exactlyEqual(block.getSample(c, i), want))
                                ++wrongSamples;
                        }
                }
                expectEquals(wrongSamples, 0);
                expectEquals(audition->getNextReadPosition(), static_cast<juce::int64>(((length + 999) / 1000) * 1000));
            }
        }

        testRanges();
        testDrafts();
        testDraftsThroughAPipeline();
    }

private:
    using Range = StemPreview::Range;

    void testRanges()
    {
        beginTest("Ranges: added stretches merge when they touch or overlap, and gaps are what's left");
        {
            std::vector<Range> ranges;
            StemPreview::addRange(ranges, {100, 200});
            StemPreview::addRange(ranges, {300, 400});
            StemPreview::addRange(ranges, {0, 50});
            expect(ranges == std::vector<Range>{{0, 50}, {100, 200}, {300, 400}});
            StemPreview::addRange(ranges, {200, 250}); // touches
            expect(ranges == std::vector<Range>{{0, 50}, {100, 250}, {300, 400}});
            StemPreview::addRange(ranges, {40, 320}); // spans three
            expect(ranges == std::vector<Range>{{0, 400}});
            StemPreview::addRange(ranges, {10, 10}); // empty: nothing
            expect(ranges == std::vector<Range>{{0, 400}});

            const std::vector<Range> some{{100, 200}, {300, 400}};
            expect(StemPreview::getUncovered(some, {0, 500}) == std::vector<Range>{{0, 100}, {200, 300}, {400, 500}});
            expect(StemPreview::getUncovered(some, {150, 350}) == std::vector<Range>{{200, 300}});
            expect(StemPreview::getUncovered(some, {120, 180}).empty());
            expect(StemPreview::findRange(some, 300).has_value());
            expect(!StemPreview::findRange(some, 200).has_value());
            expect(StemPreview::isPeakCovered({{0, 1024}}, 1, 1024));
            expect(!StemPreview::isPeakCovered({{0, 1000}}, 1, 1024));
            expect(StemPreview::isPeakCovered({{512, 600}}, 1, 600)); // a short last peak
        }

        beginTest("Out of order: chunks from the playhead first, then the start, give the in-order peaks and audio");
        {
            io::TestDirectory folder;
            const int length = 37 * StemPreview::samplesPerPeak + 123;
            const auto audio = makeAudio(length, 9);
            const auto expected = referencePeaks(audio, length);
            const std::vector<ai::Stem> wanted{ai::Stem::vocals};

            StemPreview preview(wanted, folder.getChild("Spools"));
            preview.separationStarted(wanted, length, 44100.0);

            // From 40% to the end in awkward blocks, then from the start up to there.
            const int playhead = length * 2 / 5 + 7;
            const auto writeSpan = [&](int from, int to, juce::int64 seed)
            {
                juce::Random random(seed);
                for (int start = from; start < to;)
                {
                    const auto count = std::min(to - start, 1 + random.nextInt(3000));
                    preview.stemRangeWritten(0, audio, start, start, count);
                    start += count;
                }
            };
            writeSpan(playhead, length, 1);

            // The playhead's stretch is ready, the start isn't.
            expect(preview.getReadyRanges(0) == std::vector<Range>{{playhead, length}});
            expectEquals(preview.getNumSamplesReady(0), juce::int64{0});
            expectEquals(preview.getNumPeaksReady(0), 0);
            expectEquals(preview.getNumSamplesAudible(0), static_cast<juce::int64>(length - playhead));
            expectEquals(preview.getLastWrittenEnd(0), static_cast<juce::int64>(length));
            expect(preview.createAudition(0, 0) == nullptr);
            expect(preview.createAudition(0, playhead + 10) != nullptr);
            const auto audible = preview.getAudibleRange(0, 0);
            expect(audible.has_value() && audible->start == playhead); // the next ready stretch
            for (int p = 0; p < preview.getNumPeaks(); ++p)
                if (StemPreview::isPeakCovered(preview.getReadyRanges(0), p, length))
                    expect(samePeak(preview.getPeak(0, p), expected[static_cast<size_t>(p)]));

            writeSpan(0, playhead, 2);
            expect(preview.getReadyRanges(0) == std::vector<Range>{{0, length}});
            expect(preview.isComplete());
            expectEquals(preview.getNumPeaksReady(0), static_cast<int>(expected.size()));
            int wrong = 0;
            for (int p = 0; p < preview.getNumPeaksReady(0); ++p)
                if (!samePeak(preview.getPeak(0, p), expected[static_cast<size_t>(p)]))
                    ++wrong;
            expectEquals(wrong, 0);

            // The audition plays the whole stem now, exactly.
            auto audition = preview.createAudition(0, 0);
            expect(audition != nullptr);
            if (audition != nullptr)
            {
                expectEquals(audition->getTotalLength(), static_cast<juce::int64>(length));
                juce::AudioBuffer<float> block(2, length);
                audition->getNextAudioBlock(juce::AudioSourceChannelInfo(&block, 0, length));
                int wrongSamples = 0;
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < length; ++i)
                        if (!juce::exactlyEqual(block.getSample(c, i), audio.getSample(c, i)))
                            ++wrongSamples;
                expectEquals(wrongSamples, 0);
            }
        }

        beginTest("A restarted separation never rewrites what is already shown");
        {
            const int length = 8 * StemPreview::samplesPerPeak;
            const auto first = makeAudio(length, 3);
            const auto second = makeAudio(length, 4);
            const std::vector<ai::Stem> wanted{ai::Stem::drums};
            StemPreview preview(wanted, {});
            preview.separationStarted(wanted, length, 44100.0);
            preview.phaseChanged(ai::SeparationPhase::checking, true);
            expect(preview.getPhase() == ai::SeparationPhase::checking);
            expect(preview.isOnGpu());

            preview.stemWritten(0, first, 0, 3 * StemPreview::samplesPerPeak);
            const auto shown = preview.getPeak(0, 1);
            preview.separationRestarted();
            preview.phaseChanged(ai::SeparationPhase::separating, false);
            expect(!preview.isOnGpu());
            preview.stemWritten(0, second, 0, length);
            expect(preview.isComplete());
            expect(samePeak(preview.getPeak(0, 1), shown));
            const auto expected = referencePeaks(second, length);
            expect(samePeak(preview.getPeak(0, 5), expected[5]));
        }
    }

    /** Every peak of `stem` against `expected`: the number that differ. */
    static int countWrongPeaks(const StemPreview& preview, size_t stem, const std::vector<StemPreview::Peak>& expected,
                               int from = 0, int to = -1)
    {
        const auto end = to < 0 ? static_cast<int>(expected.size()) : to;
        int wrong = 0;
        for (int p = from; p < end; ++p)
            if (!samePeak(preview.getPeak(stem, p), expected[static_cast<size_t>(p)]))
                ++wrong;
        return wrong;
    }

    /** Samples of `stem`'s audition from 0 that differ from `audio`. */
    static int countWrongAudition(const StemPreview& preview, size_t stem, const juce::AudioBuffer<float>& audio,
                                  int length)
    {
        auto audition = preview.createAudition(stem);
        if (audition == nullptr)
            return length;
        audition->prepareToPlay(512, 44100.0);
        juce::AudioBuffer<float> block(2, 512);
        int wrong = 0;
        for (int start = 0; start < length; start += 512)
        {
            audition->getNextAudioBlock(juce::AudioSourceChannelInfo(&block, 0, 512));
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 512 && start + i < length; ++i)
                    if (!juce::exactlyEqual(block.getSample(c, i), audio.getSample(c, start + i)))
                        ++wrong;
        }
        return wrong;
    }

    void testDrafts()
    {
        beginTest("Drafts fill the rows; the final audio replaces them, peaks and audition alike");
        {
            io::TestDirectory folder;
            const int length = 9 * StemPreview::samplesPerPeak + 100;
            const auto draft = makeAudio(length, 11);
            const auto refined = makeAudio(length, 12);
            const auto draftPeaks = referencePeaks(draft, length);
            const auto finalPeaks = referencePeaks(refined, length);
            const std::vector<ai::Stem> wanted{ai::Stem::vocals, ai::Stem::drums};

            StemPreview preview(wanted, folder.getChild("Spools"));
            preview.separationStarted(wanted, length, 44100.0);
            expectEquals(preview.getNumPasses(), 0);
            expect(!preview.isDraft(0));

            // Pass 1: the draft, in uneven blocks, fills both rows.
            preview.passChanged(1, 3);
            expectEquals(preview.getPass(), 1);
            expectEquals(preview.getNumPasses(), 3);
            for (int start = 0; start < length; start += 700)
                for (size_t s = 0; s < wanted.size(); ++s)
                    preview.draftWritten(s, draft, start, std::min(700, length - start));
            expect(preview.isComplete());
            expect(preview.isDraft(0) && preview.isDraft(1));
            expectEquals(preview.getRevision(0), 0u);
            expectEquals(countWrongPeaks(preview, 0, draftPeaks), 0);
            expectEquals(countWrongAudition(preview, 0, draft, length), 0);

            // Pass 3 ends: the final stems arrive. Halfway, the final part is final and the rest still
            // the draft; a peak only partly final still shows the draft.
            preview.passChanged(3, 3);
            const int half = 4 * StemPreview::samplesPerPeak + 200; // part way into peak 4
            preview.stemWritten(0, refined, 0, half);
            expect(preview.isDraft(0));
            expect(preview.getRevision(0) > 0u);
            expectEquals(countWrongPeaks(preview, 0, finalPeaks, 0, 4), 0);
            expectEquals(countWrongPeaks(preview, 0, draftPeaks, 4), 0);
            expectEquals(preview.getNumSamplesReady(0), static_cast<juce::int64>(length));

            const auto revision = preview.getRevision(0);
            preview.stemWritten(0, refined, half, length - half);
            expect(!preview.isDraft(0));
            expect(preview.getRevision(0) > revision);
            expectEquals(countWrongPeaks(preview, 0, finalPeaks), 0);
            expectEquals(countWrongAudition(preview, 0, refined, length), 0);
            expectEquals(preview.getNumSamplesAudible(0), static_cast<juce::int64>(length));

            // The other row is still its draft until its own final audio comes.
            expect(preview.isDraft(1));
            expectEquals(countWrongPeaks(preview, 1, draftPeaks), 0);
            preview.stemWritten(1, refined, 0, length);
            expect(!preview.isDraft(1));
            expectEquals(countWrongPeaks(preview, 1, finalPeaks), 0);

            // Final samples are never replaced: not by a late draft, nor by another final write.
            preview.separationRestarted();
            preview.draftWritten(0, draft, 0, length);
            preview.stemWritten(0, draft, 0, length);
            expectEquals(countWrongPeaks(preview, 0, finalPeaks), 0);
            expectEquals(countWrongAudition(preview, 0, refined, length), 0);
        }

        beginTest("Without drafts the final writes never bump the revision");
        {
            const int length = 5 * StemPreview::samplesPerPeak;
            const auto audio = makeAudio(length, 13);
            const std::vector<ai::Stem> wanted{ai::Stem::bass};
            StemPreview preview(wanted, {});
            preview.separationStarted(wanted, length, 44100.0);
            preview.stemWritten(0, audio, 0, length / 2);
            preview.stemWritten(0, audio, length / 2, length - length / 2);
            expectEquals(preview.getRevision(0), 0u);
            expect(!preview.isDraft(0));
            expectEquals(countWrongPeaks(preview, 0, referencePeaks(audio, length)), 0);
        }
    }

    void testDraftsThroughAPipeline()
    {
        beginTest("Through the job: the first model's drafts arrive during pass 1, the final stems replace them");
        {
            io::TestDirectory folder;
            io::AudioFormats formats;
            const double rate = 44100.0;
            const int length = 2 * 65536 + 321;
            const auto source = folder.getChild("mix.wav");
            const auto mixAudio = io::makeSines({220.0, 3000.0}, length, rate);
            {
                io::AudioExportSettings settings;
                settings.bitDepth = 32;
                const auto written = io::AudioFileWriter(formats).write(mixAudio, rate, settings, source);
                expect(written.wasOk(), written.getErrorMessage());
            }

            // Like Ultra: a first model whose vocals weigh 0 (drums and a draft of the vocals), then a
            // vocal model.
            const std::vector<ai::Stem> wanted{ai::Stem::instrumental, ai::Stem::vocals, ai::Stem::drums};
            auto preview = std::make_shared<StemPreview>(wanted, folder.getChild("Spools"));
            auto observer = std::make_shared<RecordingObserver>(preview);

            StemSeparationOptions options;
            options.cacheFolder = folder.getChild("Stems");
            options.modelId = "pipeline";
            options.makeSeparator = [](ai::StemQuality, std::unique_ptr<ai::Separator>& separator)
            {
                std::vector<ai::StemPipeline::Member> members;
                ai::StemPipeline::Member first;
                first.separator = std::make_unique<GainSeparator>(
                    "first",
                    std::vector<std::pair<ai::Stem, float>>{{ai::Stem::vocals, 0.2f}, {ai::Stem::drums, 0.5f}});
                first.weights = {{ai::Stem::vocals, 0.0f}};
                members.push_back(std::move(first));
                ai::StemPipeline::Member vocal;
                vocal.separator = std::make_unique<GainSeparator>(
                    "vocal",
                    std::vector<std::pair<ai::Stem, float>>{{ai::Stem::vocals, 0.3f}, {ai::Stem::instrumental, 0.7f}});
                members.push_back(std::move(vocal));
                separator = std::make_unique<ai::StemPipeline>(
                    std::move(members),
                    std::vector<ai::Stem>{ai::Stem::drums, ai::Stem::vocals, ai::Stem::instrumental});
                return juce::Result::ok();
            };
            options.observer = observer;

            core::JobContext context;
            const auto result = StemSeparationJob::separate({source, ai::StemQuality::ultra, wanted}, options, context);
            expect(result.result.wasOk(), result.result.getErrorMessage());

            // Drafts only while the first model runs; the final stems after the last.
            expectEquals(observer->events.joinIntoString(", "),
                         juce::String("started, pass 1/2, draft, pass 2/2, final"));

            // The drafts: the first model's vocals and drums, and the mix minus its vocals.
            for (size_t s = 0; s < wanted.size() && s < observer->draftSamples.size(); ++s)
                expectEquals(observer->draftSamples[s], length);
            const auto expectDraft = [&](size_t s, double gain)
            {
                if (s >= observer->drafts.size())
                    return;
                double worst = 0.0;
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < length; ++i)
                    {
                        const auto want = gain * static_cast<double>(mixAudio.getSample(c, i));
                        const auto got = static_cast<double>(observer->drafts[s].getSample(c, i));
                        worst = std::max(worst, std::abs(got - want));
                    }
                expectLessThan(worst, 1.0e-5, ai::getStemName(wanted[s]));
            };
            expectDraft(0, 0.8); // instrumental: the mix - 0.2 x the mix
            expectDraft(1, 0.2); // vocals
            expectDraft(2, 0.5); // drums

            // The final stems replaced every draft: the rows now show exactly the stem files.
            expect(preview->isComplete());
            for (size_t s = 0; s < wanted.size() && s < result.stems.size(); ++s)
            {
                expect(!preview->isDraft(s), ai::getStemName(wanted[s]));
                io::DecodedAudio stem;
                expect(io::AudioDecoder(formats).decode(result.stems[s].file, 0.0, stem).wasOk());
                if (stem.buffer.getNumSamples() != length)
                {
                    expectEquals(stem.buffer.getNumSamples(), length);
                    continue;
                }
                expectEquals(countWrongPeaks(*preview, s, referencePeaks(stem.buffer, length)), 0);
                expectEquals(countWrongAudition(*preview, s, stem.buffer, length), 0);
            }
            // The vocals changed from the draft's (0.2) to the vocal model's (0.3).
            expect(preview->getRevision(1) > 0u);
        }
    }
};

static StemPreviewTests stemPreviewTests;

} // namespace gedit::engine
