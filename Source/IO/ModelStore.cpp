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

juce::File ModelStore::getPartFile(const juce::String& fileName) const
{
    return isValidFileName(fileName) ? folder.getChildFile(fileName + ".part") : juce::File();
}

bool ModelStore::hasPartialDownload(const juce::String& fileName) const { return getPartFile(fileName).existsAsFile(); }

juce::Array<juce::File> ModelStore::getFilesFor(const juce::String& fileName) const
{
    if (!isValidFileName(fileName))
        return {};

    const auto model = folder.getChildFile(fileName);
    juce::Array<juce::File> files{model, folder.getChildFile(fileName + ".part"),
                                  folder.getChildFile(fileName + ".data")};
    if (const auto spec = folder.getChildFile(model.getFileNameWithoutExtension() + ".json"); spec != model)
        files.add(spec);
    return files;
}

juce::Result ModelStore::remove(const juce::String& fileName) const
{
    if (!isValidFileName(fileName))
        return juce::Result::fail("\"" + fileName + "\" isn't a valid model file name.");

    for (const auto& file : getFilesFor(fileName))
        if (file.exists() && !file.deleteRecursively())
            return juce::Result::fail("Couldn't delete " + file.getFullPathName() + ".");
    return juce::Result::ok();
}

juce::int64 ModelStore::getSizeOnDisk(const juce::String& fileName) const
{
    juce::int64 total = 0;
    for (const auto& file : getFilesFor(fileName))
        if (file.existsAsFile())
            total += file.getSize();
    return total;
}

juce::int64 ModelStore::getTotalSize() const
{
    juce::int64 total = 0;
    for (const auto& entry : juce::RangedDirectoryIterator(folder, true, "*", juce::File::findFiles))
        total += entry.getFileSize();
    return total;
}

juce::int64 ModelStore::getFreeSpace() const
{
    auto existing = folder;
    while (!existing.isDirectory() && existing.getParentDirectory() != existing)
        existing = existing.getParentDirectory();
    return existing.getBytesFreeOnVolume();
}

juce::StringArray ModelStore::getModelFileNames() const
{
    juce::StringArray all;
    for (const auto& entry : juce::RangedDirectoryIterator(folder, false, "*", juce::File::findFiles))
        if (!entry.isHidden())
            all.add(entry.getFile().getFileName());

    // A sibling of a model that is here (or partly downloaded) isn't a model of its own.
    auto isSibling = [this, &all](const juce::String& name)
    {
        for (const auto suffix : {".part", ".data"})
            if (name.endsWith(suffix) && name.length() > juce::String(suffix).length())
                return true;
        if (name.endsWithIgnoreCase(".json"))
        {
            const auto stem = name.dropLastCharacters(5);
            for (const auto& other : all)
                if (other != name && folder.getChildFile(other).getFileNameWithoutExtension() == stem)
                    return true;
        }
        return false;
    };

    juce::StringArray models;
    for (const auto& name : all)
    {
        if (!isSibling(name))
            models.addIfNotAlreadyThere(name);
        else if (name.endsWith(".part"))
            models.addIfNotAlreadyThere(name.dropLastCharacters(5));
    }
    models.sortNatural();
    return models;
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
