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

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <cmath>
#include <vector>

namespace gedit::dsp::analysis::synthetic
{

/** A synthetic four-to-the-floor drum loop for analysis tests. */
struct DrumTrack
{
    double bpm = 124.0;
    double leadInSeconds = 0.0;  ///< digital near-silence before the first kick
    double lengthSeconds = 30.0; ///< total length, lead-in included
    double sampleRate = 44100.0;
    int channels = 1;
    int firstBeatInBar = 0;      ///< bar position (0 = downbeat) of the first kick
    bool accentDownbeats = true; ///< louder kick plus a bass note on beat 1
    bool offbeatHats = true;
    float noiseLevel = 0.02f; ///< white noise while the music plays
    juce::int64 seed = 1;

    double beatSeconds() const { return 60.0 / bpm; }

    /** Time of the first downbeat (the first kick, or the first beat 1 after a pickup). */
    double firstDownbeat() const { return leadInSeconds + ((4 - firstBeatInBar) % 4) * beatSeconds(); }
};

/** Adds a kick drum (pitch sweep 150 -> 50 Hz, ~80 ms decay) starting at `start` seconds. */
inline void addKick(std::vector<float>& out, double rate, double start, float gain)
{
    const auto first = static_cast<size_t>(std::llround(start * rate));
    const auto length = static_cast<size_t>(0.3 * rate);
    double phase = 0.0;
    for (size_t i = 0; i < length && first + i < out.size(); ++i)
    {
        const auto t = static_cast<double>(i) / rate;
        const auto hz = 50.0 + 100.0 * std::exp(-t / 0.03);
        phase += juce::MathConstants<double>::twoPi * hz / rate;
        out[first + i] += gain * static_cast<float>(std::exp(-t / 0.08) * std::sin(phase));
    }
}

/** Adds a bass note (55 Hz sine, ~0.3 s) starting at `start` seconds. */
inline void addBass(std::vector<float>& out, double rate, double start, float gain)
{
    const auto first = static_cast<size_t>(std::llround(start * rate));
    const auto length = static_cast<size_t>(0.35 * rate);
    for (size_t i = 0; i < length && first + i < out.size(); ++i)
    {
        const auto t = static_cast<double>(i) / rate;
        const auto envelope = std::min(1.0, t / 0.005) * std::exp(-t / 0.15);
        out[first + i] += gain * static_cast<float>(envelope * std::sin(juce::MathConstants<double>::twoPi * 55.0 * t));
    }
}

/** Adds a closed hi-hat (high-passed noise burst, ~15 ms decay) starting at `start` seconds. */
inline void addHat(std::vector<float>& out, double rate, double start, float gain, juce::Random& random)
{
    const auto first = static_cast<size_t>(std::llround(start * rate));
    const auto length = static_cast<size_t>(0.06 * rate);
    float previous = 0.0f;
    for (size_t i = 0; i < length && first + i < out.size(); ++i)
    {
        const auto t = static_cast<double>(i) / rate;
        const auto noise = random.nextFloat() * 2.0f - 1.0f;
        out[first + i] += gain * static_cast<float>(std::exp(-t / 0.015)) * (noise - previous) * 0.5f;
        previous = noise;
    }
}

/** Renders `spec` into a buffer (every channel gets the same signal). */
inline juce::AudioBuffer<float> makeDrumTrack(const DrumTrack& spec)
{
    const auto rate = spec.sampleRate;
    std::vector<float> mono(static_cast<size_t>(spec.lengthSeconds * rate), 0.0f);
    juce::Random random(spec.seed);

    const auto beat = spec.beatSeconds();
    for (int n = 0;; ++n)
    {
        const auto time = spec.leadInSeconds + n * beat;
        if (time >= spec.lengthSeconds)
            break;
        const auto isDownbeat = (spec.firstBeatInBar + n) % 4 == 0;
        const auto accented = spec.accentDownbeats && isDownbeat;
        addKick(mono, rate, time, accented ? 0.9f : 0.5f);
        if (accented)
            addBass(mono, rate, time, 0.3f);
        if (spec.offbeatHats)
            addHat(mono, rate, time + beat / 2.0, 0.25f, random);
    }

    const auto musicStart = static_cast<size_t>(spec.leadInSeconds * rate);
    for (size_t i = 0; i < mono.size(); ++i)
    {
        const auto level = i >= musicStart ? spec.noiseLevel : 1.0e-5f;
        mono[i] += level * (random.nextFloat() * 2.0f - 1.0f);
    }

    juce::AudioBuffer<float> buffer(spec.channels, static_cast<int>(mono.size()));
    for (int channel = 0; channel < spec.channels; ++channel)
        buffer.copyFrom(channel, 0, mono.data(), static_cast<int>(mono.size()));
    return buffer;
}

/** Adds a harmonic tone (4 harmonics, 1/h amplitudes) for MIDI note `note` over [start, start + seconds). */
inline void addTone(std::vector<float>& out, double rate, double start, double seconds, int note, float gain)
{
    const auto hz = 440.0 * std::pow(2.0, (note - 69) / 12.0);
    const auto first = static_cast<size_t>(start * rate);
    const auto length = static_cast<size_t>(seconds * rate);
    for (size_t i = 0; i < length && first + i < out.size(); ++i)
    {
        const auto t = static_cast<double>(i) / rate;
        const auto envelope = std::min({1.0, t / 0.02, (seconds - t) / 0.05});
        double value = 0.0;
        for (int h = 1; h <= 4; ++h)
            value += std::sin(juce::MathConstants<double>::twoPi * hz * h * t) / h;
        out[first + i] += gain * static_cast<float>(envelope * value);
    }
}

/** A I-IV-V-I (major) or i-iv-V-i (minor, harmonic V) progression in the given key, two seconds per chord, each
    chord voiced around octave 3 with the root doubled in the bass, repeated `repeats` times. */
inline juce::AudioBuffer<float> makeCadence(int tonic, bool minor, double rate = 44100.0, int repeats = 2)
{
    const std::array<std::array<int, 3>, 4> major = {{{0, 4, 7}, {5, 9, 12}, {7, 11, 14}, {0, 4, 7}}};
    const std::array<std::array<int, 3>, 4> minorChords = {{{0, 3, 7}, {5, 8, 12}, {7, 11, 14}, {0, 3, 7}}};
    const auto& chords = minor ? minorChords : major;

    constexpr double chordSeconds = 2.0;
    std::vector<float> mono(static_cast<size_t>(chordSeconds * 4 * repeats * rate), 0.0f);
    const auto root = 48 + tonic;
    for (int r = 0; r < repeats; ++r)
        for (size_t c = 0; c < chords.size(); ++c)
        {
            const auto start = (r * 4 + static_cast<int>(c)) * chordSeconds;
            for (auto interval : chords[c])
                addTone(mono, rate, start, chordSeconds, root + interval, 0.12f);
            addTone(mono, rate, start, chordSeconds, root + chords[c][0] - 12, 0.12f);
        }

    juce::AudioBuffer<float> buffer(1, static_cast<int>(mono.size()));
    buffer.copyFrom(0, 0, mono.data(), static_cast<int>(mono.size()));
    return buffer;
}

} // namespace gedit::dsp::analysis::synthetic
