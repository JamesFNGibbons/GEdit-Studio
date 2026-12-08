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

#include "Engine/ArrangementRenderer.h"

#include "../Detail/AllocationCounter.h"

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <cmath>
#include <vector>

namespace gedit::engine
{

/** Warped and transposed clips through ArrangementRenderer (issues #32 and #33). */
class StretchRenderTests : public juce::UnitTest
{
public:
    StretchRenderTests() : juce::UnitTest("StretchRender", "GEdit") {}

    static constexpr double sr = 44100.0;
    static constexpr int blockSize = 512;

    static const juce::Uuid& clickSourceId()
    {
        static const juce::Uuid id;
        return id;
    }

    static const juce::Uuid& toneSourceId()
    {
        static const juce::Uuid id;
        return id;
    }

    /** 8.5 s at 120 BPM with a click (2 ms of a decaying 2 kHz tone) on every beat from 0 s. */
    static SourceAudio makeClicks()
    {
        SourceAudio s;
        s.sampleRate = sr;
        s.buffer.setSize(2, static_cast<int>(8.5 * sr));
        s.buffer.clear();
        for (int k = 0; k < 17; ++k)
        {
            const auto at = static_cast<int>(k * 0.5 * sr);
            for (int i = 0; i < static_cast<int>(0.002 * sr) && at + i < s.buffer.getNumSamples(); ++i)
            {
                const auto v = static_cast<float>(0.8 * std::exp(-i / 30.0) *
                                                  std::sin(juce::MathConstants<double>::twoPi * 2000.0 * i / sr));
                s.buffer.setSample(0, at + i, v);
                s.buffer.setSample(1, at + i, v);
            }
        }
        return s;
    }

    /** 8 s of a 440 Hz sine. */
    static SourceAudio makeTone()
    {
        SourceAudio s;
        s.sampleRate = sr;
        s.buffer.setSize(2, static_cast<int>(8.0 * sr));
        for (int i = 0; i < s.buffer.getNumSamples(); ++i)
        {
            const auto v = static_cast<float>(0.5 * std::sin(juce::MathConstants<double>::twoPi * 440.0 * i / sr));
            s.buffer.setSample(0, i, v);
            s.buffer.setSample(1, i, v);
        }
        return s;
    }

    static std::vector<model::Source> sourcesModel()
    {
        return {model::Source{clickSourceId(), juce::File(), 8.5, 120.0, 0.0},
                model::Source{toneSourceId(), juce::File(), 8.0, 120.0, 0.0}};
    }

    /** A clip of the click source, warped from 120 BPM, starting at `startBeats`. */
    static model::Clip warpedClicks(double startBeats)
    {
        model::Clip c;
        c.id = juce::Uuid();
        c.sourceId = clickSourceId();
        c.sourceStartSeconds = 0.0;
        c.sourceEndSeconds = 8.0;
        c.timelineStartBeats = startBeats;
        c.warp = true;
        c.sourceBpm = 120.0;
        return c;
    }

    static StretchSettings voices(int count)
    {
        StretchSettings settings;
        settings.voices = count;
        settings.sampleRate = sr;
        return settings;
    }

    /** Renders `numSamples` from `fromBeats` in blocks of blockSize through one scratch. */
    static juce::AudioBuffer<float> renderBlocks(const ArrangementSnapshot& snapshot, SourceAudioList sources,
                                                 RenderScratch& scratch, double fromBeats, int numSamples)
    {
        juce::AudioBuffer<float> out(2, numSamples);
        out.clear();
        auto position = fromBeats;
        for (int done = 0; done < numSamples; done += blockSize)
        {
            const auto n = juce::jmin(blockSize, numSamples - done);
            ArrangementRenderer::Options options;
            options.sampleRate = sr;
            position = ArrangementRenderer::render(snapshot, sources, scratch, out, done, n, position, options);
        }
        return out;
    }

    /** Where the click near `expected` (samples) starts: the first sample above 30% of the loudest
        within 20 ms. -1 if there is no click there. */
    static double onsetNear(const juce::AudioBuffer<float>& b, double expected)
    {
        const auto window = static_cast<int>(0.02 * sr);
        const auto from = juce::jmax(0, static_cast<int>(expected) - window);
        const auto to = juce::jmin(b.getNumSamples(), static_cast<int>(expected) + window);
        float peak = 0.0f;
        for (int i = from; i < to; ++i)
            peak = juce::jmax(peak, std::abs(b.getSample(0, i)));
        if (peak < 0.1f)
            return -1.0;
        for (int i = from; i < to; ++i)
            if (std::abs(b.getSample(0, i)) > 0.3f * peak)
                return i;
        return -1.0;
    }

