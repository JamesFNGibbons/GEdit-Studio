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
#include "Engine/StemSeparationJob.h"
#include "IO/AudioDecoder.h"
#include "IO/AudioExportSettings.h"
#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"

#include "../IO/Detail/TestHelpers.h"

#include <algorithm>
#include <atomic>
#include <thread>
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
};

static StemPreviewTests stemPreviewTests;

} // namespace gedit::engine
