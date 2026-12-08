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

#include "IO/AudioStreamWriter.h"

#include "IO/AudioFormats.h"

namespace gedit::io
{

namespace
{
/** Lets a JUCE AudioFormatWriter (which insists on owning its stream) write into the stream
    AtomicOutputFile owns. Forwards everything, including the seeks the WAV writer makes to patch
    its header when it finishes. */
class ForwardingOutputStream final : public juce::OutputStream
{
public:
    explicit ForwardingOutputStream(juce::OutputStream& destination) : target(destination) {}

    void flush() override { target.flush(); }
    bool setPosition(juce::int64 newPosition) override { return target.setPosition(newPosition); }
    juce::int64 getPosition() override { return target.getPosition(); }
    bool write(const void* data, size_t numBytes) override { return target.write(data, numBytes); }
    bool writeRepeatedByte(juce::uint8 byte, size_t numTimesToRepeat) override
    {
        return target.writeRepeatedByte(byte, numTimesToRepeat);
    }

private:
    juce::OutputStream& target;
};
} // namespace

AudioStreamWriter::~AudioStreamWriter()
{
    writer.reset(); // before `file` deletes its temporary file
}

juce::Result AudioStreamWriter::open(const juce::File& target, double sampleRate, int numChannels)
{
    writer.reset();
    channels = 0;
    written = 0;

    if (!(sampleRate > 0.0) || numChannels <= 0)
        return juce::Result::fail("The audio to save has no valid sample rate or channels.");

    auto* format = formats.findFormatForExtension("wav");
    if (format == nullptr)
        return juce::Result::fail("WAV files can't be written on this system.");

    if (const auto opened = file.open(target); opened.failed())
        return opened;

    const auto options = juce::AudioFormatWriterOptions{}
                             .withSampleRate(sampleRate)
                             .withNumChannels(numChannels)
                             .withBitsPerSample(32)
                             .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);

    std::unique_ptr<juce::OutputStream> stream = std::make_unique<ForwardingOutputStream>(*file.getStream());
    writer = format->createWriterFor(stream, options);
    if (writer == nullptr)
        return juce::Result::fail("WAV can't store " + juce::String(numChannels) + " channels of 32-bit float at " +
                                  juce::String(sampleRate, 0) + " Hz.");

    channels = numChannels;
    return juce::Result::ok();
}

juce::Result AudioStreamWriter::write(const juce::AudioBuffer<float>& buffer, int startSample, int numSamples)
{
    if (writer == nullptr)
        return juce::Result::fail("The audio file isn't open for writing.");
    if (numSamples <= 0)
        return juce::Result::ok();
    if (buffer.getNumChannels() < channels || startSample < 0 || startSample + numSamples > buffer.getNumSamples())
        return juce::Result::fail("The audio to save doesn't match the file.");

    if (!writer->writeFromAudioSampleBuffer(buffer, startSample, numSamples))
        return juce::Result::fail("Couldn't write the audio. The disk may be full.");
    written += numSamples;
    return juce::Result::ok();
}

juce::Result AudioStreamWriter::commit()
{
    if (writer == nullptr)
        return juce::Result::fail("The audio file isn't open for writing.");
    writer.reset(); // finishes the file (header sizes) before the stream closes
    return file.commit();
}

} // namespace gedit::io
