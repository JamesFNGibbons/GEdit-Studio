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

#include "IO/AudioFileWriter.h"
#include "IO/AudioFormats.h"

#include "Detail/TestHelpers.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace gedit::io
{

class AudioDecoderTests : public juce::UnitTest
{
public:
    AudioDecoderTests() : juce::UnitTest("AudioDecoder", "GEdit") {}

    void runTest() override
    {
        AudioFormats formats;
        const AudioDecoder decoder(formats);
        const AudioFileWriter writer(formats);

        const auto writeFile = [&](const juce::File& file, const juce::AudioBuffer<float>& buffer, double rate)
        {
            AudioExportSettings settings;
            settings.bitDepth = 32; // exact, so only the decoder is under test
            const auto result = writer.write(buffer, rate, settings, file);
            expect(result.wasOk(), result.getErrorMessage());
        };

        beginTest("Stereo file decodes at its own rate");
        {
            TestDirectory dir;
            const auto file = dir.getChild("stereo.wav");
            const auto signal = makeSines({300.0, 700.0}, 22050, 44100.0);
            writeFile(file, signal, 44100.0);

            DecodedAudio out;
            expect(decoder.decode(file, 0.0, out).wasOk());
            expectEquals(out.sourceChannels, 2);
            expectWithinAbsoluteError(out.sourceSampleRate, 44100.0, 1.0e-9);
            expectWithinAbsoluteError(out.sampleRate, 44100.0, 1.0e-9);
            expectWithinAbsoluteError(out.lengthSeconds, 0.5, 1.0e-9);
            expectEquals(out.buffer.getNumSamples(), 22050);
            expectLessOrEqual(maxDifference(out.buffer, 0, signal, 0, 22050), 0.0f);
            expectLessOrEqual(maxDifference(out.buffer, 1, signal, 1, 22050), 0.0f);

            // Asking for the file's own rate doesn't resample either.
            DecodedAudio same;
            expect(decoder.decode(file, 44100.0, same).wasOk());
            expectEquals(same.buffer.getNumSamples(), 22050);
        }

        beginTest("Mono file decodes to identical left and right");
        {
            TestDirectory dir;
            const auto file = dir.getChild("mono.wav");
            const auto signal = makeSines({500.0}, 100000, 44100.0); // longer than one decode chunk
            writeFile(file, signal, 44100.0);

            DecodedAudio out;
            expect(decoder.decode(file, 0.0, out).wasOk());
            expectEquals(out.sourceChannels, 1);
            expectEquals(out.buffer.getNumChannels(), 2);
            expectEquals(out.buffer.getNumSamples(), 100000);
            expectLessOrEqual(maxDifference(out.buffer, 0, out.buffer, 1, 100000), 0.0f);
            expectLessOrEqual(maxDifference(out.buffer, 0, signal, 0, 100000), 0.0f);
        }

        beginTest("Resampling 44.1k to 48k keeps length, timing and frequency");
        {
            TestDirectory dir;
            const auto file = dir.getChild("sine.wav");
            constexpr double frequency = 1000.0;
            writeFile(file, makeSines({frequency, frequency}, 44100, 44100.0), 44100.0); // exactly 1 s

            DecodedAudio out;
            expect(decoder.decode(file, 48000.0, out).wasOk());
            expectWithinAbsoluteError(out.sampleRate, 48000.0, 1.0e-9);
            expectWithinAbsoluteError(out.sourceSampleRate, 44100.0, 1.0e-9);
            expectWithinAbsoluteError(out.lengthSeconds, 1.0, 1.0e-9);
            expect(std::abs(out.buffer.getNumSamples() - 48000) <= 1);

            // One rising zero crossing per cycle (the first sample sits exactly on zero).
            expect(std::abs(countRisingZeroCrossings(out.buffer, 0) - 1000) <= 1);

            // Latency is compensated: the output matches an ideal 48k sine sample for sample. The
            // compensation is rounded to whole output samples (as the engine always did), leaving
            // under half a sample of offset: ~0.012 here, where a one-sample error would be ~0.065.
            const auto ideal = makeSines({frequency}, 48000, 48000.0);
            float worst = 0.0f;
            for (int i = 100; i < 47900; ++i)
                worst = juce::jmax(worst, std::abs(out.buffer.getSample(0, i) - ideal.getSample(0, i)));
            expectLessThan(worst, 0.02f);
        }

        beginTest("High-quality resampling 48k to 44.1k matches an ideal sine to float precision");
        {
            TestDirectory dir;
            const auto file = dir.getChild("sine48.wav");
            constexpr double frequency = 1000.0;
            writeFile(file, makeSines({frequency, frequency}, 24000, 48000.0), 48000.0); // 0.5 s

            DecodedAudio out;
            const auto result = decoder.decode(file, 44100.0, out, nullptr, {}, ResampleQuality::high);
            expect(result.wasOk(), result.getErrorMessage());
            expectWithinAbsoluteError(out.sampleRate, 44100.0, 1.0e-9);
            expectEquals(out.buffer.getNumSamples(), 22050);

            // The sinc resampler has no latency to round, so away from the edges (where the file's
            // abrupt start and end ring) it lands on the ideal sine almost exactly.
            const auto ideal = makeSines({frequency}, 22050, 44100.0);
            float worst = 0.0f;
            for (int i = 500; i < 21550; ++i)
                worst = juce::jmax(worst, std::abs(out.buffer.getSample(1, i) - ideal.getSample(0, i)));
            expectLessThan(worst, 1.0e-5f);

            const std::atomic<bool> cancel{true};
            expect(decoder.decode(file, 44100.0, out, &cancel, {}, ResampleQuality::high).failed());
        }

        beginTest("The sound starts at the first sample within 60 dB of the peak, at any decode rate");
        {
            TestDirectory dir;
            const auto file = dir.getChild("leadin.wav");
            // Half a second of -90 dB dither, then a tone on the right channel only from sample 22050.
            auto signal = makeSines({440.0, 440.0}, 44100, 44100.0);
            juce::Random random(3);
            for (int i = 0; i < 22050; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    signal.setSample(ch, i, (random.nextFloat() - 0.5f) * 6.0e-5f);
            signal.clear(0, 22050, 22050);
            signal.setSample(1, 22050, 0.0f); // a sine starts at zero: the next sample is the first sound
            writeFile(file, signal, 44100.0);

            for (const auto rate : {0.0, 48000.0})
            {
                DecodedAudio out;
                expect(decoder.decode(file, rate, out).wasOk());
                expectWithinAbsoluteError(out.soundStartSeconds, 22051.0 / 44100.0, 1.0e-9);
            }

            juce::AudioBuffer<float> silence(2, 100);
            silence.clear();
            expectEquals(DecodedAudio::findSoundStart(silence, 44100.0), 0.0);
        }

        beginTest("Missing, unreadable and non-audio files fail with a message");
        {
            TestDirectory dir;
            DecodedAudio out;

            const auto missing = decoder.decode(dir.getChild("missing.wav"), 0.0, out);
            expect(missing.failed());
            expect(missing.getErrorMessage().contains("missing.wav"));

            const auto folder = decoder.decode(dir.get(), 0.0, out);
            expect(folder.failed());
            expect(folder.getErrorMessage().isNotEmpty());

            const auto fake = dir.getChild("fake.wav");
            expect(fake.replaceWithText("This is not a WAV file, just some text pretending to be one."));
            const auto notAudio = decoder.decode(fake, 0.0, out);
            expect(notAudio.failed());
            expect(notAudio.getErrorMessage().contains("fake.wav"));

            const auto text = dir.getChild("notes.txt");
            expect(text.replaceWithText("hello"));
            expect(decoder.decode(text, 0.0, out).failed());

            expectEquals(out.buffer.getNumSamples(), 0); // untouched by failures
        }

        beginTest("A set cancel flag stops decoding");
        {
            TestDirectory dir;
            const auto file = dir.getChild("long.wav");
            writeFile(file, makeSines({200.0, 200.0}, 200000, 44100.0), 44100.0);

            std::atomic<bool> cancel{true};
            DecodedAudio out;
            const auto result = decoder.decode(file, 48000.0, out, &cancel);
            expect(result.failed());
            expect(result.getErrorMessage().contains("cancelled"));
            expectEquals(out.buffer.getNumSamples(), 0);

            cancel = false;
            expect(decoder.decode(file, 48000.0, out, &cancel).wasOk());
            expect(out.buffer.getNumSamples() > 0);
        }

        beginTest("Progress rises after each chunk and ends at 1");
        {
            TestDirectory dir;
            const auto file = dir.getChild("progress.wav");
            writeFile(file, makeSines({200.0, 200.0}, 200000, 44100.0), 44100.0); // several chunks

            for (const auto rate : {0.0, 48000.0})
            {
                std::vector<double> progress;
                DecodedAudio out;
                expect(decoder.decode(file, rate, out, nullptr, [&](double p) { progress.push_back(p); }).wasOk());
                expectGreaterThan(static_cast<int>(progress.size()), 2);
                expect(std::is_sorted(progress.begin(), progress.end()));
                expectGreaterThan(progress.front(), 0.0);
                expectWithinAbsoluteError(progress.back(), 1.0, 1.0e-12);
            }
        }
    }
};

static AudioDecoderTests audioDecoderTests;

} // namespace gedit::io
