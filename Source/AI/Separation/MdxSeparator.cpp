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

#include "AI/Separation/MdxSeparator.h"

#include "Core/Jobs/Job.h"

#include <Accelerate/Accelerate.h>

#include <algorithm>
#include <cmath>

namespace gedit::ai
{

namespace
{
vDSP_DFT_Setup asSetup(void* setup) noexcept { return static_cast<vDSP_DFT_Setup>(setup); }

/** numpy.hanning(length): the symmetric Hann window the reference crossfades chunks with. */
std::vector<float> makeSymmetricHann(int length)
{
    std::vector<float> w(static_cast<size_t>(length), 1.0f);
    if (length > 1)
        for (int n = 0; n < length; ++n)
            w[static_cast<size_t>(n)] =
                static_cast<float>(0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * n / (length - 1)));
    return w;
}
} // namespace

//==============================================================================
MdxSpectral::MdxSpectral(int size, int hop) : fftSize(size), hopSize(hop)
{
    const auto half = static_cast<size_t>(fftSize / 2);
    forwardSetup = vDSP_DFT_zrop_CreateSetup(nullptr, static_cast<vDSP_Length>(fftSize), vDSP_DFT_FORWARD);
    inverseSetup =
        vDSP_DFT_zrop_CreateSetup(asSetup(forwardSetup), static_cast<vDSP_Length>(fftSize), vDSP_DFT_INVERSE);
    inR.resize(half);
    inI.resize(half);
    outR.resize(half);
    outI.resize(half);
    frame.resize(static_cast<size_t>(fftSize));
    bins.resize(static_cast<size_t>(getNumBins()) * 2);

    window.resize(static_cast<size_t>(fftSize));
    for (int n = 0; n < fftSize; ++n)
        window[static_cast<size_t>(n)] =
            static_cast<float>(0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * n / fftSize));

    if (!isValid())
        return;

    // Calibrate vDSP's scaling against numpy's: an impulse has a flat spectrum of ones, and a flat
    // spectrum of ones inverts to an impulse of height one.
    std::fill(inR.begin(), inR.end(), 0.0f);
    std::fill(inI.begin(), inI.end(), 0.0f);
    inR[0] = 1.0f;
    vDSP_DFT_Execute(asSetup(forwardSetup), inR.data(), inI.data(), outR.data(), outI.data());
    forwardScale = 1.0f / outR[0];

    std::fill(inR.begin(), inR.end(), 1.0f);
    std::fill(inI.begin(), inI.end(), 0.0f);
    inI[0] = 1.0f; // Nyquist
    vDSP_DFT_Execute(asSetup(inverseSetup), inR.data(), inI.data(), outR.data(), outI.data());
    inverseScale = 1.0f / outR[0];
}

MdxSpectral::~MdxSpectral()
{
    if (inverseSetup != nullptr)
        vDSP_DFT_DestroySetup(asSetup(inverseSetup));
    if (forwardSetup != nullptr)
        vDSP_DFT_DestroySetup(asSetup(forwardSetup));
}

void MdxSpectral::forward(const float* in, float* out)
{
    const int half = fftSize / 2;
    for (int k = 0; k < half; ++k)
    {
        inR[static_cast<size_t>(k)] = in[2 * k];
        inI[static_cast<size_t>(k)] = in[2 * k + 1];
    }
    vDSP_DFT_Execute(asSetup(forwardSetup), inR.data(), inI.data(), outR.data(), outI.data());
    out[0] = outR[0] * forwardScale;
    out[1] = 0.0f;
    out[2 * half] = outI[0] * forwardScale;
    out[2 * half + 1] = 0.0f;
    for (int k = 1; k < half; ++k)
    {
        out[2 * k] = outR[static_cast<size_t>(k)] * forwardScale;
        out[2 * k + 1] = outI[static_cast<size_t>(k)] * forwardScale;
    }
}

void MdxSpectral::inverse(const float* in, float* out)
{
    const int half = fftSize / 2;
    inR[0] = in[0];
    inI[0] = in[2 * half];
    for (int k = 1; k < half; ++k)
    {
        inR[static_cast<size_t>(k)] = in[2 * k];
        inI[static_cast<size_t>(k)] = in[2 * k + 1];
    }
    vDSP_DFT_Execute(asSetup(inverseSetup), inR.data(), inI.data(), outR.data(), outI.data());
    for (int k = 0; k < half; ++k)
    {
        out[2 * k] = outR[static_cast<size_t>(k)] * inverseScale;
        out[2 * k + 1] = outI[static_cast<size_t>(k)] * inverseScale;
    }
}

