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

#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include <memory>

namespace gedit::io
{

/** The app's persistent user settings: the only way the app reads or writes preferences.

    Keys are dotted and namespaced by the part of the app that owns them, e.g. "browser.userPlaces",
    "export.bitDepth". Values are stored as text in one XML properties file:
    - by default the user settings file: options applicationName "GEdit Studio", filenameSuffix
      ".settings", osxLibrarySubFolder "Application Support" (macOS: ~/Library/Application Support/
      GEdit Studio.settings) and folderName "GEdit Studio" on other systems. These are the options
      juce::ApplicationProperties would be given; the file is opened directly so the same code path
      also serves the explicit-file constructor used by tests.
    - or any file passed to the constructor (tests use a temporary file, never the real one).

    String arrays are stored as one value with the entries separated by newlines ("\n"), the format
    the browser has always used for its places list, so legacy values read back unchanged after
    migrateLegacyKey(). Entries therefore can't contain line breaks, and empty entries are dropped.

    Changes are saved a few seconds after they're made, by saveIfNeeded(), and on destruction.

    Owned by the app (not a singleton) and passed by reference to whoever needs it. Message thread
    only. */
class AppSettings
{
public:
    /** Opens the user's settings file (created on first save). Message thread. */
    AppSettings();

    /** Opens `file` instead of the user's settings file (created on first save). Message thread. */
    explicit AppSettings(const juce::File& file);

    /** Saves any unsaved changes. Message thread. */
    ~AppSettings();

    /** The options used for the user's settings file. Any thread. */
    static juce::PropertiesFile::Options getDefaultOptions();

    /** The file the settings live in. Message thread. */
    juce::File getFile() const;

    /** Typed accessors. Getters return `defaultValue` if the key is missing (or, for numbers and
        bools, holds text that isn't one). Message thread. */
    juce::String getString(const juce::String& key, const juce::String& defaultValue = {}) const;
    void setString(const juce::String& key, const juce::String& value);

    bool getBool(const juce::String& key, bool defaultValue = false) const;
    void setBool(const juce::String& key, bool value);

    int getInt(const juce::String& key, int defaultValue = 0) const;
    void setInt(const juce::String& key, int value);

    double getDouble(const juce::String& key, double defaultValue = 0.0) const;
    void setDouble(const juce::String& key, double value);

    /** Newline-separated list (see the class notes); an empty array if the key is missing. */
    juce::StringArray getStringArray(const juce::String& key) const;
    void setStringArray(const juce::String& key, const juce::StringArray& values);

    /** Deletes `key` if present. Message thread. */
    void remove(const juce::String& key);

    /** True if `key` has a value. Message thread. */
    bool contains(const juce::String& key) const;

    /** One-time rename of a key from an older version of the app. If `newKey` has no value yet,
        the value of `oldKey` is copied to it as-is; `oldKey` is then removed either way. Returns
        true if a value was copied. Safe to call on every launch. Message thread. */
    bool migrateLegacyKey(const juce::String& oldKey, const juce::String& newKey);

    /** Writes the file now if anything changed. Message thread. */
    juce::Result saveIfNeeded();

    /** Re-reads the file, discarding unsaved changes (e.g. after another window saved).
        Message thread. */
    juce::Result reload();

private:
    std::unique_ptr<juce::PropertiesFile> properties;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AppSettings)
};

} // namespace gedit::io
