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

    Deliberately minimal: downloading, verifying and listing models is the model manager's job
    (issue #36). Writes go through AtomicFileWriter. Holds no state beyond the folder, so every method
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

    /** Reads any model file into memory (e.g. one the user picked). Any thread except the audio
        thread. */
    static juce::Result readFile(const juce::File& file, juce::MemoryBlock& data);

private:
    juce::File folder;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModelStore)
};

} // namespace gedit::io