    void runTest() override
    {
        const auto clicks = makeClicks();
        const auto tone = makeTone();
        const std::vector<const SourceAudio*> sources{&clicks, &tone};

        beginTest("A warped clip at a new tempo lands on the grid");
        {
            model::Track track;
            track.clips = {warpedClicks(1.0)};
            const auto snapshot = ArrangementSnapshot::create(sourcesModel(), {track}, model::BeatGrid(128.0), {});
            expect(snapshot->hasStretchedRegions());
            const auto& region = snapshot->tracks[0].regions.front();
            expectWithinAbsoluteError(region.playbackRate, 128.0 / 120.0, 1.0e-12);
            expectWithinAbsoluteError(region.getEndSeconds(), (1.0 + 16.0) * 60.0 / 128.0, 1.0e-9);

            RenderScratch scratch;
            scratch.prepare(blockSize, 1, voices(2));
            const auto out = renderBlocks(*snapshot, sources, scratch, 0.0, static_cast<int>(9.0 * sr));

            const auto samplesPerBeat = 60.0 / 128.0 * sr;
            for (int k = 1; k < 15; ++k)
            {
                const auto expected = (1.0 + k) * samplesPerBeat;
                const auto onset = onsetNear(out, expected);
                expect(onset >= 0.0, "click " + juce::String(k) + " is missing");
                expectLessOrEqual(std::abs(onset - expected), 0.001 * sr,
                                  "click " + juce::String(k) + " is off the grid");
            }
        }

        beginTest("A loop wrap re-primes the stretcher on the grid");
        {
            model::Track track;
            track.clips = {warpedClicks(0.0)};
            const auto snapshot =
                ArrangementSnapshot::create(sourcesModel(), {track}, model::BeatGrid(128.0), {{2.0, 6.0}, true});
            RenderScratch scratch;
            scratch.prepare(blockSize, 1, voices(2));
            const auto samplesPerBeat = 60.0 / 128.0 * sr;
            // From beat 2: three passes of beats 2..6.
            const auto out = renderBlocks(*snapshot, sources, scratch, 2.0, static_cast<int>(12.0 * samplesPerBeat));
            for (int pass = 0; pass < 3; ++pass)
                for (int beat = 1; beat < 4; ++beat) // the clicks on beats 3, 4 and 5
                {
                    const auto expected = (pass * 4.0 + beat) * samplesPerBeat;
                    const auto onset = onsetNear(out, expected);
                    expect(onset >= 0.0, "pass " + juce::String(pass) + " beat " + juce::String(beat));
                    expectLessOrEqual(std::abs(onset - expected), 0.001 * sr,
                                      "pass " + juce::String(pass) + " beat " + juce::String(beat));
                }
        }

        beginTest("A clip transposed by 12 semitones plays an octave up, at the same speed");
        {
            model::Clip c;
            c.id = juce::Uuid();
            c.sourceId = toneSourceId();
            c.sourceEndSeconds = 8.0;
            c.transposeSemitones = 12;
            c.preserveFormants = true;
            model::Track track;
            track.clips = {c};
            const auto snapshot = ArrangementSnapshot::create(sourcesModel(), {track}, model::BeatGrid(120.0), {});
            const auto& region = snapshot->tracks[0].regions.front();
            expect(region.stretched);
            expect(juce::exactlyEqual(region.playbackRate, 1.0));
            expectWithinAbsoluteError(region.pitchScale, 2.0, 1.0e-12);

            RenderScratch scratch;
            scratch.prepare(blockSize, 1, voices(2));
            const auto out = renderBlocks(*snapshot, sources, scratch, 0.0, static_cast<int>(2.0 * sr));

            constexpr int order = 15;
            constexpr int size = 1 << order;
            juce::dsp::FFT fft(order);
            std::vector<float> data(static_cast<size_t>(2 * size), 0.0f);
            const auto from = static_cast<int>(0.5 * sr);
            for (int i = 0; i < size; ++i)
                data[static_cast<size_t>(i)] = static_cast<float>(
                    (0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * i / size)) * out.getSample(0, from + i));
            fft.performFrequencyOnlyForwardTransform(data.data());
            int best = 1;
            for (int k = 1; k < size / 2; ++k)
                if (data[static_cast<size_t>(k)] > data[static_cast<size_t>(best)])
                    best = k;
            expectWithinAbsoluteError(best * sr / size, 880.0, 2.0 * sr / size);
        }

