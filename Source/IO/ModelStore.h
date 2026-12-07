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

#include <juce_core/juce_core.h>

namespace gedit::io
{

/** The folder of neural-network model files (.onnx) that the ai layer runs, and the way to read them
    into memory for ai::InferenceSession.

    Location: the folder defaults to "GEdit Studio Models" next to the app's settings file
    (~/Library/Application Support on macOS); tests pass their own. Models are addressed by file
    name only ("scnet-xl-ihf.onnx"), never by a path, so nothing outside the folder can be read or
    written through a store.

    A model can come with siblings that belong to it and go with it when it is removed: "<name>.part"
    (a download in progress, see Downloader), "<name>.data" (ONNX external weights) and
    "<stem>.json" (a spec file). Downloading lives in Downloader and engine::ModelInstallJob. Writes
    go through AtomicFileWriter. Holds no state beyond the folder, so every method
    may be called from any thread except the audio thread. */
class ModelStore
{
public:
    /** `folder` defaults to getDefaultFolder(). It is created on the first write. */
    explicit ModelStore(const juce::File& folder = getDefaultFolder());

    /** "GEdit Studio Models" next to the app's settings file. Any thread. */
    static juce::File getDefaultFolder();

    /** The folder this store reads and writes. Any thread. */
    const juce::File& getFolder() const noexcept { return folder; }

    /** True if `fileName` is a plain file name (no folders, not "." or ".."). Any thread. */
    static bool isValidFileName(const juce::String& fileName);

    /** The file a model called `fileName` is stored in (it may not exist), or an empty File if the
        name isn't valid. Any thread except the audio thread. */
    juce::File getFile(const juce::String& fileName) const;

    /** True if a model called `fileName` is in the folder. Any thread except the audio thread. */
    bool contains(const juce::String& fileName) const;

    /** Reads the whole model `fileName` into `data`. Fails (and empties `data`) if the name isn't
        valid or the file is missing, empty or unreadable. Any thread except the audio thread. */
    juce::Result read(const juce::String& fileName, juce::MemoryBlock& data) const;

    /** Saves `data` as the model `fileName`, atomically, replacing any model of that name. Any thread
        except the audio thread. */
    juce::Result write(const juce::String& fileName, const juce::MemoryBlock& data) const;

    /** The partial download of `fileName` ("<fileName>.part"), or an empty File for an invalid name.
        Any thread except the audio thread. */
    juce::File getPartFile(const juce::String& fileName) const;

    /** True if a download of `fileName` was started but hasn't finished (its .part exists). Any thread
        except the audio thread. */
    bool hasPartialDownload(const juce::String& fileName) const;

    /** Deletes model `fileName` and its siblings (.part, .data and .json). Succeeds if none of them
        exist. Any thread except the audio thread. */
    juce::Result remove(const juce::String& fileName) const;

    /** Bytes used by model `fileName` and its siblings (0 if none exist or the name is invalid). Any
        thread except the audio thread. */
    juce::int64 getSizeOnDisk(const juce::String& fileName) const;

    /** Bytes used by every file in the folder. Any thread except the audio thread. */
    juce::int64 getTotalSize() const;

    /** Bytes free on the disk the folder is on (or would be on, before it exists); 0 if unknown. Any
        thread except the audio thread. */
    juce::int64 getFreeSpace() const;

    /** The models in the folder, by file name, sorted: every file that isn't another model's sibling,
        plus models with only a partial download. Hidden files are skipped. Any thread except the audio
        thread. */
    juce::StringArray getModelFileNames() const;

    /** The files that belong to model `fileName`: the model itself, then its siblings (they may not
        exist). Empty for an invalid name. Any thread. */
    juce::Array<juce::File> getFilesFor(const juce::String& fileName) const;

    /** Reads any model file into memory (e.g. one the user picked). Any thread except the audio
        thread. */
    static juce::Result readFile(const juce::File& file, juce::MemoryBlock& data);

private:
    juce::File folder;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModelStore)
};

} // namespace gedit::io
