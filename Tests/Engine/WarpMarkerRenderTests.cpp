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
#include "../Detail/DriftingClicks.h"
#include "Model/Edit.h"

#include <array>
#include <cmath>
#include <vector>

namespace gedit::engine
{

/** Clips with warp markers through ArrangementRenderer (issue #34): a drifting recording, auto-warped,
    plays its beats on the grid; one stretch voice plays across the markers without starting again. */
class WarpMarkerRenderTests : public juce::UnitTest
{
public:
    WarpMarkerRenderTests() : juce::UnitTest("WarpMarkerRender", "GEdit") {}

    static constexpr double sr = 44100.0;
    static constexpr int blockSize = 512;
    static constexpr double projectBpm = 124.0;

    /** A click (2 ms of a decaying 2 kHz tone) at each of `times`, in `lengthSeconds` of stereo audio. */
    static SourceAudio makeClicks(const std::vector<double>& times, double lengthSeconds)
    {
        SourceAudio s;
        s.sampleRate = sr;
        s.buffer.setSize(2, static_cast<int>(lengthSeconds * sr));
        s.buffer.clear();
        for (const auto t : times)
        {
            const auto at = static_cast<int>(std::lround(t * sr));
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

    /** `lengthSeconds` of a 440 Hz sine. */
    static SourceAudio makeTone(double lengthSeconds)
    {
        SourceAudio s;
        s.sampleRate = sr;
        s.buffer.setSize(2, static_cast<int>(lengthSeconds * sr));
        for (int i = 0; i < s.buffer.getNumSamples(); ++i)
        {
            const auto v = static_cast<float>(0.5 * std::sin(juce::MathConstants<double>::twoPi * 440.0 * i / sr));
            s.buffer.setSample(0, i, v);
            s.buffer.setSample(1, i, v);
        }
        return s;
    }

    static StretchSettings voices(int count)
    {
        StretchSettings settings;
        settings.voices = count;
        settings.sampleRate = sr;
        return settings;
    }

    static juce::File tempFile(const juce::String& name)
    {
        return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(name);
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
        const auto clicks = test::driftingClickTimes(33); // 118 to 122 BPM over 32 beats from 0.5 s
        const auto clickLength = clicks.back() + 1.0;
        const auto clickAudio = makeClicks(clicks, clickLength);

        // An edit of the drifting recording (detected at 120 BPM, bar 1 at 0.5 s), auto-warped to a
        // project at 124 BPM.
        model::Edit edit;
        edit.addTrackWithFile(tempFile("drifting-drums.wav"), clickLength, model::BeatGrid(120.0, 0.5, 4));
        edit.setBpm(projectBpm);
        const auto clipId = edit.getTracks().front().clips.front().id;
        const auto placed = edit.autoWarpClip(clipId, clicks, 4);
        const std::vector<const SourceAudio*> clickSources{&clickAudio};

        beginTest("A warped clip with markers is a run of regions sharing one mapping");
        {
            expect(placed > 2, "auto-warp placed markers");
            const auto snapshot = ArrangementSnapshot::fromEdit(edit);
            const auto& regions = snapshot->tracks[0].regions;
            const auto& clip = *edit.findClip(clipId);
            expect(regions.size() > 2);
            expectEquals(static_cast<int>(regions.size()), regions.front().warpSegments);
            for (size_t i = 0; i < regions.size(); ++i)
            {
                expectEquals(regions[i].warpSegment, static_cast<int>(i));
                expect(regions[i].mappingId == regions.front().mappingId);
                expect(regions[i].stretched);
                if (i > 0)
                    expectWithinAbsoluteError(regions[i].timelineStartSeconds, regions[i - 1].getEndSeconds(), 1.0e-9);
            }
            expect(clip.warpMarkers.size() >= regions.size());

            // Any change to the mapping gives it a new id, so a playing voice starts again.
            auto moved = edit.getProjectState();
            moved.tracks[0].clips[0].warpMarkers[2].beat += 0.25;
            const auto other =
                ArrangementSnapshot::create(moved.sources, moved.tracks, moved.grid, moved.loop, moved.master);
            expect(other->tracks[0].regions.front().mappingId != regions.front().mappingId);
        }

        beginTest("An auto-warped drifting recording plays its clicks on the project grid");
        {
            const auto snapshot = ArrangementSnapshot::fromEdit(edit);
            RenderScratch scratch;
            scratch.prepare(blockSize, 1, voices(2));
            const auto& clip = *edit.findClip(clipId);
            const auto timing = edit.getClipTiming();
            const auto samplesPerBeat = 60.0 / projectBpm * sr;
            const auto lastBeat = timing.sourceSecondsToBeat(clip, clicks.back());
            const auto out = renderBlocks(*snapshot, clickSources, scratch, 0.0,
                                          static_cast<int>((lastBeat + 2.0) * samplesPerBeat));

            double worst = 0.0;
            for (size_t n = 1; n + 1 < clicks.size(); ++n)
            {
                const auto beat = std::round(timing.sourceSecondsToBeat(clip, clicks[n]));
                const auto expected = beat * samplesPerBeat;
                const auto onset = onsetNear(out, expected);
                expect(onset >= 0.0, "click " + juce::String(static_cast<int>(n)) + " is missing");
                if (onset >= 0.0)
                    worst = juce::jmax(worst, std::abs(onset - expected));
            }
            expectLessOrEqual(worst, 0.002 * sr, "every click within 2 ms of its grid beat");
        }

        beginTest("Seeking into the middle of a run lands on the grid too");
        {
            const auto snapshot = ArrangementSnapshot::fromEdit(edit);
            RenderScratch scratch;
            scratch.prepare(blockSize, 1, voices(2));
            const auto& clip = *edit.findClip(clipId);
            const auto timing = edit.getClipTiming();
            const auto samplesPerBeat = 60.0 / projectBpm * sr;
            const auto from = std::round(timing.sourceSecondsToBeat(clip, clicks[13])) - 0.5;
            const auto out =
                renderBlocks(*snapshot, clickSources, scratch, from, static_cast<int>(8.0 * samplesPerBeat));
            for (size_t n = 14; n < 20; ++n)
            {
                const auto expected = (std::round(timing.sourceSecondsToBeat(clip, clicks[n])) - from) * samplesPerBeat;
                const auto onset = onsetNear(out, expected);
                expect(onset >= 0.0);
                expectLessOrEqual(std::abs(onset - expected), 0.002 * sr);
            }
        }

        beginTest("A sine plays smoothly across markers: the voice changes its ratio, it doesn't restart");
        {
            const auto tone = makeTone(12.0);
            const std::vector<const SourceAudio*> toneSources{&tone};
            model::Edit toneEdit;
            toneEdit.addTrackWithFile(tempFile("tone.wav"), 12.0, model::BeatGrid(120.0, 0.0, 4));
            const auto id = toneEdit.getTracks().front().clips.front().id;
            toneEdit.setClipWarp(id, true);
            // 2 s plays over 3 beats, then 2 s over 5 beats: rates of 4/3 and 4/5 either side of 2 s.
            toneEdit.setClipWarpMarkers(id, {{0.0, 0.0}, {2.0, 3.0}, {4.0, 8.0}, {12.0, 24.0}});
            const auto snapshot = ArrangementSnapshot::fromEdit(toneEdit);
            expectEquals(static_cast<int>(snapshot->tracks[0].regions.size()), 3);

            RenderScratch scratch;
            scratch.prepare(blockSize, 1, voices(2));
            const auto out = renderBlocks(*snapshot, toneSources, scratch, 0.0, static_cast<int>(5.0 * sr));

            // A 440 Hz sine at 0.5 moves at most about 0.03 a sample; a restart or a jump between two
            // stretchers would step much further.
            const auto markerSamples = {static_cast<int>(1.5 * sr), static_cast<int>(4.0 * sr)};
            for (const auto at : markerSamples)
            {
                float biggestStep = 0.0f;
                for (int i = at - 2048; i < at + 2048; ++i)
                    biggestStep = juce::jmax(biggestStep, std::abs(out.getSample(0, i + 1) - out.getSample(0, i)));
                expectLessThan(biggestStep, 0.12f, "a step at the marker at sample " + juce::String(at));
            }
        }

        beginTest("Rendering across markers neither allocates nor frees");
        {
            const auto snapshot = ArrangementSnapshot::fromEdit(edit);
            RenderScratch scratch;
            scratch.prepare(blockSize, 1, voices(2));
            juce::AudioBuffer<float> out(2, 4 * blockSize);
            constexpr std::array<int, 5> blockSizes{512, 64, 1, 2048, 333};
            double position = 0.0;

            for (int block = 0; block < 20; ++block) // Rubber Band's lazy first allocations
            {
                ArrangementRenderer::Options options;
                options.sampleRate = sr;
                out.clear();
                position =
                    ArrangementRenderer::render(*snapshot, clickSources, scratch, out, 0, blockSize, position, options);
            }

            test::ScopedAllocationCounter counter;
            for (int block = 0; block < 400; ++block)
            {
                ArrangementRenderer::Options options;
                options.sampleRate = sr;
                const int numSamples = blockSizes[static_cast<size_t>(block) % blockSizes.size()];
                if (block % 80 == 0)
                    position = 3.0 * block / 80.0; // a seek into another segment: the voice re-primes
                out.clear();
                position = ArrangementRenderer::render(*snapshot, clickSources, scratch, out, 0, numSamples, position,
                                                       options);
            }
            counter.stop();
            expectEquals(static_cast<int>(counter.getAllocations()), 0, "allocations in render()");
            expectEquals(static_cast<int>(counter.getFrees()), 0, "frees in render()");
        }

        beginTest("An unwarped clip ignores its markers and renders as before");
        {
            const auto tone = makeTone(12.0);
            const std::vector<const SourceAudio*> toneSources{&tone};
            model::Edit plain;
            plain.addTrackWithFile(tempFile("tone.wav"), 12.0, model::BeatGrid(120.0, 0.0, 4));
            const auto id = plain.getTracks().front().clips.front().id;
            const auto before = ArrangementSnapshot::fromEdit(plain);

            plain.setClipWarp(id, true);
            plain.setClipWarpMarkers(id, {{0.0, 0.0}, {2.0, 3.0}, {12.0, 24.0}});
            plain.setClipWarp(id, false);
            const auto after = ArrangementSnapshot::fromEdit(plain);
            expectEquals(static_cast<int>(after->tracks[0].regions.size()), 1);
            expect(!after->hasStretchedRegions());
            expectEquals(after->tracks[0].regions.front().warpSegments, 1);

            RenderScratch a, b;
            a.prepare(blockSize, 1, voices(2));
            b.prepare(blockSize, 1, voices(2));
            const auto length = static_cast<int>(3.0 * sr);
            const auto x = renderBlocks(*before, toneSources, a, 0.0, length);
            const auto y = renderBlocks(*after, toneSources, b, 0.0, length);
            bool identical = true;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < length; ++i)
                    identical = identical && juce::exactlyEqual(x.getSample(ch, i), y.getSample(ch, i));
            expect(identical);
        }
    }
};

static WarpMarkerRenderTests warpMarkerRenderTests;

} // namespace gedit::engine
