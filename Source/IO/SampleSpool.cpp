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

#include "IO/SampleSpool.h"

#include <algorithm>

namespace gedit::io
{

std::shared_ptr<SampleSpool> SampleSpool::create(const juce::File& file, int numChannels, juce::Result& error)
{
    error = juce::Result::ok();
    if (numChannels <= 0)
    {
        error = juce::Result::fail("A preview file needs at least one channel.");
        return nullptr;
    }
    if (const auto folder = file.getParentDirectory().createDirectory(); folder.failed())
    {
        error = juce::Result::fail("Couldn't create the folder for " + file.getFullPathName() + ": " +
                                   folder.getErrorMessage());
        return nullptr;
    }
    if (file.exists() && !file.deleteFile())
    {
        error = juce::Result::fail("Couldn't replace " + file.getFullPathName() + ".");
        return nullptr;
    }

    auto out = std::make_unique<juce::FileOutputStream>(file);
    if (out->failedToOpen())
    {
        error =
            juce::Result::fail("Couldn't create " + file.getFullPathName() + ": " + out->getStatus().getErrorMessage());
        return nullptr;
    }
    return std::shared_ptr<SampleSpool>(new SampleSpool(file, numChannels, std::move(out)));
}

SampleSpool::SampleSpool(juce::File fileToUse, int numChannels, std::unique_ptr<juce::FileOutputStream> out)
    : file(std::move(fileToUse)),
      channels(numChannels),
      stream(std::move(out))
{
}

SampleSpool::~SampleSpool()
{
    stream.reset();
    [[maybe_unused]] const auto deleted = file.deleteFile();
}

juce::Result SampleSpool::append(const juce::AudioBuffer<float>& buffer, int startSample, int numSamples)
{
    return writeAt(written, buffer, startSample, numSamples);
}

juce::Result SampleSpool::writeAt(juce::int64 startFrame, const juce::AudioBuffer<float>& buffer, int startSample,
                                  int numSamples)
{
    if (numSamples <= 0)
        return juce::Result::ok();
    if (stream == nullptr)
        return juce::Result::fail("The preview file " + file.getFullPathName() + " is closed.");
    if (startSample < 0 || startSample + numSamples > buffer.getNumSamples() || startFrame < 0)
        return juce::Result::fail("Audio of the wrong size was written to a preview file.");

    const auto frameBytes = static_cast<juce::int64>(static_cast<size_t>(channels) * sizeof(float));
    if (!stream->setPosition(startFrame * frameBytes))
        return juce::Result::fail("Couldn't write to " + file.getFullPathName() + ".");

    const auto numChannels = static_cast<size_t>(channels);
    const auto count = static_cast<size_t>(numSamples);
    const auto total = count * numChannels;
    if (interleaved.size() < total)
        interleaved.resize(total);

    for (int c = 0; c < channels; ++c)
    {
        const auto column = static_cast<size_t>(c);
        if (c < buffer.getNumChannels())
        {
            const auto* source = buffer.getReadPointer(c, startSample);
            for (size_t i = 0; i < count; ++i)
                interleaved[i * numChannels + column] = source[i];
        }
        else
        {
            for (size_t i = 0; i < count; ++i)
                interleaved[i * numChannels + column] = 0.0f;
        }
    }

    if (!stream->write(interleaved.data(), total * sizeof(float)))
        return juce::Result::fail("Couldn't write to " + file.getFullPathName() + ".");
    stream->flush(); // handed to the OS before any reader is told about it
    if (const auto status = stream->getStatus(); status.failed())
        return juce::Result::fail("Couldn't write to " + file.getFullPathName() + ": " + status.getErrorMessage());

    written = std::max(written, startFrame + numSamples);
    frames.store(written, std::memory_order_release);
    return juce::Result::ok();
}

// =============================================================================================
SampleSpool::Reader::Reader(std::shared_ptr<const SampleSpool> spoolToRead) : spool(std::move(spoolToRead))
{
    jassert(spool != nullptr);
}

int SampleSpool::Reader::read(juce::int64 startFrame, juce::AudioBuffer<float>& dest, int destStart, int numFrames)
{
    if (numFrames <= 0)
        return 0;
    if (destStart < 0 || destStart + numFrames > dest.getNumSamples())
    {
        jassertfalse;
        return 0;
    }

    // Only what the writer has published, which is all in the file.
    const auto available = spool->getNumFrames();
    int count = 0;
    if (startFrame >= 0 && startFrame < available)
        count = static_cast<int>(std::min(static_cast<juce::int64>(numFrames), available - startFrame));

    if (count > 0 && stream == nullptr)
    {
        stream = std::make_unique<juce::FileInputStream>(spool->getFile());
        if (stream->failedToOpen())
        {
            stream.reset();
            count = 0;
        }
    }

    const auto numChannels = static_cast<size_t>(spool->getNumChannels());
    if (count > 0)
    {
        const auto total = static_cast<size_t>(count) * numChannels;
        if (scratch.size() < total)
            scratch.resize(total);
        const auto frameBytes = static_cast<juce::int64>(numChannels * sizeof(float));
        const auto bytes = static_cast<int>(total * sizeof(float));

        if (!stream->setPosition(startFrame * frameBytes) || stream->read(scratch.data(), bytes) != bytes)
            count = 0;
    }

    if (count > 0)
    {
        for (int c = 0; c < dest.getNumChannels(); ++c)
        {
            auto* out = dest.getWritePointer(c, destStart);
            const auto column = static_cast<size_t>(c);
            if (column < numChannels)
            {
                for (size_t i = 0; i < static_cast<size_t>(count); ++i)
                    out[i] = scratch[i * numChannels + column];
            }
            else
            {
                juce::FloatVectorOperations::clear(out, count);
            }
        }
    }

    if (count < numFrames)
        dest.clear(destStart + count, numFrames - count);
    return count;
}

} // namespace gedit::io
