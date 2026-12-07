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

#include "../DSP/Analysis/SyntheticTracks.h"
#include "DSP/Analysis/BandSplitter.h"
#include "DSP/Analysis/BandWaveform.h"
#include "DSP/Analysis/TrackAnalyser.h"
#include "Engine/ArrangementRenderer.h"
#include "Engine/OfflineRenderer.h"
#include "Engine/OverviewRenderJob.h"
#include "IO/AudioDecoder.h"
#include "Model/Edit.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace gedit::engine
{

/** End-to-end timing: a synthetic 134 BPM kick track whose kick times are known exactly goes through the real
    pipeline (model::Edit with tempo and bar 1, ArrangementSnapshot, OfflineRenderer, OverviewRenderJob and its
    BandWaveform, and tempo detection). Every kick must start within one overview bin of its grid beat, from the
    first beat to the last of a six-minute edit, after clips are moved and split, and the export must hold the
    source's samples exactly where the timeline puts them. */
class TimingTruthTests : public juce::UnitTest
{
public:
    TimingTruthTests() : juce::UnitTest("Timing truth (end to end)", "GEdit") {}

    static constexpr double rate = 48000.0;
    static constexpr double bpm = 134.0;
    static constexpr int leadInSamples = 6567; // ~137 ms of near-silence before the first kick (bar 1)
    static constexpr double lengthSeconds = 360.0;

    void runTest() override
    {
        dsp::analysis::synthetic::DrumTrack spec;
        spec.bpm = bpm;
        spec.sampleRate = rate;
        spec.channels = 2;
        spec.leadInSeconds = leadInSamples / rate;
        spec.lengthSeconds = lengthSeconds;
        const auto audio = std::make_shared<SourceAudio>();
        audio->buffer = dsp::analysis::synthetic::makeDrumTrack(spec);
        audio->sampleRate = rate;
        const auto lead = spec.leadInSeconds;

        const auto trueGridEdit = [&](model::Edit& edit)
        {
            edit.setSource(juce::File(), lengthSeconds);
            edit.setBeatGrid(model::BeatGrid(bpm, lead));
        };

        beginTest("With the true tempo and bar 1, every kick in the overview is within a bin of its beat line");
        {
            model::Edit edit;
            trueGridEdit(edit);
            const auto& clip = edit.getTracks().front().clips.front();
            expectWithinAbsoluteError(clip.timelineStartBeats, 0.0, 1.0e-9);
            expectWithinAbsoluteError(clip.sourceStartSeconds, lead, 1.0e-9);

            const auto stats = measure(edit, audio, 0.0);
            report("true grid", stats);
            expectGreaterThan(stats.checked, 790);
            expectLessOrEqual(stats.worstPeak, 1);
            expectLessOrEqual(stats.worstLowVsReference, 1);
            expectLessThan(std::abs(stats.meanLowVsReference), 0.5);
        }

        beginTest("The export holds every source sample exactly where the timeline puts it");
        {
            model::Edit edit;
            trueGridEdit(edit);
            const auto snapshot = ArrangementSnapshot::fromEdit(edit);
            OfflineRenderer::Settings settings;
            settings.range = OfflineRenderer::getArrangementRange(*snapshot);
            settings.sampleRate = rate;
            const std::vector<const SourceAudio*> sources{audio.get()};
            juce::AudioBuffer<float> mix;
            expect(OfflineRenderer::render(*snapshot, sources, settings, mix).wasOk());

            // Timeline sample m plays source sample m + leadInSamples (between the clip's 3 ms fades).
            const auto fade = static_cast<int>(std::ceil(ArrangementRenderer::fadeSeconds * rate)) + 1;
            const auto end = juce::jmin(mix.getNumSamples(), audio->buffer.getNumSamples() - leadInSamples) - fade;
            expectGreaterThan(end, static_cast<int>((lengthSeconds - 1.0) * rate));
            float worst = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int m = fade; m < end; ++m)
                    worst = juce::jmax(worst,
                                       std::abs(mix.getSample(ch, m) - audio->buffer.getSample(ch, m + leadInSamples)));
            expectLessThan(worst, 1.0e-5f);
        }

        beginTest("Detected tempo and bar 1 put every kick within a bin of its beat line, late in the edit too");
        {
            dsp::analysis::TrackAnalysis analysis;
            expect(dsp::analysis::analyseTrack(audio->buffer, rate, {}, analysis).wasOk());
            const auto trueSpb = 60.0 / bpm;
            const auto lastBeat = std::floor((lengthSeconds - lead) / trueSpb);
            const auto errorAt = [&](double beat)
            { return analysis.firstBeatSeconds + beat * 60.0 / analysis.bpm - (lead + beat * trueSpb); };
            logMessage("detected " + juce::String(analysis.bpm, 4) + " BPM, bar 1 at " +
                       juce::String(analysis.firstBeatSeconds * 1000.0, 2) + " ms (true " +
                       juce::String(lead * 1000.0, 2) + " ms); grid error at the first beat " +
                       juce::String(errorAt(0.0) * 1000.0, 2) + " ms, at the last " +
                       juce::String(errorAt(lastBeat) * 1000.0, 2) + " ms");
            expectWithinAbsoluteError(errorAt(0.0), 0.0, 0.0025);
            expectWithinAbsoluteError(errorAt(lastBeat), 0.0, 0.0025);

            model::Edit edit;
            edit.setSource(juce::File(), lengthSeconds);
            edit.setBeatGrid(model::BeatGrid(analysis.bpm, analysis.firstBeatSeconds));
            const auto stats = measure(edit, audio, 0.0);
            report("detected grid", stats);
            expectLessOrEqual(stats.worstPeak, 1);
            expectLessOrEqual(stats.worstLowVsReference, 1);
        }

        beginTest("A clip moved half a beat off the grid shows its kicks half a beat off, not on the lines");
        {
            model::Edit edit;
            trueGridEdit(edit);
            edit.moveClip(edit.getTracks().front().clips.front().id, 0.5);

            const auto offGrid = measure(edit, audio, 0.5);
            report("moved +0.5 beat, measured at beat + 0.5", offGrid);
            expectLessOrEqual(offGrid.worstPeak, 1);
            expectLessOrEqual(offGrid.worstLowVsReference, 1);

            // Measured against the beat lines, nothing starts near them.
            const auto onGrid = measure(edit, audio, 0.0);
            expectEquals(onGrid.within1, 0);
        }

        beginTest("Clips moved a bar, or split on bar lines and moved, keep their kicks on the beats");
        {
            model::Edit edit;
            trueGridEdit(edit);
            edit.moveClip(edit.getTracks().front().clips.front().id, 4.0);
            auto stats = measure(edit, audio, 0.0);
            report("moved one bar", stats);
            expectLessOrEqual(stats.worstPeak, 1);
            expectLessOrEqual(stats.worstLowVsReference, 1);

            // Bar 1's accented kick now starts bar 2.
            OverviewRequest request;
            request.snapshot = ArrangementSnapshot::fromEdit(edit);
            request.audio = {audio};
            OverviewResult result;
            expect(OverviewRenderJob::render(request, result).wasOk());
            const auto spb = request.snapshot->secondsPerBeat;
            const auto beatPeak = [&](double beat)
            { return result.waveform.summarise(beat * spb, (beat + 0.1) * spb).peak; };
            expectGreaterThan(beatPeak(4.0), beatPeak(5.0) * 1.3f);
            expectGreaterThan(beatPeak(8.0), beatPeak(7.0) * 1.3f);

            // Split at bar 9 and bar 41 and move the pieces onto later bar lines, leaving gaps.
            model::Edit split;
            trueGridEdit(split);
            split.splitAt(32.0);
            split.splitAt(160.0);
            const auto& clips = split.getTracks().front().clips;
            expectEquals(static_cast<int>(clips.size()), 3);
            const auto middle = clips[1].id, last = clips[2].id;
            split.moveClip(last, 200.0);
            split.moveClip(middle, 48.0);
            stats = measure(split, audio, 0.0);
            report("split and moved", stats);
            expectGreaterThan(stats.checked, 700);
            expectLessOrEqual(stats.worstPeak, 1);
            expectLessOrEqual(stats.worstLowVsReference, 1);
        }

        beginTest("After a silent bar, the music's bar 1 is the timeline's bar 1, so a drop lands on its phrase line");
        {
            // A bar of near-silence, then the music on bar 1, quiet for 8 bars and loud (the drop) from bar 9.
            dsp::analysis::synthetic::DrumTrack song = spec;
            song.leadInSeconds = 4.0 * 60.0 / bpm;
            song.lengthSeconds = 60.0;
            auto songAudio = std::make_shared<SourceAudio>();
            songAudio->buffer = dsp::analysis::synthetic::makeDrumTrack(song);
            songAudio->sampleRate = rate;
            const auto dropSample = static_cast<int>((song.leadInSeconds + 32.0 * 60.0 / bpm - 0.05) * rate);
            songAudio->buffer.applyGain(0, dropSample, 0.3f);

            // As the app loads it: the sound start measured on decoding, the grid from detection.
            const auto soundStart = io::DecodedAudio::findSoundStart(songAudio->buffer, rate);
            dsp::analysis::TrackAnalysis analysis;
            expect(dsp::analysis::analyseTrack(songAudio->buffer, rate, {}, analysis).wasOk());
            expectWithinAbsoluteError(analysis.firstBeatSeconds, song.leadInSeconds, 0.0025);

            const auto dropBeat = [&](double soundStartSeconds)
            {
                model::Edit edit;
                edit.setSource(juce::File(), song.lengthSeconds, soundStartSeconds);
                edit.setBeatGrid(model::BeatGrid(analysis.bpm, analysis.firstBeatSeconds));
                OverviewRequest request;
                request.snapshot = ArrangementSnapshot::fromEdit(edit);
                request.audio = {songAudio};
                OverviewResult result;
                expect(OverviewRenderJob::render(request, result).wasOk());
                const auto& wave = result.waveform;
                for (size_t i = 0; i < wave.bins.size(); ++i)
                    if (wave.bins[i].peak > 0.6f * wave.getPeak())
                        return static_cast<double>(i) * wave.binSeconds / request.snapshot->secondsPerBeat;
                return -1.0;
            };

            // The drop's first kick starts on bar 9's line (beat 32), within a bin...
            const auto binBeats = 0.0025 * bpm / 60.0;
            expectWithinAbsoluteError(dropBeat(soundStart), 32.0, binBeats);
            // ...where keeping the silent bar put it on bar 10, a bar after the phrase line.
            expectWithinAbsoluteError(dropBeat(0.0), 36.0, binBeats);
        }
    }

private:
    struct Stats
    {
        int checked = 0, within1 = 0, worstPeak = 0, worstLow = 0, worstLowVsReference = 0;
        double meanPeak = 0.0, meanLow = 0.0, meanLowVsReference = 0.0;
    };

    /** The low band of the exported mix filtered forwards and then backwards (so with no delay at all), as
        mean square per bin: what the overview's low band should show, in time. */
    static std::vector<float> zeroPhaseLowBins(const ArrangementSnapshot& snapshot, const SourceAudio& audio,
                                               int samplesPerBin)
    {
        OfflineRenderer::Settings settings;
        settings.range = OfflineRenderer::getArrangementRange(snapshot);
        settings.sampleRate = rate;
        const std::vector<const SourceAudio*> sources{&audio};
        juce::AudioBuffer<float> mix;
        OfflineRenderer::render(snapshot, sources, settings, mix);

        const auto n = mix.getNumSamples();
        std::vector<float> low(static_cast<size_t>(n));
        dsp::analysis::BandSplitter splitter;
        splitter.prepare(rate);
        for (int i = 0; i < n; ++i)
            low[static_cast<size_t>(i)] = splitter.process(0.5f * (mix.getSample(0, i) + mix.getSample(1, i))).low;
        splitter.reset();
        for (int i = n - 1; i >= 0; --i)
            low[static_cast<size_t>(i)] = splitter.process(low[static_cast<size_t>(i)]).low;

        std::vector<float> bins(static_cast<size_t>((n + samplesPerBin - 1) / samplesPerBin), 0.0f);
        for (int i = 0; i < n; ++i)
            bins[static_cast<size_t>(i / samplesPerBin)] +=
                low[static_cast<size_t>(i)] * low[static_cast<size_t>(i)] / static_cast<float>(samplesPerBin);
        return bins;
    }

    /** Renders the overview of `edit` and finds, for every beat b of the timeline with a kick near
        b + offsetBeats, how many bins from that time the kick starts: in the peak, and in the low band (where
        the level first reaches half its local maximum). The low band is also compared with a zero-phase
        reference, since a band's energy builds up over the first cycles of a kick. */
    Stats measure(const model::Edit& edit, const std::shared_ptr<SourceAudio>& audio, double offsetBeats)
    {
        OverviewRequest request;
        request.snapshot = ArrangementSnapshot::fromEdit(edit);
        request.audio = {audio};
        OverviewResult result;
        expect(OverviewRenderJob::render(request, result).wasOk());
        const auto& wave = result.waveform;
        const auto binSeconds = wave.binSeconds;
        const auto beatSeconds = request.snapshot->secondsPerBeat;
        const auto numBins = static_cast<long long>(wave.bins.size());
        const auto reference =
            zeroPhaseLowBins(*request.snapshot, *audio, static_cast<int>(std::lround(binSeconds * rate)));

        Stats stats;
        double sumPeak = 0.0, sumLow = 0.0, sumLowVsReference = 0.0;
        const auto beats = static_cast<long long>(wave.getLengthSeconds() / beatSeconds);
        for (long long b = 0; b < beats; ++b)
        {
            const auto t = (static_cast<double>(b) + offsetBeats) * beatSeconds;
            const auto expected = static_cast<long long>(std::floor(t / binSeconds));
            // The kick, not the off-beat hats a half beat either side.
            const auto from = juce::jmax(0LL, static_cast<long long>((t - 0.25 * beatSeconds) / binSeconds));
            const auto to = juce::jmin(numBins, static_cast<long long>((t + 0.25 * beatSeconds) / binSeconds));

            const auto onsetOf = [&](auto value) -> std::pair<long long, float>
            {
                float most = 0.0f;
                for (auto i = from; i < to; ++i)
                    most = juce::jmax(most, value(i));
                for (auto i = from; i < to; ++i)
                    if (value(i) >= 0.5f * most)
                        return {i, most};
                return {to, most};
            };
            const auto [peakBin, peakLevel] = onsetOf([&](auto i) { return wave.bins[static_cast<size_t>(i)].peak; });
            const auto [lowBin, lowLevel] =
                onsetOf([&](auto i) { return std::sqrt(wave.bins[static_cast<size_t>(i)].low); });
            const auto referenceBin = onsetOf(
                                          [&](auto i)
                                          {
                                              return i < static_cast<long long>(reference.size())
                                                         ? std::sqrt(reference[static_cast<size_t>(i)])
                                                         : 0.0f;
                                          })
                                          .first;
            if (peakLevel < 0.3f || lowLevel < 0.03f)
                continue; // no kick here (a gap between clips, or the end)

            const auto peakError = static_cast<int>(peakBin - expected);
            const auto lowError = static_cast<int>(lowBin - expected);
            const auto lowVsReference = static_cast<int>(lowBin - referenceBin);
            sumPeak += peakError;
            sumLow += lowError;
            sumLowVsReference += lowVsReference;
            stats.worstPeak = juce::jmax(stats.worstPeak, std::abs(peakError));
            stats.worstLow = juce::jmax(stats.worstLow, std::abs(lowError));
            stats.worstLowVsReference = juce::jmax(stats.worstLowVsReference, std::abs(lowVsReference));
            stats.within1 += std::abs(peakError) <= 1 ? 1 : 0;
            ++stats.checked;
        }
        if (stats.checked > 0)
        {
            stats.meanPeak = sumPeak / stats.checked;
            stats.meanLow = sumLow / stats.checked;
            stats.meanLowVsReference = sumLowVsReference / stats.checked;
        }
        return stats;
    }

    void report(const juce::String& label, const Stats& s)
    {
        logMessage(label + ": " + juce::String(s.checked) + " kicks; peak starts " + juce::String(s.meanPeak, 2) +
                   " bins from the line on average (worst " + juce::String(s.worstPeak) + "), low band " +
                   juce::String(s.meanLow, 2) + " (worst " + juce::String(s.worstLow) +
                   "), low band vs zero-phase reference " + juce::String(s.meanLowVsReference, 2) + " (worst " +
                   juce::String(s.worstLowVsReference) + ")");
    }
};

static TimingTruthTests timingTruthTests;

} // namespace gedit::engine
