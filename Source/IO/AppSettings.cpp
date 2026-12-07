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

namespace gedit::io
{

namespace
{
/** Keys must be dotted and namespaced ("browser.userPlaces"); see docs/CODING_STANDARDS.md §7. */
[[maybe_unused]] bool isNamespacedKey(const juce::String& key) noexcept // only used in jasserts
{
    return key.containsChar('.') && !key.startsWithChar('.') && !key.endsWithChar('.');
}
} // namespace

AppSettings::AppSettings() : properties(std::make_unique<juce::PropertiesFile>(getDefaultOptions())) {}

AppSettings::AppSettings(const juce::File& file)
    : properties(std::make_unique<juce::PropertiesFile>(file, getDefaultOptions()))
{
}

AppSettings::~AppSettings() { saveIfNeeded(); }

juce::PropertiesFile::Options AppSettings::getDefaultOptions()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "GEdit Studio";
    options.filenameSuffix = ".settings";
    options.osxLibrarySubFolder = "Application Support";
#if !JUCE_MAC
    options.folderName = "GEdit Studio";
#endif
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    return options;
}

juce::File AppSettings::getFile() const { return properties->getFile(); }

juce::String AppSettings::getString(const juce::String& key, const juce::String& defaultValue) const
{
    jassert(isNamespacedKey(key));
    return properties->getValue(key, defaultValue);
}

void AppSettings::setString(const juce::String& key, const juce::String& value)
{
    jassert(isNamespacedKey(key));
    properties->setValue(key, value);
}

bool AppSettings::getBool(const juce::String& key, bool defaultValue) const
{
    jassert(isNamespacedKey(key));
    return properties->getBoolValue(key, defaultValue);
}

void AppSettings::setBool(const juce::String& key, bool value)
{
    jassert(isNamespacedKey(key));
    properties->setValue(key, value);
}

int AppSettings::getInt(const juce::String& key, int defaultValue) const
{
    jassert(isNamespacedKey(key));
    return properties->getIntValue(key, defaultValue);
}

void AppSettings::setInt(const juce::String& key, int value)
{
    jassert(isNamespacedKey(key));
    properties->setValue(key, value);
}

double AppSettings::getDouble(const juce::String& key, double defaultValue) const
{
    jassert(isNamespacedKey(key));
    return properties->getDoubleValue(key, defaultValue);
}

void AppSettings::setDouble(const juce::String& key, double value)
{
    jassert(isNamespacedKey(key));
    properties->setValue(key, value); // stored with round-trip precision
}

juce::StringArray AppSettings::getStringArray(const juce::String& key) const
{
    jassert(isNamespacedKey(key));
    auto values = juce::StringArray::fromLines(properties->getValue(key));
    values.removeEmptyStrings(false);
    return values;
}

void AppSettings::setStringArray(const juce::String& key, const juce::StringArray& values)
{
    jassert(isNamespacedKey(key));
    for ([[maybe_unused]] const auto& value : values)
        jassert(!value.containsAnyOf("\r\n")); // would split into several entries when read back

    properties->setValue(key, values.joinIntoString("\n"));
}

void AppSettings::remove(const juce::String& key)
{
    jassert(isNamespacedKey(key));
    properties->removeValue(key);
}

bool AppSettings::contains(const juce::String& key) const
{
    jassert(isNamespacedKey(key));
    return properties->containsKey(key);
}

bool AppSettings::migrateLegacyKey(const juce::String& oldKey, const juce::String& newKey)
{
    jassert(isNamespacedKey(newKey));

    if (!properties->containsKey(oldKey))
        return false;

    const auto copied = !properties->containsKey(newKey);
    if (copied)
        properties->setValue(newKey, properties->getValue(oldKey));

    properties->removeValue(oldKey);
    return copied;
}

juce::Result AppSettings::saveIfNeeded()
{
    if (properties->saveIfNeeded())
        return juce::Result::ok();

    return juce::Result::fail("Couldn't save your settings to \"" + getFile().getFullPathName() +
                              "\". Check that the folder is writable.");
}

juce::Result AppSettings::reload()
{
    if (properties->reload())
        return juce::Result::ok();

    return juce::Result::fail("Couldn't read your settings from \"" + getFile().getFullPathName() + "\".");
}

} // namespace gedit::io
