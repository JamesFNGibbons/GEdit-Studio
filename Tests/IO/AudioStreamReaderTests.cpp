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

#include "IO/AudioStreamReader.h"

#include "IO/AudioDecoder.h"
#include "IO/AudioExportSettings.h"
#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"
#include "IO/AudioStreamWriter.h"

#include "Detail/TestHelpers.h"

namespace gedit::io
{

/** AudioStreamReader and AudioStreamWriter: the block-by-block read and write paths stem separation
    streams through. */
class AudioStreamReaderTests : public juce::UnitTest
{
public:
    AudioStreamReaderTests() : juce::UnitTest("AudioStreamReader", "GEdit") {}

    /** Reads all of `reader` (plus `extra` samples past the end) in blocks of varying size. */
    juce::AudioBuffer<float> readAll(AudioStreamReader& reader, int extra)
    {
        juce::AudioBuffer<float> all(2, reader.getLength() + extra);
        juce::Random random(3);
        for (int pos = 0; pos < all.getNumSamples();)
        {
            const auto count = juce::jmin(all.getNumSamples() - pos, 1 + random.nextInt(5000));
            const auto read = reader.read(all, pos, count);
            expect(read.wasOk(), read.getErrorMessage());
            pos += count;
        }
        return all;
    }

    void runTest() override
    {
        AudioFormats formats;
        TestDirectory folder;
        const double rate = 48000.0;
        const int length = 30011;

        AudioExportSettings float32;
        float32.bitDepth = 32;
        AudioExportSettings int16;
        int16.bitDepth = 16;

        beginTest("Reading in blocks gives exactly what AudioDecoder decodes");
        {
            for (const auto* settings : {&float32, &int16})
            {
                const auto file = folder.getChild("stereo" + juce::String(settings->bitDepth) + ".wav");
                expect(AudioFileWriter(formats)
                           .write(makeSines({440.0, 1000.0}, length, rate), rate, *settings, file)
                           .wasOk());

                AudioStreamReader reader(formats);
                expect(reader.open(file).wasOk());
                expectEquals(reader.getLength(), length);
                expectEquals(reader.getSampleRate(), rate);
                expectEquals(reader.getSourceChannels(), 2);

                const auto streamed = readAll(reader, 100);
                expectEquals(reader.getPosition(), length);

                DecodedAudio decoded;
                expect(AudioDecoder(formats).decode(file, 0.0, decoded).wasOk());
                for (int c = 0; c < 2; ++c)
                {
                    expectEquals(maxDifference(streamed, c, decoded.buffer, c, length), 0.0f);
                    expectEquals(streamed.getMagnitude(c, length, 100), 0.0f); // past the end
                }
            }
        }

        beginTest("A mono file is read on both channels");
        {
            const auto file = folder.getChild("mono.wav");
            expect(AudioFileWriter(formats).write(makeSines({440.0}, length, rate), rate, float32, file).wasOk());
            AudioStreamReader reader(formats);
            expect(reader.open(file).wasOk());
            expectEquals(reader.getSourceChannels(), 1);
            const auto streamed = readAll(reader, 0);
            expectEquals(maxDifference(streamed, 0, streamed, 1, length), 0.0f);
            expectGreaterThan(streamed.getMagnitude(1, 0, length), 0.4f);
        }

        beginTest("Missing files fail clearly");
        {
            AudioStreamReader reader(formats);
            const auto opened = reader.open(folder.getChild("nothing.wav"));
            expect(opened.failed());
            expect(opened.getErrorMessage().contains("nothing.wav"));
            juce::AudioBuffer<float> buffer(2, 10);
            expect(reader.read(buffer, 0, 10).failed());
        }

        beginTest("The stream writer stores float samples exactly, and only on commit");
        {
            const auto source = makeSines({440.0, 1000.0}, length, rate);
            const auto target = folder.getChild("streamed.wav");
            {
                AudioStreamWriter writer(formats);
                expect(writer.open(target, rate, 2).wasOk());
                for (int pos = 0; pos < length; pos += 4096)
                    expect(writer.write(source, pos, juce::jmin(4096, length - pos)).wasOk());
                expectEquals(static_cast<int>(writer.getNumSamplesWritten()), length);
                expect(!target.existsAsFile());
                expect(writer.commit().wasOk());
            }
            DecodedAudio decoded;
            expect(AudioDecoder(formats).decode(target, 0.0, decoded).wasOk());
            expectEquals(decoded.buffer.getNumSamples(), length);
            for (int c = 0; c < 2; ++c)
                expectEquals(maxDifference(source, c, decoded.buffer, c, length), 0.0f);

            // Abandoned without commit: the existing file is untouched and nothing is left behind.
            const auto before = folder.getNumEntries();
            {
                AudioStreamWriter writer(formats);
                expect(writer.open(target, rate, 2).wasOk());
                expect(writer.write(source, 0, 100).wasOk());
            }
            expectEquals(folder.getNumEntries(), before);
            expect(AudioDecoder(formats).decode(target, 0.0, decoded).wasOk());
            expectEquals(decoded.buffer.getNumSamples(), length);
        }
    }
};

static AudioStreamReaderTests audioStreamReaderTests;

} // namespace gedit::io
