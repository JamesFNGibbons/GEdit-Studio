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

#include "AI/ChunkedRunner.h"
#include "AI/InferenceSession.h"
#include "AI/Separation/Separator.h"
#include "AI/Stems.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace gedit::ai
{

/** How to run one RoFormer (BS-RoFormer or Mel-Band RoFormer) exported by Unblend
    (https://github.com/Ryan5453/unblend/blob/main/onnx.md): the network alone, with the STFT and iSTFT
    done here. Every value can come from the model's own metadata (applyMetadata()); the catalogue
    supplies the same values as a fallback for files without it. Plain value: any thread. */
struct RoFormerParameters
{
    juce::String modelId;
    int fftSize = 2048;          // stft_n_fft (a power of two: dsp::Stft's requirement)
    int hopSize = 512;           // stft_hop_length
    int winLength = 2048;        // stft_win_length; must equal fftSize
    bool normalized = false;     // stft_normalized: false for every registered RoFormer
    int segmentSamples = 352800; // samples per model call; the graph's T is 1 + segmentSamples / hopSize
    int numChannels = 2;         // audio_channels

    /** Stem names, as the model declares them ("sources"): ["bass", "drums", "other", "vocals",
        "guitar", "piano"] for BS-RoFormer SW, ["vocals", "other"] for the vocal models. */
    std::vector<juce::String> sources;

    /** S, the stems the graph emits: the first numStems of `sources`. */
    int numStems = 1;

    /** True when the graph emits only sources[0] of a two-source model and the second is computed
        here as mix - sources[0] ("output_complement"). */
    bool outputComplement = false;

    /** MSST's num_overlap: chunks start every segmentSamples / numOverlap samples (ai::ChunkedRunner).
        Used when splitOverlap is 0. */
    int numOverlap = 2;

    /** Unblend's split_overlap: the share of a chunk the next one overlaps, so chunks start every
        int(segmentSamples * (1 - splitOverlap)) samples (0.25: a step of three quarters of a chunk,
        which no whole numOverlap gives). 0 uses numOverlap instead. 0 <= splitOverlap < 1. The
        model's time scales with the number of chunks, so this is the main speed setting. */
    double splitOverlap = 0.0;

    /** How each chunk's output is weighted when the chunks are overlap-added: MSST's fade (the
        default), or Unblend's triangular split weight, which goes with splitOverlap. */
    ChunkWindow chunkWindow = ChunkWindow::fade;

    std::string inputReal = "spec_real", inputImag = "spec_imag";
    std::string outputReal = "out_spec_real", outputImag = "out_spec_imag";

    /** Frames per model call: 1 + segmentSamples / hopSize (torch.stft with center=True). */
    int getNumFrames() const noexcept { return 1 + segmentSamples / juce::jmax(1, hopSize); }

    /** fftSize / 2 + 1: every onesided bin, uncropped. */
    int getNumBins() const noexcept { return fftSize / 2 + 1; }

    /** Samples from one chunk's start to the next: int(segmentSamples * (1 - splitOverlap)) when
        splitOverlap is set (as unblend/apply.py computes its stride), else segmentSamples /
        numOverlap. At least 1. */
    int getStep() const noexcept;

    /** The stems separate() produces: the first numStems sources, then the complement if there is
        one. A vocal model's complement ("other" in Unblend's metadata) is Stem::instrumental. Fails
        if a name isn't a stem the app knows. */
    juce::Result getStems(std::vector<Stem>& stems) const;

    /** Overrides the fields `metadata` (Unblend's metadata_props) sets, then validate()s. Missing
        keys keep their current value. Fails for settings this separator can't honour (a window other
        than Hann, win_length != n_fft, external normalisation ...). */
    juce::Result applyMetadata(const InferenceSession::Metadata& metadata);

    /** Checks the settings are usable. */
    juce::Result validate() const;
};

/** The Stem an Unblend source name stands for ("vocals" -> Stem::vocals), or nullopt. Any thread. */
std::optional<Stem> stemFromSourceName(const juce::String& name);

/** A RoFormer separator: up to six stems (BS-RoFormer SW) or vocals plus their complement
    (BS-RoFormer anvuew, Mel-Band RoFormer Kim).

    Per chunk of segmentSamples (ai::ChunkedRunner: overlap-add with the parameters' step and window,
    MSST's fade by default and Unblend's triangular weight in the catalogue; the
    last chunk is completed by reflection or zeros, so every call has the graph's fixed T):
    1. dsp::Stft: torch.stft(center=True, reflect, periodic Hann, unnormalized), all n_fft / 2 + 1
       bins, laid out planar as spec_real / spec_imag [1, C, F, T].
    2. The network: out_spec_real / out_spec_imag [1, S, C, F, T].
    3. dsp::Istft (torch.istft, length = segmentSamples) of each stem.
    The complement stem, if any, is mix - stem 0, block by block as the stems are finished.

    The network is a function so tests can run the pipeline without a model; create() wraps an
    ai::InferenceSession. Worker thread, one separate() at a time. */
class RoFormerSeparator final : public Separator
{
public:
    /** Runs the network on one spectrogram: `real` and `imag` are [1, C, F, T]; `outReal` and
        `outImag` arrive sized for [1, S, C, F, T] and must be filled. */
    using Network = std::function<juce::Result(std::span<const float> real, std::span<const float> imag,
                                               std::vector<float>& outReal, std::vector<float>& outImag,
                                               const std::atomic<bool>* cancel)>;

    /** `parameters` should validate(); separate() fails if they don't. */
    RoFormerSeparator(RoFormerParameters parameters, Network network, juce::String providerDescription = "Test");

    /** Loads an Unblend RoFormer .onnx into an InferenceSession (CoreML preferred), reads its
        metadata over `fallback` and checks its tensors against the result. Worker thread. */
    static juce::Result create(const juce::MemoryBlock& model, const RoFormerParameters& fallback,
                               const InferenceOptions& options, std::unique_ptr<RoFormerSeparator>& separator);

    /** The settings in use (after the model's metadata). Any thread. */
    const RoFormerParameters& getParameters() const noexcept { return params; }

    juce::String getModelId() const override { return params.modelId; }
    double getSampleRate() const override { return 44100.0; }
    std::vector<Stem> getStems() const override;
    juce::String getProviderDescription() const override { return provider; }
    /** separateStream() over a buffer. */
    juce::Result separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                          const std::atomic<bool>* cancel, const Progress& progress) override;

    /** Streams through ChunkedRunner::runStream: besides the network's tensors it holds about one
        segment of the mix and one of each stem, however long the track. */
    juce::Result separateStream(int length, const MixReader& readMix, const StemWriter& writeStems,
                                const std::atomic<bool>* cancel, const Progress& progress) override;

    /** From the chunk that finishes `firstSample` to the end, then from the start
        (ChunkedRunner::runFrom): the same results as separateStream(), sooner where it matters. */
    bool canSeparateFrom() const override { return true; }
    juce::Result separateFrom(int length, int firstSample, const MixRangeReader& readMix,
                              const StemRangeWriter& writeStems, const std::atomic<bool>* cancel,
                              const Progress& progress) override;

private:
    /** separateStream() (readInOrder and writeInOrder set) or separateFrom() (readAt and writeAt). */
    juce::Result runChunks(int length, int firstSample, const MixReader* readInOrder, const StemWriter* writeInOrder,
                           const MixRangeReader* readAt, const StemRangeWriter* writeAt,
                           const std::atomic<bool>* cancel, const Progress& progress);

    RoFormerParameters params;
    Network network;
    juce::String provider;
    std::shared_ptr<InferenceSession> session; // kept alive for `network`
};

} // namespace gedit::ai
