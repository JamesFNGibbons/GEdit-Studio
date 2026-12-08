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

#include "Engine/RestoreProcessing.h"

#include "IO/AudioStreamReader.h"

#include <algorithm>

namespace gedit::engine
{

namespace
{
/** dsp::RestorationProcessor behind the RestoreProcessing interface. The callbacks are passed on as
    lambdas, so they convert to whatever callable types the processor takes. */
class DspRestoreProcessing final : public RestoreProcessing
{
public:
    DspRestoreProcessing(const dsp::RestorationSettings& settings, double sampleRate, int numChannels)
        : processor(settings, sampleRate, numChannels)
    {
    }

    juce::Result process(const RestoreRead& read, const RestoreWrite& write, juce::int64 totalSamples,
                         const RestoreKeepGoing& keepGoing) override
    {
        return processor.process([&read](juce::AudioBuffer<float>& buffer, juce::int64 start, int numSamples)
                                 { return read(buffer, start, numSamples); },
                                 [&write](const juce::AudioBuffer<float>& buffer, juce::int64 start, int numSamples)
                                 { return write(buffer, start, numSamples); }, totalSamples,
                                 [&keepGoing](float progress) { return keepGoing(progress); });
    }

    juce::Result processRegion(juce::AudioBuffer<float>& audio) override { return processor.processRegion(audio); }

    void setOutputDifference(bool difference) override { processor.setOutputDifference(difference); }

private:
    dsp::RestorationProcessor processor;
};
} // namespace

std::unique_ptr<RestoreProcessing> RestoreProcessing::create(const Factory& factory,
                                                             const dsp::RestorationSettings& settings,
                                                             double sampleRate, int numChannels)
{
    if (factory)
        return factory(settings, sampleRate, numChannels);
    return std::make_unique<DspRestoreProcessing>(settings, sampleRate, numChannels);
}

RestoreRead RestoreProcessing::makeRead(io::AudioStreamReader& reader)
{
    return [&reader](juce::AudioBuffer<float>& dest, juce::int64 start, int numSamples) -> juce::Result
    {
        if (numSamples <= 0)
            return juce::Result::ok();
        if (dest.getNumChannels() != 2 || dest.getNumSamples() < numSamples)
            return juce::Result::fail("The audio couldn't be read into a buffer of the wrong size.");

        // Before the file's start: silence.
        int offset = 0;
        if (start < 0)
        {
            offset = static_cast<int>(std::min(static_cast<juce::int64>(numSamples), -start));
            dest.clear(0, offset);
            start = 0;
        }
        if (offset >= numSamples)
            return juce::Result::ok();

        if (static_cast<juce::int64>(reader.getPosition()) != start)
            reader.seek(start);
        return reader.read(dest, offset, numSamples - offset);
    };
}

} // namespace gedit::engine
