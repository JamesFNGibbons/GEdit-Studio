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
#include <complex>
#include <numbers>

namespace gedit::dsp
{

/** Coefficients of one second-order IIR section, normalised so a0 = 1:

        y[n] = b0 x[n] + b1 x[n-1] + b2 x[n-2] - a1 y[n-1] - a2 y[n-2]

    The designs are Robert Bristow-Johnson's "Audio EQ Cookbook" (bilinear transform with the centre frequency
    pre-warped, so the gain at the design frequency is exact). Plain value type: stateless, real-time safe, any thread.

    Linear interpolation between two stable sections is always stable (the stability region of (a1, a2) is a
    triangle, which is convex), which is what makes per-sample coefficient smoothing safe. */
struct BiquadCoefficients
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    /** A section that passes its input through unchanged. */
    [[nodiscard]] static constexpr BiquadCoefficients identity() noexcept { return {1.0, 0.0, 0.0, 0.0, 0.0}; }

    /** Second-order low-pass. Q = 1/sqrt(2) is Butterworth (-3 dB at `frequency`). */
    [[nodiscard]] static BiquadCoefficients lowPass(double sampleRate, double frequency, double q) noexcept
    {
        const auto w = Warp(sampleRate, frequency, q);
        const auto b = (1.0 - w.cosine) * 0.5;
        return normalise(b, 1.0 - w.cosine, b, 1.0 + w.alpha, -2.0 * w.cosine, 1.0 - w.alpha);
    }

    /** Second-order high-pass. Q = 1/sqrt(2) is Butterworth (-3 dB at `frequency`). */
    [[nodiscard]] static BiquadCoefficients highPass(double sampleRate, double frequency, double q) noexcept
    {
        const auto w = Warp(sampleRate, frequency, q);
        const auto b = (1.0 + w.cosine) * 0.5;
        return normalise(b, -(1.0 + w.cosine), b, 1.0 + w.alpha, -2.0 * w.cosine, 1.0 - w.alpha);
    }

    /** Second-order all-pass: unity magnitude, 180 degrees of phase shift at `frequency`. */
    [[nodiscard]] static BiquadCoefficients allPass(double sampleRate, double frequency, double q) noexcept
    {
        const auto w = Warp(sampleRate, frequency, q);
        return normalise(1.0 - w.alpha, -2.0 * w.cosine, 1.0 + w.alpha, 1.0 + w.alpha, -2.0 * w.cosine, 1.0 - w.alpha);
    }

    /** Notch (band-reject): zero gain at `frequency`, bandwidth set by Q. */
    [[nodiscard]] static BiquadCoefficients notch(double sampleRate, double frequency, double q) noexcept
    {
        const auto w = Warp(sampleRate, frequency, q);
        return normalise(1.0, -2.0 * w.cosine, 1.0, 1.0 + w.alpha, -2.0 * w.cosine, 1.0 - w.alpha);
    }

    /** Peaking (bell) filter: exactly `gainDb` at `frequency`, 0 dB far from it. */
    [[nodiscard]] static BiquadCoefficients bell(double sampleRate, double frequency, double q, double gainDb) noexcept
    {
        const auto w = Warp(sampleRate, frequency, q);
        const auto a = std::pow(10.0, gainDb / 40.0);
        return normalise(1.0 + w.alpha * a, -2.0 * w.cosine, 1.0 - w.alpha * a, 1.0 + w.alpha / a, -2.0 * w.cosine,
                         1.0 - w.alpha / a);
    }

    /** Low shelf: `gainDb` below `frequency`, 0 dB above, half the gain (in dB) at `frequency`. */
    [[nodiscard]] static BiquadCoefficients lowShelf(double sampleRate, double frequency, double q,
                                                     double gainDb) noexcept
    {
        const auto w = Warp(sampleRate, frequency, q);
        const auto a = std::pow(10.0, gainDb / 40.0);
        const auto s = 2.0 * std::sqrt(a) * w.alpha;
        return normalise(a * ((a + 1.0) - (a - 1.0) * w.cosine + s), 2.0 * a * ((a - 1.0) - (a + 1.0) * w.cosine),
                         a * ((a + 1.0) - (a - 1.0) * w.cosine - s), (a + 1.0) + (a - 1.0) * w.cosine + s,
                         -2.0 * ((a - 1.0) + (a + 1.0) * w.cosine), (a + 1.0) + (a - 1.0) * w.cosine - s);
    }

