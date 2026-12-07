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

#include "IO/AudioFormats.h"

#include "Detail/TestHelpers.h"

namespace gedit::io
{

class AudioFormatsTests : public juce::UnitTest
{
public:
    AudioFormatsTests() : juce::UnitTest("AudioFormats", "GEdit") {}

    void runTest() override
    {
        AudioFormats formats;

        beginTest("Basic formats are registered");
        {
            for (auto extension : {"wav", ".aif", "aiff", "flac", "ogg", "mp3", ".WAV"})
                expect(formats.findFormatForExtension(extension) != nullptr, extension);

            expect(formats.findFormatForExtension("txt") == nullptr);
            expect(formats.findFormatForExtension({}) == nullptr);
        }

        beginTest("Read wildcard lists the readable extensions");
        {
            const auto wildcard = formats.getReadWildcard();
            for (auto extension : {"*.wav", "*.aif", "*.flac", "*.ogg", "*.mp3"})
                expect(wildcard.contains(extension), extension);
        }

        beginTest("isReadable checks existence and extension");
        {
            TestDirectory dir;
            const auto wav = dir.getChild("a.wav");
            const auto text = dir.getChild("a.txt");
            expect(!formats.isReadable(wav)); // doesn't exist yet

            expect(wav.replaceWithText("not really audio"));
            expect(text.replaceWithText("hello"));
            expect(formats.isReadable(wav)); // name only: decoding would still fail
            expect(!formats.isReadable(text));
            expect(!formats.isReadable(dir.get()));
        }
    }
};

static AudioFormatsTests audioFormatsTests;

} // namespace gedit::io
