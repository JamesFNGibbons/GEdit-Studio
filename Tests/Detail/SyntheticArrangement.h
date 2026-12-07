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

#pragma once

// A busy synthetic arrangement for the real-time safety tests and the benchmarks: several tracks,
// each with a clip on every bar cut from one of a few in-memory sources, at varied gains and pans.

#include "Engine/ArrangementRenderer.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace gedit::test
{

/** `seconds` of deterministic stereo "music" at `sampleRate`: a few detuned sines with a decaying
    kick-like burst every half second (120 BPM) and some noise, about -6 dBFS. Different `seed`s give
    different material. */
inline juce::AudioBuffer<float> makeMusic(double seconds, double sampleRate, std::uint32_t seed = 1)
{
    const int length = static_cast<int>(seconds * sampleRate);
    juce::AudioBuffer<float> buffer(2, length);
    const double twoPi = juce::MathConstants<double>::twoPi;
    const double root = 110.0 * (1.0 + 0.05 * static_cast<double>(seed % 7));
    const int beatLength = static_cast<int>(sampleRate * 0.5);
    std::uint32_t noise = seed * 2654435761u + 1u;

    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getWritePointer(1);
    for (int i = 0; i < length; ++i)
    {
        const double t = static_cast<double>(i) / sampleRate;
        const double sinceBeat = static_cast<double>(i % beatLength) / sampleRate;
        const double kick = std::exp(-sinceBeat * 30.0) * std::sin(twoPi * 55.0 * sinceBeat);
        const double chord = std::sin(twoPi * root * t) + 0.5 * std::sin(twoPi * root * 1.5 * t) +
                             0.3 * std::sin(twoPi * root * 2.0 * t);
        noise = noise * 1664525u + 1013904223u;
        const double hiss = (static_cast<double>(noise >> 8) / 16777216.0 - 0.5) * 0.05;
        const auto value = static_cast<float>(0.25 * kick + 0.1 * chord + hiss);
        left[i] = value;
        right[i] = value * 0.9f + static_cast<float>(hiss);
    }
    return buffer;
}

/** An arrangement and the audio it plays. Keep it alive while rendering: `sources` points into
    `audio`. */
struct SyntheticArrangement
{
    std::vector<std::unique_ptr<engine::SourceAudio>> audio;
    std::vector<const engine::SourceAudio*> sources; // parallel to snapshot->sources
    std::shared_ptr<const engine::ArrangementSnapshot> snapshot;

    engine::SourceAudioList getSources() const noexcept { return sources; }
};

/** `numTracks` tracks at 120 BPM, each `lengthSeconds` long with a one-bar (2 s) clip on every bar,
    cut from `numSources` sources of `sourceSeconds` each at `sampleRate`. Tracks have different
    volumes and pans; every clip has its own gain and source position. */
inline SyntheticArrangement makeArrangement(int numTracks, double lengthSeconds, double sampleRate, int numSources = 4,
                                            double sourceSeconds = 60.0)
{
    constexpr double barSeconds = 2.0; // 4 beats at 120 BPM
    constexpr double secondsPerBeat = 0.5;

    SyntheticArrangement result;
    std::vector<model::Source> sources;
    for (int s = 0; s < numSources; ++s)
    {
        auto audio = std::make_unique<engine::SourceAudio>();
        audio->buffer = makeMusic(sourceSeconds, sampleRate, static_cast<std::uint32_t>(s + 1));
        audio->sampleRate = sampleRate;
        result.sources.push_back(audio.get());
        result.audio.push_back(std::move(audio));
        sources.push_back(model::Source{juce::Uuid(), juce::File(), sourceSeconds, 120.0, 0.0, 0.0});
    }

    const int barsPerSource = juce::jmax(1, static_cast<int>(sourceSeconds / barSeconds) - 1);
    const int numBars = static_cast<int>(lengthSeconds / barSeconds);
    std::vector<model::Track> tracks;
    for (int t = 0; t < numTracks; ++t)
    {
        model::Track track;
        track.mix.volumeDb = -3.0f - static_cast<float>(t % 6);
        track.mix.pan = static_cast<float>((t % 9) - 4) * 0.2f;
        for (int bar = 0; bar < numBars; ++bar)
        {
            model::Clip clip;
            clip.sourceId = sources[static_cast<size_t>((t + bar) % numSources)].id;
            clip.sourceStartSeconds = static_cast<double>((bar * 7 + t * 3) % barsPerSource) * barSeconds;
            clip.sourceEndSeconds = clip.sourceStartSeconds + barSeconds;
            clip.timelineStartBeats = static_cast<double>(bar) * barSeconds / secondsPerBeat;
            clip.gainDb = static_cast<float>((bar + t) % 5) - 2.0f;
            track.clips.push_back(clip);
        }
        tracks.push_back(std::move(track));
    }

    result.snapshot = engine::ArrangementSnapshot::create(sources, tracks, model::BeatGrid(120.0), {});
    return result;
}

} // namespace gedit::test
