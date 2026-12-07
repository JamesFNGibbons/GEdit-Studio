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

#include "IO/ModelStore.h"

#include "IO/AppSettings.h"
#include "IO/AtomicFileWriter.h"

namespace gedit::io
{

ModelStore::ModelStore(const juce::File& f) : folder(f) {}

juce::File ModelStore::getDefaultFolder()
{
    return AppSettings::getDefaultOptions().getDefaultFile().getParentDirectory().getChildFile("GEdit Studio Models");
}

bool ModelStore::isValidFileName(const juce::String& fileName)
{
    return fileName.isNotEmpty() && fileName != "." && fileName != ".." && !fileName.containsAnyOf("/\\:") &&
           fileName == fileName.trim();
}

juce::File ModelStore::getFile(const juce::String& fileName) const
{
    return isValidFileName(fileName) ? folder.getChildFile(fileName) : juce::File();
}

bool ModelStore::contains(const juce::String& fileName) const { return getFile(fileName).existsAsFile(); }

juce::Result ModelStore::read(const juce::String& fileName, juce::MemoryBlock& data) const
{
    if (!isValidFileName(fileName))
    {
        data.reset();
        return juce::Result::fail("\"" + fileName + "\" isn't a valid model file name.");
    }
    return readFile(getFile(fileName), data);
}

juce::Result ModelStore::write(const juce::String& fileName, const juce::MemoryBlock& data) const
{
    if (!isValidFileName(fileName))
        return juce::Result::fail("\"" + fileName + "\" isn't a valid model file name.");
    return AtomicFileWriter::writeBinary(getFile(fileName), data);
}

juce::Result ModelStore::readFile(const juce::File& file, juce::MemoryBlock& data)
{
    data.reset();

    if (!file.existsAsFile())
        return juce::Result::fail("The model file " + file.getFullPathName() + " doesn't exist.");

    if (!file.loadFileAsData(data) || static_cast<juce::int64>(data.getSize()) != file.getSize())
    {
        data.reset();
        return juce::Result::fail("The model file " + file.getFullPathName() + " couldn't be read.");
    }

    if (data.isEmpty())
        return juce::Result::fail("The model file " + file.getFullPathName() + " is empty.");

    return juce::Result::ok();
}

} // namespace gedit::io
