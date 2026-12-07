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

#include <functional>

namespace gedit::io
{

/** Writes files so that a crash, a full disk or a failing writer never leaves a half-written file.

    Every write goes into a temporary file next to the target (same folder, so the final rename
    can't cross volumes), is flushed and checked, and only then replaces the target in one rename.
    If anything fails, the existing target is left untouched and the temporary file is deleted.

    The target's parent folder is created if it doesn't exist yet (and is left in place if the
    write then fails).

    All file writes in the app go through this class (docs/CODING_STANDARDS.md §7). Static only.
    Any thread except the audio thread; two writes to the same target at once aren't supported. */
class AtomicFileWriter
{
public:
    /** Produces the file's contents. Returns ok, or a failure (which aborts the write and is passed
        back to the caller). Stream errors are also caught after it returns. */
    using Writer = std::function<juce::Result(juce::OutputStream&)>;

    /** Writes whatever `writer` puts into the stream to `target`, atomically. */
    static juce::Result write(const juce::File& target, const Writer& writer);

    /** Writes `text` to `target` as UTF-8 (no byte-order mark), atomically. */
    static juce::Result writeText(const juce::File& target, const juce::String& text);

    /** Writes `data` to `target`, atomically. */
    static juce::Result writeBinary(const juce::File& target, const juce::MemoryBlock& data);

private:
    AtomicFileWriter() = delete;
};

} // namespace gedit::io
