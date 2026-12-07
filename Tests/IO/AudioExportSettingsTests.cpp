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

#include "IO/AudioExportSettings.h"

#include <limits>

namespace gedit::io
{

class AudioExportSettingsTests : public juce::UnitTest
{
public:
    AudioExportSettingsTests() : juce::UnitTest("AudioExportSettings", "GEdit") {}

    void runTest() override
    {
        using Format = AudioExportSettings::Format;

        const auto make = [](Format format, int bitDepth, double sampleRate = 0.0)
        {
            AudioExportSettings settings;
            settings.format = format;
            settings.bitDepth = bitDepth;
            settings.sampleRate = sampleRate;
            return settings;
        };

        beginTest("Defaults are valid");
        expect(AudioExportSettings{}.validate().wasOk());

        beginTest("Supported format and bit depth combinations pass");
        {
            for (auto depth : {16, 24, 32})
                expect(make(Format::wav, depth).validate().wasOk());
            for (auto depth : {16, 24})
            {
                expect(make(Format::aiff, depth).validate().wasOk());
                expect(make(Format::flac, depth).validate().wasOk());
            }
        }

        beginTest("Unsupported bit depths are rejected with a message");
        {
            const auto flac32 = make(Format::flac, 32).validate();
            expect(flac32.failed());
            expect(flac32.getErrorMessage().contains("FLAC"));

            expect(make(Format::aiff, 32).validate().failed());
            expect(make(Format::wav, 8).validate().failed());
            expect(make(Format::wav, 0).validate().failed());
            expect(make(Format::flac, 20).validate().failed());
        }

        beginTest("Sample rate must be 0 or in range");
        {
            expect(make(Format::wav, 24, 0.0).validate().wasOk());
            expect(make(Format::wav, 24, 48000.0).validate().wasOk());
            expect(make(Format::wav, 24, 192000.0).validate().wasOk());
            expect(make(Format::wav, 24, -44100.0).validate().failed());
            expect(make(Format::wav, 24, 1000.0).validate().failed());
            expect(make(Format::wav, 24, 1.0e6).validate().failed());
            expect(make(Format::wav, 24, std::numeric_limits<double>::quiet_NaN()).validate().failed());
        }

        beginTest("Extensions and names");
        {
            expectEquals(make(Format::wav, 24).getFileExtension(), juce::String(".wav"));
            expectEquals(make(Format::aiff, 24).getFileExtension(), juce::String(".aiff"));
            expectEquals(make(Format::flac, 24).getFileExtension(), juce::String(".flac"));
            expectEquals(AudioExportSettings::getFormatName(Format::flac), juce::String("FLAC"));
            expect(make(Format::wav, 32).isFloatingPoint());
            expect(!make(Format::wav, 24).isFloatingPoint());
            expectEquals(make(Format::mp3, 24).getFileExtension(), juce::String(".mp3"));
            expectEquals(AudioExportSettings::getFormatName(Format::mp3), juce::String("MP3"));
        }

        using Mode = AudioExportSettings::BitrateMode;
        const auto mp3 = [](Mode mode, int kbps, double sampleRate = 0.0)
        {
            AudioExportSettings settings;
            settings.format = Format::mp3;
            settings.bitrateMode = mode;
            settings.bitrateKbps = kbps;
            settings.sampleRate = sampleRate;
            return settings;
        };

        beginTest("MP3: every offered bitrate is valid in both modes, and nothing else");
        {
            expectEquals(AudioExportSettings::getSupportedBitrates().getFirst(), 128);
            expectEquals(AudioExportSettings::getSupportedBitrates().getLast(), 320);
            for (auto kbps : AudioExportSettings::getSupportedBitrates())
            {
                expect(mp3(Mode::cbr, kbps).validate().wasOk());
                expect(mp3(Mode::vbr, kbps).validate().wasOk());
            }

            const auto tooLow = mp3(Mode::cbr, 96).validate();
            expect(tooLow.failed());
            expect(tooLow.getErrorMessage().contains("kbps"));
            expect(mp3(Mode::cbr, 0).validate().failed());
            expect(mp3(Mode::vbr, 330).validate().failed());
            expect(mp3(static_cast<Mode>(7), 320).validate().failed());
        }

        beginTest("MP3: bit depth doesn't apply, and it's never floating point");
        {
            for (auto depth : {0, 8, 16, 24, 32})
            {
                auto settings = mp3(Mode::cbr, 320);
                settings.bitDepth = depth;
                expect(settings.validate().wasOk());
                expect(!settings.isFloatingPoint());
            }
            expect(AudioExportSettings::getSupportedBitDepths(Format::mp3).isEmpty());
            expect(!AudioExportSettings::usesBitDepth(Format::mp3));
            expect(AudioExportSettings::usesBitDepth(Format::flac));
        }

        beginTest("MP3: sample rate must be 0, 32, 44.1 or 48 kHz");
        {
            for (auto rate : {0.0, 32000.0, 44100.0, 48000.0})
                expect(mp3(Mode::cbr, 320, rate).validate().wasOk());
            for (auto rate : {22050.0, 88200.0, 96000.0, -44100.0, std::numeric_limits<double>::quiet_NaN()})
                expect(mp3(Mode::cbr, 320, rate).validate().failed());

            expectWithinAbsoluteError(mp3(Mode::cbr, 320).getFileSampleRate(48000.0), 48000.0, 1.0e-9);
            expectWithinAbsoluteError(mp3(Mode::cbr, 320).getFileSampleRate(96000.0), 48000.0, 1.0e-9);
            expectWithinAbsoluteError(mp3(Mode::cbr, 320).getFileSampleRate(176400.0), 44100.0, 1.0e-9);
            expectWithinAbsoluteError(mp3(Mode::cbr, 320, 32000.0).getFileSampleRate(96000.0), 32000.0, 1.0e-9);
            expectWithinAbsoluteError(make(Format::wav, 24).getFileSampleRate(96000.0), 96000.0, 1.0e-9);
        }

        beginTest("MP3: VBR quality follows the target bitrate");
        {
            expectWithinAbsoluteError(AudioExportSettings::getVbrQuality(320), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError(AudioExportSettings::getVbrQuality(245), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError(AudioExportSettings::getVbrQuality(190), 2.0f, 1.0e-6f);
            expectWithinAbsoluteError(AudioExportSettings::getVbrQuality(128), 5.0f, 1.0e-6f);
            float previous = -1.0f;
            for (auto kbps : {320, 256, 224, 192, 160, 128})
            {
                const auto q = AudioExportSettings::getVbrQuality(kbps);
                expectGreaterOrEqual(q, previous);
                previous = q;
            }
            expectEquals(AudioExportSettings::getVbrTypicalKbps(AudioExportSettings::getVbrQuality(192)), 190);
            expectEquals(AudioExportSettings::getVbrTypicalKbps(0.0f), 245);
        }

        beginTest("Quality names");
        {
            expectEquals(make(Format::wav, 24).getQualityName(), juce::String("24-bit"));
            expectEquals(make(Format::wav, 32).getQualityName(), juce::String("32-bit float"));
            expectEquals(mp3(Mode::cbr, 320).getQualityName(), juce::String("320 kbps CBR"));
            expectEquals(mp3(Mode::vbr, 192).getQualityName(), juce::String("VBR, about 190 kbps"));
        }
    }
};

static AudioExportSettingsTests audioExportSettingsTests;

} // namespace gedit::io
