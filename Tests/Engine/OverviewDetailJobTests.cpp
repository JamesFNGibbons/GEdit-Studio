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

#include "Engine/OverviewDetailJob.h"

#include "Engine/OfflineRenderer.h"

#include <atomic>
#include <cmath>
#include <vector>

namespace gedit::engine
{

class OverviewDetailJobTests : public juce::UnitTest
{
public:
    OverviewDetailJobTests() : juce::UnitTest("OverviewDetailJob", "GEdit") {}

    // 120 BPM: one beat = 0.5 s.
    static constexpr double rate = 48000.0;

    void runTest() override
    {
        const juce::Uuid clicksId, noiseId;
        auto clicks = std::make_shared<SourceAudio>(makeClicks());
        auto noise = std::make_shared<SourceAudio>(makeNoise());
        const std::vector<model::Source> sources{{clicksId, juce::File(), 10.0, 120.0, 0.0},
                                                 {noiseId, juce::File(), 10.0, 120.0, 0.0}};

        const auto request = [&](std::vector<model::Track> tracks, double start, double end)
        {
            OverviewDetailRequest r;
            r.mix.snapshot = ArrangementSnapshot::create(sources, tracks, model::BeatGrid(120.0), {});
            r.mix.audio = {clicks, noise};
            r.startSeconds = start;
            r.endSeconds = end;
            return r;
        };
        const auto exportOf = [&](const OverviewDetailRequest& r)
        {
            OfflineRenderer::Settings settings;
            settings.range = OfflineRenderer::getArrangementRange(*r.mix.snapshot);
            settings.sampleRate = rate;
            std::vector<const SourceAudio*> list{clicks.get(), noise.get()};
            juce::AudioBuffer<float> whole;
            expect(OfflineRenderer::render(*r.mix.snapshot, list, settings, whole).wasOk());
            return whole;
        };

        // Three tracks: clicks, and two noise tracks with different volumes and pans, one starting off
        // the sample grid's beat lines (beat 3.3713), so source positions are fractional.
        const std::vector<model::Track> mix{track({clip(clicksId, 0.5, 4.0, 2.0)}),
                                            track({clip(noiseId, 0.0, 6.0, 0.0)}, -3.0f),
                                            track({clip(noiseId, 2.0, 5.0, 3.3713)}, -6.0f, 0.5f)};

        beginTest("The range render matches a full export render sample for sample");
        {
            const auto r = request(mix, 1.2345, 3.21);
            OverviewDetail detail;
            expect(OverviewDetailJob::render(r, detail).wasOk());
            expectEquals(detail.sampleRate, rate);
            expect(detail.startSample <= static_cast<juce::int64>(1.2345 * rate));
            expect(detail.getEndSample() >= static_cast<juce::int64>(3.21 * rate));

            const auto whole = exportOf(r);
            expect(detail.getEndSample() <= whole.getNumSamples());
            float worst = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < detail.audio.getNumSamples(); ++i)
                    worst = juce::jmax(worst, std::abs(detail.audio.getSample(ch, i) -
                                                       whole.getSample(ch, static_cast<int>(detail.startSample) + i)));
            // Identical but for the last bits of the fractional playhead (the start beat is rounded), which
            // move a sample by about 1e-7 where a clip plays from between source samples.
            expectLessThan(worst, 1.0e-6f);
        }

        beginTest("A click sits on its exact timeline sample, and nowhere else");
        {
            // The clip starts at beat 2 (1 s) and plays the source from 0.5 s: its click at 1 s plays
            // at 1.5 s, timeline sample 72000.
            const auto r = request({track({clip(clicksId, 0.5, 4.0, 2.0)})}, 1.4, 1.6);
            OverviewDetail detail;
            expect(OverviewDetailJob::render(r, detail).wasOk());
            const auto clickIndex = static_cast<int>(72000 - detail.startSample);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < detail.audio.getNumSamples(); ++i)
                {
                    const auto value = detail.audio.getSample(ch, i);
                    if (i == clickIndex)
                        expectWithinAbsoluteError(value, 0.9f, 1.0e-6f);
                    else if (std::abs(value) > 1.0e-7f)
                        expect(false, "unexpected sound at sample " + juce::String(i));
                }
        }

