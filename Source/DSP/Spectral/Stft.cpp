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

#include "DSP/Spectral/Stft.h"

#include "DSP/Primitives/Reflect.h"

#include <algorithm>
#include <cmath>

namespace gedit::dsp
{

int Stft::getFftOrder(int size) noexcept
{
    jassert(juce::isPowerOfTwo(size) && size >= 2);
    int order = 0;
    while (order < 30 && (1 << order) < size)
        ++order;
    return order;
}

Stft::Stft(int fftSizeToUse, int hopSizeToUse, StftWindow windowType)
    : fftSize(fftSizeToUse),
      hopSize(hopSizeToUse),
      fft(getFftOrder(fftSizeToUse))
{
    jassert(hopSize > 0 && hopSize <= fftSize);
    for (auto w : makeWindow(windowType, fftSize))
        window.push_back(static_cast<float>(w));
    scratch.resize(static_cast<size_t>(fftSize) * 2);
}

std::vector<double> Stft::makeWindow(StftWindow windowType, int size)
{
    if (windowType == StftWindow::rectangular)
        return std::vector<double>(static_cast<size_t>(juce::jmax(0, size)), 1.0);
    return makePeriodicHann(size);
}

std::vector<double> Stft::makePeriodicHann(int size)
{
    std::vector<double> w(static_cast<size_t>(juce::jmax(0, size)));
    for (int n = 0; n < size; ++n)
        w[static_cast<size_t>(n)] =
            0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * static_cast<double>(n) / size);
    return w;
}

void Stft::process(const juce::AudioBuffer<float>& input, Spectrogram& out)
{
    process(input.getArrayOfReadPointers(), input.getNumChannels(), input.getNumSamples(), out);
}

void Stft::process(const float* const* channels, int numChannels, int numSamples, Spectrogram& out)
{
    const auto numBins = getNumBins();
    const auto numFrames = getNumFrames(numSamples);
    out.setSize(numChannels, numBins, numFrames);
    if (numSamples <= 0)
    {
        std::fill(out.data.begin(), out.data.end(), 0.0f);
        return;
    }

    const auto pad = fftSize / 2;
    const auto paddedLength = numSamples + 2 * pad;
    padded.resize(static_cast<size_t>(paddedLength));

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto* in = channels[ch];
        for (int i = 0; i < paddedLength; ++i)
            padded[static_cast<size_t>(i)] = in[reflectIndex(i - pad, numSamples)];

        for (int frame = 0; frame < numFrames; ++frame)
        {
            const auto* frameStart = padded.data() + static_cast<size_t>(frame) * static_cast<size_t>(hopSize);
            for (int n = 0; n < fftSize; ++n)
                scratch[static_cast<size_t>(n)] = frameStart[n] * window[static_cast<size_t>(n)];

            // Interleaved (re, im) for bins 0..n_fft/2: unscaled, e^{-i...} like torch.
            fft.performRealOnlyForwardTransform(scratch.data(), true);

            for (int bin = 0; bin < numBins; ++bin)
            {
                const auto index = out.indexOf(ch, bin, frame);
                out.data[index] = scratch[static_cast<size_t>(bin) * 2];
                out.data[index + 1] = scratch[static_cast<size_t>(bin) * 2 + 1];
            }
        }
    }
}

} // namespace gedit::dsp
