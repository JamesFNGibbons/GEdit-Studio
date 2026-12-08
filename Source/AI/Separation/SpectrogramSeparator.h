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

#include "AI/ChunkedRunner.h"
#include "AI/InferenceSession.h"
#include "AI/Separation/Separator.h"
#include "AI/Stems.h"
#include "DSP/Spectral/Istft.h"
#include "DSP/Spectral/Stft.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace gedit::ai
{

/** Which of Unblend's four-stem families a SpectrogramSeparator runs. They share the outline (the network
    alone in the graph; the STFT before it and the iSTFT after it done here) but frame the transform
    differently. See https://github.com/Ryan5453/unblend/blob/main/onnx.md. */
enum class SpectrogramFamily
{
    /** HT Demucs (model_family "demucs"): a hybrid of a spectrogram branch and a waveform branch.
        - The whole track is normalised first: (x - mean) / (1e-5 + std), mean and unbiased std of the
          channel-mean signal; undone on every stem afterwards.
        - Per chunk of L samples (le = ceil(L / hop), pad = hop / 2 * 3): reflect-pad pad samples on the
          left and pad + le * hop - L on the right, then a centred, normalised, periodic Hann STFT;
          drop the top bin and keep frames 2 .. 2 + le. spec_real / spec_imag are [1, C, n_fft / 2, le].
        - The graph also takes the chunk itself, `audio` [1, C, L].
        - It returns out_spec_real / out_spec_imag [1, S, C, n_fft / 2, le] and out_wave [1, S, C, L].
        - Each stem's spectrogram goes back with a zero top bin and two zero frames at each end through
          a centred, normalised Hann iSTFT of length le * hop + 2 * pad, of which samples
          [pad, pad + L) are kept, and out_wave is added to them. */
    htDemucs,

    /** SCNet (model_family "scnet"): spectrogram in, spectrograms out, like RoFormer.
        - No normalisation of the track.
        - Each chunk of L samples gets stft_padding(L, hop) trailing zeros (making an odd number of hops,
          so the network sees an even frame count), then a centred STFT (rectangular window for plain
          SCNet such as SCNet XL, Hann for masked SCNet), normalised. spec_real / spec_imag are
          [1, C, n_fft / 2 + 1, T] with T = 1 + (L + padding) / hop.
        - It returns out_spec_real / out_spec_imag [1, S, C, n_fft / 2 + 1, T]; each stem goes back
          through the matching iSTFT, and its first L samples are kept. */
    scnet
};

/** How to run one of Unblend's HT Demucs or SCNet exports. Every value can come from the model's own
    metadata (applyMetadata()); ai::ModelCatalogue supplies the same values as a fallback. Plain value:
    any thread. */
struct SpectrogramModelParameters
{
    juce::String modelId;
    SpectrogramFamily family = SpectrogramFamily::htDemucs;

    int fftSize = 4096;     // stft_n_fft (a power of two: dsp::Stft's requirement)
    int hopSize = 1024;     // stft_hop_length
    int winLength = 4096;   // stft_win_length; must equal fftSize
    bool normalized = true; // stft_normalized: scale the STFT by 1 / sqrt(n_fft), the iSTFT by sqrt(n_fft)
    dsp::StftWindow window = dsp::StftWindow::hann; // stft_window: "hann", or "none" (rectangular)

    /** The chunk length L the track is split into (HT Demucs: segment_samples, 343980; SCNet:
        logical_segment_samples, 485100, before its trailing zeros). */
    int segmentSamples = 343980;
    int numChannels = 2; // audio_channels

    /** Stem names, as the model declares them ("sources"): ["drums", "bass", "other", "vocals"]. */
    std::vector<juce::String> sources{"drums", "bass", "other", "vocals"};

    /** S, the stems the graph emits: the first numStems of `sources`. */
    int numStems = 4;

    /** external_normalization: normalise the track before separating (HT Demucs only). */
    bool trackNormalization = true;

    /** Unblend's split_overlap: chunks start every int(L * (1 - splitOverlap)) samples, and are
        blended with ChunkWindow::triangular. */
    double splitOverlap = 0.25;

    /** Also produce Stem::instrumental, the mix minus the vocals (needs a "vocals" source). */
    bool addInstrumental = true;

    std::string inputReal = "spec_real", inputImag = "spec_imag", inputAudio = "audio";
    std::string outputReal = "out_spec_real", outputImag = "out_spec_imag", outputWave = "out_wave";

    /** True for HT Demucs, whose graph also takes the waveform and returns out_wave. */
    bool hasWaveBranch() const noexcept { return family == SpectrogramFamily::htDemucs; }

    /** HT Demucs: the reflection on the left of each chunk, hop / 2 * 3 (1536). SCNet: the trailing
        zeros, stft_padding(L, hop) (1300 for 485100 / 1024). */
    int getStftPadding() const noexcept;

    /** Samples the STFT sees per chunk: HT Demucs le * hop + 2 * pad (347136); SCNet L + padding
        (486400, the export's segment_samples). */
    int getTransformSamples() const noexcept;

    /** F: HT Demucs n_fft / 2 (the top bin dropped); SCNet n_fft / 2 + 1. */
    int getNumBins() const noexcept;

    /** T: HT Demucs ceil(L / hop) (336); SCNet 1 + getTransformSamples() / hop (476). */
    int getNumFrames() const noexcept;

    /** C * F * T: the size of one real or imaginary spectrogram. */
    size_t getPlaneSize() const noexcept;

    /** Samples between chunk starts: int(L * (1 - splitOverlap)), at least 1. */
    int getStep() const noexcept;

    /** The stems separate() produces: the first numStems sources, then the instrumental if
        addInstrumental. Fails if a name isn't a stem the app knows. */
    juce::Result getStems(std::vector<Stem>& stems) const;

    /** Overrides the fields `metadata` (Unblend's metadata_props) sets, then validate()s. Missing keys
        keep their current value. Fails for another family, or settings this separator can't honour. */
    juce::Result applyMetadata(const InferenceSession::Metadata& metadata);

    /** Checks the settings are usable. */
    juce::Result validate() const;

    /** unblend/scnet.py `stft_padding`: the trailing zeros that make `samples` an odd number of hops
        (so the centred STFT has an even frame count). Any thread. */
    static int getScnetPadding(int samples, int hopSize) noexcept;
};

/** The transforms around one Unblend HT Demucs or SCNet graph (see SpectrogramFamily for the framing):
    a chunk of the mix to the graph's spec_real / spec_imag, and one stem's out_spec back to audio. All
    its buffers are allocated when it is made, so a chunk costs no allocation. Worker thread, one call
    at a time. */
class SpectrogramTransform
{
public:
    /** `parameters` must validate(). */
    explicit SpectrogramTransform(const SpectrogramModelParameters& parameters);

    const SpectrogramModelParameters& getParameters() const noexcept { return params; }

    /** Transforms `chunk` (numChannels x segmentSamples) into `real` and `imag`, each getPlaneSize()
        floats laid out planar [C, F, T] like the graph's input. */
    void analyse(const juce::AudioBuffer<float>& chunk, std::span<float> real, std::span<float> imag);

    /** Transforms one stem's spectrogram (`real` and `imag`, getPlaneSize() floats each, [C, F, T])
        back into numChannels channels of segmentSamples samples at `out`. For HT Demucs this is the
        spectrogram branch only: the caller adds out_wave. */
    void synthesise(std::span<const float> real, std::span<const float> imag, float* const* out);

private:
    SpectrogramModelParameters params;
    int numBins = 0, numFrames = 0, transformSamples = 0, padding = 0;
    float inScale = 1.0f, outScale = 1.0f;

    dsp::Stft stft;
    dsp::Istft istft;
    juce::AudioBuffer<float> padded;   // numChannels x transformSamples
    dsp::Spectrogram spectrum;         // the STFT of `padded`, every bin and frame
    dsp::Spectrogram stemSpectrum;     // one stem, every bin and frame, for the iSTFT
    juce::AudioBuffer<float> istftOut; // HT Demucs: numChannels x (padding + segmentSamples)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrogramTransform)
};

/** A separator for Unblend's HT Demucs and SCNet ONNX exports: drums, bass, other and vocals, plus the
    instrumental (mix - vocals).

    The chunking is ai::ChunkedRunner with Unblend's defaults: chunks of segmentSamples starting every
    int(segmentSamples * 0.75) samples, blended with its triangular split weight. Unlike Unblend, the
    ends of the track are covered by ChunkedRunner's reflected border instead of zeros, and there is no
    random shift (Unblend's shifts=1 jitters the chunk grid by up to half a second).

    The network is a function so tests can run the pipeline without a model; create() wraps an
    ai::InferenceSession. Every buffer is allocated once, when the separator is made. Worker thread, one
    separate() at a time. */
class SpectrogramSeparator final : public Separator
{
public:
    /** Runs the network on one chunk: `real` and `imag` are [1, C, F, T], `audio` is [1, C, L] for HT
        Demucs (empty for SCNet). `outReal` and `outImag` arrive sized for [1, S, C, F, T] and `outWave`
        for [1, S, C, L] (HT Demucs; empty for SCNet), and must be filled. */
    using Network = std::function<juce::Result(std::span<const float> real, std::span<const float> imag,
                                               std::span<const float> audio, std::vector<float>& outReal,
                                               std::vector<float>& outImag, std::vector<float>& outWave,
                                               const std::atomic<bool>* cancel)>;

    /** `parameters` should validate(); separate() fails if they don't. */
    SpectrogramSeparator(SpectrogramModelParameters parameters, Network network,
                         juce::String providerDescription = "Test");

    ~SpectrogramSeparator() override;

    /** Loads an Unblend HT Demucs or SCNet .onnx into an InferenceSession with `options`, reads its
        metadata over `fallback` and checks its tensors against the result. Worker thread. */
    static juce::Result create(const juce::MemoryBlock& model, const SpectrogramModelParameters& fallback,
                               const InferenceOptions& options, std::unique_ptr<SpectrogramSeparator>& separator);

    /** The settings in use (after the model's metadata). Any thread. */
    const SpectrogramModelParameters& getParameters() const noexcept { return params; }

    juce::String getModelId() const override { return params.modelId; }
    double getSampleRate() const override { return 44100.0; }
    std::vector<Stem> getStems() const override;
    juce::String getProviderDescription() const override { return provider; }

    /** Normalises the whole mix first when the model asks for it (HT Demucs), exactly as Unblend does,
        then runs as separateStream(). */
    juce::Result separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                          const std::atomic<bool>* cancel, const Progress& progress) override;

    /** Streams through ChunkedRunner::runStream: besides the network's tensors it holds about one
        chunk of the mix and one of each stem, however long the track.

        A stream can't be measured before it is separated, so it isn't normalised. For HT Demucs that
        changes almost nothing: its graph normalises each chunk itself (spectrogram and waveform, by
        their own mean and std) and undoes it on the way out, so the track-level step only shifts the
        DC offset and the 1e-5 guard. */
    juce::Result separateStream(int length, const MixReader& readMix, const StemWriter& writeStems,
                                const std::atomic<bool>* cancel, const Progress& progress) override;

private:
    /** x -> (x - mean) / scale on the way in, y -> y * scale + mean on the way out. */
    struct Normalisation
    {
        bool active = false;
        float mean = 0.0f;
        float scale = 1.0f;
    };

    juce::Result run(int length, const MixReader& readMix, const StemWriter& writeStems,
                     const std::atomic<bool>* cancel, const Progress& progress, Normalisation normalisation);
    juce::Result processChunk(const juce::AudioBuffer<float>& chunk, std::vector<juce::AudioBuffer<float>>& stems,
                              const std::atomic<bool>* cancel);

    SpectrogramModelParameters params;
    Network network;
    juce::String provider;
    std::shared_ptr<InferenceSession> session; // kept alive for `network`

    // Allocated once (in the constructor, when the parameters validate).
    std::unique_ptr<SpectrogramTransform> transform;
    std::unique_ptr<ChunkedRunner> runner;
    std::vector<float> real, imag, audio, outReal, outImag, outWave;
    std::vector<juce::AudioBuffer<float>> outputs; // what goes to the StemWriter
    juce::AudioBuffer<float> pending;              // the mix read but not yet written (for the instrumental)
    size_t vocalsIndex = 0;                        // in sources, when addInstrumental
};

} // namespace gedit::ai
