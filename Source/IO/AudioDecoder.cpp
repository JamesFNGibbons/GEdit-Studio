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

#include "IO/AudioDecoder.h"

#include "DSP/Resampling/SincResampler.h"
#include "IO/AudioFormats.h"
#include "IO/Detail/Resample.h"

#include <cmath>
#include <limits>

namespace gedit::io
{

namespace
{
// Samples read between cancel checks (about 1.5 s at 44.1 kHz).
constexpr int chunkSize = 65536;

// Longest file we'll load, in samples. Matches the engine's historical limit and leaves headroom
// for the int arithmetic JUCE does on buffer lengths.
constexpr juce::int64 maxLength = std::numeric_limits<int>::max() / 4;

juce::String quoted(const juce::File& file) { return "\"" + file.getFileName() + "\""; }

bool isCancelled(const std::atomic<bool>* cancel) noexcept
{
    return cancel != nullptr && cancel->load(std::memory_order_relaxed);
}

juce::Result cancelled(const juce::File& file)
{
    return juce::Result::fail("Loading " + quoted(file) + " was cancelled.");
}
} // namespace

double DecodedAudio::findSoundStart(const juce::AudioBuffer<float>& buffer, double sampleRate) noexcept
{
    const auto numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() <= 0 || !(sampleRate > 0.0))
        return 0.0;

    const auto peak = buffer.getMagnitude(0, numSamples);
    if (peak <= 0.0f)
        return 0.0;

    const auto threshold = peak * juce::Decibels::decibelsToGain(soundThresholdDb);
    auto first = numSamples;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        const auto* data = buffer.getReadPointer(ch);
        for (int i = 0; i < first; ++i)
            if (std::abs(data[i]) >= threshold)
            {
                first = i;
                break;
            }
    }
    return static_cast<double>(first) / sampleRate;
}

juce::Result AudioDecoder::decode(const juce::File& file, double targetSampleRate, DecodedAudio& out,
                                  const std::atomic<bool>* cancel, const std::function<void(double)>& onProgress,
                                  ResampleQuality quality) const
{
    if (file.isDirectory())
        return juce::Result::fail(quoted(file) + " is a folder, not an audio file.");
    if (!file.existsAsFile())
        return juce::Result::fail(quoted(file) + " doesn't exist. It may have been moved or deleted.");
    if (!file.hasReadAccess())
        return juce::Result::fail(quoted(file) + " can't be opened. Check that you have permission to read it.");

    auto reader = formats.createReaderFor(file);
    if (reader == nullptr)
        return juce::Result::fail(quoted(file) + " isn't a supported audio file, or it is damaged.");

    const auto fileRate = reader->sampleRate;
    if (!(fileRate > 0.0) || reader->numChannels == 0 || reader->lengthInSamples <= 0)
        return juce::Result::fail(quoted(file) + " contains no audio.");
    if (reader->lengthInSamples > maxLength)
        return juce::Result::fail(quoted(file) + " is too long to load.");

    const auto len = static_cast<int>(reader->lengthInSamples);
    const auto resampling = targetSampleRate > 0.0 && !juce::approximatelyEqual(targetSampleRate, fileRate);
    if (resampling && !detail::getResampledLength(len, fileRate, targetSampleRate).has_value())
        return juce::Result::fail(quoted(file) + " is too long to load at " +
                                  juce::String(targetSampleRate / 1000.0, 1) + " kHz.");

    juce::AudioBuffer<float> decoded(2, len);
    decoded.clear();

    // Reading is most of the work; resampling (no progress of its own) gets the last part.
    const auto readShare = resampling ? 0.8 : 1.0;
    const auto report = [&onProgress](double proportion)
    {
        if (onProgress)
            onProgress(proportion);
    };

    for (int pos = 0; pos < len; pos += chunkSize)
    {
        if (isCancelled(cancel))
            return cancelled(file);

        const auto count = juce::jmin(chunkSize, len - pos);
        if (!reader->read(&decoded, pos, count, pos, true, true))
            return juce::Result::fail(quoted(file) + " couldn't be decoded. The file may be damaged or incomplete.");
        report(readShare * static_cast<double>(pos + count) / static_cast<double>(len));
    }

    if (reader->numChannels == 1)
        decoded.copyFrom(1, 0, decoded, 0, 0, len);

    DecodedAudio result;
    result.lengthSeconds = static_cast<double>(len) / fileRate;
    result.sourceChannels = static_cast<int>(reader->numChannels);
    result.sourceSampleRate = fileRate;
    result.soundStartSeconds = DecodedAudio::findSoundStart(decoded, fileRate);

    if (resampling)
    {
        const auto resampled =
            quality == ResampleQuality::high
                ? dsp::SincResampler::resample(decoded, fileRate, targetSampleRate, result.buffer, cancel)
                : detail::resample(decoded, fileRate, targetSampleRate, result.buffer, cancel);
        if (!resampled)
            return isCancelled(cancel) ? cancelled(file) : juce::Result::fail(quoted(file) + " couldn't be resampled.");
        result.sampleRate = targetSampleRate;
    }
    else
    {
        result.buffer = std::move(decoded);
        result.sampleRate = fileRate;
    }

    out = std::move(result);
    report(1.0);
    return juce::Result::ok();
}

} // namespace gedit::io
