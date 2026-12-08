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

#include "DSP/Spectral/Istft.h"

#include <algorithm>

namespace gedit::dsp
{

namespace
{
// torch.istft's NOLA threshold: below it the envelope counts as zero.
constexpr double minEnvelope = 1.0e-11;
} // namespace

Istft::Istft(int fftSizeToUse, int hopSizeToUse, StftWindow windowType)
    : fftSize(fftSizeToUse),
      hopSize(hopSizeToUse),
      fft(Stft::getFftOrder(fftSizeToUse))
{
    jassert(hopSize > 0 && hopSize <= fftSize);
    for (auto w : Stft::makeWindow(windowType, fftSize))
        window.push_back(static_cast<float>(w));
    scratch.resize(static_cast<size_t>(fftSize) * 2);
}

void Istft::process(const Spectrogram& in, int length, juce::AudioBuffer<float>& out)
{
    jassert(in.numBins == fftSize / 2 + 1);
    out.setSize(in.numChannels, juce::jmax(0, length), false, false, true);
    process(in.data, in.numChannels, in.numFrames, length, out.getArrayOfWritePointers());
}

void Istft::process(std::span<const float> spectrum, int numChannels, int numFrames, int length, float* const* out)
{
    const auto numBins = fftSize / 2 + 1;
    jassert(spectrum.size() >=
            static_cast<size_t>(numChannels) * static_cast<size_t>(numBins) * static_cast<size_t>(numFrames) * 2);
    if (length <= 0)
        return;

    const auto fullLength = numFrames > 0 ? fftSize + hopSize * (numFrames - 1) : 0;
    const auto start = fftSize / 2; // center=True

    // The envelope depends only on the frame count, so compute it once for every channel.
    envelope.assign(static_cast<size_t>(fullLength), 0.0);
    for (int frame = 0; frame < numFrames; ++frame)
        for (int n = 0; n < fftSize; ++n)
        {
            const auto w = static_cast<double>(window[static_cast<size_t>(n)]);
            envelope[static_cast<size_t>(frame * hopSize + n)] += w * w;
        }

    const auto frameStride = static_cast<size_t>(numFrames) * 2;
    const auto channelStride = static_cast<size_t>(numBins) * frameStride;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        accumulator.assign(static_cast<size_t>(fullLength), 0.0);
        const auto* channelData = spectrum.data() + static_cast<size_t>(ch) * channelStride;

        for (int frame = 0; frame < numFrames; ++frame)
        {
            for (int bin = 0; bin < numBins; ++bin)
            {
                const auto* value =
                    channelData + static_cast<size_t>(bin) * frameStride + static_cast<size_t>(frame) * 2;
                scratch[static_cast<size_t>(bin) * 2] = value[0];
                scratch[static_cast<size_t>(bin) * 2 + 1] = value[1];
            }
            // juce::dsp::FFT reads only bins 0..n_fft/2 and scales by 1 / n_fft, like irfft.
            fft.performRealOnlyInverseTransform(scratch.data());

            auto* acc = accumulator.data() + static_cast<size_t>(frame) * static_cast<size_t>(hopSize);
            for (int n = 0; n < fftSize; ++n)
                acc[n] += static_cast<double>(scratch[static_cast<size_t>(n)]) *
                          static_cast<double>(window[static_cast<size_t>(n)]);
        }

        auto* dest = out[ch];
        for (int i = 0; i < length; ++i)
        {
            const auto source = static_cast<size_t>(start + i);
            dest[i] = (start + i < fullLength && envelope[source] > minEnvelope)
                          ? static_cast<float>(accumulator[source] / envelope[source])
                          : 0.0f;
        }
    }
}

} // namespace gedit::dsp
