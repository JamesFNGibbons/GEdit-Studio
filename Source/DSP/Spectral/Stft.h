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

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <cstddef>
#include <span>
#include <vector>

namespace gedit::dsp
{

/** A complex spectrogram laid out exactly like PyTorch's
    `torch.view_as_real(torch.stft(x, ..., return_complex=True))` for an input of shape
    [channels, samples]: a row-major float array of shape [channels, bins, frames, 2], where the last
    axis is (real, imaginary). This is the layout the RoFormer and SCNet model front ends feed to
    their networks, so it can be handed to ai::InferenceSession without reshuffling.

    A plain value type. Resizing keeps the allocation when the new size fits (std::vector), so one
    Spectrogram can be reused chunk after chunk. Any thread, one at a time. */
struct Spectrogram
{
    int numChannels = 0;
    int numBins = 0;
    int numFrames = 0;
    /** numChannels * numBins * numFrames * 2 floats. */
    std::vector<float> data;

    /** Sets the shape and resizes `data` (new values are zero; existing ones are left as they are). */
    void setSize(int channels, int bins, int frames)
    {
        numChannels = channels;
        numBins = bins;
        numFrames = frames;
        data.resize(static_cast<size_t>(channels) * static_cast<size_t>(bins) * static_cast<size_t>(frames) * 2);
    }

    /** Index of the real part of (channel, bin, frame) in `data`; the imaginary part follows it. */
    size_t indexOf(int channel, int bin, int frame) const noexcept
    {
        return ((static_cast<size_t>(channel) * static_cast<size_t>(numBins) + static_cast<size_t>(bin)) *
                    static_cast<size_t>(numFrames) +
                static_cast<size_t>(frame)) *
               2;
    }

    float real(int channel, int bin, int frame) const noexcept { return data[indexOf(channel, bin, frame)]; }
    float imag(int channel, int bin, int frame) const noexcept { return data[indexOf(channel, bin, frame) + 1]; }
};

/** The analysis (and synthesis) window of Stft and Istft. */
enum class StftWindow
{
    /** Periodic Hann, torch.hann_window(n_fft): the default, and what RoFormer, HT Demucs and masked
        SCNet use. */
    hann,
    /** All ones, torch.ones(n_fft) (what torch uses for window=None): plain SCNet (SCNet XL). */
    rectangular
};

/** Short-time Fourier transform matching `torch.stft` as the MSST RoFormer and SCNet models call it:

        torch.stft(x, n_fft, hop_length=hop, win_length=n_fft, window=torch.hann_window(n_fft),
                   center=True, pad_mode="reflect", normalized=False, onesided=True,
                   return_complex=True)

    Conventions, exactly:
    - Window: periodic Hann of length n_fft, w[n] = 0.5 - 0.5 cos(2 pi n / n_fft) (torch.hann_window's
      default periodic=True; it is NOT symmetric, w[n_fft - n] = w[n] and w[0] = 0), or all ones with
      StftWindow::rectangular.
    - center=True: the signal is padded by n_fft / 2 samples on each side by reflection without
      repeating the edge sample (numpy/torch "reflect": x[-k] = x[k], x[L-1+k] = x[L-1-k]), so frame t
      is centred on input sample t * hop.
    - Frames: 1 + floor(L / hop) for an input of L samples. Frame t holds padded samples
      [t * hop, t * hop + n_fft).
    - X[c, f, t] = sum_n w[n] x_padded[c, t * hop + n] exp(-2 pi i f n / n_fft), for f = 0..n_fft/2
      (onesided: n_fft / 2 + 1 bins). normalized=False: no scaling at all (a full-scale sine of
      amplitude A in bin k shows |X| = A * n_fft / 4 with this window).
    - Output layout: see Spectrogram ([channels, bins, frames, 2]).

    torch rejects reflect padding when L <= n_fft / 2; here the reflection keeps folding back and
    forth so any length works, but results only match torch for L > n_fft / 2.

    n_fft must be a power of two (2048 and 4096 for the models we run, 8 in tests) and
    0 < hop <= n_fft. Computes in float through juce::dsp::FFT (vDSP on macOS); results agree with
    torch to float precision.

    Offline, not real-time: process() may allocate when the output grows. Owns its FFT and scratch,
    so one instance must be used by one thread at a time; use one per worker thread. */
class Stft
{
public:
    /** Any thread. */
    Stft(int fftSize, int hopSize, StftWindow windowType = StftWindow::hann);

    int getFftSize() const noexcept { return fftSize; }
    int getHopSize() const noexcept { return hopSize; }

    /** n_fft / 2 + 1. */
    int getNumBins() const noexcept { return fftSize / 2 + 1; }

    /** 1 + floor(numSamples / hop): the frame count torch.stft gives with center=True. */
    int getNumFrames(int numSamples) const noexcept { return 1 + numSamples / hopSize; }

    /** The periodic Hann window torch.hann_window(size) returns (in double precision). Any thread. */
    static std::vector<double> makePeriodicHann(int size);

    /** The window `windowType` stands for, `size` samples long (in double precision). Any thread. */
    static std::vector<double> makeWindow(StftWindow windowType, int size);

    /** log2(fftSize), the order juce::dsp::FFT takes; fftSize must be a power of two >= 2. Any
        thread. */
    static int getFftOrder(int fftSize) noexcept;

    /** Transforms `numChannels` channels of `numSamples` samples into `out` (resized to
        [numChannels, getNumBins(), getNumFrames(numSamples), 2]). Worker thread. */
    void process(const float* const* channels, int numChannels, int numSamples, Spectrogram& out);

    /** process() for a whole AudioBuffer. Worker thread. */
    void process(const juce::AudioBuffer<float>& input, Spectrogram& out);

private:
    int fftSize, hopSize;
    juce::dsp::FFT fft;
    std::vector<float> window;
    std::vector<float> padded; // one channel, centre-padded
    std::vector<float> scratch;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Stft)
};

} // namespace gedit::dsp
