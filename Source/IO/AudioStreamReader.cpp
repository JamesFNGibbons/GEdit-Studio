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

#include "IO/AudioStreamReader.h"

#include "IO/AudioFormats.h"

#include <limits>

namespace gedit::io
{

namespace
{
// Longest file we'll read, in samples: AudioDecoder's limit.
constexpr juce::int64 maxLength = std::numeric_limits<int>::max() / 4;

juce::String quoted(const juce::File& file) { return "\"" + file.getFileName() + "\""; }
} // namespace

juce::Result AudioStreamReader::open(const juce::File& file)
{
    reader.reset();
    sampleRate = 0.0;
    length = sourceChannels = position = 0;
    name = quoted(file);

    if (file.isDirectory())
        return juce::Result::fail(name + " is a folder, not an audio file.");
    if (!file.existsAsFile())
        return juce::Result::fail(name + " doesn't exist. It may have been moved or deleted.");
    if (!file.hasReadAccess())
        return juce::Result::fail(name + " can't be opened. Check that you have permission to read it.");

    auto opened = formats.createReaderFor(file);
    if (opened == nullptr)
        return juce::Result::fail(name + " isn't a supported audio file, or it is damaged.");
    if (!(opened->sampleRate > 0.0) || opened->numChannels == 0 || opened->lengthInSamples <= 0)
        return juce::Result::fail(name + " contains no audio.");
    if (opened->lengthInSamples > maxLength)
        return juce::Result::fail(name + " is too long to load.");

    sampleRate = opened->sampleRate;
    length = static_cast<int>(opened->lengthInSamples);
    sourceChannels = static_cast<int>(opened->numChannels);
    reader = std::move(opened);
    return juce::Result::ok();
}

juce::Result AudioStreamReader::read(juce::AudioBuffer<float>& dest, int destStart, int numSamples)
{
    if (reader == nullptr)
        return juce::Result::fail("No audio file is open.");
    if (dest.getNumChannels() != 2 || destStart < 0 || numSamples < 0 || destStart + numSamples > dest.getNumSamples())
        return juce::Result::fail("The audio couldn't be read into a buffer of the wrong size.");

    const auto available = juce::jlimit(0, numSamples, length - position);
    if (available > 0)
    {
        // The same call AudioDecoder::decode makes, so the samples match it exactly.
        if (!reader->read(&dest, destStart, available, position, true, true))
            return juce::Result::fail(name + " couldn't be decoded. The file may be damaged or incomplete.");
        if (sourceChannels == 1)
            dest.copyFrom(1, destStart, dest, 0, destStart, available);
    }
    if (available < numSamples)
        dest.clear(destStart + available, numSamples - available);

    position += available;
    return juce::Result::ok();
}

void AudioStreamReader::seek(juce::int64 newPosition) noexcept
{
    if (reader != nullptr)
        position =
            static_cast<int>(juce::jlimit(static_cast<juce::int64>(0), static_cast<juce::int64>(length), newPosition));
}

} // namespace gedit::io
