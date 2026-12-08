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

#include "AI/Separation/RoFormerSeparator.h"

#include "AI/ChunkedRunner.h"
#include "Core/Jobs/Job.h"
#include "DSP/Spectral/Istft.h"
#include "DSP/Spectral/Stft.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gedit::ai
{

namespace
{
/** The metadata value for `key`, or nullptr. */
const std::string* findValue(const InferenceSession::Metadata& metadata, const char* key)
{
    const auto it = metadata.find(key);
    return it == metadata.end() ? nullptr : &it->second;
}

/** Reads a positive whole number. */
juce::Result readInt(const InferenceSession::Metadata& metadata, const char* key, int& value)
{
    if (const auto* text = findValue(metadata, key))
    {
        const auto trimmed = juce::String(*text).trim();
        if (trimmed.isEmpty() || !trimmed.containsOnly("0123456789") || trimmed.length() > 9)
            return juce::Result::fail("The model's \"" + juce::String(key) + "\" setting isn't a number.");
        value = trimmed.getIntValue();
    }
    return juce::Result::ok();
}

/** Reads "true" / "false". */
juce::Result readBool(const InferenceSession::Metadata& metadata, const char* key, bool& value)
{
    if (const auto* text = findValue(metadata, key))
    {
        const auto trimmed = juce::String(*text).trim().toLowerCase();
        if (trimmed != "true" && trimmed != "false")
            return juce::Result::fail("The model's \"" + juce::String(key) + "\" setting isn't true or false.");
        value = trimmed == "true";
    }
    return juce::Result::ok();
}

bool contains(const std::vector<std::string>& names, const std::string& name)
{
    return std::find(names.begin(), names.end(), name) != names.end();
}

/** The declared shape of `name`, or an empty shape. */
InferenceSession::Shape shapeOf(const std::vector<std::string>& names,
                                const std::vector<InferenceSession::Shape>& shapes, const std::string& name)
{
    for (size_t i = 0; i < names.size() && i < shapes.size(); ++i)
        if (names[i] == name)
            return shapes[i];
    return {};
}

/** True if a declared dimension is dynamic or equals `expected`. */
bool fits(std::int64_t declared, int expected) { return declared < 0 || declared == expected; }
} // namespace

//==============================================================================
std::optional<Stem> stemFromSourceName(const juce::String& name)
{
    const auto n = name.trim().toLowerCase();
    if (n == "vocals" || n == "vocal")
        return Stem::vocals;
    if (n == "drums")
        return Stem::drums;
    if (n == "bass")
        return Stem::bass;
    if (n == "other")
        return Stem::other;
    if (n == "guitar")
        return Stem::guitar;
    if (n == "piano")
        return Stem::piano;
    if (n == "instrumental" || n == "instrum" || n == "accompaniment" || n == "no_vocals")
        return Stem::instrumental;
    return std::nullopt;
}

juce::Result RoFormerParameters::getStems(std::vector<Stem>& stems) const
{
    stems.clear();
    if (numStems < 1 || static_cast<size_t>(numStems) > sources.size())
        return juce::Result::fail("The separation model's stem list doesn't match its outputs.");

    for (size_t i = 0; i < static_cast<size_t>(numStems); ++i)
    {
        const auto stem = stemFromSourceName(sources[i]);
        if (!stem.has_value())
            return juce::Result::fail("The separation model makes a stem GEdit Studio doesn't know: \"" + sources[i] +
                                      "\".");
        stems.push_back(*stem);
    }

    if (outputComplement)
    {
        if (sources.size() < 2)
            return juce::Result::fail("The separation model's stem list doesn't match its outputs.");
        // Unblend names a vocal model's remainder "other"; it is everything but the vocals.
        auto complement =
            stems.front() == Stem::vocals ? std::optional<Stem>(Stem::instrumental) : stemFromSourceName(sources[1]);
        if (!complement.has_value())
            return juce::Result::fail("The separation model makes a stem GEdit Studio doesn't know: \"" + sources[1] +
                                      "\".");
        stems.push_back(*complement);
    }
    return juce::Result::ok();
}

int RoFormerParameters::getStep() const noexcept
{
    if (splitOverlap > 0.0)
        return juce::jmax(1, static_cast<int>(static_cast<double>(segmentSamples) * (1.0 - splitOverlap)));
    return juce::jmax(1, segmentSamples / juce::jmax(1, numOverlap));
}

juce::Result RoFormerParameters::validate() const
{
    if (fftSize < 2 || !juce::isPowerOfTwo(fftSize))
        return juce::Result::fail("This separation model's FFT size isn't supported.");
    if (hopSize < 1 || hopSize > fftSize)
        return juce::Result::fail("This separation model's hop size isn't supported.");
    if (winLength != fftSize)
        return juce::Result::fail("This separation model's window length isn't supported.");
    if (segmentSamples <= fftSize / 2 || segmentSamples % hopSize != 0)
        return juce::Result::fail("This separation model's segment length isn't supported.");
    if (numChannels < 1)
        return juce::Result::fail("This separation model's channel count isn't supported.");
    if (numOverlap < 1)
        return juce::Result::fail("The separation overlap must be at least 1.");
    if (!(splitOverlap >= 0.0 && splitOverlap < 1.0))
        return juce::Result::fail("The separation overlap must be at least 0 and less than 1.");
    if (outputComplement && numStems != 1)
        return juce::Result::fail("The separation model's stem list doesn't match its outputs.");
    std::vector<Stem> stems;
    return getStems(stems);
}

juce::Result RoFormerParameters::applyMetadata(const InferenceSession::Metadata& metadata)
{
    if (const auto* family = findValue(metadata, "model_family"); family != nullptr && *family != "roformer")
        return juce::Result::fail("This isn't a RoFormer model (it is \"" + juce::String(*family) + "\").");
    if (const auto* window = findValue(metadata, "stft_window"); window != nullptr && *window != "hann")
        return juce::Result::fail("This separation model's STFT window isn't supported.");

    bool externalNormalization = false;
    int sampleRate = 44100;
    for (const auto& step :
         {readInt(metadata, "stft_n_fft", fftSize), readInt(metadata, "stft_hop_length", hopSize),
          readInt(metadata, "stft_win_length", winLength), readInt(metadata, "segment_samples", segmentSamples),
          readInt(metadata, "audio_channels", numChannels), readInt(metadata, "num_stems", numStems),
          readInt(metadata, "sample_rate", sampleRate), readBool(metadata, "stft_normalized", normalized),
          readBool(metadata, "output_complement", outputComplement),
          readBool(metadata, "external_normalization", externalNormalization)})
        if (step.failed())
            return step;

    if (externalNormalization)
        return juce::Result::fail("This separation model needs normalisation GEdit Studio doesn't do for RoFormers.");
    if (sampleRate != 44100)
        return juce::Result::fail("This separation model runs at " + juce::String(sampleRate) +
                                  " Hz; only 44.1 kHz is supported.");

    if (const auto* text = findValue(metadata, "sources"))
    {
        const auto parsed = juce::JSON::parse(juce::String(*text));
        const auto* list = parsed.getArray();
        if (list == nullptr || list->isEmpty())
            return juce::Result::fail("The model's \"sources\" setting isn't a list of stems.");
        sources.clear();
        for (const auto& name : *list)
            sources.push_back(name.toString());
    }

    return validate();
}

//==============================================================================
RoFormerSeparator::RoFormerSeparator(RoFormerParameters parameters, Network networkToUse,
                                     juce::String providerDescription)
    : params(std::move(parameters)),
      network(std::move(networkToUse)),
      provider(std::move(providerDescription))
{
}

juce::Result RoFormerSeparator::create(const juce::MemoryBlock& model, const RoFormerParameters& fallback,
                                       const InferenceOptions& options, std::unique_ptr<RoFormerSeparator>& separator)
{
    separator.reset();
    std::unique_ptr<InferenceSession> created;
    if (const auto result = InferenceSession::create(model, options, created); result.failed())
        return result;
    std::shared_ptr<InferenceSession> shared(std::move(created));

    auto p = fallback;
    if (const auto result = p.applyMetadata(shared->getMetadata()); result.failed())
        return result;

    // Unblend's tensor names; a file that names them differently is read positionally.
    const auto& inputs = shared->getInputNames();
    const auto& outputs = shared->getOutputNames();
    if (!contains(inputs, p.inputReal) || !contains(inputs, p.inputImag))
    {
        if (inputs.size() != 2)
            return juce::Result::fail("The separation model doesn't take a real and an imaginary spectrogram.");
        p.inputReal = inputs[0];
        p.inputImag = inputs[1];
    }
    if (!contains(outputs, p.outputReal) || !contains(outputs, p.outputImag))
    {
        if (outputs.size() < 2)
            return juce::Result::fail("The separation model doesn't return a real and an imaginary spectrogram.");
        p.outputReal = outputs[0];
        p.outputImag = outputs[1];
    }

    // The graph is traced at one segment length: its declared T and S win over the metadata.
    const auto inShape = shapeOf(inputs, shared->getInputShapes(), p.inputReal);
    if (inShape.size() == 4)
    {
        if (inShape[3] > 1 && inShape[3] != p.getNumFrames())
            p.segmentSamples = static_cast<int>(inShape[3] - 1) * p.hopSize;
        if (!fits(inShape[1], p.numChannels) || !fits(inShape[2], p.getNumBins()) ||
            !fits(inShape[3], p.getNumFrames()))
            return juce::Result::fail("The separation model's input shape doesn't match its STFT settings.");
    }
    const auto outShape = shapeOf(outputs, shared->getOutputShapes(), p.outputReal);
    if (outShape.size() == 5 && outShape[1] > 0)
        p.numStems = static_cast<int>(outShape[1]);
    if (const auto result = p.validate(); result.failed())
        return result;

    const std::vector<std::int64_t> inputShape{1, p.numChannels, p.getNumBins(), p.getNumFrames()};
    const std::vector<std::int64_t> outputShape{1, p.numStems, p.numChannels, p.getNumBins(), p.getNumFrames()};
    const auto names = p;

    auto run = [shared, names, inputShape, outputShape](std::span<const float> real, std::span<const float> imag,
                                                        std::vector<float>& outReal, std::vector<float>& outImag,
                                                        const std::atomic<bool>* cancel)
    {
        InferenceSession::Inputs in{{names.inputReal, TensorView{inputShape, real}},
                                    {names.inputImag, TensorView{inputShape, imag}}};
        InferenceSession::Outputs out;
        out[names.outputReal] = Tensor{outputShape, std::move(outReal)};
        out[names.outputImag] = Tensor{outputShape, std::move(outImag)};
        const auto result = shared->run(in, out, cancel);
        outReal = std::move(out[names.outputReal].data);
        outImag = std::move(out[names.outputImag].data);
        return result;
    };

    separator = std::make_unique<RoFormerSeparator>(p, run, shared->getProviderDescription());
    separator->session = shared;
    return juce::Result::ok();
}

std::vector<Stem> RoFormerSeparator::getStems() const
{
    std::vector<Stem> stems;
    params.getStems(stems);
    return stems;
}

juce::Result RoFormerSeparator::separate(const juce::AudioBuffer<float>& mix,
                                         std::vector<juce::AudioBuffer<float>>& stems, const std::atomic<bool>* cancel,
                                         const Progress& progress)
{
    if (const auto valid = params.validate(); valid.failed())
        return valid;
    if (mix.getNumChannels() != params.numChannels)
        return juce::Result::fail("Stem separation needs a stereo mix.");

    const int numChannels = mix.getNumChannels();
    const int numSamples = mix.getNumSamples();
    stems.assign(getStems().size(), juce::AudioBuffer<float>(numChannels, numSamples));

    int readPosition = 0, writePosition = 0;
    const auto readMix = [&mix, &readPosition, numSamples](juce::AudioBuffer<float>& dest, int destStart, int count)
    {
        const auto available = juce::jlimit(0, count, numSamples - readPosition);
        for (int c = 0; c < dest.getNumChannels(); ++c)
        {
            if (available > 0)
                dest.copyFrom(c, destStart, mix, c, readPosition, available);
            if (available < count)
                dest.clear(c, destStart + available, count - available);
        }
        readPosition += available;
        return juce::Result::ok();
    };
    const auto writeStems =
        [&stems, &writePosition, numSamples](const std::vector<juce::AudioBuffer<float>>& blocks, int start, int count)
    {
        if (count > numSamples - writePosition || blocks.size() != stems.size())
            return juce::Result::fail("The separation produced the wrong amount of audio.");
        for (size_t s = 0; s < stems.size(); ++s)
            for (int c = 0; c < stems[s].getNumChannels(); ++c)
                stems[s].copyFrom(c, writePosition, blocks[s], c, start, count);
        writePosition += count;
        return juce::Result::ok();
    };

    return separateStream(numSamples, readMix, writeStems, cancel, progress);
}

juce::Result RoFormerSeparator::separateStream(int numSamples, const MixReader& readMix, const StemWriter& writeStems,
                                               const std::atomic<bool>* cancel, const Progress& progress)
{
    if (!readMix || !writeStems)
        return juce::Result::fail("The separation was set up wrongly.");
    return runChunks(numSamples, 0, &readMix, &writeStems, nullptr, nullptr, cancel, progress);
}

juce::Result RoFormerSeparator::separateFrom(int numSamples, int firstSample, const MixRangeReader& readMix,
                                             const StemRangeWriter& writeStems, const std::atomic<bool>* cancel,
                                             const Progress& progress)
{
    if (!readMix || !writeStems)
        return juce::Result::fail("The separation was set up wrongly.");
    return runChunks(numSamples, firstSample, nullptr, nullptr, &readMix, &writeStems, cancel, progress);
}

juce::Result RoFormerSeparator::runChunks(int numSamples, int firstSample, const MixReader* readInOrder,
                                          const StemWriter* writeInOrder, const MixRangeReader* readAt,
                                          const StemRangeWriter* writeAt, const std::atomic<bool>* cancel,
                                          const Progress& progress)
{
    const auto isCancelled = [cancel] { return cancel != nullptr && cancel->load(); };

    if (const auto valid = params.validate(); valid.failed())
        return valid;
    if (params.numChannels != 2)
        return juce::Result::fail("Stem separation needs a stereo mix.");
    if (!network)
        return juce::Result::fail("The separation model isn't loaded.");
    const bool inOrder = readInOrder != nullptr && writeInOrder != nullptr;
    if (numSamples < 0 || (!inOrder && (readAt == nullptr || writeAt == nullptr)))
        return juce::Result::fail("The separation was set up wrongly.");

    const int numChannels = params.numChannels;
    const int numBins = params.getNumBins();
    const int numFrames = params.getNumFrames();
    const auto numStems = static_cast<size_t>(params.numStems);

    if (numSamples == 0)
        return juce::Result::ok();

    dsp::Stft stft(params.fftSize, params.hopSize);
    dsp::Istft istft(params.fftSize, params.hopSize);
    dsp::Spectrogram spectrum;

    // Memory (checked for the GPU work): every buffer here is made once per run and reused for every
    // chunk, never per chunk. The STFT of one chunk (`spectrum`, about 19 MB for BS-RoFormer SW) is
    // the only spectrogram that exists: it is overwritten by the next chunk, and no chunk's spectrum
    // outlives its own process() call. The network's outputs are written in place (the session gets
    // `outReal` / `outImag` already sized and fills them without a copy, see create()), and the
    // inputs are passed without copying (TensorView). The tensors are float32: the fp16 models take
    // and return float32 (only their weights are fp16), so there is no conversion to avoid.
    // Planar [C, F, T] per real / imaginary part, as the graph takes it; outputs [S, C, F, T].
    const auto plane = static_cast<size_t>(numChannels) * static_cast<size_t>(numBins) * static_cast<size_t>(numFrames);
    std::vector<float> real(plane), imag(plane), outReal(numStems * plane), outImag(numStems * plane),
        stemSpectrum(plane * 2);

    // torch.stft(normalized=True) scales by 1 / sqrt(n_fft) and torch.istft undoes it.
    const auto norm = std::sqrt(static_cast<float>(params.fftSize));
    const float inScale = params.normalized ? 1.0f / norm : 1.0f;
    const float outScale = params.normalized ? norm : 1.0f;

    auto process = [&](const juce::AudioBuffer<float>& chunk,
                       std::vector<juce::AudioBuffer<float>>& chunkStems) -> juce::Result
    {
        if (isCancelled())
            return core::Job::cancelledResult();

        // dsp::Spectrogram is [C, F, T, 2] (re, im interleaved): the same order, split in two.
        stft.process(chunk, spectrum);
        if (spectrum.numChannels != numChannels || spectrum.numBins != numBins || spectrum.numFrames != numFrames)
            return juce::Result::fail("The spectrogram doesn't match the separation model's shape.");
        for (size_t i = 0; i < plane; ++i)
        {
            real[i] = spectrum.data[2 * i] * inScale;
            imag[i] = spectrum.data[2 * i + 1] * inScale;
        }

        outReal.resize(numStems * plane);
        outImag.resize(numStems * plane);
        if (const auto ran = network(real, imag, outReal, outImag, cancel); ran.failed())
            return isCancelled() ? core::Job::cancelledResult() : ran;
        if (outReal.size() != numStems * plane || outImag.size() != numStems * plane)
            return juce::Result::fail("The separation model returned an unexpected shape.");

        for (size_t s = 0; s < numStems; ++s)
        {
            const auto offset = s * plane;
            for (size_t i = 0; i < plane; ++i)
            {
                stemSpectrum[2 * i] = outReal[offset + i] * outScale;
                stemSpectrum[2 * i + 1] = outImag[offset + i] * outScale;
            }
            istft.process(std::span<const float>(stemSpectrum), numChannels, numFrames, chunk.getNumSamples(),
                          chunkStems[s].getArrayOfWritePointers());
        }
        return juce::Result::ok();
    };

    // The complement stem (mix - stem 0) needs the mix for the samples being written: keep what has
    // been read and not yet written (at most about a chunk).
    juce::AudioBuffer<float> pending(numChannels, 0);
    int pendingCount = 0, written = 0;
    std::vector<juce::AudioBuffer<float>> outputs;

    const auto read = [&](juce::AudioBuffer<float>& dest, int destStart, int count) -> juce::Result
    {
        if (const auto loaded = (*readInOrder)(dest, destStart, count); loaded.failed() || !params.outputComplement)
            return loaded;
        if (pending.getNumSamples() < pendingCount + count)
            pending.setSize(numChannels, pendingCount + count, true, false, true);
        for (int c = 0; c < numChannels; ++c)
            pending.copyFrom(c, pendingCount, dest, c, destStart, count);
        pendingCount += count;
        return juce::Result::ok();
    };

    const auto write = [&](const std::vector<juce::AudioBuffer<float>>& stems, int start, int count) -> juce::Result
    {
        if (!params.outputComplement)
            return (*writeInOrder)(stems, start, count);
        if (count > pendingCount || stems.empty())
            return juce::Result::fail("The separation got ahead of its input.");

        outputs.resize(numStems + 1);
        for (auto& output : outputs)
            if (output.getNumChannels() != numChannels || output.getNumSamples() < count)
                output.setSize(numChannels, count, false, false, true);
        for (size_t s = 0; s < numStems; ++s)
            for (int c = 0; c < numChannels; ++c)
                outputs[s].copyFrom(c, 0, stems[s], c, start, count);
        for (int c = 0; c < numChannels; ++c)
        {
            const auto* in = pending.getReadPointer(c);
            const auto* first = stems.front().getReadPointer(c, start);
            auto* out = outputs[numStems].getWritePointer(c);
            for (int i = 0; i < count; ++i)
                out[i] = in[i] - first[i];

            // Forget the mix just used.
            auto* held = pending.getWritePointer(c);
            std::copy(held + count, held + pendingCount, held);
        }
        pendingCount -= count;
        written += count;
        return (*writeInOrder)(outputs, 0, count);
    };

    // Out of order (separateFrom()): the complement reads the mix for exactly the samples written,
    // the same samples the in-order run keeps in `pending`, so the results are identical.
    juce::AudioBuffer<float> mixRange;
    const auto writeRange = [&](const std::vector<juce::AudioBuffer<float>>& stems, int start, int position,
                                int count) -> juce::Result
    {
        if (!params.outputComplement)
            return (*writeAt)(stems, start, position, count);
        if (stems.empty())
            return juce::Result::fail("The separation model returned no stems.");

        outputs.resize(numStems + 1);
        for (auto& output : outputs)
            if (output.getNumChannels() != numChannels || output.getNumSamples() < count)
                output.setSize(numChannels, count, false, false, true);
        if (mixRange.getNumChannels() != numChannels || mixRange.getNumSamples() < count)
            mixRange.setSize(numChannels, count, false, false, true);
        if (const auto loaded = (*readAt)(mixRange, 0, position, count); loaded.failed())
            return loaded;
        for (size_t s = 0; s < numStems; ++s)
            for (int c = 0; c < numChannels; ++c)
                outputs[s].copyFrom(c, 0, stems[s], c, start, count);
        for (int c = 0; c < numChannels; ++c)
        {
            const auto* in = mixRange.getReadPointer(c);
            const auto* first = stems.front().getReadPointer(c, start);
            auto* out = outputs[numStems].getWritePointer(c);
            for (int i = 0; i < count; ++i)
                out[i] = in[i] - first[i];
        }
        written += count;
        return (*writeAt)(outputs, 0, position, count);
    };

    ChunkSettings settings;
    settings.chunkLength = params.segmentSamples;
    settings.numOverlap = params.numOverlap;
    settings.stepLength = params.splitOverlap > 0.0 ? params.getStep() : 0; // 0: from numOverlap
    settings.numStems = params.numStems;
    settings.window = params.chunkWindow;

    core::JobContext* contextPointer = nullptr;
    core::JobContext context(
        [&progress, &contextPointer]
        {
            if (progress && contextPointer != nullptr)
                progress(contextPointer->getProgress());
        });
    contextPointer = &context;

    ChunkedRunner runner(settings);
    const auto ran = inOrder ? runner.runStream(numChannels, numSamples, read, process, write, context)
                             : runner.runFrom(numChannels, numSamples, runner.getChunkAt(firstSample, numSamples),
                                              *readAt, process, writeRange, context);
    if (ran.failed())
        return isCancelled() ? core::Job::cancelledResult() : ran;
    if (params.outputComplement && written != numSamples)
        return juce::Result::fail("The separation model returned audio of the wrong length.");

    if (progress)
        progress(1.0);
    return juce::Result::ok();
}

} // namespace gedit::ai
