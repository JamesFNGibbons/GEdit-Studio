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

#include "IO/AppSettings.h"

#include "Detail/TestHelpers.h"

namespace gedit::io
{

class AppSettingsTests : public juce::UnitTest
{
public:
    AppSettingsTests() : juce::UnitTest("AppSettings", "GEdit") {}

    void runTest() override
    {
        beginTest("Default options match the app's settings file");
        {
            const auto options = AppSettings::getDefaultOptions();
            expectEquals(options.applicationName, juce::String("GEdit Studio"));
            expectEquals(options.filenameSuffix, juce::String(".settings"));
            expectEquals(options.osxLibrarySubFolder, juce::String("Application Support"));
        }

        beginTest("Typed values round-trip, missing keys give defaults");
        {
            TestDirectory dir;
            AppSettings settings(dir.getChild("test.settings"));
            expect(settings.getFile() == dir.getChild("test.settings"));

            expectEquals(settings.getString("test.missing", "fallback"), juce::String("fallback"));
            expect(settings.getBool("test.missing", true));
            expectEquals(settings.getInt("test.missing", 7), 7);
            expectWithinAbsoluteError(settings.getDouble("test.missing", 2.5), 2.5, 0.0);
            expect(settings.getStringArray("test.missing").isEmpty());

            const auto unicode = juce::String::fromUTF8("h\xc3\xa9llo w\xc3\xb6rld");
            settings.setString("test.string", unicode);
            settings.setBool("test.bool", true);
            settings.setInt("test.int", -123456);
            settings.setDouble("test.double", 0.1);
            settings.setStringArray("test.array", {"/Users/a/Music", "/Volumes/Disk 2/Edits"});

            expectEquals(settings.getString("test.string"), unicode);
            expect(settings.getBool("test.bool"));
            expectEquals(settings.getInt("test.int"), -123456);
            expectWithinAbsoluteError(settings.getDouble("test.double"), 0.1, 0.0);
            expect(settings.getStringArray("test.array") ==
                   juce::StringArray{"/Users/a/Music", "/Volumes/Disk 2/Edits"});

            settings.setBool("test.bool", false);
            expect(!settings.getBool("test.bool", true));
        }

        beginTest("contains and remove");
        {
            TestDirectory dir;
            AppSettings settings(dir.getChild("test.settings"));
            expect(!settings.contains("test.key"));
            settings.setString("test.key", {});
            expect(settings.contains("test.key"));
            settings.remove("test.key");
            expect(!settings.contains("test.key"));
            settings.remove("test.key"); // removing a missing key is harmless
        }

        beginTest("Values persist across instances");
        {
            TestDirectory dir;
            const auto file = dir.getChild("nested/test.settings");
            {
                AppSettings settings(file);
                settings.setString("a.string", "kept");
                settings.setInt("a.int", 42);
                settings.setDouble("a.double", 1.0 / 3.0);
                settings.setStringArray("a.array", {"one", "two", "three"});
                settings.setBool("a.bool", true);
                expect(settings.saveIfNeeded().wasOk());
                settings.setInt("a.int", 43); // saved by the destructor
            }
            expect(file.existsAsFile());

            AppSettings reopened(file);
            expectEquals(reopened.getString("a.string"), juce::String("kept"));
            expectEquals(reopened.getInt("a.int"), 43);
            expectWithinAbsoluteError(reopened.getDouble("a.double"), 1.0 / 3.0, 0.0);
            expect(reopened.getStringArray("a.array") == juce::StringArray{"one", "two", "three"});
            expect(reopened.getBool("a.bool"));
        }

        beginTest("migrateLegacyKey copies once and removes the old key");
        {
            TestDirectory dir;
            AppSettings settings(dir.getChild("test.settings"));

            expect(!settings.migrateLegacyKey("browserUserPlaces", "browser.userPlaces")); // nothing to do

            // Legacy values are written the way the old browser code did: a raw newline-joined string.
            {
                juce::PropertiesFile legacy(settings.getFile(), AppSettings::getDefaultOptions());
                legacy.setValue("browserUserPlaces", "/a\n/b");
                legacy.setValue("browserPreviewOnSelect", true);
                legacy.setValue("browserSelectedPlace", "/old");
                expect(legacy.saveIfNeeded());
            }
            expect(settings.reload().wasOk());

            settings.setString("browser.selectedPlace", "/new"); // already migrated: must win

            expect(settings.migrateLegacyKey("browserUserPlaces", "browser.userPlaces"));
            expect(settings.migrateLegacyKey("browserPreviewOnSelect", "browser.previewOnSelect"));
            expect(!settings.migrateLegacyKey("browserSelectedPlace", "browser.selectedPlace"));

            expect(settings.getStringArray("browser.userPlaces") == juce::StringArray{"/a", "/b"});
            expect(settings.getBool("browser.previewOnSelect"));
            expectEquals(settings.getString("browser.selectedPlace"), juce::String("/new"));

            // Old keys are gone (checked through a raw PropertiesFile, as they aren't namespaced).
            expect(settings.saveIfNeeded().wasOk());
            juce::PropertiesFile raw(settings.getFile(), AppSettings::getDefaultOptions());
            expect(!raw.containsKey("browserUserPlaces"));
            expect(!raw.containsKey("browserPreviewOnSelect"));
            expect(!raw.containsKey("browserSelectedPlace"));

            // Running it again (next launch) changes nothing.
            expect(!settings.migrateLegacyKey("browserUserPlaces", "browser.userPlaces"));
            expect(settings.getStringArray("browser.userPlaces") == juce::StringArray{"/a", "/b"});
        }
    }
};

static AppSettingsTests appSettingsTests;

} // namespace gedit::io
