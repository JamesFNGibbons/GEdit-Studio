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

#include <atomic>
#include <optional>

namespace gedit::io::detail
{

/** Number of samples a buffer of `inputLength` samples at `inputRate` has after resampling to
    `outputRate` (rounded up, so no audio is lost), or std::nullopt if either rate isn't positive
    or the result wouldn't fit comfortably in an int. Any thread. */
std::optional<int> getResampledLength(int inputLength, double inputRate, double outputRate) noexcept;

/** Resamples every channel of `input` from `inputRate` to `outputRate` into `output` (resized to
    input.getNumChannels() x getResampledLength()).

    Uses one juce::LagrangeInterpolator per channel and compensates its base latency, so sample 0
    of the output lines up with sample 0 of the input and source times stay exact. Reads past the
    end of the input are treated as silence. The work is done in chunks; `cancel` (optional) is
    checked between chunks.

    This is the one resampler the io layer uses (decoding and export), so a file decoded at a new
    rate and a buffer exported at a new rate are treated identically.

    Returns false (leaving `output` in an unspecified state) if the rates are invalid, the result
    would be too long, or `cancel` was set. Allocates: message or background thread, never the
    audio thread. */
bool resample(const juce::AudioBuffer<float>& input, double inputRate, double outputRate,
              juce::AudioBuffer<float>& output, const std::atomic<bool>* cancel = nullptr);

} // namespace gedit::io::detail
