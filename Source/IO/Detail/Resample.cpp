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

#include "IO/Detail/Resample.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace gedit::io::detail
{

namespace
{
// Output samples produced between cancel checks.
constexpr int chunkSize = 65536;

// Longest buffer we'll produce: leaves headroom for the int arithmetic JUCE does on lengths.
constexpr double maxLength = static_cast<double>(std::numeric_limits<int>::max() / 4);
} // namespace

std::optional<int> getResampledLength(int inputLength, double inputRate, double outputRate) noexcept
{
    if (inputLength < 0 || !(inputRate > 0.0) || !(outputRate > 0.0) || !std::isfinite(inputRate) ||
        !std::isfinite(outputRate))
        return std::nullopt;

    const auto ratio = inputRate / outputRate; // input samples per output sample
    const auto length = std::ceil(static_cast<double>(inputLength) / ratio);
    if (!(length <= maxLength))
        return std::nullopt;

    return static_cast<int>(length);
}

bool resample(const juce::AudioBuffer<float>& input, double inputRate, double outputRate,
              juce::AudioBuffer<float>& output, const std::atomic<bool>* cancel)
{
    const auto inLen = input.getNumSamples();
    const auto outLen = getResampledLength(inLen, inputRate, outputRate);
    if (!outLen.has_value())
        return false;

    const auto ratio = inputRate / outputRate;
    // The interpolator's output lags its input by its base latency (in input samples). Run it that
    // many output samples longer and drop the start, so source times stay exact.
    const auto latency = static_cast<int>(std::lround(juce::LagrangeInterpolator::getBaseLatency() / ratio));
    const auto total = *outLen + latency;

    output.setSize(input.getNumChannels(), *outLen, false, false, true);
    std::vector<float> scratch(static_cast<size_t>(std::min(chunkSize, juce::jmax(1, total))));

    // Stands in for the input once it's used up: the interpolator then pads with zeros, exactly as
    // it does in a single call (it must never be handed zero available samples, or it reads one
    // sample past the end).
    static constexpr float silence[1]{};

    for (int ch = 0; ch < input.getNumChannels(); ++ch)
    {
        juce::LagrangeInterpolator interpolator;
        const auto* in = input.getReadPointer(ch);
        int consumed = 0;

        for (int produced = 0; produced < total;)
        {
            if (cancel != nullptr && cancel->load(std::memory_order_relaxed))
                return false;

            const auto count = std::min(static_cast<int>(scratch.size()), total - produced);
            if (consumed < inLen)
                consumed += interpolator.process(ratio, in + consumed, scratch.data(), count, inLen - consumed, 0);
            else
                interpolator.process(ratio, silence, scratch.data(), count, 1, 0);

            // Keep only what lies after the latency.
            const auto skip = juce::jlimit(0, count, latency - produced);
            if (count > skip)
                output.copyFrom(ch, produced + skip - latency, scratch.data() + skip, count - skip);

            produced += count;
        }
    }

    return true;
}

} // namespace gedit::io::detail
