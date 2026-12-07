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
        }
    }
};

static AudioExportSettingsTests audioExportSettingsTests;

} // namespace gedit::io