void MdxSpectral::stft(const float* samples, int numSamples, int numBinsKept, float* realOut, float* imagOut,
                       size_t binStride)
{
    const int pad = fftSize / 2;
    const int numFrames = 1 + numSamples / hopSize;
    padded.resize(static_cast<size_t>(numSamples + 2 * pad));
    for (int j = 0; j < numSamples + 2 * pad; ++j)
    {
        int index = j - pad;
        while (index < 0 || index >= numSamples)
            index = index < 0 ? -index : 2 * (numSamples - 1) - index;
        padded[static_cast<size_t>(j)] = samples[index];
    }

    numBinsKept = std::min(numBinsKept, getNumBins());
    for (int t = 0; t < numFrames; ++t)
    {
        const float* start = padded.data() + static_cast<size_t>(t) * static_cast<size_t>(hopSize);
        for (int n = 0; n < fftSize; ++n)
            frame[static_cast<size_t>(n)] = start[n] * window[static_cast<size_t>(n)];
        forward(frame.data(), bins.data());
        for (int f = 0; f < numBinsKept; ++f)
        {
            const auto at = static_cast<size_t>(f) * binStride + static_cast<size_t>(t);
            realOut[at] = bins[static_cast<size_t>(2 * f)];
            imagOut[at] = bins[static_cast<size_t>(2 * f + 1)];
        }
    }
}

void MdxSpectral::istft(const float* real, const float* imag, int numBinsGiven, size_t binStride, int numFrames,
                        float* out)
{
    const auto total = static_cast<size_t>(fftSize + hopSize * (numFrames - 1));
    accumulator.assign(total, 0.0f);
    envelope.assign(total, 0.0f);
    numBinsGiven = std::min(numBinsGiven, getNumBins());

    for (int t = 0; t < numFrames; ++t)
    {
        std::fill(bins.begin(), bins.end(), 0.0f);
        for (int f = 0; f < numBinsGiven; ++f)
        {
            const auto at = static_cast<size_t>(f) * binStride + static_cast<size_t>(t);
            bins[static_cast<size_t>(2 * f)] = real[at];
            bins[static_cast<size_t>(2 * f + 1)] = imag[at];
        }
        inverse(bins.data(), frame.data());
        const auto offset = static_cast<size_t>(t) * static_cast<size_t>(hopSize);
        for (int n = 0; n < fftSize; ++n)
        {
            const auto w = window[static_cast<size_t>(n)];
            accumulator[offset + static_cast<size_t>(n)] += frame[static_cast<size_t>(n)] * w;
            envelope[offset + static_cast<size_t>(n)] += w * w;
        }
    }

    const int length = hopSize * (numFrames - 1);
    const auto pad = static_cast<size_t>(fftSize / 2);
    for (int i = 0; i < length; ++i)
    {
        const auto e = envelope[pad + static_cast<size_t>(i)];
        out[i] = e > 1.0e-11f ? accumulator[pad + static_cast<size_t>(i)] / e : 0.0f;
    }
}

//==============================================================================
MdxSeparator::MdxSeparator(MdxParameters parameters, Network networkToUse, juce::String providerDescription)
    : params(std::move(parameters)),
      network(std::move(networkToUse)),
      provider(std::move(providerDescription))
{
}

juce::Result MdxSeparator::create(const juce::MemoryBlock& model, const MdxParameters& parameters,
                                  const InferenceOptions& options, std::unique_ptr<MdxSeparator>& separator)
{
    separator.reset();
    std::unique_ptr<InferenceSession> created;
    if (const auto result = InferenceSession::create(model, options, created); result.failed())
        return result;

    std::shared_ptr<InferenceSession> shared(std::move(created));
    if (shared->getInputNames().empty() || shared->getOutputNames().empty())
        return juce::Result::fail("The separation model has no inputs or outputs.");

    const auto inputName = shared->getInputNames().front();
    const auto outputName = shared->getOutputNames().front();
    const std::vector<std::int64_t> shape{1, 4, parameters.dimF, parameters.dimT};

    auto run = [shared, inputName, outputName, shape](const std::vector<float>& in, std::vector<float>& out,
                                                      const std::atomic<bool>* cancel)
    {
        out.resize(in.size());
        InferenceSession::Inputs inputs{{inputName, TensorView{shape, in}}};
        InferenceSession::Outputs outputs;
        outputs[outputName] = Tensor{shape, std::move(out)};
        const auto result = shared->run(inputs, outputs, cancel);
        out = std::move(outputs[outputName].data);
        if (result.wasOk() && out.size() != in.size())
            return juce::Result::fail("The separation model returned an unexpected shape.");
        return result;
    };

    separator = std::make_unique<MdxSeparator>(parameters, run, shared->getProviderDescription());
    separator->session = shared;
    return juce::Result::ok();
}

