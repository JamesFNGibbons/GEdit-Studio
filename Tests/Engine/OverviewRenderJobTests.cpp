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

#include "Engine/OverviewRenderJob.h"

#include "Engine/OfflineRenderer.h"

#include <atomic>
#include <cmath>
#include <vector>

namespace gedit::engine
{

class OverviewRenderJobTests : public juce::UnitTest
{
public:
    OverviewRenderJobTests() : juce::UnitTest("OverviewRenderJob", "GEdit") {}

    // 120 BPM: one beat = 0.5 s.
    static constexpr double rate = 48000.0;

    void runTest() override
    {
        const juce::Uuid clicksId, noiseId;
        auto clicks = std::make_shared<SourceAudio>(makeClicks());
        auto noise = std::make_shared<SourceAudio>(makeNoise());
        const std::vector<model::Source> sources{{clicksId, juce::File(), 10.0, 120.0, 0.0},
                                                 {noiseId, juce::File(), 10.0, 120.0, 0.0}};

        auto request = [&](std::vector<model::Track> tracks, model::MasterMix master = {})
        {
            OverviewRequest r;
            r.snapshot = ArrangementSnapshot::create(sources, tracks, model::BeatGrid(120.0), {}, master);
            r.audio = {clicks, noise};
            return r;
        };

        beginTest("A click lands in the bin of its timeline position, where the clip put it");
        {
            // The clip starts at beat 2 (1 s) and plays the source from 0.5 s, so the source's clicks
            // at 1 s and 2.5 s play at 1.5 s and 3 s.
            OverviewResult out;
            expect(OverviewRenderJob::render(request({track({clip(clicksId, 0.5, 4.0, 2.0)})}), out).wasOk());
            expectEquals(out.sampleRate, rate);

            const auto& wave = out.waveform;
            expect(wave.binSeconds > 0.0 && wave.binSeconds < 0.003);
            expectWithinAbsoluteError(wave.getLengthSeconds(), 4.5, wave.binSeconds);

            const auto binOf = [&](double seconds)
            { return static_cast<size_t>(std::floor(seconds * rate) / std::round(wave.binSeconds * rate)); };
            for (size_t i = 0; i < wave.bins.size(); ++i)
            {
                const bool isClick = i == binOf(1.5) || i == binOf(3.0);
                if (isClick)
                    expectWithinAbsoluteError(wave.bins[i].peak, 0.9f, 1.0e-4f);
                else if (wave.bins[i].peak > 1.0e-6f)
                    expect(false, "unexpected sound in bin " + juce::String(static_cast<int>(i)));
            }
        }

        beginTest("The waveform matches analysing a one-piece OfflineRenderer export of the same mix");
        {
            // Two tracks over several render pieces, one turned down and panned.
            const auto r = request(
                {track({clip(noiseId, 0.0, 6.0, 0.0)}, -3.0f), track({clip(noiseId, 2.0, 5.0, 3.0)}, -6.0f, 0.5f)});
            OverviewResult out;
            expect(OverviewRenderJob::render(r, out).wasOk());

            OfflineRenderer::Settings settings;
            settings.range = OfflineRenderer::getArrangementRange(*r.snapshot);
            settings.sampleRate = rate;
            std::vector<const SourceAudio*> list{clicks.get(), noise.get()};
            juce::AudioBuffer<float> whole;
            expect(OfflineRenderer::render(*r.snapshot, list, settings, whole).wasOk());
            dsp::analysis::BandWaveformAnalyser analyser;
            analyser.prepare(rate, r.binSeconds);
            analyser.process(whole.getReadPointer(0), whole.getReadPointer(1), whole.getNumSamples());
            const auto expected = analyser.finish();

            expectEquals(static_cast<int>(out.waveform.bins.size()), static_cast<int>(expected.bins.size()));
            float worst = 0.0f;
            for (size_t i = 0; i < juce::jmin(out.waveform.bins.size(), expected.bins.size()); ++i)
                worst = juce::jmax(worst, std::abs(out.waveform.bins[i].peak - expected.bins[i].peak),
                                   std::abs(out.waveform.bins[i].low - expected.bins[i].low));
            expectLessThan(worst, 1.0e-4f);
        }

        beginTest("Mute, track volume and master volume are heard as playback hears them");
        {
            const auto peakOf = [&](const OverviewRequest& r)
            {
                OverviewResult out;
                expect(OverviewRenderJob::render(r, out).wasOk());
                return out.waveform.getPeak();
            };
            const auto clickTrack = [&](float volumeDb = 0.0f, bool muted = false)
            { return track({clip(clicksId, 0.0, 3.0, 0.0)}, volumeDb, 0.0f, muted); };

            expectWithinAbsoluteError(peakOf(request({clickTrack()})), 0.9f, 1.0e-4f);
            expectEquals(peakOf(request({clickTrack(0.0f, true)})), 0.0f);
            expectWithinAbsoluteError(peakOf(request({clickTrack(-6.0f)})), 0.9f * 0.501187f, 1.0e-3f);
            model::MasterMix master;
            master.volumeDb = -6.0f;
            expectWithinAbsoluteError(peakOf(request({clickTrack()}, master)), 0.9f * 0.501187f, 1.0e-3f);
        }

        beginTest("While rendering, partial waveforms grow and each is the start of the final one");
        {
            // 3 s of noise: several render pieces, so several partials when they aren't throttled.
            const auto r = request({track({clip(noiseId, 0.0, 6.0, 0.0)})});
            std::vector<std::shared_ptr<const OverviewResult>> partials;
            OverviewResult out;
            expect(OverviewRenderJob::render(
                       r, out, nullptr, {},
                       [&](std::shared_ptr<const OverviewResult> soFar) { partials.push_back(std::move(soFar)); }, 0.0)
                       .wasOk());

            expectGreaterThan(static_cast<int>(partials.size()), 1);
            size_t previous = 0;
            for (const auto& p : partials)
            {
                expect(p != nullptr && p->snapshot == r.snapshot);
                expectWithinAbsoluteError(p->sampleRate, rate, 1.0e-9);
                expectWithinAbsoluteError(p->waveform.binSeconds, out.waveform.binSeconds, 1.0e-12);
                expectGreaterThan(p->waveform.bins.size(), previous);
                expectLessThan(p->waveform.bins.size(), out.waveform.bins.size());
                previous = p->waveform.bins.size();

                float worst = 0.0f;
                for (size_t i = 0; i < p->waveform.bins.size(); ++i)
                    worst = juce::jmax(worst, std::abs(p->waveform.bins[i].peak - out.waveform.bins[i].peak),
                                       std::abs(p->waveform.bins[i].low - out.waveform.bins[i].low));
                expectLessThan(worst, 1.0e-9f);
            }

            // The job publishes them for the overview through its partial slot.
            OverviewRenderJob job(r);
            auto slot = job.getPartialSlot();
            expect(slot->take() == nullptr);
            slot->publish(partials.front());
            expect(slot->take() == partials.front());
            expect(slot->take() == nullptr);
        }

        beginTest("An empty arrangement gives an empty waveform");
        {
            OverviewResult out;
            expect(OverviewRenderJob::render(request({}), out).wasOk());
            expect(out.waveform.bins.empty());
            expect(OverviewRenderJob::render(OverviewRequest{}, out).wasOk());
            expect(out.waveform.bins.empty());
        }

        beginTest("Cancelling stops the render; the job keeps no result");
        {
            std::atomic<bool> cancel{true};
            OverviewResult out;
            const auto r = request({track({clip(noiseId, 0.0, 6.0, 0.0)})});
            expect(core::Job::isCancelledResult(OverviewRenderJob::render(r, out, &cancel)));

            OverviewRenderJob job(r);
            core::JobContext context;
            context.cancel();
            expect(core::Job::isCancelledResult(job.run(context)));
            expect(job.getResult() == nullptr);

            OverviewRenderJob finished(r);
            core::JobContext running;
            expect(finished.run(running).wasOk());
            expect(finished.getResult() != nullptr && !finished.getResult()->waveform.bins.empty());
            expectWithinAbsoluteError(running.getProgress(), 1.0, 1.0e-9);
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
        juce::Random random(42);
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

static OverviewRenderJobTests overviewRenderJobTests;

} // namespace gedit::engine
