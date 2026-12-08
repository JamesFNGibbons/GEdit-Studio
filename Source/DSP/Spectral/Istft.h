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

#pragma once

#include "DSP/Spectral/Stft.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <span>
#include <vector>

namespace gedit::dsp
{

/** Inverse short-time Fourier transform matching `torch.istft` as the MSST RoFormer and SCNet
    models call it:

        torch.istft(X, n_fft, hop_length=hop, win_length=n_fft, window=torch.hann_window(n_fft),
                    center=True, normalized=False, onesided=True, length=L)

    so Istft(Stft(x)) gives x back (to float precision) for any L. Conventions, exactly:
    - Each frame is inverted with a onesided inverse real DFT scaled by 1 / n_fft (torch.fft.irfft):
      the imaginary parts of the DC and Nyquist bins are ignored.
    - Each frame is multiplied by the same window as Stft (synthesis window: periodic Hann, or all ones
      with StftWindow::rectangular) and overlap-added at t * hop into a buffer of n_fft + hop * (frames - 1) samples.
    - The sum is divided by the window envelope, sum_t w[n - t * hop]^2 (window-sum normalisation).
      Where the envelope is below 1e-11 (torch would raise an error there instead) the output is 0.
    - center=True: n_fft / 2 samples are dropped from the start, then `length` samples are kept; if
      fewer are available the rest is zero, as torch pads.
    - Input layout: see Spectrogram ([channels, bins, frames, 2]); bins must be n_fft / 2 + 1.

    Offline, not real-time: may allocate scratch the first time or when frames grow. Owns its FFT
    and scratch, so one instance must be used by one thread at a time. */
class Istft
{
public:
    /** `fftSize` a power of two, 0 < hopSize <= fftSize. Any thread. */
    Istft(int fftSize, int hopSize, StftWindow windowType = StftWindow::hann);

    int getFftSize() const noexcept { return fftSize; }
    int getHopSize() const noexcept { return hopSize; }

    /** Inverts `numChannels` x (n_fft/2 + 1) x `numFrames` x 2 floats in `spectrum` into
        `numChannels` output channels of `length` samples each. Worker thread. */
    void process(std::span<const float> spectrum, int numChannels, int numFrames, int length, float* const* out);

    /** Inverts `in` into `out` (resized to in.numChannels x length). Worker thread. */
    void process(const Spectrogram& in, int length, juce::AudioBuffer<float>& out);

private:
    int fftSize, hopSize;
    juce::dsp::FFT fft;
    std::vector<float> window;
    std::vector<float> scratch;
    std::vector<double> accumulator, envelope;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Istft)
};

} // namespace gedit::dsp