std::vector<Stem> MdxSeparator::getStems() const
{
    const auto other = params.primaryStem == Stem::vocals ? Stem::instrumental : Stem::vocals;
    return {params.primaryStem, other};
}

juce::Result MdxSeparator::separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                                    const std::atomic<bool>* cancel, const Progress& progress)
{
    if (mix.getNumChannels() != 2)
        return juce::Result::fail("Stem separation needs a stereo mix.");

    const int numSamples = mix.getNumSamples();
    stems.assign(2, juce::AudioBuffer<float>(2, numSamples));

    int readPosition = 0, writePosition = 0;
    const auto readMix = [&mix, &readPosition, numSamples](juce::AudioBuffer<float>& dest, int destStart, int count)
    {
        const auto available = juce::jlimit(0, count, numSamples - readPosition);
        for (int c = 0; c < 2; ++c)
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
        if (count > numSamples - writePosition)
            return juce::Result::fail("The separation produced too much audio.");
        for (size_t s = 0; s < stems.size(); ++s)
            for (int c = 0; c < 2; ++c)
                stems[s].copyFrom(c, writePosition, blocks[s], c, start, count);
        writePosition += count;
        return juce::Result::ok();
    };

    return separateStream(numSamples, readMix, writeStems, cancel, progress);
}

