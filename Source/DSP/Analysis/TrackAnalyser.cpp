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

#include "DSP/Analysis/TrackAnalyser.h"

#include "DSP/Analysis/BeatFollower.h"
#include "DSP/Analysis/FeatureExtractor.h"

namespace gedit::dsp::analysis
{

namespace
{

constexpr double minimumSeconds = 1.0;
constexpr float extractionShare = 0.85f; // share of the progress bar spent extracting features

bool cancelled(const std::atomic<bool>* flag) noexcept
{
    return flag != nullptr && flag->load(std::memory_order_relaxed);
}

} // namespace

juce::String AnalysisOptions::getFingerprint() const
{
    // FNV-1a over the options' text form: stable across runs and platforms.
    const auto text = juce::String(tempo.minBpm, 6) + "|" + juce::String(tempo.maxBpm, 6) + "|" +
                      juce::String(tempo.preferredBpm, 6) + "|" + juce::String(tempo.doubleTempoThreshold, 6) + "|" +
                      juce::String(tempo.maxCandidates) + "|" + juce::String(beats.beatsPerBar) + "|" +
                      juce::String(beats.accentThreshold, 6) + "|" + juce::String(static_cast<int>(keyProfile)) + "|" +
                      juce::String(detectKey ? 1 : 0) + "|" + juce::String(analysisSampleRate, 6);
    auto hash = static_cast<juce::uint64>(14695981039346656037ull);
    for (const auto c : text.toStdString())
    {
        hash ^= static_cast<juce::uint8>(c);
        hash *= 1099511628211ull;
    }
    return juce::String::toHexString(static_cast<juce::int64>(hash)).paddedLeft('0', 16);
}

juce::Result TrackAnalyser::analyse(const juce::AudioBuffer<float>& audio, double sampleRate, TrackAnalysis& result,
                                    const std::atomic<bool>* shouldCancel, const ProgressCallback& onProgress) const
{
    const auto cancelledResult = [] { return juce::Result::fail("Analysis was cancelled."); };
    const auto report = [&onProgress](float value)
    {
        if (onProgress)
            onProgress(value);
    };

    if (audio.getNumChannels() <= 0 || audio.getNumSamples() <= 0 || !(sampleRate > 0.0))
        return juce::Result::fail("There is no audio to analyse.");
    if (audio.getNumSamples() < sampleRate * minimumSeconds)
        return juce::Result::fail("The audio is too short to analyse.");

    report(0.0f);
    const FeatureExtractor extractor(FeatureExtractor::Options{options.analysisSampleRate, extractionShare});
    const auto features = extractor.extract(audio, sampleRate, shouldCancel, onProgress);
    if (cancelled(shouldCancel))
        return cancelledResult();
    if (!features.has_value())
        return juce::Result::fail("The audio could not be analysed.");
    if (features->isSilent)
        return juce::Result::fail("The audio is silent.");
    report(extractionShare);

    TrackAnalysis analysis;
    analysis.audioStartSeconds = features->audibleStartSeconds;

    const auto tempo = TempoDetector(options.tempo).detect(*features, shouldCancel);
    if (cancelled(shouldCancel))
        return cancelledResult();
    report(0.95f);

    if (tempo.isValid())
    {
        analysis.bpm = tempo.bpm;
        analysis.tempoConfidence = tempo.confidence;
        analysis.tempoCandidates = tempo.candidates;

        auto grid = BeatTracker(options.beats).track(*features, tempo.bpm);
        if (grid.isValid())
        {
            analysis.firstBeatSeconds = grid.firstDownbeatSeconds;
            analysis.trackedBeatTimes = BeatFollower::followBeats(*features, grid);
            analysis.beatTimes = std::move(grid.beatTimes);
            analysis.downbeatFromAccents = grid.downbeatFromAccents;
            analysis.downbeatConfidence = grid.downbeatConfidence;
        }
    }

    analysis.transientTimes = BeatFollower::findTransients(*features);

    if (options.detectKey)
    {
        const auto key = KeyDetector(options.keyProfile).detect(*features);
        if (key.isValid())
        {
            analysis.key = key.key;
            analysis.keyConfidence = key.confidence;
        }
    }

    if (cancelled(shouldCancel))
        return cancelledResult();

    result = std::move(analysis);
    report(1.0f);
    return juce::Result::ok();
}

juce::Result analyseTrack(const juce::AudioBuffer<float>& audio, double sampleRate, const AnalysisOptions& options,
                          TrackAnalysis& result, const std::atomic<bool>* shouldCancel,
                          const ProgressCallback& onProgress)
{
    return TrackAnalyser(options).analyse(audio, sampleRate, result, shouldCancel, onProgress);
}

} // namespace gedit::dsp::analysis