    /** High shelf: `gainDb` above `frequency`, 0 dB below, half the gain (in dB) at `frequency`. */
    [[nodiscard]] static BiquadCoefficients highShelf(double sampleRate, double frequency, double q,
                                                      double gainDb) noexcept
    {
        const auto w = Warp(sampleRate, frequency, q);
        const auto a = std::pow(10.0, gainDb / 40.0);
        const auto s = 2.0 * std::sqrt(a) * w.alpha;
        return normalise(a * ((a + 1.0) + (a - 1.0) * w.cosine + s), -2.0 * a * ((a - 1.0) + (a + 1.0) * w.cosine),
                         a * ((a + 1.0) + (a - 1.0) * w.cosine - s), (a + 1.0) - (a - 1.0) * w.cosine + s,
                         2.0 * ((a - 1.0) - (a + 1.0) * w.cosine), (a + 1.0) - (a - 1.0) * w.cosine - s);
    }

    /** `from` + (`to` - `from`) * t, coefficient by coefficient (stable whenever both ends are). */
    [[nodiscard]] static BiquadCoefficients interpolate(const BiquadCoefficients& from, const BiquadCoefficients& to,
                                                        double t) noexcept
    {
        return {from.b0 + (to.b0 - from.b0) * t, from.b1 + (to.b1 - from.b1) * t, from.b2 + (to.b2 - from.b2) * t,
                from.a1 + (to.a1 - from.a1) * t, from.a2 + (to.a2 - from.a2) * t};
    }

    /** The complex response at `frequency` (Hz). */
    [[nodiscard]] std::complex<double> responseAt(double frequency, double sampleRate) const noexcept
    {
        const auto omega = 2.0 * std::numbers::pi * frequency / sampleRate;
        const auto z1 = std::polar(1.0, -omega); // z^-1
        const auto z2 = z1 * z1;
        return (b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2);
    }

    /** The magnitude at `frequency` (Hz), as a linear gain. */
    [[nodiscard]] double magnitudeAt(double frequency, double sampleRate) const noexcept
    {
        return std::abs(responseAt(frequency, sampleRate));
    }

    /** True if every coefficient is bit-for-bit the same (used for change detection, not maths). */
    [[nodiscard]] bool isSameAs(const BiquadCoefficients& other) const noexcept
    {
        return !(b0 < other.b0 || b0 > other.b0 || b1 < other.b1 || b1 > other.b1 || b2 < other.b2 || b2 > other.b2 ||
                 a1 < other.a1 || a1 > other.a1 || a2 < other.a2 || a2 > other.a2);
    }

private:
    /** The shared pre-warped quantities of the cookbook designs. Frequencies are kept below Nyquist. */
    struct Warp
    {
        Warp(double sampleRate, double frequency, double q) noexcept
        {
            const auto limited = std::clamp(frequency, 1.0, 0.4999 * sampleRate);
            const auto omega = 2.0 * std::numbers::pi * limited / sampleRate;
            cosine = std::cos(omega);
            alpha = std::sin(omega) / (2.0 * std::max(q, 1.0e-3));
        }

        double cosine = 1.0;
        double alpha = 0.0;
    };

    [[nodiscard]] static BiquadCoefficients normalise(double nb0, double nb1, double nb2, double na0, double na1,
                                                      double na2) noexcept
    {
        return {nb0 / na0, nb1 / na0, nb2 / na0, na1 / na0, na2 / na0};
    }
};

/** The memory of one biquad section for one channel (transposed direct form II, in double precision so low-frequency
    sections stay accurate). Real-time safe. Owned by its effect and used on the audio thread. */
struct BiquadState
{
    double z1 = 0.0, z2 = 0.0;

    /** Filters one sample through `c`. */
    double process(const BiquadCoefficients& c, double x) noexcept
    {
        const auto y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return y;
    }

    /** Clears the memory. */
    void reset() noexcept { z1 = z2 = 0.0; }
};

} // namespace gedit::dsp
