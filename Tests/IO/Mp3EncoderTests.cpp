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

#include "IO/Detail/Mp3Encoder.h"

#include "IO/AudioDecoder.h"
#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"

#include "Detail/TestHelpers.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace gedit::io
{

namespace
{
/** Amplitude of the `frequency` component of `data` (Goertzel), 1 for a full-scale sine. */
double toneAmplitude(const float* data, int length, double frequency, double sampleRate)
{
    const auto coefficient = 2.0 * std::cos(juce::MathConstants<double>::twoPi * frequency / sampleRate);
    double s1 = 0.0, s2 = 0.0;
    for (int i = 0; i < length; ++i)
    {
        const auto s0 = static_cast<double>(data[i]) + coefficient * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const auto power = s1 * s1 + s2 * s2 - coefficient * s1 * s2;
    return 2.0 * std::sqrt(juce::jmax(0.0, power)) / static_cast<double>(length);
}

/** True if `bytes` occur somewhere in `data`. */
bool containsBytes(const juce::MemoryBlock& data, const void* bytes, size_t numBytes)
{
    const auto* begin = static_cast<const char*>(data.getData());
    const auto* end = begin + data.getSize();
    const auto* needle = static_cast<const char*>(bytes);
    return std::search(begin, end, needle, needle + numBytes) != end;
}

bool containsText(const juce::MemoryBlock& data, const char* text) { return containsBytes(data, text, strlen(text)); }

/** `text` as UTF-16LE with a byte-order mark, as LAME writes non-Latin-1 ID3v2 text. */
juce::MemoryBlock utf16le(const juce::String& text)
{
    juce::MemoryOutputStream out;
    out.writeByte(static_cast<char>(0xff));
    out.writeByte(static_cast<char>(0xfe));
    for (auto* p = text.toUTF16().getAddress(); *p != 0; ++p)
        out.writeShort(static_cast<short>(*p)); // little-endian
    return out.getMemoryBlock();
}
} // namespace

class Mp3EncoderTests : public juce::UnitTest
{
public:
    Mp3EncoderTests() : juce::UnitTest("Mp3Encoder", "GEdit") {}

    void runTest() override
    {
        using Format = AudioExportSettings::Format;
        using Mode = AudioExportSettings::BitrateMode;

        AudioFormats formats;
        const AudioFileWriter writer(formats);
        const AudioDecoder decoder(formats);

        constexpr double rate = 44100.0;
        constexpr int seconds = 2;
        constexpr int length = static_cast<int>(rate) * seconds;
        constexpr double tone = 1000.0;
        constexpr float gain = 0.5f;
        const auto signal = makeSines({tone, tone}, length, rate, gain);

        // LAME adds its encoder delay (576 + 529 samples) at the start and pads the end to whole
        // 1152-sample frames; a decoder that ignores the LAME info frame also plays that frame as
        // silence. Allow all of it.
        constexpr int lengthTolerance = 576 + 529 + 2 * 1152;

        const auto mp3Settings = [](Mode mode, int kbps)
        {
            AudioExportSettings settings;
            settings.format = Format::mp3;
            settings.bitrateMode = mode;
            settings.bitrateKbps = kbps;
            return settings;
        };

        const auto checkRoundTrip =
            [&](const juce::File& file, double expectedRate, int expectedLength, int expectedChannels)
        {
            DecodedAudio decoded;
            const auto result = decoder.decode(file, 0.0, decoded);
            expect(result.wasOk(), result.getErrorMessage());
            expectWithinAbsoluteError(decoded.sourceSampleRate, expectedRate, 1.0e-9);
            expectEquals(decoded.sourceChannels, expectedChannels); // the decoder always returns stereo

            const auto decodedLength = decoded.buffer.getNumSamples();
            expectGreaterOrEqual(decodedLength, expectedLength);
            expectLessOrEqual(decodedLength, expectedLength + lengthTolerance);

            // The tone survives at the right level, with nothing much at other frequencies. The
            // middle second is measured, well clear of the encoder delay and padding.
            const auto start = decodedLength / 4;
            const auto n = static_cast<int>(expectedRate) / 2;
            for (int ch = 0; ch < decoded.buffer.getNumChannels(); ++ch)
            {
                const auto* data = decoded.buffer.getReadPointer(ch, start);
                expectWithinAbsoluteError(toneAmplitude(data, n, tone, expectedRate), static_cast<double>(gain), 0.05);
                expectLessThan(toneAmplitude(data, n, 3.0 * tone, expectedRate), 0.01);
                expectLessThan(toneAmplitude(data, n, 440.0, expectedRate), 0.01);
            }
        };

        beginTest("CBR round trip keeps the length and the tone");
        {
            TestDirectory dir;
            const auto file = dir.getChild("cbr.mp3");
            const auto result = writer.write(signal, rate, mp3Settings(Mode::cbr, 320), file);
            expect(result.wasOk(), result.getErrorMessage());
            checkRoundTrip(file, rate, length, 2);
        }

        beginTest("VBR round trip keeps the length and the tone");
        {
            TestDirectory dir;
            const auto file = dir.getChild("vbr.mp3");
            const auto result = writer.write(signal, rate, mp3Settings(Mode::vbr, 192), file);
            expect(result.wasOk(), result.getErrorMessage());
            checkRoundTrip(file, rate, length, 2);
        }

        beginTest("Mono at 48 kHz");
        {
            TestDirectory dir;
            const auto mono = makeSines({tone}, 48000, 48000.0, gain);
            const auto file = dir.getChild("mono.mp3");
            const auto result = writer.write(mono, 48000.0, mp3Settings(Mode::cbr, 128), file);
            expect(result.wasOk(), result.getErrorMessage());
            checkRoundTrip(file, 48000.0, 48000, 1);
        }

        beginTest("Rates MP3 can't store are converted");
        {
            TestDirectory dir;
            const auto hiRes = makeSines({tone, tone}, 96000, 96000.0, gain);
            const auto file = dir.getChild("96k.mp3");
            const auto result = writer.write(hiRes, 96000.0, mp3Settings(Mode::cbr, 256), file);
            expect(result.wasOk(), result.getErrorMessage());
            checkRoundTrip(file, 48000.0, 48000, 2);

            expectWithinAbsoluteError(mp3Settings(Mode::cbr, 256).getFileSampleRate(88200.0), 44100.0, 1.0e-9);
            expectWithinAbsoluteError(mp3Settings(Mode::cbr, 256).getFileSampleRate(22050.0), 44100.0, 1.0e-9);
            expectWithinAbsoluteError(mp3Settings(Mode::cbr, 256).getFileSampleRate(32000.0), 32000.0, 1.0e-9);
        }

        beginTest("CBR file size follows the bitrate");
        {
            TestDirectory dir;
            for (auto kbps : {128, 320})
            {
                const auto file = dir.getChild(juce::String(kbps) + ".mp3");
                expect(writer.write(signal, rate, mp3Settings(Mode::cbr, kbps), file).wasOk());
                const auto expectedBytes = kbps * 1000 / 8 * seconds;
                expectWithinAbsoluteError(static_cast<double>(file.getSize()), static_cast<double>(expectedBytes),
                                          expectedBytes * 0.1);
            }
        }

        beginTest("The title and artist are written as ID3v2 tags");
        {
            TestDirectory dir;
            auto settings = mp3Settings(Mode::cbr, 192);
            settings.title = "Midnight Edit (GEdit)";
            settings.artist = "Test Artist";
            const auto file = dir.getChild("tagged.mp3");
            expect(writer.write(signal, rate, settings, file).wasOk());

            juce::MemoryBlock bytes;
            expect(file.loadFileAsData(bytes));
            expect(bytes.getSize() > 10 && std::memcmp(bytes.getData(), "ID3", 3) == 0);
            expect(containsText(bytes, "TIT2"));
            expect(containsText(bytes, "Midnight Edit (GEdit)"));
            expect(containsText(bytes, "TPE1"));
            expect(containsText(bytes, "Test Artist"));

            // Still decodes, with the tag skipped.
            checkRoundTrip(file, rate, length, 2);
        }

        beginTest("Titles outside Latin-1 are written as UTF-16");
        {
            TestDirectory dir;
            auto settings = mp3Settings(Mode::cbr, 192);
            settings.title = juce::String(juce::CharPointer_UTF8("\xce\xa9mega \xe2\x80\x94 Edit"));
            const auto file = dir.getChild("unicode.mp3");
            expect(writer.write(signal, rate, settings, file).wasOk());

            juce::MemoryBlock bytes;
            expect(file.loadFileAsData(bytes));
            const auto expected = utf16le(settings.title);
            expect(containsBytes(bytes, expected.getData(), expected.getSize()));
        }

        beginTest("No tag when there's no title or artist");
        {
            TestDirectory dir;
            const auto file = dir.getChild("untagged.mp3");
            expect(writer.write(signal, rate, mp3Settings(Mode::cbr, 192), file).wasOk());
            juce::MemoryBlock bytes;
            expect(file.loadFileAsData(bytes));
            expect(!containsText(bytes, "TIT2"));
        }

        beginTest("Unsupported input fails without writing");
        {
            TestDirectory dir;
            const auto file = dir.getChild("bad.mp3");
            const auto surround = makeSines({tone, tone, tone}, 1000, rate);
            const auto threeChannels = writer.write(surround, rate, mp3Settings(Mode::cbr, 320), file);
            expect(threeChannels.failed());
            expect(threeChannels.getErrorMessage().contains("stereo"));

            expect(writer.write(signal, rate, mp3Settings(Mode::cbr, 100), file).failed());
            expectEquals(dir.getNumEntries(), 0);

            juce::MemoryOutputStream out;
            expect(detail::Mp3Encoder::encode(signal, 96000.0, mp3Settings(Mode::cbr, 320), out).failed());
        }

        beginTest("A cancelled encode writes nothing");
        {
            TestDirectory dir;
            const auto file = dir.getChild("cancelled.mp3");
            const std::atomic<bool> cancel{true};
            expect(writer.write(signal, rate, mp3Settings(Mode::cbr, 320), file, &cancel).failed());
            expectEquals(dir.getNumEntries(), 0);
        }

        beginTest("Progress reaches the end");
        {
            TestDirectory dir;
            double last = 0.0;
            int calls = 0;
            expect(writer
                       .write(signal, rate, mp3Settings(Mode::vbr, 128), dir.getChild("progress.mp3"), nullptr,
                              [&](double p)
                              {
                                  expectGreaterOrEqual(p, last);
                                  last = p;
                                  ++calls;
                              })
                       .wasOk());
            expectGreaterThan(calls, 1);
            expectWithinAbsoluteError(last, 1.0, 1.0e-9);
        }

        beginTest("LAME version");
        expect(detail::Mp3Encoder::getLameVersion().startsWith("3.100"));
    }
};

static Mp3EncoderTests mp3EncoderTests;

} // namespace gedit::io
