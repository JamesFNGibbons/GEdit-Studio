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

#include "AI/InferenceSession.h"
#include "AI/Separation/Separator.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <memory>
#include <vector>

namespace gedit::ai
{

/** The settings of one UVR MDX-Net model, as UVR's mdx_model_data/model_data.json lists them. */
struct MdxParameters
{
    juce::String modelId;
    int fftSize = 7680;      // mdx_n_fft_scale_set; any length vDSP's DFT supports (f * 2^n, f in 1, 3, 5, 15)
    int hopSize = 1024;      // fixed for every MDX-Net model
    int dimF = 3072;         // mdx_dim_f_set: frequency bins the network sees
    int dimT = 256;          // 2 ^ mdx_dim_t_set: frames per chunk
    float compensate = 1.0f; // gain applied to the network's output
    Stem primaryStem = Stem::vocals;
    double overlap = 0.25; // proportion of each chunk shared with the next
};

/** A real STFT / iSTFT pair laid out the way MDX-Net networks take it, for FFT sizes that need not be
    a power of two (7680, 6144 ...). Matches torch.stft / torch.istft with center=True, reflect
    padding, a periodic Hann window and normalized=False. Uses Accelerate's DFT. One thread at a
    time. */
class MdxSpectral
{
public:
    explicit MdxSpectral(int fftSize, int hopSize);
    ~MdxSpectral();

    bool isValid() const noexcept { return forwardSetup != nullptr && inverseSetup != nullptr; }
    int getNumBins() const noexcept { return fftSize / 2 + 1; }

    /** Forward real DFT of `fftSize` samples into fftSize / 2 + 1 complex bins (re, im interleaved),
        exp(-2 pi i k n / N) and unscaled, like numpy.fft.rfft. */
    void forward(const float* frame, float* bins);

    /** Inverse of forward(), scaled by 1 / N (numpy.fft.irfft); the imaginary parts of DC and
        Nyquist are ignored. */
    void inverse(const float* bins, float* frame);

    /** torch.stft of one channel of `numSamples` samples (more than fftSize / 2), keeping the first
        `numBinsKept` bins: bin f of frame t goes to realOut / imagOut[f * binStride + t]. There are
        1 + numSamples / hop frames. */
    void stft(const float* samples, int numSamples, int numBinsKept, float* realOut, float* imagOut, size_t binStride);

    /** torch.istft with length = hop * (numFrames - 1), written to `out`. `real` / `imag` hold
        `numBinsGiven` bins laid out as stft() writes them; higher bins count as zero. */
    void istft(const float* real, const float* imag, int numBinsGiven, size_t binStride, int numFrames, float* out);

private:
    int fftSize, hopSize;
    void* forwardSetup = nullptr;
    void* inverseSetup = nullptr;
    float forwardScale = 1.0f, inverseScale = 1.0f;
    std::vector<float> window, inR, inI, outR, outI, frame, bins, padded, accumulator, envelope;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MdxSpectral)
};

/** A UVR MDX-Net separator: two stems, the model's primary stem (vocals for Kim_Vocal_2) and the
    rest of the mix (mix minus the primary), so the two always sum exactly to the input.

    The audio is processed in overlapping chunks of hop * (dimT - 1) samples, Hann-crossfaded, exactly
    as python-audio-separator's MDX separator does (streamed: only one chunk of the mix and the
    output is held at a time, see separateStream()): each chunk is turned into a [1, 4, dimF, dimT]
    spectrogram (left real, left imag, right real, right imag), the lowest three bins zeroed, run
    through the network, inverted and scaled by `compensate`.

    The network is a function so tests can run the pipeline without a model; create() wraps an
    ai::InferenceSession. Worker thread, one separate() at a time. */
class MdxSeparator final : public Separator
{
public:
    /** Runs the network on one [1, 4, dimF, dimT] spectrogram, writing the same shape to `out`. */
    using Network =
        std::function<juce::Result(const std::vector<float>& in, std::vector<float>& out, const std::atomic<bool>*)>;

    MdxSeparator(MdxParameters parameters, Network network, juce::String providerDescription = "Test");

    /** Loads an .onnx MDX-Net model into an InferenceSession (CoreML preferred) and wraps it. Worker
        thread. */
    static juce::Result create(const juce::MemoryBlock& model, const MdxParameters& parameters,
                               const InferenceOptions& options, std::unique_ptr<MdxSeparator>& separator);

    juce::String getModelId() const override { return params.modelId; }
    double getSampleRate() const override { return 44100.0; }
    std::vector<Stem> getStems() const override;
    juce::String getProviderDescription() const override { return provider; }
    /** separateStream() over a buffer. */
    juce::Result separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                          const std::atomic<bool>* cancel, const Progress& progress) override;

    /** Streams: besides the network's tensors it keeps one chunk (hop * (dimT - 1) samples) of the
        mix, of the overlap-added output and of its window sums, and one step of finished stems. */
    juce::Result separateStream(int length, const MixReader& readMix, const StemWriter& writeStems,
                                const std::atomic<bool>* cancel, const Progress& progress) override;

private:
    MdxParameters params;
    Network network;
    juce::String provider;
    std::shared_ptr<InferenceSession> session; // kept alive for `network`
};

} // namespace gedit::ai
