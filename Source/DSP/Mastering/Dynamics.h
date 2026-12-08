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

#include <algorithm>
#include <cmath>

namespace gedit::dsp::dynamics
{

/** Building blocks shared by the compressor, the multiband compressor and the limiter. All stateless (or plain value
    types), real-time safe, any thread. Levels and gains here are in dB unless the name says otherwise. */

/** Level used for silence, so logarithms never see zero. */
inline constexpr double silenceDb = -200.0;

/** 20 log10 |x|, floored at silenceDb. */
[[nodiscard]] inline double amplitudeToDb(double amplitude) noexcept
{
    return amplitude > 1.0e-10 ? 20.0 * std::log10(amplitude) : silenceDb;
}

/** 10 log10 of a mean-square power, floored at silenceDb. */
[[nodiscard]] inline double powerToDb(double power) noexcept
{
    return power > 1.0e-20 ? 10.0 * std::log10(power) : silenceDb;
}

/** 10^(dB / 20). */
[[nodiscard]] inline double dbToAmplitude(double db) noexcept { return std::pow(10.0, db * 0.05); }

/** The static curve of a downward compressor with a soft knee (Giannoulis, Massberg and Reiss, "Digital Dynamic Range
    Compressor Design", JAES 2012): the gain change in dB (always <= 0) for an input level `levelDb`.

    Below the knee nothing happens; above it the output rises 1/ratio dB per dB; inside a knee of `kneeDb` centred on
    the threshold the two are joined by a quadratic. A ratio of 1 never changes the gain. */
[[nodiscard]] inline double compressorGainDb(double levelDb, double thresholdDb, double ratio, double kneeDb) noexcept
{
    const auto over = levelDb - thresholdDb;
    const auto slope = 1.0 / std::max(ratio, 1.0) - 1.0; // <= 0

    if (kneeDb > 1.0e-6 && 2.0 * std::abs(over) <= kneeDb)
    {
        const auto x = over + kneeDb * 0.5;
        return slope * x * x / (2.0 * kneeDb);
    }
    return over > 0.0 ? slope * over : 0.0;
}

/** One-pole smoothing coefficient for a time constant of `milliseconds` at `sampleRate` (0 for an instant jump). */
[[nodiscard]] inline double timeCoefficient(double milliseconds, double sampleRate) noexcept
{
    const auto samples = milliseconds * 0.001 * sampleRate;
    return samples > 1.0e-3 ? std::exp(-1.0 / samples) : 0.0;
}

/** Program-dependent ("auto") release, shared by the compressor and the limiter.

    It keeps a slow (1 s) average of the gain reduction. When the current reduction is much deeper than that average
    the reduction came from a short peak and is released quickly (fastMs); when it matches the average the material is
    being held down steadily and is released slowly (slowMs), which avoids pumping. A plain value type, one per
    channel or band. Audio thread. */
struct AutoRelease
{
    /** Slow average of the gain change in dB (<= 0). */
    double average = 0.0;

    /** Advances the average by one sample and returns the release coefficient to use for envelope value `envelopeDb`.
        `averageCoefficient` is timeCoefficient(1000 ms); fast and slow are the release extremes in ms. */
    double next(double envelopeDb, double averageCoefficient, double fastMs, double slowMs, double sampleRate) noexcept
    {
        average = averageCoefficient * average + (1.0 - averageCoefficient) * envelopeDb;
        const auto sustained = envelopeDb < -0.01 ? std::clamp(average / envelopeDb, 0.0, 1.0) : 1.0;
        return timeCoefficient(fastMs + (slowMs - fastMs) * sustained, sampleRate);
    }

    void reset() noexcept { average = 0.0; }
};

/** Gain-change envelope with separate attack and release: the "smooth decoupled" peak detector of Giannoulis et al.,
    run on the gain change in dB. The release acts on a held copy of the target (it jumps down at once and recovers at
    the release rate), and the attack then smooths that held value. Because the hold rides over the dips between
    waveform peaks, a steady tone settles at the static curve's reduction for its peak level, without the ripple and
    under-reading of a detector that applies attack and release to the instantaneous level. A plain value type, one
    per channel or band. Audio thread. */
struct GainEnvelope
{
    /** The held target in dB (<= 0). */
    double heldDb = 0.0;

    /** The smoothed gain change in dB (<= 0): the value to apply. */
    double envelopeDb = 0.0;

    /** Advances by one sample towards `targetDb` and returns the new envelope value. */
    double next(double targetDb, double attackCoefficient, double releaseCoefficient) noexcept
    {
        heldDb = std::min(targetDb, releaseCoefficient * heldDb + (1.0 - releaseCoefficient) * targetDb);
        envelopeDb = attackCoefficient * envelopeDb + (1.0 - attackCoefficient) * heldDb;
        return envelopeDb;
    }

    void reset() noexcept { heldDb = envelopeDb = 0.0; }
};

} // namespace gedit::dsp::dynamics
