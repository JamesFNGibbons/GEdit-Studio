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

#pragma once

#include "DSP/Framework/EffectRegistry.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>

namespace gedit::engine
{

/** What a loudness measurement of a whole render found. */
struct LoudnessMeasurement
{
    float integratedLufs = -100.0f; ///< -100 or below: silent
    float truePeakDb = -100.0f;
    float loudnessRange = 0.0f;

    bool isSilent() const noexcept { return !(integratedLufs > -70.0f); }
};

/** Loudness-normalised export: bring a render to a target integrated loudness (LUFS) without its true
    peak going over a ceiling (dBTP). Two passes: measure, then apply the gain, and a limiter only if
    the gain would push the true peak over the ceiling (a final safety trim catches what the limiter
    leaves over).

    plan() and safetyTrimDb() are the pure maths (tested on their own); measure() and limit() do the
    work on a buffer. Static only; any thread except the audio thread (they allocate). */
class LoudnessNormalisation
{
public:
    /** The most gain normalisation applies either way, in dB. */
    static constexpr float maxGainDb = 30.0f;
    /** How far over the ceiling the true peak may go before a limiter is used, in dB. */
    static constexpr float ceilingTolerance = 0.05f;

    struct Plan
    {
        float gainDb = 0.0f;             ///< to apply to the whole render
        bool needsLimiter = false;       ///< the gain alone would take the true peak over the ceiling
        float expectedTruePeakDb = 0.0f; ///< the true peak after the gain, before any limiting
    };

    /** The gain to reach `targetLufs` from `measuredLufs` (limited to ±maxGainDb; 0 for silence), and
        whether the true peak would then pass `ceilingDb`. */
    static Plan plan(float measuredLufs, float measuredTruePeakDb, float targetLufs, float ceilingDb) noexcept;

    /** The gain (0 or negative) that brings `truePeakDb` down to `ceilingDb`. */
    static float safetyTrimDb(float truePeakDb, float ceilingDb) noexcept;

    /** Integrated loudness, loudness range and true peak of a stereo (or mono) buffer, with
        dsp::LoudnessMeter. `cancel` is polled between blocks. */
    static LoudnessMeasurement measure(const juce::AudioBuffer<float>& buffer, double sampleRate,
                                       const std::atomic<bool>* cancel = nullptr);

    /** Runs the buffer through the registry's limiter (engine::mastering::limiterId) with its ceiling
        set to `ceilingDb`, latency compensated. Returns false, leaving the buffer alone, if there is
        no limiter. */
    static bool limit(juce::AudioBuffer<float>& buffer, double sampleRate, float ceilingDb,
                      const dsp::EffectRegistry& registry = dsp::EffectRegistry::instance());

private:
    LoudnessNormalisation() = delete;
};

} // namespace gedit::engine
