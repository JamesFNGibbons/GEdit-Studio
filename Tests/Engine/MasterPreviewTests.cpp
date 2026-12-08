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

#include "../Detail/SyntheticArrangement.h"
#include "Engine/Mastering/MasteringDevices.h"
#include "Engine/Mastering/MasterPreviewJob.h"
#include "Engine/Mastering/WaveformPeaks.h"
#include "Engine/OfflineRenderer.h"

#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace gedit::engine
{

/** The master waveform preview: the peak mipmap against brute force (and the same however the audio
    is streamed), the preview job's two versions through a gain device, and the over-compression
    warning maths. */
class MasterPreviewTests : public juce::UnitTest
{
public:
    MasterPreviewTests() : juce::UnitTest("Master preview", "GEdit") {}

    static constexpr double rate = 48000.0;

    /** Deterministic noise with a few loud spikes, `length` samples of stereo. */
    static juce::AudioBuffer<float> makeSignal(int length)
    {
        juce::AudioBuffer<float> buffer(2, length);
        std::uint32_t state = 12345u;
        for (int i = 0; i < length; ++i)
            for (int ch = 0; ch < 2; ++ch)
            {
                state = state * 1664525u + 1013904223u;
                auto value = (static_cast<float>(state >> 8) / 16777216.0f - 0.5f) * 0.6f;
                if (i % 9973 == ch * 17)
                    value = ch == 0 ? 1.3f : -1.1f; // over 0 dBFS, on one channel at a time
                buffer.setSample(ch, i, value);
            }
        return buffer;
    }

    /** The bucket of `level` at `index`, from the raw samples. */
    static WaveformPeaks::Bucket bruteForce(const juce::AudioBuffer<float>& signal, int level, juce::int64 index,
                                            const std::vector<float>* reduction = nullptr)
    {
        const auto size = WaveformPeaks::getBucketSize(level);
        const auto start = static_cast<int>(index * size);
        const auto end = static_cast<int>(juce::jmin<juce::int64>(signal.getNumSamples(), (index + 1) * size));
        WaveformPeaks::Bucket b;
        b.min = std::numeric_limits<float>::max();
        b.max = std::numeric_limits<float>::lowest();
        double squares = 0.0;
        for (int i = start; i < end; ++i)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto v = signal.getSample(ch, i);
                b.min = juce::jmin(b.min, v);
                b.max = juce::jmax(b.max, v);
                squares += static_cast<double>(v) * static_cast<double>(v);
            }
            if (reduction != nullptr)
                b.reductionDb = juce::jmax(b.reductionDb, (*reduction)[static_cast<size_t>(i)]);
        }
        b.rms = static_cast<float>(std::sqrt(squares / (2.0 * static_cast<double>(end - start))));
        return b;
    }

    static WaveformPeaks build(const juce::AudioBuffer<float>& signal, bool randomChunks)
    {
        WaveformPeaksBuilder builder;
        builder.prepare(rate, signal.getNumSamples());
        std::uint32_t state = 777u;
        for (int done = 0; done < signal.getNumSamples();)
        {
            int n = signal.getNumSamples() - done;
            if (randomChunks)
            {
                state = state * 1664525u + 1013904223u;
                n = juce::jmin(n, 1 + static_cast<int>((state >> 8) % 997u));
            }
            builder.process(signal.getReadPointer(0, done), signal.getReadPointer(1, done), n);
            done += n;
        }
        return builder.finish();
    }

    void expectSameBucket(const WaveformPeaks::Bucket& a, const WaveformPeaks::Bucket& b, float rmsTolerance)
    {
        JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // the mipmap keeps the exact samples
        expect(a.min == b.min && a.max == b.max);
        JUCE_END_IGNORE_WARNINGS_GCC_LIKE
        expectWithinAbsoluteError(a.rms, b.rms, rmsTolerance);
        expectWithinAbsoluteError(a.reductionDb, b.reductionDb, 1.0e-6f);
    }

    struct Arrangement
    {
        std::vector<std::shared_ptr<const SourceAudio>> audio;
        std::shared_ptr<const ArrangementSnapshot> snapshot;
    };

    /** One track of 6 s of music, with `master` on the master. */
    static Arrangement makeArrangement(const model::MasterMix& master)
    {
        Arrangement a;
        auto audio = std::make_shared<SourceAudio>();
        audio->buffer = test::makeMusic(6.0, rate, 4);
        audio->sampleRate = rate;
        a.audio.push_back(audio);
        std::vector<model::Source> sources{model::Source{juce::Uuid(), juce::File(), 6.0, 120.0, 0.0, 0.0}};

        model::Track track;
        track.mix.volumeDb = -1.0f;
        model::Clip clip;
        clip.sourceId = sources.front().id;
        clip.sourceStartSeconds = 0.0;
        clip.sourceEndSeconds = 6.0;
        clip.timelineStartBeats = 0.0;
        track.clips.push_back(clip);
        a.snapshot =
            ArrangementSnapshot::create(sources, std::vector<model::Track>{track}, model::BeatGrid(120.0), {}, master);
        return a;
    }

    void runTest() override
    {
        const auto signal = makeSignal(100003); // not a whole number of buckets

        beginTest("Every level of the mipmap matches brute force");
        {
            const auto peaks = build(signal, false);
            expectEquals(peaks.getLengthInSamples(), static_cast<juce::int64>(signal.getNumSamples()));
            expect(peaks.getNumLevels() >= 6);
            expectEquals(peaks.getNumBuckets(0), static_cast<juce::int64>((100003 + 63) / 64));
            expectEquals(peaks.getNumBuckets(peaks.getNumLevels() - 1), static_cast<juce::int64>(1));
            for (int level = 0; level < peaks.getNumLevels(); ++level)
                for (juce::int64 i = 0; i < peaks.getNumBuckets(level); ++i)
                    expectSameBucket(peaks.getBucket(level, i), bruteForce(signal, level, i),
                                     0.5f / WaveformPeaks::rmsSteps + 1.0e-6f);
            expectWithinAbsoluteError(peaks.getPeak(), 1.3f, 0.0f);
            expect(peaks.getMemoryBytes() < static_cast<size_t>(100003 / 64 * 11 * 4 / 3 + 1024));
        }

        beginTest("Streaming in pieces gives the same mipmap as one go");
        {
            const auto whole = build(signal, false);
            const auto streamed = build(signal, true);
            expectEquals(streamed.getNumLevels(), whole.getNumLevels());
            for (int level = 0; level < whole.getNumLevels(); ++level)
            {
                expectEquals(streamed.getNumBuckets(level), whole.getNumBuckets(level));
                for (juce::int64 i = 0; i < whole.getNumBuckets(level); ++i)
                    expectSameBucket(streamed.getBucket(level, i), whole.getBucket(level, i), 0.0f);
            }
        }

        beginTest("summarise() never loses a peak and is exact on bucket boundaries");
        {
            const auto peaks = build(signal, false);
            std::uint32_t state = 99u;
            for (int trial = 0; trial < 200; ++trial)
            {
                state = state * 1664525u + 1013904223u;
                const auto start = static_cast<int>((state >> 8) % 90000u);
                state = state * 1664525u + 1013904223u;
                const auto length = 1 + static_cast<int>((state >> 8) % 9000u);
                const auto s = peaks.summarise(start, start + length);
                float lo = std::numeric_limits<float>::max(), hi = std::numeric_limits<float>::lowest();
                for (int i = start; i < start + length; ++i)
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        lo = juce::jmin(lo, signal.getSample(ch, i));
                        hi = juce::jmax(hi, signal.getSample(ch, i));
                    }
                expect(s.min <= lo && s.max >= hi);
            }

            // One level-1 bucket exactly: the same as brute force over them.
            const auto exact = peaks.summarise(512, 768);
            const auto expected = bruteForce(signal, 1, 2); // level-1 bucket 2 = samples 512..767
            JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal")
            expect(exact.min == expected.min && exact.max == expected.max);
            JUCE_END_IGNORE_WARNINGS_GCC_LIKE
        }

        beginTest("Gain reduction per bucket is the most applied there");
        {
            WaveformPeaksBuilder builder;
            builder.prepare(rate);
            std::vector<float> reduction(static_cast<size_t>(signal.getNumSamples()), 0.0f);
            for (int done = 0, k = 0; done < signal.getNumSamples(); ++k)
            {
                const auto n = juce::jmin(100, signal.getNumSamples() - done);
                const auto db = -0.25f * static_cast<float>(k % 40); // 0 .. -9.75 dB
                builder.process(signal.getReadPointer(0, done), signal.getReadPointer(1, done), n, db);
                for (int i = done; i < done + n; ++i)
                    reduction[static_cast<size_t>(i)] = -db;
                done += n;
            }
            const auto peaks = builder.finish();
            for (int level = 0; level < peaks.getNumLevels(); ++level)
                for (juce::int64 i = 0; i < peaks.getNumBuckets(level); ++i)
                    expectWithinAbsoluteError(peaks.getBucket(level, i).reductionDb,
                                              bruteForce(signal, level, i, &reduction).reductionDb, 1.0e-6f);
        }

        beginTest("A partial snapshot is the full build's prefix, and covers the same samples at every level");
        {
            const auto whole = build(signal, false);
            for (const auto cut : {1, 64, 100, 4096, 37777, 65536, 99999})
            {
                WaveformPeaksBuilder builder;
                builder.prepare(rate, signal.getNumSamples());
                // Fed in uneven pieces up to `cut`, then snapshotted mid-stream.
                for (int done = 0; done < cut;)
                {
                    const auto n = juce::jmin(cut - done, 300);
                    builder.process(signal.getReadPointer(0, done), signal.getReadPointer(1, done), n);
                    done += n;
                }
                const auto partial = builder.snapshot();
                const auto finished = static_cast<juce::int64>(cut / WaveformPeaks::samplesPerBucket);
                expectEquals(partial.getLengthInSamples(), finished * WaveformPeaks::samplesPerBucket);
                expectEquals(builder.getSamplesProcessed(), static_cast<juce::int64>(cut)); // unchanged
                if (finished == 0)
                {
                    expect(partial.isEmpty());
                    continue;
                }

                // The samples the snapshot covers, for brute force over the provisional buckets.
                juce::AudioBuffer<float> prefix(2, static_cast<int>(partial.getLengthInSamples()));
                for (int ch = 0; ch < 2; ++ch)
                    prefix.copyFrom(ch, 0, signal, ch, 0, prefix.getNumSamples());

                for (int level = 0; level < partial.getNumLevels(); ++level)
                {
                    const auto size = WaveformPeaks::getBucketSize(level);
                    const auto buckets = partial.getNumBuckets(level);
                    expectEquals(buckets, (partial.getLengthInSamples() + size - 1) / size);
                    for (juce::int64 i = 0; i < buckets; ++i)
                    {
                        const bool finishedBucket = (i + 1) * size <= partial.getLengthInSamples();
                        if (finishedBucket)
                            expectSameBucket(partial.getBucket(level, i), whole.getBucket(level, i), 0.0f);
                        else
                            expectSameBucket(partial.getBucket(level, i), bruteForce(prefix, level, i),
                                             0.5f / WaveformPeaks::rmsSteps + 1.0e-6f);
                    }
                }

                // summarise() over the whole partial sees every sample in it.
                const auto all = partial.summarise(0, partial.getLengthInSamples());
                float lo = std::numeric_limits<float>::max(), hi = std::numeric_limits<float>::lowest();
                for (int i = 0; i < prefix.getNumSamples(); ++i)
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        lo = juce::jmin(lo, prefix.getSample(ch, i));
                        hi = juce::jmax(hi, prefix.getSample(ch, i));
                    }
                JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal")
                expect(all.min == lo && all.max == hi);
                JUCE_END_IGNORE_WARNINGS_GCC_LIKE
            }

            // Snapshotting doesn't disturb the build.
            WaveformPeaksBuilder builder;
            builder.prepare(rate, signal.getNumSamples());
            for (int done = 0; done < signal.getNumSamples();)
            {
                const auto n = juce::jmin(signal.getNumSamples() - done, 5000);
                builder.process(signal.getReadPointer(0, done), signal.getReadPointer(1, done), n);
                (void)builder.snapshot();
                done += n;
            }
            const auto rebuilt = builder.finish();
            expectEquals(rebuilt.getNumLevels(), whole.getNumLevels());
            for (int level = 0; level < whole.getNumLevels(); ++level)
                for (juce::int64 i = 0; i < whole.getNumBuckets(level); ++i)
                    expectSameBucket(rebuilt.getBucket(level, i), whole.getBucket(level, i), 0.0f);
        }

        beginTest("The preview job posts partial previews that grow towards the final one");
        {
            const auto a = makeArrangement({});
            MasterPreviewRequest request;
            request.snapshot = a.snapshot;
            request.audio = a.audio;
            MasterPreview preview;
            std::vector<std::shared_ptr<const MasterPreview>> partials;
            expect(MasterPreviewJob::render(request, preview, nullptr, {}, dsp::EffectRegistry::instance(),
                                            [&partials](std::shared_ptr<const MasterPreview> p)
                                            { partials.push_back(std::move(p)); })
                       .wasOk());
            expect(preview.complete);
            expectEquals(preview.renderedSamples, preview.totalSamples);
            expect(!partials.empty()); // at least the one at the start
            juce::int64 last = -1;
            for (const auto& p : partials)
            {
                expect(!p->complete);
                expectEquals(p->totalSamples, preview.totalSamples);
                expect(p->renderedSamples >= last);
                last = p->renderedSamples;
                for (juce::int64 i = 0; i < p->original->peaks.getNumBuckets(0); ++i)
                    expectSameBucket(p->original->peaks.getBucket(0, i), preview.original->peaks.getBucket(0, i), 0.0f);
            }
            expectEquals(partials.front()->renderedSamples, static_cast<juce::int64>(0));

            // The feed keeps only the newest.
            MasterPreviewFeed feed;
            expect(feed.take() == nullptr);
            feed.post(partials.front());
            auto newest = std::make_shared<MasterPreview>();
            feed.post(newest);
            expect(feed.take() == newest);
            expect(feed.take() == nullptr);
        }

        beginTest("The preview job: mastered peaks are the original times the gain");
        {
            auto gainDb = 6.0f;
            model::MasterMix master;
            auto slot = mastering::makeSlot(mastering::gainId, [gainDb](dsp::Effect& e)
                                            { mastering::set(e, mastering::Role::gain, gainDb); });
            expect(slot.has_value());
            if (slot.has_value())
                master.devices.slots.push_back(*slot);
            master.chainBypassed = true; // the A/B switch doesn't matter: both versions are rendered
            const auto a = makeArrangement(master);

            MasterPreviewRequest request;
            request.snapshot = a.snapshot;
            request.audio = a.audio;
            MasterPreview preview;
            expect(MasterPreviewJob::render(request, preview).wasOk());
            expect(!preview.isEmpty());
            expect(preview.hasChain);
            expect(!preview.ceilingDb.has_value());
            expect(preview.original != preview.mastered);

            const auto& original = preview.original->peaks;
            const auto& mastered = preview.mastered->peaks;
            expectEquals(mastered.getLengthInSamples(), original.getLengthInSamples());
            expectEquals(original.getLengthInSamples(), static_cast<juce::int64>(6.0 * rate));

            // After the gain parameter has settled (0.1 s), every bucket is scaled exactly.
            const auto gain = juce::Decibels::decibelsToGain(gainDb);
            const auto firstBucket = static_cast<juce::int64>(0.1 * rate) / WaveformPeaks::samplesPerBucket;
            float worst = 0.0f;
            for (auto i = firstBucket; i < original.getNumBuckets(0); ++i)
            {
                const auto o = original.getBucket(0, i);
                const auto m = mastered.getBucket(0, i);
                worst = juce::jmax(worst, std::abs(m.max - o.max * gain) - 1.0e-5f * std::abs(o.max * gain));
                worst = juce::jmax(worst, std::abs(m.min - o.min * gain) - 1.0e-5f * std::abs(o.min * gain));
            }
            expectLessThan(worst, 1.0e-6f);
            expectWithinAbsoluteError(preview.mastered->integratedLufs - preview.original->integratedLufs, gainDb,
                                      0.05f);

            // The original is exactly what an offline render without the master devices gives.
            OfflineRenderer::Settings settings;
            settings.range = OfflineRenderer::getArrangementRange(*a.snapshot);
            settings.sampleRate = rate;
            settings.blockSize = MasterPreviewJob::blockSize;
            settings.masterDevices = false;
            std::vector<const SourceAudio*> sources{a.audio.front().get()};
            juce::AudioBuffer<float> render;
            expect(OfflineRenderer::render(*a.snapshot, sources, settings, render).wasOk());
            float renderWorst = 0.0f;
            for (juce::int64 i = 0; i < original.getNumBuckets(0); ++i)
            {
                const auto expected = bruteForce(render, 0, i);
                const auto got = original.getBucket(0, i);
                renderWorst = juce::jmax(
                    renderWorst, juce::jmax(std::abs(got.min - expected.min), std::abs(got.max - expected.max)));
            }
            expectLessThan(renderWorst, 1.0e-6f);
        }

        beginTest("Without master devices both versions are the same");
        {
            const auto a = makeArrangement({});
            MasterPreviewRequest request;
            request.snapshot = a.snapshot;
            request.audio = a.audio;
            MasterPreview preview;
            expect(MasterPreviewJob::render(request, preview).wasOk());
            expect(!preview.hasChain);
            expect(preview.original == preview.mastered);
            expect(!preview.assess().warn);
        }

        beginTest("The over-compression warning");
        {
            const auto low = OverCompression::assess(6.0f, 0.0);
            expect(low.warn);
            expectEquals(low.text, juce::String::fromUTF8("Heavily limited \xc2\xb7 PLR 6 dB"));
            expect(!OverCompression::assess(9.0f, 0.1).warn);
            expect(!OverCompression::assess(8.0f, 0.2).warn); // the limits themselves are fine
            expect(OverCompression::assess(12.0f, 0.25).warn);
            expect(!OverCompression::assess(0.0f, 0.0).warn); // silence: no reading

            // 30% of the track under 7 dB of reduction (whole buckets), the rest under 2 dB.
            WaveformPeaksBuilder builder;
            builder.prepare(rate);
            const auto tone = makeSignal(6400);
            builder.process(tone.getReadPointer(0), tone.getReadPointer(1), 1920, -7.0f);
            builder.process(tone.getReadPointer(0, 1920), tone.getReadPointer(1, 1920), 6400 - 1920, -2.0f);
            const auto peaks = builder.finish();
            expectWithinAbsoluteError(peaks.getShareWithReductionOver(OverCompression::heavyReductionDb), 0.3, 1.0e-9);
            expect(OverCompression::assess(10.0f, peaks.getShareWithReductionOver(6.0f)).warn);

            // Crest of a bucket: peak over RMS.
            WaveformPeaks::Bucket b;
            b.max = 1.0f;
            b.min = -0.5f;
            b.rms = 0.25f;
            expectWithinAbsoluteError(WaveformPeaks::getCrestDb(b), 20.0f * std::log10(4.0f), 1.0e-4f);
        }
    }
};

static MasterPreviewTests masterPreviewTests;

} // namespace gedit::engine