juce::Result MdxSeparator::separateStream(int numSamples, const MixReader& readMix, const StemWriter& writeStems,
                                          const std::atomic<bool>* cancel, const Progress& progress)
{
    const auto isCancelled = [cancel] { return cancel != nullptr && cancel->load(); };

    if (numSamples < 0 || !readMix || !writeStems)
        return juce::Result::fail("The separation was set up wrongly.");

    MdxSpectral spectral(params.fftSize, params.hopSize);
    if (!spectral.isValid())
        return juce::Result::fail("This separation model's FFT size isn't supported.");

    // The chunking of python-audio-separator's MDXSeparator.demix(), with batch size 1, over the mix
    // with `trim` zeros before it and `pad` after (padded positions [0, total)).
    const int trim = params.fftSize / 2;
    const int chunkSize = params.hopSize * (params.dimT - 1);
    const int genSize = chunkSize - 2 * trim;
    if (chunkSize <= 0 || genSize <= 0)
        return juce::Result::fail("This separation model's chunk settings aren't supported.");
    const int pad = genSize + trim - numSamples % genSize;
    const int total = trim + numSamples + pad;
    // Chunks never leave gaps (an overlap below 0 would), so a step's samples are final once its
    // chunk is in.
    const int step = std::clamp(static_cast<int>((1.0 - params.overlap) * chunkSize), 1, chunkSize);

    // Sliding windows over padded positions [start, start + chunkSize), where `start` is the current
    // chunk's: the padded mix, the overlap-added network output and the sum of the windows applied.
    // Everything before `start` has been finished and handed to writeStems.
    juce::AudioBuffer<float> input(2, chunkSize), summed(2, chunkSize);
    input.clear();
    summed.clear();
    std::vector<float> divider(static_cast<size_t>(chunkSize), 0.0f);
    std::vector<juce::AudioBuffer<float>> finished(2, juce::AudioBuffer<float>(2, step));
    int filled = 0; // window samples of `input` already loaded

    const auto plane = static_cast<size_t>(params.dimF) * static_cast<size_t>(params.dimT);
    std::vector<float> spec(4 * plane), predicted(4 * plane), wave(static_cast<size_t>(chunkSize));
    const auto fullWindow = makeSymmetricHann(chunkSize);
    std::vector<float> partialWindow;

    const int mixBegin = trim, mixEnd = trim + numSamples; // where the mix sits in the padded signal
    const int numChunks = (total + step - 1) / step;
    int chunkIndex = 0;
    for (int start = 0; start < total; start += step, ++chunkIndex)
    {
        if (isCancelled())
            return core::Job::cancelledResult();

        // Load the rest of this chunk's window: the mix where it lies, zeros elsewhere. Successive
        // loads cover consecutive positions, so the mix is read once, in order.
        {
            const int from = std::clamp(start + filled, mixBegin, mixEnd);
            const int to = std::clamp(start + chunkSize, mixBegin, mixEnd);
            input.clear(filled, chunkSize - filled);
            if (to > from)
                if (const auto loaded = readMix(input, from - start, to - from); loaded.failed())
                    return loaded;
            filled = chunkSize;
        }

        const int actual = std::min(chunkSize, total - start);
        if (actual != chunkSize)
            partialWindow = makeSymmetricHann(actual);
        const auto& window = actual == chunkSize ? fullWindow : partialWindow;

        // [1, 4, dimF, dimT]: left real, left imag, right real, right imag. Past `total` the window
        // holds zeros, as the reference's zero-filled last chunk does.
        for (int c = 0; c < 2; ++c)
            spectral.stft(input.getReadPointer(c), chunkSize, params.dimF,
                          spec.data() + static_cast<size_t>(2 * c) * plane,
                          spec.data() + static_cast<size_t>(2 * c + 1) * plane, static_cast<size_t>(params.dimT));
        // The reference zeroes the lowest three bins before running the network.
        for (size_t p = 0; p < 4; ++p)
            std::fill_n(spec.begin() + static_cast<std::ptrdiff_t>(p * plane), 3 * params.dimT, 0.0f);

        if (const auto ran = network(spec, predicted, cancel); ran.failed())
            return isCancelled() ? core::Job::cancelledResult() : ran;
        if (predicted.size() != spec.size())
            return juce::Result::fail("The separation model returned an unexpected shape.");

        for (int c = 0; c < 2; ++c)
        {
            spectral.istft(predicted.data() + static_cast<size_t>(2 * c) * plane,
                           predicted.data() + static_cast<size_t>(2 * c + 1) * plane, params.dimF,
                           static_cast<size_t>(params.dimT), params.dimT, wave.data());
            auto* out = summed.getWritePointer(c);
            for (int i = 0; i < actual; ++i)
                out[i] += wave[static_cast<size_t>(i)] * window[static_cast<size_t>(i)];
        }
        for (int i = 0; i < actual; ++i)
            divider[static_cast<size_t>(i)] += window[static_cast<size_t>(i)];

        // No later chunk reaches before start + step: those positions are final. Primary stem =
        // network output x compensate; the other stem = mix - primary, so they null exactly.
        const bool isLast = start + step >= total;
        const int finalEnd = isLast ? total : start + step;
        const int emitFrom = std::max(start, mixBegin), emitTo = std::min(finalEnd, mixEnd);
        if (emitTo > emitFrom)
        {
            const int offset = emitFrom - start, count = emitTo - emitFrom;
            for (int c = 0; c < 2; ++c)
            {
                const auto* sum = summed.getReadPointer(c, offset);
                const auto* in = input.getReadPointer(c, offset);
                auto* primary = finished[0].getWritePointer(c);
                auto* rest = finished[1].getWritePointer(c);
                for (int i = 0; i < count; ++i)
                {
                    const auto d = divider[static_cast<size_t>(offset + i)];
                    primary[i] = d > 1.0e-8f ? sum[i] / d * params.compensate : 0.0f;
                    rest[i] = in[i] - primary[i];
                }
            }
            if (const auto written = writeStems(finished, 0, count); written.failed())
                return written;
        }

        // Slide the windows on by a step.
        if (!isLast)
        {
            const int keep = chunkSize - step;
            for (int c = 0; c < 2; ++c)
            {
                auto* in = input.getWritePointer(c);
                std::copy(in + step, in + chunkSize, in);
                auto* out = summed.getWritePointer(c);
                std::copy(out + step, out + chunkSize, out);
                std::fill(out + keep, out + chunkSize, 0.0f);
            }
            std::copy(divider.begin() + step, divider.end(), divider.begin());
            std::fill(divider.begin() + keep, divider.end(), 0.0f);
            filled = keep;
        }

        if (progress)
            progress(static_cast<double>(chunkIndex + 1) / numChunks);
    }

    if (progress)
        progress(1.0);
    return juce::Result::ok();
}

} // namespace gedit::ai
