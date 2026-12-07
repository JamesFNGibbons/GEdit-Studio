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

#include "IO/AtomicFileWriter.h"

namespace gedit::io
{

namespace
{
juce::String quoted(const juce::File& file) { return "\"" + file.getFullPathName() + "\""; }
} // namespace

juce::Result AtomicFileWriter::write(const juce::File& target, const Writer& writer)
{
    jassert(writer != nullptr);

    if (target == juce::File() || target.isDirectory())
        return juce::Result::fail("Can't save to " + quoted(target) + ": it isn't a valid file name.");

    const auto folder = target.getParentDirectory();
    if (const auto created = folder.createDirectory(); created.failed())
        return juce::Result::fail("Can't create the folder " + quoted(folder) + ": " + created.getErrorMessage());

    // Deletes the temporary file when it goes out of scope, whatever happens below.
    const juce::TemporaryFile temp(target);

    {
        juce::FileOutputStream stream(temp.getFile());
        if (!stream.openedOk())
            return juce::Result::fail("Can't save to " + quoted(target) + ": " + stream.getStatus().getErrorMessage());

        if (auto result = writer(stream); result.failed())
            return result;

        stream.flush();
        if (stream.getStatus().failed())
            return juce::Result::fail("Couldn't save " + quoted(target) + ": " + stream.getStatus().getErrorMessage());
    } // closes the stream before the rename

    if (!temp.overwriteTargetFileWithTemporary())
        return juce::Result::fail("Couldn't replace " + quoted(target) +
                                  ". Check that the folder is writable and the file isn't locked.");

    return juce::Result::ok();
}

//==============================================================================
AtomicOutputFile::~AtomicOutputFile()
{
    stream.reset(); // close before the temporary file deletes itself
    temp.reset();
}

juce::Result AtomicOutputFile::open(const juce::File& targetFile)
{
    stream.reset();
    temp.reset();
    target = targetFile;

    if (target == juce::File() || target.isDirectory())
        return juce::Result::fail("Can't save to " + quoted(target) + ": it isn't a valid file name.");

    const auto folder = target.getParentDirectory();
    if (const auto created = folder.createDirectory(); created.failed())
        return juce::Result::fail("Can't create the folder " + quoted(folder) + ": " + created.getErrorMessage());

    temp = std::make_unique<juce::TemporaryFile>(target);
    stream = std::make_unique<juce::FileOutputStream>(temp->getFile());
    if (!stream->openedOk())
    {
        const auto message = stream->getStatus().getErrorMessage();
        stream.reset();
        temp.reset();
        return juce::Result::fail("Can't save to " + quoted(target) + ": " + message);
    }
    return juce::Result::ok();
}

juce::Result AtomicOutputFile::commit()
{
    if (stream == nullptr || temp == nullptr)
        return juce::Result::fail("Can't save to " + quoted(target) + ": the file isn't open.");

    stream->flush();
    const auto status = stream->getStatus();
    stream.reset(); // closes the file before the rename
    if (status.failed())
    {
        temp.reset();
        return juce::Result::fail("Couldn't save " + quoted(target) + ": " + status.getErrorMessage());
    }

    const auto replaced = temp->overwriteTargetFileWithTemporary();
    temp.reset();
    if (!replaced)
        return juce::Result::fail("Couldn't replace " + quoted(target) +
                                  ". Check that the folder is writable and the file isn't locked.");
    return juce::Result::ok();
}

juce::Result AtomicFileWriter::writeText(const juce::File& target, const juce::String& text)
{
    return write(target,
                 [&text](juce::OutputStream& out)
                 {
                     return out.writeText(text, false, false, nullptr) ? juce::Result::ok()
                                                                       : juce::Result::fail("Couldn't write the text.");
                 });
}

juce::Result AtomicFileWriter::writeBinary(const juce::File& target, const juce::MemoryBlock& data)
{
    return write(target,
                 [&data](juce::OutputStream& out)
                 {
                     if (data.isEmpty())
                         return juce::Result::ok(); // an empty file; OutputStream::write rejects a null pointer
                     return out.write(data.getData(), data.getSize()) ? juce::Result::ok()
                                                                      : juce::Result::fail("Couldn't write the data.");
                 });
}

} // namespace gedit::io
