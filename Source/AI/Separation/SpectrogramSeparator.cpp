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

#include "AI/Separation/SpectrogramSeparator.h"

#include "AI/Separation/RoFormerSeparator.h"
#include "Core/Jobs/Job.h"
#include "DSP/Primitives/Reflect.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace gedit::ai
{

namespace
{
/** Unblend's normalisation guard: (x - mean) / (1e-5 + std). */
constexpr double normalisationEpsilon = 1.0e-5;

/** The metadata value for `key`, or nullptr. */
const std::string* findValue(const InferenceSession::Metadata& metadata, const char* key)
{
    const auto it = metadata.find(key);
    return it == metadata.end() ? nullptr : &it->second;
}

/** Reads a positive whole number, if the key is there. */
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

/** Reads "true" / "false", if the key is there. */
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

size_t toSize(int value) { return static_cast<size_t>(juce::jmax(0, value)); }

juce::String getFamilyName(SpectrogramFamily family)
{
    return family == SpectrogramFamily::htDemucs ? "HT Demucs" : "SCNet";
}
} // namespace

//==============================================================================
int SpectrogramModelParameters::getScnetPadding(int samples, int hop) noexcept
{
    if (hop < 1 || samples < 0)
        return 0;
    auto padding = hop - samples % hop;
    if (((samples + padding) / hop) % 2 == 0)
        padding += hop;
    return padding;
}

int SpectrogramModelParameters::getStftPadding() const noexcept
{
    if (family == SpectrogramFamily::htDemucs)
        return hopSize / 2 * 3;
    return getScnetPadding(segmentSamples, hopSize);
}

int SpectrogramModelParameters::getTransformSamples() const noexcept
{
    if (family == SpectrogramFamily::htDemucs)
        return 2 * getStftPadding() + getNumFrames() * hopSize;
    return segmentSamples + getStftPadding();
}

int SpectrogramModelParameters::getNumBins() const noexcept
{
    return family == SpectrogramFamily::htDemucs ? fftSize / 2 : fftSize / 2 + 1;
}

int SpectrogramModelParameters::getNumFrames() const noexcept
{
    const auto hop = juce::jmax(1, hopSize);
    if (family == SpectrogramFamily::htDemucs)
        return (segmentSamples + hop - 1) / hop;
    return 1 + getTransformSamples() / hop;
}

size_t SpectrogramModelParameters::getPlaneSize() const noexcept
{
    return toSize(numChannels) * toSize(getNumBins()) * toSize(getNumFrames());
}

int SpectrogramModelParameters::getStep() const noexcept
{
    // int(L * (1 - split_overlap)), as unblend/apply.py computes the stride.
    return juce::jmax(1, static_cast<int>(static_cast<double>(segmentSamples) * (1.0 - splitOverlap)));
}

juce::Result SpectrogramModelParameters::getStems(std::vector<Stem>& stems) const
{
    stems.clear();
    if (numStems < 1 || toSize(numStems) > sources.size())
        return juce::Result::fail("The separation model's stem list doesn't match its outputs.");

    for (size_t i = 0; i < toSize(numStems); ++i)
    {
        const auto stem = stemFromSourceName(sources[i]);
        if (!stem.has_value())
            return juce::Result::fail("The separation model makes a stem GEdit Studio doesn't know: \"" + sources[i] +
                                      "\".");
        stems.push_back(*stem);
    }

    if (addInstrumental)
    {
        if (std::find(stems.begin(), stems.end(), Stem::vocals) == stems.end())
            return juce::Result::fail("The separation model makes no vocals to take the instrumental from.");
        if (std::find(stems.begin(), stems.end(), Stem::instrumental) == stems.end())
            stems.push_back(Stem::instrumental);
    }
    return juce::Result::ok();
}

juce::Result SpectrogramModelParameters::validate() const
{
    if (fftSize < 2 || !juce::isPowerOfTwo(fftSize))
        return juce::Result::fail("This separation model's FFT size isn't supported.");
    if (hopSize < 1 || hopSize > fftSize)
        return juce::Result::fail("This separation model's hop size isn't supported.");
    if (winLength != fftSize)
        return juce::Result::fail("This separation model's window length isn't supported.");
    if (segmentSamples <= fftSize / 2 || segmentSamples > 20'000'000)
        return juce::Result::fail("This separation model's segment length isn't supported.");
    if (numChannels < 1)
        return juce::Result::fail("This separation model's channel count isn't supported.");
    if (!(splitOverlap >= 0.0 && splitOverlap < 1.0))
        return juce::Result::fail("The separation overlap must be at least 0 and below 1.");

    if (family == SpectrogramFamily::htDemucs)
    {
        // Demucs' framing: hop = n_fft / 4, and 2 * (hop / 2 * 3) = 3 hops of padding, so the STFT
        // has exactly le + 4 frames.
        if (hopSize % 2 != 0 || fftSize != 4 * hopSize)
            return juce::Result::fail("This HT Demucs model's STFT settings aren't supported.");
        if (window != dsp::StftWindow::hann)
            return juce::Result::fail("This HT Demucs model's STFT window isn't supported.");
    }
    else if (getTransformSamples() % hopSize != 0)
    {
        return juce::Result::fail("This SCNet model's segment length isn't supported.");
    }

    std::vector<Stem> stems;
    return getStems(stems);
}

juce::Result SpectrogramModelParameters::applyMetadata(const InferenceSession::Metadata& metadata)
{
    if (const auto* name = findValue(metadata, "model_family"))
    {
        const auto expected = family == SpectrogramFamily::htDemucs ? "demucs" : "scnet";
        if (*name != expected)
            return juce::Result::fail("This isn't an " + getFamilyName(family) + " model (it is \"" +
                                      juce::String(*name) + "\").");
    }

    if (const auto* name = findValue(metadata, "stft_window"))
    {
        if (*name == "hann")
            window = dsp::StftWindow::hann;
        else if (*name == "none")
            window = dsp::StftWindow::rectangular;
        else
            return juce::Result::fail("This separation model's STFT window isn't supported.");
    }

    int sampleRate = 44100, segment = -1, logicalSegment = -1, stftPad = -1, frameTrim = 2;
    for (const auto& step :
         {readInt(metadata, "stft_n_fft", fftSize), readInt(metadata, "stft_hop_length", hopSize),
          readInt(metadata, "stft_win_length", winLength), readInt(metadata, "audio_channels", numChannels),
          readInt(metadata, "sample_rate", sampleRate), readInt(metadata, "segment_samples", segment),
          readInt(metadata, "logical_segment_samples", logicalSegment), readInt(metadata, "stft_pad_samples", stftPad),
          readInt(metadata, "stft_frame_trim", frameTrim), readBool(metadata, "stft_normalized", normalized),
          readBool(metadata, "external_normalization", trackNormalization)})
        if (step.failed())
            return step;

    if (sampleRate != 44100)
        return juce::Result::fail("This separation model runs at " + juce::String(sampleRate) +
                                  " Hz; only 44.1 kHz is supported.");

    if (family == SpectrogramFamily::htDemucs)
    {
        if (segment > 0)
            segmentSamples = segment;
        if (frameTrim != 2 || (stftPad >= 0 && stftPad != hopSize / 2 * 3))
            return juce::Result::fail("This HT Demucs model's STFT framing isn't supported.");
    }
    else
    {
        // segment_samples is the padded length the graph sees; logical_segment_samples the chunk.
        if (logicalSegment > 0)
            segmentSamples = logicalSegment;
        else if (segment > 0 && stftPad >= 0)
            segmentSamples = segment - stftPad;
        trackNormalization = false; // SCNet runs on the raw mix
        if (segment > 0 && segment != segmentSamples + getScnetPadding(segmentSamples, hopSize))
            return juce::Result::fail("This SCNet model's segment length doesn't match its padding.");
    }

    if (const auto* text = findValue(metadata, "sources"))
    {
        const auto parsed = juce::JSON::parse(juce::String(*text));
        const auto* list = parsed.getArray();
        if (list == nullptr || list->isEmpty())
            return juce::Result::fail("The model's \"sources\" setting isn't a list of stems.");
        sources.clear();
        for (const auto& name : *list)
            sources.push_back(name.toString());
        numStems = static_cast<int>(sources.size());
    }

    return validate();
}

//==============================================================================
SpectrogramTransform::SpectrogramTransform(const SpectrogramModelParameters& parameters)
    : params(parameters),
      numBins(parameters.getNumBins()),
      numFrames(parameters.getNumFrames()),
      transformSamples(parameters.getTransformSamples()),
      padding(parameters.getStftPadding()),
      stft(parameters.fftSize, parameters.hopSize, parameters.window),
      istft(parameters.fftSize, parameters.hopSize, parameters.window)
{
    jassert(params.validate().wasOk());

    // torch.stft(normalized=True) scales by 1 / sqrt(n_fft) and torch.istft undoes it.
    const auto norm = std::sqrt(static_cast<float>(params.fftSize));
    inScale = params.normalized ? 1.0f / norm : 1.0f;
    outScale = params.normalized ? norm : 1.0f;

    padded.setSize(params.numChannels, transformSamples);
    padded.clear(); // SCNet's trailing zeros are never written again

    const auto allBins = params.fftSize / 2 + 1;
    const auto allFrames = 1 + transformSamples / params.hopSize; // HT Demucs: numFrames + 4
    spectrum.setSize(params.numChannels, allBins, allFrames);
    stemSpectrum.setSize(params.numChannels, allBins, allFrames); // the parts never written stay zero
    if (params.hasWaveBranch())
        istftOut.setSize(params.numChannels, padding + params.segmentSamples);
}

void SpectrogramTransform::analyse(const juce::AudioBuffer<float>& chunk, std::span<float> real, std::span<float> imag)
{
    const auto numChannels = params.numChannels;
    const auto length = params.segmentSamples;
    jassert(chunk.getNumChannels() == numChannels && chunk.getNumSamples() == length);
    jassert(real.size() == params.getPlaneSize() && imag.size() == params.getPlaneSize());

    const auto isDemucs = params.family == SpectrogramFamily::htDemucs;
    for (int c = 0; c < numChannels; ++c)
    {
        const auto* in = chunk.getReadPointer(c);
        auto* dest = padded.getWritePointer(c);
        if (isDemucs)
        {
            // Demucs' pad1d(reflect): `padding` on the left, the rest of transformSamples on the right.
            for (int i = 0; i < transformSamples; ++i)
                dest[i] = in[dsp::reflectIndex(i - padding, length)];
        }
        else
        {
            std::copy(in, in + length, dest); // then the trailing zeros, set once
        }
    }

    stft.process(padded.getArrayOfReadPointers(), numChannels, transformSamples, spectrum);

    // HT Demucs keeps frames 2 .. 2 + le and drops the top bin; SCNet keeps everything.
    const auto frameOffset = isDemucs ? 2 : 0;
    size_t index = 0;
    for (int c = 0; c < numChannels; ++c)
        for (int bin = 0; bin < numBins; ++bin)
            for (int frame = 0; frame < numFrames; ++frame, ++index)
            {
                const auto from = spectrum.indexOf(c, bin, frame + frameOffset);
                real[index] = spectrum.data[from] * inScale;
                imag[index] = spectrum.data[from + 1] * inScale;
            }
}

void SpectrogramTransform::synthesise(std::span<const float> real, std::span<const float> imag, float* const* out)
{
    const auto numChannels = params.numChannels;
    const auto length = params.segmentSamples;
    jassert(real.size() >= params.getPlaneSize() && imag.size() >= params.getPlaneSize());

    const auto isDemucs = params.family == SpectrogramFamily::htDemucs;
    const auto frameOffset = isDemucs ? 2 : 0;
    size_t index = 0;
    for (int c = 0; c < numChannels; ++c)
        for (int bin = 0; bin < numBins; ++bin)
            for (int frame = 0; frame < numFrames; ++frame, ++index)
            {
                const auto to = stemSpectrum.indexOf(c, bin, frame + frameOffset);
                stemSpectrum.data[to] = real[index] * outScale;
                stemSpectrum.data[to + 1] = imag[index] * outScale;
            }

    if (!isDemucs)
    {
        istft.process(std::span<const float>(stemSpectrum.data), numChannels, stemSpectrum.numFrames, length, out);
        return;
    }

    // HTDemucs._ispec: the iSTFT of length le * hop + 2 * pad, then samples [pad, pad + L).
    istft.process(std::span<const float>(stemSpectrum.data), numChannels, stemSpectrum.numFrames, padding + length,
                  istftOut.getArrayOfWritePointers());
    for (int c = 0; c < numChannels; ++c)
    {
        const auto* from = istftOut.getReadPointer(c, padding);
        std::copy(from, from + length, out[c]);
    }
}

//==============================================================================
SpectrogramSeparator::SpectrogramSeparator(SpectrogramModelParameters parameters, Network networkToUse,
                                           juce::String providerDescription)
    : params(std::move(parameters)),
      network(std::move(networkToUse)),
      provider(std::move(providerDescription))
{
    if (params.validate().failed())
        return; // separate() reports it

    transform = std::make_unique<SpectrogramTransform>(params);

    ChunkSettings settings;
    settings.chunkLength = params.segmentSamples;
    settings.numOverlap = 1; // the step is set directly
    settings.stepLength = params.getStep();
    settings.numStems = params.numStems;
    settings.window = ChunkWindow::triangular;
    runner = std::make_unique<ChunkedRunner>(settings);

    const auto plane = params.getPlaneSize();
    const auto numStems = toSize(params.numStems);
    const auto waveSize = toSize(params.numChannels) * toSize(params.segmentSamples);
    real.assign(plane, 0.0f);
    imag.assign(plane, 0.0f);
    outReal.assign(numStems * plane, 0.0f);
    outImag.assign(numStems * plane, 0.0f);
    if (params.hasWaveBranch())
    {
        audio.assign(waveSize, 0.0f);
        outWave.assign(numStems * waveSize, 0.0f);
    }

    outputs.resize(getStems().size());
    for (auto& output : outputs)
        output.setSize(params.numChannels, params.segmentSamples);
    if (params.addInstrumental)
        pending.setSize(params.numChannels, 2 * params.segmentSamples);

    for (size_t i = 0; i < numStems; ++i)
        if (stemFromSourceName(params.sources[i]) == Stem::vocals)
            vocalsIndex = i;
}

SpectrogramSeparator::~SpectrogramSeparator() = default;

juce::Result SpectrogramSeparator::create(const juce::MemoryBlock& model, const SpectrogramModelParameters& fallback,
                                          const InferenceOptions& options,
                                          std::unique_ptr<SpectrogramSeparator>& separator)
{
    separator.reset();
    std::unique_ptr<InferenceSession> created;
    if (const auto result = InferenceSession::create(model, options, created); result.failed())
        return result;
    std::shared_ptr<InferenceSession> shared(std::move(created));

    auto p = fallback;
    if (const auto result = p.applyMetadata(shared->getMetadata()); result.failed())
        return result;

    // Unblend's tensor names; a file that names them differently is read positionally (the order
    // Unblend exports them in).
    const auto wave = p.hasWaveBranch();
    const auto& inputs = shared->getInputNames();
    const auto& outputNames = shared->getOutputNames();
    if (!contains(inputs, p.inputReal) || !contains(inputs, p.inputImag) || (wave && !contains(inputs, p.inputAudio)))
    {
        if (inputs.size() != (wave ? 3u : 2u))
            return juce::Result::fail("The separation model doesn't take the inputs " + getFamilyName(p.family) +
                                      " needs.");
        p.inputReal = inputs[0];
        p.inputImag = inputs[1];
        if (wave)
            p.inputAudio = inputs[2];
    }
    if (!contains(outputNames, p.outputReal) || !contains(outputNames, p.outputImag) ||
        (wave && !contains(outputNames, p.outputWave)))
    {
        if (outputNames.size() < (wave ? 3u : 2u))
            return juce::Result::fail("The separation model doesn't return the outputs " + getFamilyName(p.family) +
                                      " needs.");
        p.outputReal = outputNames[0];
        p.outputImag = outputNames[1];
        if (wave)
            p.outputWave = outputNames[2];
    }

    // The graph is traced at one chunk length: check its declared shapes against the settings.
    const auto outShape = shapeOf(outputNames, shared->getOutputShapes(), p.outputReal);
    if (outShape.size() == 5 && outShape[1] > 0)
        p.numStems = static_cast<int>(outShape[1]);
    if (const auto result = p.validate(); result.failed())
        return result;

    const auto inShape = shapeOf(inputs, shared->getInputShapes(), p.inputReal);
    if (inShape.size() == 4 &&
        (!fits(inShape[1], p.numChannels) || !fits(inShape[2], p.getNumBins()) || !fits(inShape[3], p.getNumFrames())))
        return juce::Result::fail("The separation model's input shape doesn't match its STFT settings.");
    if (outShape.size() == 5 && (!fits(outShape[2], p.numChannels) || !fits(outShape[3], p.getNumBins()) ||
                                 !fits(outShape[4], p.getNumFrames())))
        return juce::Result::fail("The separation model's output shape doesn't match its STFT settings.");
    if (wave)
    {
        const auto audioShape = shapeOf(inputs, shared->getInputShapes(), p.inputAudio);
        if (audioShape.size() == 3 && (!fits(audioShape[1], p.numChannels) || !fits(audioShape[2], p.segmentSamples)))
            return juce::Result::fail("The separation model's audio input doesn't match its segment length.");
        const auto waveShape = shapeOf(outputNames, shared->getOutputShapes(), p.outputWave);
        if (waveShape.size() == 4 && (!fits(waveShape[1], p.numStems) || !fits(waveShape[2], p.numChannels) ||
                                      !fits(waveShape[3], p.segmentSamples)))
            return juce::Result::fail("The separation model's audio output doesn't match its segment length.");
    }

    const std::vector<std::int64_t> specShape{1, p.numChannels, p.getNumBins(), p.getNumFrames()};
    const std::vector<std::int64_t> outSpecShape{1, p.numStems, p.numChannels, p.getNumBins(), p.getNumFrames()};
    const std::vector<std::int64_t> audioShape{1, p.numChannels, p.segmentSamples};
    const std::vector<std::int64_t> outWaveShape{1, p.numStems, p.numChannels, p.segmentSamples};
    const auto names = p;

    auto runGraph = [shared, names, specShape, outSpecShape, audioShape, outWaveShape](
                        std::span<const float> realIn, std::span<const float> imagIn, std::span<const float> audioIn,
                        std::vector<float>& realOut, std::vector<float>& imagOut, std::vector<float>& waveOut,
                        const std::atomic<bool>* cancel)
    {
        InferenceSession::Inputs in{{names.inputReal, TensorView{specShape, realIn}},
                                    {names.inputImag, TensorView{specShape, imagIn}}};
        if (names.hasWaveBranch())
            in[names.inputAudio] = TensorView{audioShape, audioIn};

        // The outputs are written in place (no copy) into the separator's buffers.
        InferenceSession::Outputs out;
        out[names.outputReal] = Tensor{outSpecShape, std::move(realOut)};
        out[names.outputImag] = Tensor{outSpecShape, std::move(imagOut)};
        if (names.hasWaveBranch())
            out[names.outputWave] = Tensor{outWaveShape, std::move(waveOut)};
        const auto result = shared->run(in, out, cancel);
        realOut = std::move(out[names.outputReal].data);
        imagOut = std::move(out[names.outputImag].data);
        if (names.hasWaveBranch())
            waveOut = std::move(out[names.outputWave].data);
        return result;
    };

    separator = std::make_unique<SpectrogramSeparator>(p, runGraph, shared->getProviderDescription());
    separator->session = shared;
    return juce::Result::ok();
}

std::vector<Stem> SpectrogramSeparator::getStems() const
{
    std::vector<Stem> stems;
    params.getStems(stems);
    return stems;
}

juce::Result SpectrogramSeparator::separate(const juce::AudioBuffer<float>& mix,
                                            std::vector<juce::AudioBuffer<float>>& stems,
                                            const std::atomic<bool>* cancel, const Progress& progress)
{
    if (const auto valid = params.validate(); valid.failed())
        return valid;
    if (mix.getNumChannels() != params.numChannels)
        return juce::Result::fail("Stem separation needs a stereo mix.");

    const int numChannels = mix.getNumChannels();
    const int numSamples = mix.getNumSamples();
    stems.assign(getStems().size(), juce::AudioBuffer<float>(numChannels, numSamples));

    // unblend/api.py _normalize: mean and unbiased std of the channel-mean signal.
    Normalisation normalisation;
    if (params.trackNormalization && params.hasWaveBranch() && numSamples > 0)
    {
        const auto reference = [&mix, numChannels](int i)
        {
            double sum = 0.0;
            for (int c = 0; c < numChannels; ++c)
                sum += static_cast<double>(mix.getSample(c, i));
            return sum / static_cast<double>(numChannels);
        };
        double total = 0.0;
        for (int i = 0; i < numSamples; ++i)
            total += reference(i);
        const auto mean = total / static_cast<double>(numSamples);
        double squares = 0.0;
        for (int i = 0; i < numSamples; ++i)
        {
            const auto d = reference(i) - mean;
            squares += d * d;
        }
        const auto deviation = numSamples > 1 ? std::sqrt(squares / static_cast<double>(numSamples - 1)) : 0.0;
        normalisation.active = true;
        normalisation.mean = static_cast<float>(mean);
        normalisation.scale = static_cast<float>(normalisationEpsilon + deviation);
    }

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

    return run(numSamples, readMix, writeStems, cancel, progress, normalisation);
}

juce::Result SpectrogramSeparator::separateStream(int length, const MixReader& readMix, const StemWriter& writeStems,
                                                  const std::atomic<bool>* cancel, const Progress& progress)
{
    return run(length, readMix, writeStems, cancel, progress, {});
}

juce::Result SpectrogramSeparator::processChunk(const juce::AudioBuffer<float>& chunk,
                                                std::vector<juce::AudioBuffer<float>>& stems,
                                                const std::atomic<bool>* cancel)
{
    const auto isCancelled = [cancel] { return cancel != nullptr && cancel->load(); };
    if (isCancelled())
        return core::Job::cancelledResult();

    const auto numChannels = params.numChannels;
    const auto length = params.segmentSamples;
    const auto plane = params.getPlaneSize();
    const auto numStems = toSize(params.numStems);
    const auto waveSize = toSize(numChannels) * toSize(length);
    const auto wave = params.hasWaveBranch();

    transform->analyse(chunk, real, imag);
    if (wave)
        for (int c = 0; c < numChannels; ++c)
        {
            const auto* in = chunk.getReadPointer(c);
            std::copy(in, in + length, audio.begin() + static_cast<std::ptrdiff_t>(toSize(c) * toSize(length)));
        }

    // The sizes the network fills (unchanged after the first chunk: no allocation).
    outReal.resize(numStems * plane);
    outImag.resize(numStems * plane);
    outWave.resize(wave ? numStems * waveSize : 0);
    if (const auto ran = network(real, imag, audio, outReal, outImag, outWave, cancel); ran.failed())
        return isCancelled() ? core::Job::cancelledResult() : ran;
    if (outReal.size() != numStems * plane || outImag.size() != numStems * plane ||
        outWave.size() != (wave ? numStems * waveSize : 0))
        return juce::Result::fail("The separation model returned an unexpected shape.");

    for (size_t s = 0; s < numStems; ++s)
    {
        auto& stem = stems[s];
        transform->synthesise(std::span<const float>(outReal.data() + s * plane, plane),
                              std::span<const float>(outImag.data() + s * plane, plane),
                              stem.getArrayOfWritePointers());
        if (wave)
            // HT Demucs: the waveform branch adds to the spectrogram branch.
            for (int c = 0; c < numChannels; ++c)
            {
                const auto* branch = outWave.data() + (s * toSize(numChannels) + toSize(c)) * toSize(length);
                auto* dest = stem.getWritePointer(c);
                for (int i = 0; i < length; ++i)
                    dest[i] += branch[i];
            }
    }
    return juce::Result::ok();
}

juce::Result SpectrogramSeparator::run(int numSamples, const MixReader& readMix, const StemWriter& writeStems,
                                       const std::atomic<bool>* cancel, const Progress& progress,
                                       Normalisation normalisation)
{
    const auto isCancelled = [cancel] { return cancel != nullptr && cancel->load(); };

    if (const auto valid = params.validate(); valid.failed())
        return valid;
    if (params.numChannels != 2)
        return juce::Result::fail("Stem separation needs a stereo mix.");
    if (!network || transform == nullptr || runner == nullptr)
        return juce::Result::fail("The separation model isn't loaded.");
    if (numSamples < 0 || !readMix || !writeStems)
        return juce::Result::fail("The separation was set up wrongly.");
    if (numSamples == 0)
        return juce::Result::ok();

    const int numChannels = params.numChannels;
    const auto numStems = toSize(params.numStems);
    const auto instrumental = params.addInstrumental;
    const auto normalise = normalisation.active && normalisation.scale > 0.0f;
    const auto inverseScale = normalise ? 1.0f / normalisation.scale : 1.0f;
    const auto scale = normalise ? normalisation.scale : 1.0f;

    // The instrumental (mix - vocals) needs the raw mix for the samples being written: keep what
    // has been read and not yet written (at most about a chunk and a step).
    int pendingCount = 0;

    const auto read = [&](juce::AudioBuffer<float>& dest, int destStart, int count) -> juce::Result
    {
        if (const auto loaded = readMix(dest, destStart, count); loaded.failed())
            return loaded;
        if (instrumental)
        {
            if (pending.getNumSamples() < pendingCount + count)
                pending.setSize(numChannels, pendingCount + count, true, false, true);
            for (int c = 0; c < numChannels; ++c)
                pending.copyFrom(c, pendingCount, dest, c, destStart, count);
            pendingCount += count;
        }
        if (normalise)
            for (int c = 0; c < numChannels; ++c)
            {
                auto* samples = dest.getWritePointer(c, destStart);
                for (int i = 0; i < count; ++i)
                    samples[i] = (samples[i] - normalisation.mean) * inverseScale;
            }
        return juce::Result::ok();
    };

    const auto write = [&](const std::vector<juce::AudioBuffer<float>>& stems, int start, int count) -> juce::Result
    {
        if (!normalise && !instrumental)
            return writeStems(stems, start, count);
        if (stems.size() != numStems || (instrumental && count > pendingCount))
            return juce::Result::fail("The separation got ahead of its input.");

        for (auto& output : outputs)
            if (output.getNumChannels() != numChannels || output.getNumSamples() < count)
                output.setSize(numChannels, count, false, false, true);

        // unblend/api.py: sources * (1e-5 + std) + mean, on every stem.
        for (size_t s = 0; s < numStems; ++s)
            for (int c = 0; c < numChannels; ++c)
            {
                const auto* in = stems[s].getReadPointer(c, start);
                auto* out = outputs[s].getWritePointer(c);
                for (int i = 0; i < count; ++i)
                    out[i] = normalise ? in[i] * scale + normalisation.mean : in[i];
            }

        if (instrumental)
        {
            for (int c = 0; c < numChannels; ++c)
            {
                const auto* mixed = pending.getReadPointer(c);
                const auto* vocals = outputs[vocalsIndex].getReadPointer(c);
                auto* out = outputs[numStems].getWritePointer(c);
                for (int i = 0; i < count; ++i)
                    out[i] = mixed[i] - vocals[i];

                // Forget the mix just used.
                auto* held = pending.getWritePointer(c);
                std::copy(held + count, held + pendingCount, held);
            }
            pendingCount -= count;
        }
        return writeStems(outputs, 0, count);
    };

    const auto process =
        [this, cancel](const juce::AudioBuffer<float>& chunk, std::vector<juce::AudioBuffer<float>>& chunkStems)
    { return processChunk(chunk, chunkStems, cancel); };

    core::JobContext* contextPointer = nullptr;
    core::JobContext context(
        [&progress, &contextPointer]
        {
            if (progress && contextPointer != nullptr)
                progress(contextPointer->getProgress());
        });
    contextPointer = &context;

    if (const auto ran = runner->runStream(numChannels, numSamples, read, process, write, context); ran.failed())
        return isCancelled() ? core::Job::cancelledResult() : ran;
    if (instrumental && pendingCount != 0)
        return juce::Result::fail("The separation model returned audio of the wrong length.");

    if (progress)
        progress(1.0);
    return juce::Result::ok();
}

} // namespace gedit::ai