        beginTest("Its bins line up with the whole-mix overview's and give the same colours");
        {
            const auto r = request(mix, 1.0, 2.0);
            OverviewDetail detail;
            expect(OverviewDetailJob::render(r, detail).wasOk());
            OverviewResult whole;
            expect(OverviewRenderJob::render(r.mix, whole).wasOk());

            const auto samplesPerBin = juce::roundToInt(whole.waveform.binSeconds * rate);
            expectEquals(static_cast<int>(detail.startSample % samplesPerBin), 0);
            expectWithinAbsoluteError(detail.bands.binSeconds, whole.waveform.binSeconds, 1.0e-12);

            const auto firstBin = static_cast<size_t>(detail.startSample / samplesPerBin);
            float worstPeak = 0.0f, worstBand = 0.0f;
            for (auto t = 1.0; t < 2.0; t += whole.waveform.binSeconds)
            {
                const auto i = static_cast<size_t>(std::floor(t * rate / samplesPerBin));
                const auto& a = whole.waveform.bins[i];
                const auto& b = detail.bands.bins[i - firstBin];
                worstPeak = juce::jmax(worstPeak, std::abs(a.peak - b.peak));
                worstBand = juce::jmax(worstBand, std::abs(a.low - b.low) / juce::jmax(1.0e-6f, a.low),
                                       std::abs(a.high - b.high) / juce::jmax(1.0e-6f, a.high));
            }
            expectLessThan(worstPeak, 1.0e-5f);
            expectLessThan(worstBand, 0.02f); // filters warmed up from a different start
        }

        beginTest("Mute and volume are heard as an export hears them");
        {
            const auto peakOf = [&](std::vector<model::Track> tracks)
            {
                OverviewDetail detail;
                expect(OverviewDetailJob::render(request(std::move(tracks), 1.4, 1.6), detail).wasOk());
                return detail.audio.getMagnitude(0, detail.audio.getNumSamples());
            };
            expectWithinAbsoluteError(peakOf({track({clip(clicksId, 0.5, 4.0, 2.0)})}), 0.9f, 1.0e-6f);
            expectEquals(peakOf({track({clip(clicksId, 0.5, 4.0, 2.0)}, 0.0f, 0.0f, true)}), 0.0f);
            expectWithinAbsoluteError(peakOf({track({clip(clicksId, 0.5, 4.0, 2.0)}, -6.0f)}), 0.9f * 0.501187f,
                                      1.0e-3f);
        }

        beginTest("Empty arrangements and ranges give an empty result; cancelling stops it");
        {
            OverviewDetail detail;
            expect(OverviewDetailJob::render(request({}, 0.0, 1.0), detail).wasOk());
            expectEquals(detail.audio.getNumSamples(), 0);
            expect(OverviewDetailJob::render(request(mix, 2.0, 2.0), detail).wasOk());
            expectEquals(detail.audio.getNumSamples(), 0);

            std::atomic<bool> cancel{true};
            expect(core::Job::isCancelledResult(OverviewDetailJob::render(request(mix, 0.0, 1.0), detail, &cancel)));

            OverviewDetailJob job(request(mix, 0.0, 1.0));
            auto slot = job.getResultSlot();
            core::JobContext context;
            expect(job.run(context).wasOk());
            expect(*slot != nullptr && (*slot)->audio.getNumSamples() > 0);
        }
    }

private:
    /** 10 s of silence with 0.9 clicks at 1 s and 2.5 s. */
    static SourceAudio makeClicks()
    {
        SourceAudio s;
        s.sampleRate = rate;
        s.buffer.setSize(2, static_cast<int>(10.0 * rate));
        s.buffer.clear();
        for (const auto seconds : {1.0, 2.5})
            for (int ch = 0; ch < 2; ++ch)
                s.buffer.setSample(ch, static_cast<int>(seconds * rate), 0.9f);
        return s;
    }

    static SourceAudio makeNoise()
    {
        SourceAudio s;
        s.sampleRate = rate;
        s.buffer.setSize(2, static_cast<int>(10.0 * rate));
        juce::Random random(7);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < s.buffer.getNumSamples(); ++i)
                s.buffer.setSample(ch, i, random.nextFloat() * 1.2f - 0.6f);
        return s;
    }

    static model::Clip clip(const juce::Uuid& source, double srcStart, double srcEnd, double startBeats)
    {
        model::Clip c;
        c.sourceId = source;
        c.sourceStartSeconds = srcStart;
        c.sourceEndSeconds = srcEnd;
        c.timelineStartBeats = startBeats;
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
};

static OverviewDetailJobTests overviewDetailJobTests;

} // namespace gedit::engine
