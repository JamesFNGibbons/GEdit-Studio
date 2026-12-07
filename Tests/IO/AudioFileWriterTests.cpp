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

#include "IO/AudioDecoder.h"
#include "IO/AudioFormats.h"

#include "Detail/TestHelpers.h"

#include <cmath>

namespace gedit::io
{

class AudioFileWriterTests : public juce::UnitTest
{
public:
    AudioFileWriterTests() : juce::UnitTest("AudioFileWriter", "GEdit") {}

    void runTest() override
    {
        using Format = AudioExportSettings::Format;

        AudioFormats formats;
        const AudioFileWriter writer(formats);
        const AudioDecoder decoder(formats);

        constexpr double rate = 44100.0;
        constexpr int length = 10000;
        const auto signal = makeSines({440.0, 1250.0}, length, rate, 0.8f);

        struct Case
        {
            Format format;
            int bitDepth;
        };

        for (const auto& c :
             {Case{Format::wav, 16}, Case{Format::wav, 24}, Case{Format::wav, 32}, Case{Format::aiff, 16},
              Case{Format::aiff, 24}, Case{Format::flac, 16}, Case{Format::flac, 24}})
        {
            AudioExportSettings settings;
            settings.format = c.format;
            settings.bitDepth = c.bitDepth;

            beginTest("Round trip " + AudioExportSettings::getFormatName(c.format) + " " + juce::String(c.bitDepth) +
                      "-bit");

            TestDirectory dir;
            const auto file = dir.getChild("out" + settings.getFileExtension());
            const auto written = writer.write(signal, rate, settings, file);
            expect(written.wasOk(), written.getErrorMessage());
            expectEquals(dir.getNumEntries(), 1); // just the file: no temp left over

            DecodedAudio decoded;
            const auto read = decoder.decode(file, 0.0, decoded);
            expect(read.wasOk(), read.getErrorMessage());
            expectEquals(decoded.sourceChannels, 2);
            expectEquals(decoded.buffer.getNumChannels(), 2);
            expectEquals(decoded.buffer.getNumSamples(), length);
            expectWithinAbsoluteError(decoded.sampleRate, rate, 1.0e-9);

            // Within two quantisation steps (rounding plus JUCE's scaling); 32-bit float is exact.
            const auto tolerance = c.bitDepth == 32 ? 0.0f : 2.0f / static_cast<float>(1 << (c.bitDepth - 1));
            for (int ch = 0; ch < 2; ++ch)
                expectLessOrEqual(maxDifference(decoded.buffer, ch, signal, ch, length), tolerance);
        }

        beginTest("Integer formats clamp, 32-bit float doesn't");
        {
            TestDirectory dir;
            juce::AudioBuffer<float> loud(1, 4);
            for (int i = 0; i < 4; ++i)
                loud.setSample(0, i, i % 2 == 0 ? 1.5f : -1.5f);

            AudioExportSettings settings;
            settings.bitDepth = 16;
            const auto clipped = dir.getChild("clipped.wav");
            expect(writer.write(loud, rate, settings, clipped).wasOk());

            settings.bitDepth = 32;
            const auto unclipped = dir.getChild("float.wav");
            expect(writer.write(loud, rate, settings, unclipped).wasOk());

            DecodedAudio a, b;
            expect(decoder.decode(clipped, 0.0, a).wasOk());
            expect(decoder.decode(unclipped, 0.0, b).wasOk());
            expectLessOrEqual(a.buffer.getMagnitude(0, 0, 4), 1.0f);
            expectGreaterThan(a.buffer.getMagnitude(0, 0, 4), 0.99f); // clamped, not wrapped
            expectWithinAbsoluteError(b.buffer.getMagnitude(0, 0, 4), 1.5f, 1.0e-6f);
        }

        beginTest("Exporting at another rate resamples");
        {
            TestDirectory dir;
            AudioExportSettings settings;
            settings.sampleRate = 48000.0;
            const auto file = dir.getChild("48k.wav");
            expect(writer.write(signal, rate, settings, file).wasOk());

            DecodedAudio decoded;
            expect(decoder.decode(file, 0.0, decoded).wasOk());
            expectWithinAbsoluteError(decoded.sourceSampleRate, 48000.0, 1.0e-9);
            const auto expected = static_cast<int>(std::ceil(length * 48000.0 / rate));
            expect(std::abs(decoded.buffer.getNumSamples() - expected) <= 1);
        }

        beginTest("Metadata is passed to the writer");
        {
            TestDirectory dir;
            AudioExportSettings settings;
            settings.metadata.set(juce::WavAudioFormat::bwavDescription, "GEdit test");
            const auto file = dir.getChild("meta.wav");
            expect(writer.write(signal, rate, settings, file).wasOk());

            auto reader = formats.createReaderFor(file);
            expect(reader != nullptr);
            if (reader != nullptr)
                expectEquals(reader->metadataValues[juce::WavAudioFormat::bwavDescription], juce::String("GEdit test"));
        }

        beginTest("Invalid settings and empty audio fail without writing");
        {
            TestDirectory dir;
            const auto file = dir.getChild("bad.flac");

            AudioExportSettings settings;
            settings.format = Format::flac;
            settings.bitDepth = 32;
            const auto invalid = writer.write(signal, rate, settings, file);
            expect(invalid.failed());
            expect(invalid.getErrorMessage().isNotEmpty());

            settings.bitDepth = 16;
            expect(writer.write(juce::AudioBuffer<float>(), rate, settings, file).failed());
            expect(writer.write(signal, 0.0, settings, file).failed());
            expectEquals(dir.getNumEntries(), 0);
        }

        beginTest("A failed export keeps the existing file");
        {
            TestDirectory dir;
            const auto file = dir.getChild("keep.wav");
            AudioExportSettings settings;
            expect(writer.write(signal, rate, settings, file).wasOk());
            const auto sizeBefore = file.getSize();

            // 65536 channels can't be stored in a WAV header, so the format refuses to write.
            juce::AudioBuffer<float> tooWide(65536, 1);
            tooWide.clear();
            expect(writer.write(tooWide, rate, settings, file).failed());
            expectEquals(file.getSize(), sizeBefore);
            expectEquals(dir.getNumEntries(), 1);
        }
    }
};

static AudioFileWriterTests audioFileWriterTests;

} // namespace gedit::io
