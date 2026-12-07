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

// Shared helpers for the io tests.

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>
#include <initializer_list>

namespace gedit::io
{

/** A fresh, uniquely named folder in the system temp directory, deleted with everything in it when
    this goes out of scope. Every io test writes only inside one of these. Test thread. */
class TestDirectory
{
public:
    TestDirectory()
        : folder(juce::File::getSpecialLocation(juce::File::tempDirectory)
                     .getNonexistentChildFile("GEditIOTest_" + juce::Uuid().toString(), {}, false))
    {
        [[maybe_unused]] const auto created = folder.createDirectory();
        jassert(created.wasOk());
    }

    ~TestDirectory() { folder.deleteRecursively(); }

    const juce::File& get() const noexcept { return folder; }

    /** A file (not created) inside the folder. */
    juce::File getChild(const juce::String& name) const { return folder.getChildFile(name); }

    /** Number of files and folders directly inside the folder. */
    int getNumEntries() const { return folder.getNumberOfChildFiles(juce::File::findFilesAndDirectories); }

private:
    juce::File folder;

    JUCE_DECLARE_NON_COPYABLE(TestDirectory)
};

/** `length` samples at `sampleRate`, one channel per entry of `frequencies`, each a sine of that
    frequency (Hz) and amplitude `gain`. */
inline juce::AudioBuffer<float> makeSines(std::initializer_list<double> frequencies, int length, double sampleRate,
                                          float gain = 0.5f)
{
    juce::AudioBuffer<float> buffer(static_cast<int>(frequencies.size()), length);
    int ch = 0;
    for (auto frequency : frequencies)
    {
        auto* data = buffer.getWritePointer(ch++);
        for (int i = 0; i < length; ++i)
            data[i] = gain * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * frequency *
                                                         static_cast<double>(i) / sampleRate));
    }
    return buffer;
}

/** Largest absolute difference between `numSamples` samples of two channels. */
inline float maxDifference(const juce::AudioBuffer<float>& a, int channelA, const juce::AudioBuffer<float>& b,
                           int channelB, int numSamples)
{
    float worst = 0.0f;
    for (int i = 0; i < numSamples; ++i)
        worst = juce::jmax(worst, std::abs(a.getSample(channelA, i) - b.getSample(channelB, i)));
    return worst;
}

/** Number of upward zero crossings in a channel (about one per cycle of a sine). */
inline int countRisingZeroCrossings(const juce::AudioBuffer<float>& buffer, int channel)
{
    int count = 0;
    for (int i = 1; i < buffer.getNumSamples(); ++i)
        if (buffer.getSample(channel, i - 1) < 0.0f && buffer.getSample(channel, i) >= 0.0f)
            ++count;
    return count;
}

} // namespace gedit::io
