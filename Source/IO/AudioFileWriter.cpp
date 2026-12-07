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

#include "IO/AudioFileWriter.h"

#include "IO/AtomicFileWriter.h"
#include "IO/AudioFormats.h"
#include "IO/Detail/Mp3Encoder.h"
#include "IO/Detail/Resample.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>
#include <unordered_map>

namespace gedit::io
{

namespace
{
/** Lets a JUCE AudioFormatWriter (which insists on owning its stream) write into a stream owned by
    AtomicFileWriter. Forwards everything, including seeks: WAV, AIFF and FLAC writers go back to
    patch their headers when they finish. */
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

/** Pipeline stage 3 (see AudioFileWriter): readies final-rate float samples for an integer bit depth.

    This is where dither belongs: when the dsp layer provides it, apply it to `buffer` here, before
    the clamp, using settings.bitDepth as the target word length. */
void prepareForQuantisation(juce::AudioBuffer<float>& buffer, const AudioExportSettings& settings)
{
    jassert(!settings.isFloatingPoint());
    juce::ignoreUnused(settings);

    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        juce::FloatVectorOperations::clip(buffer.getWritePointer(ch), buffer.getReadPointer(ch), -1.0f, 1.0f,
                                          buffer.getNumSamples());
}

/** Samples written per call to a JUCE writer: progress and cancellation are checked in between. */
constexpr int writeChunkSize = 65536;

bool isCancelled(const std::atomic<bool>* cancel) noexcept { return cancel != nullptr && cancel->load(); }

juce::Result cancelledResult() { return juce::Result::fail("The export was cancelled."); }

std::unordered_map<juce::String, juce::String> toMap(const juce::StringPairArray& pairs)
{
    std::unordered_map<juce::String, juce::String> map;
    for (int i = 0; i < pairs.size(); ++i)
        map[pairs.getAllKeys()[i]] = pairs.getAllValues()[i];
    return map;
}
} // namespace

juce::Result AudioFileWriter::write(const juce::AudioBuffer<float>& buffer, double bufferSampleRate,
                                    const AudioExportSettings& settings, const juce::File& target,
                                    const std::atomic<bool>* cancel, const Progress& progress) const
{
    if (const auto valid = settings.validate(); valid.failed())
        return valid;
    if (buffer.getNumChannels() <= 0 || buffer.getNumSamples() <= 0)
        return juce::Result::fail("There is no audio to export.");
    if (!(bufferSampleRate > 0.0))
        return juce::Result::fail("The audio to export has no valid sample rate.");

    const auto isMp3 = settings.format == AudioExportSettings::Format::mp3;
    if (isMp3 && buffer.getNumChannels() > 2)
        return juce::Result::fail("MP3 can store mono or stereo audio, not " + juce::String(buffer.getNumChannels()) +
                                  " channels.");

    // MP3 is encoded by LAME (detail::Mp3Encoder); JUCE's MP3 format can only read.
    auto* format = isMp3 ? nullptr : formats.findFormatForExtension(settings.getFileExtension());
    if (!isMp3 && format == nullptr)
        return juce::Result::fail(AudioExportSettings::getFormatName(settings.format) +
                                  " files can't be written on this system.");

    const auto fileRate = settings.getFileSampleRate(bufferSampleRate);

    // Only copy when a stage has to change the samples.
    const juce::AudioBuffer<float>* samples = &buffer;
    juce::AudioBuffer<float> processed;

    if (!juce::approximatelyEqual(fileRate, bufferSampleRate))
    {
        if (!detail::resample(buffer, bufferSampleRate, fileRate, processed, cancel))
            return isCancelled(cancel) ? cancelledResult()
                                       : juce::Result::fail("The audio is too long to export at " +
                                                            juce::String(fileRate / 1000.0, 1) + " kHz.");
        samples = &processed;
    }

    if (!settings.isFloatingPoint())
    {
        if (samples == &buffer)
            processed.makeCopyOf(buffer);
        prepareForQuantisation(processed, settings);
        samples = &processed;
    }

    if (isMp3)
        return AtomicFileWriter::write(
            target, [&](juce::OutputStream& out)
            { return detail::Mp3Encoder::encode(*samples, fileRate, settings, out, cancel, progress); });

    const auto options =
        juce::AudioFormatWriterOptions{}
            .withSampleRate(fileRate)
            .withNumChannels(samples->getNumChannels())
            .withBitsPerSample(settings.bitDepth)
            .withSampleFormat(settings.isFloatingPoint() ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                                                         : juce::AudioFormatWriterOptions::SampleFormat::integral)
            .withMetadataValues(toMap(settings.metadata));

    return AtomicFileWriter::write(
        target,
        [&](juce::OutputStream& out)
        {
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<ForwardingOutputStream>(out);
            auto writer = format->createWriterFor(stream, options);
            if (writer == nullptr)
                return juce::Result::fail(AudioExportSettings::getFormatName(settings.format) + " can't store " +
                                          juce::String(samples->getNumChannels()) + " channels at " +
                                          juce::String(settings.bitDepth) + "-bit, " + juce::String(fileRate, 0) +
                                          " Hz.");

            // In chunks, so the export can report progress and be cancelled.
            const auto total = samples->getNumSamples();
            for (int start = 0; start < total; start += writeChunkSize)
            {
                if (isCancelled(cancel))
                    return cancelledResult();

                const auto n = juce::jmin(writeChunkSize, total - start);
                if (!writer->writeFromAudioSampleBuffer(*samples, start, n))
                    return juce::Result::fail("Couldn't write the audio. The disk may be full.");

                if (progress)
                    progress(static_cast<double>(start + n) / static_cast<double>(total));
            }

            writer.reset(); // finishes the file (header sizes, FLAC stream info) before the stream closes
            return juce::Result::ok();
        });
}

} // namespace gedit::io