        beginTest("An unwarped clip renders bit-identically, with or without stretch voices");
        {
            model::Clip a;
            a.id = juce::Uuid();
            a.sourceId = toneSourceId();
            a.sourceStartSeconds = 1.0;
            a.sourceEndSeconds = 5.0;
            a.timelineStartBeats = 2.0;
            a.fadeIn.seconds = 0.25;
            a.warp = true; // warped, but from 120 BPM at 120 BPM: a rate of exactly 1
            a.sourceBpm = 120.0;
            auto b = a;
            b.id = juce::Uuid();
            b.sourceStartSeconds = 5.0;
            b.sourceEndSeconds = 7.0;
            b.timelineStartBeats = 10.0;
            b.warp = false;
            model::Track track;
            track.clips = {a, b};
            const auto snapshot = ArrangementSnapshot::create(sourcesModel(), {track}, model::BeatGrid(120.0), {});
            expect(!snapshot->hasStretchedRegions());

            RenderScratch with, without;
            with.prepare(blockSize, 1, voices(4));
            without.prepare(blockSize, 1);
            const auto length = static_cast<int>(7.0 * sr);
            const auto x = renderBlocks(*snapshot, sources, with, 0.0, length);
            const auto y = renderBlocks(*snapshot, sources, without, 0.0, length);
            bool identical = true;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < length; ++i)
                    identical = identical && juce::exactlyEqual(x.getSample(ch, i), y.getSample(ch, i));
            expect(identical);

            // And it is the source itself, sample for sample, once the fade-in is over.
            const auto start = static_cast<int>(1.0 * sr); // beat 2 at 120 BPM
            for (const int i : {static_cast<int>(0.3 * sr), static_cast<int>(1.5 * sr), static_cast<int>(3.9 * sr)})
                expectWithinAbsoluteError(y.getSample(0, start + i),
                                          tone.buffer.getSample(0, static_cast<int>(1.0 * sr) + i), 1.0e-6f);
        }

        beginTest("Rendering warped and transposed clips neither allocates nor frees");
        {
            model::Track warped, transposed;
            warped.clips = {warpedClicks(0.0)};
            warped.clips.front().sourceEndSeconds = 4.0;
            auto second = warpedClicks(8.0); // butt-joined to the first, with a crossfade: two voices at once
            second.sourceStartSeconds = 4.0;
            second.fadeIn.seconds = 0.1;
            warped.clips.push_back(second);
            model::Clip c;
            c.id = juce::Uuid();
            c.sourceId = toneSourceId();
            c.sourceEndSeconds = 8.0;
            c.transposeSemitones = -5;
            c.cents = 20;
            transposed.clips = {c};
            const auto snapshot = ArrangementSnapshot::create(sourcesModel(), {warped, transposed},
                                                              model::BeatGrid(128.0), {{1.0, 7.0}, true});

            RenderScratch scratch;
            scratch.prepare(blockSize, 2, voices(4));
            juce::AudioBuffer<float> out(2, 4 * blockSize);
            constexpr std::array<int, 5> blockSizes{512, 64, 1, 2048, 333};
            double position = 0.0;

            // Rubber Band allocates its working memory lazily on its first few calls: one warm-up pass.
            for (int block = 0; block < 20; ++block)
            {
                ArrangementRenderer::Options options;
                options.sampleRate = sr;
                out.clear();
                position =
                    ArrangementRenderer::render(*snapshot, sources, scratch, out, 0, blockSize, position, options);
            }

            test::ScopedAllocationCounter counter;
            for (int block = 0; block < 300; ++block)
            {
                ArrangementRenderer::Options options;
                options.sampleRate = sr;
                const int numSamples = blockSizes[static_cast<size_t>(block) % blockSizes.size()];
                if (block % 50 == 0)
                    position = 0.5 * block / 50.0; // a seek: the stretchers re-prime
                out.clear();
                position =
                    ArrangementRenderer::render(*snapshot, sources, scratch, out, 0, numSamples, position, options);
            }
            counter.stop();
            expectEquals(static_cast<int>(counter.getAllocations()), 0, "allocations in render()");
            expectEquals(static_cast<int>(counter.getFrees()), 0, "frees in render()");
        }

        beginTest("With no stretch voice free a stretched region plays varispeed rather than silence");
        {
            model::Track track;
            track.clips = {warpedClicks(0.0)};
            const auto snapshot = ArrangementSnapshot::create(sourcesModel(), {track}, model::BeatGrid(128.0), {});
            RenderScratch scratch;
            scratch.prepare(blockSize, 1); // no voices
            const auto out = renderBlocks(*snapshot, sources, scratch, 0.0, static_cast<int>(2.0 * sr));
            const auto samplesPerBeat = 60.0 / 128.0 * sr;
            const auto onset = onsetNear(out, 2.0 * samplesPerBeat);
            expect(onset >= 0.0);
            expectLessOrEqual(std::abs(onset - 2.0 * samplesPerBeat), 0.001 * sr);
        }
    }
};

static StretchRenderTests stretchRenderTests;

} // namespace gedit::engine
