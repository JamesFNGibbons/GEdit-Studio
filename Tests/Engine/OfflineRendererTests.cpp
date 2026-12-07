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

#include "Engine/OfflineRenderer.h"

#include "Core/Jobs/Job.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace gedit::engine
{

class OfflineRendererTests : public juce::UnitTest
{
public:
    OfflineRendererTests() : juce::UnitTest("OfflineRenderer", "GEdit") {}

    // 120 BPM: one beat = 0.5 s.
    static constexpr double sourceRate = 48000.0;

    /** 30 s of reproducible stereo noise at 48 kHz. */
    static SourceAudio makeSource(int seed = 1234)
    {
        SourceAudio s;
        s.sampleRate = sourceRate;
        s.buffer.setSize(2, static_cast<int>(30.0 * sourceRate));
        juce::Random random(seed);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < s.buffer.getNumSamples(); ++i)
                s.buffer.setSample(ch, i, random.nextFloat() * 1.6f - 0.8f);
        return s;
    }

    static const juce::Uuid& sourceId(int index)
    {
        static const std::array<juce::Uuid, 2> ids{juce::Uuid(), juce::Uuid()};
        return ids[static_cast<size_t>(index)];
    }

    static model::Clip clip(double srcStart, double srcEnd, double startBeats, float gainDb = 0.0f, int source = 0)
    {
        model::Clip c;
        c.sourceId = sourceId(source);
        c.sourceStartSeconds = srcStart;
        c.sourceEndSeconds = srcEnd;
        c.timelineStartBeats = startBeats;
        c.gainDb = gainDb;
        return c;
    }

    static model::Track track(std::vector<model::Clip> clips, float volumeDb = 0.0f, float pan = 0.0f,
                              bool muted = false)
    {
        model::Track t;
        t.clips = std::move(clips);
        t.mix.volumeDb = volumeDb;
        t.mix.pan = pan;
        t.mix.muted = muted;
        return t;
    }

    /** Three tracks; ends at beat 28. Track 1: cuts, gains, a gap and a seamless split, from source 0
        (the only track playing from beat 0 to 8). Track 2: source 1, turned down and panned, beats
        8..16. Track 3: muted. */
    static std::shared_ptr<const ArrangementSnapshot> makeSnapshot(model::LoopRegion loop = {})
    {
        const std::vector<model::Track> tracks{
            track({clip(2.0, 6.0, 0.0), clip(10.0, 12.0, 8.0, -3.0f), clip(6.0, 8.0, 16.0, 2.0f),
                   clip(20.0, 22.0, 20.0), clip(22.0, 24.0, 24.0)}),
            track({clip(1.0, 5.0, 8.0, 0.0f, 1)}, -4.0f, 0.3f), track({clip(0.0, 4.0, 10.0)}, 0.0f, 0.0f, true)};
        const std::vector<model::Source> sources{{sourceId(0), juce::File(), 30.0, 120.0, 0.0},
                                                 {sourceId(1), juce::File(), 30.0, 120.0, 0.0}};
        return ArrangementSnapshot::create(sources, tracks, model::BeatGrid(120.0), loop);
    }

    /** What AudioEngine's audio callback produces: blocks rendered into a cleared mix buffer with
        the playhead carried from one block to the next, with one scratch for the whole run. */
    static juce::AudioBuffer<float> renderRealTime(const ArrangementSnapshot& snapshot, SourceAudioList sources,
                                                   double sampleRate, double fromBeats, int numSamples, int blockSize)
    {
        juce::AudioBuffer<float> out(2, numSamples), mix(2, blockSize);
        out.clear();
        RenderScratch scratch;
        scratch.prepare(blockSize, 256);
        const ArrangementRenderer::Options options{sampleRate, false};
        auto position = fromBeats;
        for (int done = 0; done < numSamples;)
        {
            const int n = juce::jmin(blockSize, numSamples - done);
            mix.clear(0, n);
            position = ArrangementRenderer::render(snapshot, sources, scratch, mix, 0, n, position, options);
            for (int ch = 0; ch < 2; ++ch)
                out.copyFrom(ch, done, mix, ch, 0, n);
            done += n;
        }
        return out;
    }

    static int countDifferences(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        if (a.getNumSamples() != b.getNumSamples() || a.getNumChannels() != b.getNumChannels())
            return -1;
        int count = 0;
        JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // bit-exact comparison is the point
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
        {
            for (int i = 0; i < a.getNumSamples(); ++i)
                count += a.getSample(ch, i) != b.getSample(ch, i) ? 1 : 0;
        }
        JUCE_END_IGNORE_WARNINGS_GCC_LIKE
        return count;
    }

    static float maxDifference(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        float m = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < juce::jmin(a.getNumSamples(), b.getNumSamples()); ++i)
                m = juce::jmax(m, std::abs(a.getSample(ch, i) - b.getSample(ch, i)));
        return m;
    }

    static OfflineRenderer::Settings settingsFor(model::BeatRange range, double rate, double tail = 0.0)
    {
        OfflineRenderer::Settings s;
        s.range = range;
        s.sampleRate = rate;
        s.tailSeconds = tail;
        return s;
    }

    void runTest() override
    {
        const auto source = makeSource();
        const auto secondSource = makeSource(5678);
        const std::vector<const SourceAudio*> sources{&source, &secondSource};
        const auto snapshot = makeSnapshot();

        beginTest("Whole-arrangement range runs from bar 1 to the end of the last clip");
        {
            const auto range = OfflineRenderer::getArrangementRange(*snapshot);
            expectWithinAbsoluteError(range.start, 0.0, 1.0e-12);
            expectWithinAbsoluteError(range.end, 28.0, 1.0e-9);
            expect(OfflineRenderer::getArrangementRange(*makeSnapshotWithoutClips()).isEmpty());
        }

        beginTest("Renders the full mix: every audible track, with its volume and pan");
        {
            // Beats 8..16: track 1 (clip 10..12 s at -3 dB, from beat 8 to 12) plus track 2 (source 1
            // from 1 s, -4 dB, panned right 0.3). Check mid-clip, away from the fades.
            const model::BeatRange range{8.0, 16.0};
            juce::AudioBuffer<float> offline;
            expect(OfflineRenderer::render(*snapshot, sources, settingsFor(range, sourceRate), offline).wasOk());

            const auto clipGain = juce::Decibels::decibelsToGain(-3.0f);
            const auto trackGain = juce::Decibels::decibelsToGain(-4.0f);
            const auto [panLeft, panRight] = ArrangementRenderer::panGains(0.3f);
            for (const int i : {1000, 50000, 90000})
            {
                const auto expectedLeft = clipGain * source.buffer.getSample(0, 10 * 48000 + i) +
                                          trackGain * panLeft * secondSource.buffer.getSample(0, 48000 + i);
                const auto expectedRight = clipGain * source.buffer.getSample(1, 10 * 48000 + i) +
                                           trackGain * panRight * secondSource.buffer.getSample(1, 48000 + i);
                expectWithinAbsoluteError(offline.getSample(0, i), expectedLeft, 1.0e-6f);
                expectWithinAbsoluteError(offline.getSample(1, i), expectedRight, 1.0e-6f);
            }

            // The muted track (beats 10..18) isn't heard: beats 16..18 hold only track 1's clip.
            juce::AudioBuffer<float> withoutMuted;
            const std::vector<const SourceAudio*> noSecond{&source, nullptr};
            expect(OfflineRenderer::render(*snapshot, noSecond, settingsFor({16.0, 18.0}, sourceRate), withoutMuted)
                       .wasOk());
            const auto clip3Gain = juce::Decibels::decibelsToGain(2.0f);
            expectWithinAbsoluteError(withoutMuted.getSample(0, 20000),
                                      clip3Gain * source.buffer.getSample(0, 6 * 48000 + 20000), 1.0e-6f);
        }

        beginTest("Matches the real-time render path sample for sample");
        {
            for (const auto rate : {48000.0, 44100.0}) // same rate as the source, and resampled
            {
                const auto range = OfflineRenderer::getArrangementRange(*snapshot);
                juce::AudioBuffer<float> offline;
                expect(OfflineRenderer::render(*snapshot, sources, settingsFor(range, rate), offline).wasOk());

                const auto expectedLength = static_cast<int>(std::ceil(28.0 * 0.5 * rate - 1.0e-6));
                expectEquals(offline.getNumSamples(), expectedLength);
                expect(OfflineRenderer::getPeak(offline) > 0.5f);

                const auto realTime = renderRealTime(*snapshot, sources, rate, 0.0, expectedLength, 512);
                expectEquals(countDifferences(offline, realTime), 0, "rate " + juce::String(rate));
            }
        }

        beginTest("Fades and crossfades export exactly as they play");
        {
            auto fadedIn = clip(2.0, 6.0, 0.0);
            fadedIn.fadeIn = {0.7, model::FadeCurve::linear};
            fadedIn.fadeOut = {0.4, model::FadeCurve::equalPower}; // crossfades with the next clip
            auto incoming = clip(10.0, 14.0, 8.0, -2.0f, 1);
            incoming.fadeIn = {0.6, model::FadeCurve::equalPower};
            incoming.fadeOut = {1.3, model::FadeCurve::linear};
            const std::vector<model::Track> tracks{track({fadedIn, incoming}), track({clip(3.0, 9.0, 2.0)}, -6.0f)};
            const std::vector<model::Source> models{{sourceId(0), juce::File(), 30.0, 120.0, 0.0},
                                                    {sourceId(1), juce::File(), 30.0, 120.0, 0.0}};
            const auto faded = ArrangementSnapshot::create(models, tracks, model::BeatGrid(120.0), {});
            expect(faded->tracks[0].regions[1].timelineStartSeconds < 4.0); // the crossfade starts early

            for (const auto rate : {48000.0, 44100.0})
            {
                const auto range = OfflineRenderer::getArrangementRange(*faded);
                juce::AudioBuffer<float> offline;
                expect(OfflineRenderer::render(*faded, sources, settingsFor(range, rate), offline).wasOk());
                const auto realTime = renderRealTime(*faded, sources, rate, 0.0, offline.getNumSamples(), 512);
                expectEquals(countDifferences(offline, realTime), 0, "rate " + juce::String(rate));
            }
        }

        beginTest("Block size only affects the last bits of the playhead");
        {
            auto settings = settingsFor(OfflineRenderer::getArrangementRange(*snapshot), sourceRate);
            settings.blockSize = 4096;
            juce::AudioBuffer<float> offline;
            expect(OfflineRenderer::render(*snapshot, sources, settings, offline).wasOk());
            const auto realTime = renderRealTime(*snapshot, sources, sourceRate, 0.0, offline.getNumSamples(), 480);
            expect(maxDifference(offline, realTime) < 1.0e-5f);
        }

        beginTest("Loop range renders the loop once; the loop brace never wraps an export");
        {
            const model::LoopRegion loop{{4.0, 8.0}, true};
            const auto looped = makeSnapshot(loop);
            const auto loopRange = OfflineRenderer::getLoopRange(*looped);
            expect(loopRange.has_value());

            juce::AudioBuffer<float> offline;
            expect(OfflineRenderer::render(*looped, sources, settingsFor(*loopRange, sourceRate), offline).wasOk());
            expectEquals(offline.getNumSamples(), 96000);
            const auto straight = renderRealTime(*snapshot, sources, sourceRate, 4.0, 96000, 512);
            expectEquals(countDifferences(offline, straight), 0);

            // The whole arrangement with looping on still plays straight through.
            juce::AudioBuffer<float> whole, wholeNoLoop;
            const auto range = OfflineRenderer::getArrangementRange(*looped);
            expect(OfflineRenderer::render(*looped, sources, settingsFor(range, sourceRate), whole).wasOk());
            expect(OfflineRenderer::render(*snapshot, sources, settingsFor(range, sourceRate), wholeNoLoop).wasOk());
            expectEquals(countDifferences(whole, wholeNoLoop), 0);

            expect(!OfflineRenderer::getLoopRange(*makeSnapshot({{4.0, 4.0}, true})).has_value());
        }

        beginTest("A beat range can start mid-clip");
        {
            const model::BeatRange range{1.5, 3.25};
            juce::AudioBuffer<float> offline;
            expect(OfflineRenderer::render(*snapshot, sources, settingsFor(range, sourceRate), offline).wasOk());
            expectEquals(offline.getNumSamples(), 42000);
            const auto realTime = renderRealTime(*snapshot, sources, sourceRate, 1.5, 42000, 512);
            expectEquals(countDifferences(offline, realTime), 0);
            // Beat 1.5 is 0.75 s into the first clip (source 2 s): no fade, the source plays as is.
            expectWithinAbsoluteError(offline.getSample(0, 0), source.buffer.getSample(0, 2 * 48000 + 36000), 1.0e-7f);
        }

        beginTest("Tail adds time after the range");
        {
            const model::BeatRange range{16.0, 28.0};
            juce::AudioBuffer<float> offline;
            expect(OfflineRenderer::render(*snapshot, sources, settingsFor(range, sourceRate, 1.0), offline).wasOk());
            expectEquals(offline.getNumSamples(), 12 * 24000 + 48000);
            expectEquals(offline.getMagnitude(12 * 24000, 48000), 0.0f);
            expect(offline.getMagnitude(0, 12 * 24000) > 0.1f);
        }

        beginTest("Bad ranges fail with a message and leave no audio");
        {
            juce::AudioBuffer<float> out(2, 10);
            auto r = OfflineRenderer::render(*snapshot, sources, settingsFor({4.0, 4.0}, sourceRate), out);
            expect(r.failed() && r.getErrorMessage().isNotEmpty());
            expectEquals(out.getNumSamples(), 0);

            const auto tooLongBeats = OfflineRenderer::maxLengthSeconds / 0.5 + 10.0;
            r = OfflineRenderer::render(*snapshot, sources, settingsFor({0.0, tooLongBeats}, sourceRate), out);
            expect(r.failed());
            r = OfflineRenderer::render(*snapshot, sources, settingsFor({0.0, 4.0}, 0.0), out);
            expect(r.failed());
        }

        beginTest("No source renders silence");
        {
            juce::AudioBuffer<float> out;
            expect(OfflineRenderer::render(*snapshot, {}, settingsFor({0.0, 4.0}, sourceRate), out).wasOk());
            expectEquals(out.getNumSamples(), 96000);
            expectEquals(OfflineRenderer::getPeak(out), 0.0f);
        }

        beginTest("Progress rises to 1");
        {
            std::vector<double> progress;
            juce::AudioBuffer<float> out;
            expect(OfflineRenderer::render(*snapshot, sources, settingsFor({0.0, 28.0}, sourceRate), out, nullptr,
                                           [&](double p) { progress.push_back(p); })
                       .wasOk());
            expect(progress.size() > 2);
            expect(std::is_sorted(progress.begin(), progress.end()));
            expectWithinAbsoluteError(progress.back(), 1.0, 1.0e-12);
        }

        beginTest("Cancellation stops the render");
        {
            std::atomic<bool> cancel{true};
            juce::AudioBuffer<float> out;
            auto r = OfflineRenderer::render(*snapshot, sources, settingsFor({0.0, 28.0}, sourceRate), out, &cancel);
            expect(core::Job::isCancelledResult(r));
            expectEquals(out.getNumSamples(), 0);

            cancel = false;
            int calls = 0;
            r = OfflineRenderer::render(*snapshot, sources, settingsFor({0.0, 28.0}, sourceRate), out, &cancel,
                                        [&](double)
                                        {
                                            ++calls;
                                            cancel = true;
                                        });
            expect(core::Job::isCancelledResult(r));
            expectEquals(calls, 1);
            expectEquals(out.getNumSamples(), 0);
        }

        beginTest("Peak, clip count and peak normalisation");
        {
            juce::AudioBuffer<float> b(2, 100);
            b.clear();
            b.setSample(0, 10, 0.5f);
            b.setSample(1, 20, -0.25f);
            expectEquals(OfflineRenderer::getPeak(b), 0.5f);
            expectEquals(OfflineRenderer::countClippedSamples(b), static_cast<juce::int64>(0));

            const auto gain = OfflineRenderer::normaliseToPeak(b, -0.3f);
            const auto ceiling = juce::Decibels::decibelsToGain(-0.3f);
            expectWithinAbsoluteError(gain, ceiling / 0.5f, 1.0e-6f);
            expectWithinAbsoluteError(OfflineRenderer::getPeak(b), ceiling, 1.0e-6f);
            expectWithinAbsoluteError(b.getSample(1, 20), -0.25f * gain, 1.0e-6f);

            // Too loud: normalisation turns it down.
            b.setSample(0, 30, 1.5f);
            b.setSample(1, 40, -1.2f);
            b.setSample(1, 41, 1.0f); // exactly full scale doesn't clip
            expectEquals(OfflineRenderer::countClippedSamples(b), static_cast<juce::int64>(2));
            expect(OfflineRenderer::normaliseToPeak(b) < 1.0f);
            expectEquals(OfflineRenderer::countClippedSamples(b), static_cast<juce::int64>(0));
            expectWithinAbsoluteError(OfflineRenderer::getPeak(b),
                                      juce::Decibels::decibelsToGain(OfflineRenderer::defaultCeilingDb), 1.0e-6f);

            juce::AudioBuffer<float> silent(2, 50);
            silent.clear();
            expectEquals(OfflineRenderer::normaliseToPeak(silent), 1.0f);
            expectEquals(OfflineRenderer::getPeak(silent), 0.0f);
        }
    }

    static std::shared_ptr<const ArrangementSnapshot> makeSnapshotWithoutClips()
    {
        return ArrangementSnapshot::create({}, {model::Track{}}, model::BeatGrid(120.0), {});
    }
};

static OfflineRendererTests offlineRendererTests;

} // namespace gedit::engine
