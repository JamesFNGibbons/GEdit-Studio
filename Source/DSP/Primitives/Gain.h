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

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gedit::dsp
{

/** Level (in dB) treated as minus infinity by decibelsToGain() and gainToDecibels() unless a caller passes its own
    floor. Anything at or below the floor is silence. */
inline constexpr float minusInfinityDb = -100.0f;

/** Converts decibels to a linear gain. Levels at or below `floorDb` count as minus infinity and return exactly 0.
    0 dB returns exactly 1. Stateless and real-time safe. Any thread. */
template <typename FloatType>
[[nodiscard]] inline FloatType decibelsToGain(FloatType decibels,
                                              FloatType floorDb = static_cast<FloatType>(minusInfinityDb)) noexcept
{
    return decibels > floorDb ? std::pow(static_cast<FloatType>(10), decibels * static_cast<FloatType>(0.05))
                              : static_cast<FloatType>(0);
}

/** Converts a linear gain to decibels, clamped to `floorDb` (which stands for minus infinity) for silence or very small
    gains. Stateless and real-time safe. Any thread. */
template <typename FloatType>
[[nodiscard]] inline FloatType gainToDecibels(FloatType gain,
                                              FloatType floorDb = static_cast<FloatType>(minusInfinityDb)) noexcept
{
    return gain > static_cast<FloatType>(0) ? std::max(floorDb, static_cast<FloatType>(20) * std::log10(gain))
                                            : floorDb;
}

/** Left and right gains produced by a pan law. */
struct PanGains
{
    float left = 1.0f;
    float right = 1.0f;
};

/** Classic constant-power (sin/cos, -3 dB centre) pan law for placing a mono source in a stereo field.
    `pan` runs from -1 (hard left) through 0 (centre) to +1 (hard right) and is clamped to that range. The result
    always satisfies left² + right² = 1. Stateless and real-time safe. Any thread. */
[[nodiscard]] inline PanGains constantPowerPan(float pan) noexcept
{
    const auto angle = (std::clamp(pan, -1.0f, 1.0f) + 1.0f) * std::numbers::pi_v<float> * 0.25f;
    return {std::cos(angle), std::sin(angle)};
}

/** Balance control for stereo material built on the constant-power law: the constant-power gains are scaled so the
    centre is exactly unity on both sides, then capped at unity. Panning towards one side leaves that side untouched
    and fades the other along the sine curve, so the control never boosts (no clipping) and is bit-exact at centre.
    `pan` runs from -1 (left only) to +1 (right only). Stateless and real-time safe. Any thread. */
[[nodiscard]] inline PanGains constantPowerBalance(float pan) noexcept
{
    const auto clamped = std::clamp(pan, -1.0f, 1.0f);
    const auto gains = constantPowerPan(clamped);
    const auto toUnity = std::numbers::sqrt2_v<float>;

    // The side being panned towards is set to exactly 1 by branch rather than by arithmetic, so the centre is
    // bit-exact whatever the maths library returns for sin/cos(pi/4).
    return {clamped <= 0.0f ? 1.0f : std::min(1.0f, gains.left * toUnity),
            clamped >= 0.0f ? 1.0f : std::min(1.0f, gains.right * toUnity)};
}

} // namespace gedit::dsp
