/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
 * Modified: 2026-12-08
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

#include "IO/AccelerationCache.h"

#include "IO/AppSettings.h"
#include "IO/AtomicFileWriter.h"

namespace gedit::io
{

AccelerationCache::AccelerationCache() : AccelerationCache(getDefaultFolder()) {}

AccelerationCache::AccelerationCache(const juce::File& cacheFolder) : folder(cacheFolder) {}

juce::File AccelerationCache::getDefaultFolder()
{
    return AppSettings::getDefaultOptions()
        .getDefaultFile()
        .getParentDirectory()
        .getChildFile("GEdit Studio Caches")
        .getChildFile("Acceleration");
}

bool AccelerationCache::isValidKey(const juce::String& key)
{
    return key.isNotEmpty() && key.length() <= 128 &&
           key.containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_");
}

juce::File AccelerationCache::getDecisionFile(const juce::String& key) const
{
    return folder.getChildFile("Decisions").getChildFile(key + ".json");
}

juce::File AccelerationCache::getCoreMLCacheFolder(const juce::String& key) const
{
    return folder.getChildFile("CoreML").getChildFile(key);
}

juce::Result AccelerationCache::createCoreMLCacheFolder(const juce::String& key) const
{
    if (!isValidKey(key))
        return juce::Result::fail("\"" + key + "\" can't name an acceleration cache entry.");
    return getCoreMLCacheFolder(key).createDirectory();
}

std::optional<juce::var> AccelerationCache::readDecision(const juce::String& key) const
{
    if (!isValidKey(key))
        return std::nullopt;

    const auto file = getDecisionFile(key);
    if (!file.existsAsFile())
        return std::nullopt;

    juce::var parsed;
    if (juce::JSON::parse(file.loadFileAsString(), parsed).failed() || !parsed.isObject())
        return std::nullopt;
    return parsed;
}

juce::Result AccelerationCache::writeDecision(const juce::String& key, const juce::var& decision) const
{
    if (!isValidKey(key))
        return juce::Result::fail("\"" + key + "\" can't name an acceleration cache entry.");
    if (!decision.isObject())
        return juce::Result::fail("An acceleration decision must be a JSON object.");
    return AtomicFileWriter::writeText(getDecisionFile(key), juce::JSON::toString(decision));
}

juce::Result AccelerationCache::clear(const juce::String& key) const
{
    if (!isValidKey(key))
        return juce::Result::ok();

    const auto file = getDecisionFile(key);
    if (file.exists() && !file.deleteFile())
        return juce::Result::fail("Couldn't delete " + file.getFullPathName() + ".");

    const auto coreML = getCoreMLCacheFolder(key);
    if (coreML.exists() && !coreML.deleteRecursively())
        return juce::Result::fail("Couldn't delete " + coreML.getFullPathName() + ".");
    return juce::Result::ok();
}

} // namespace gedit::io
