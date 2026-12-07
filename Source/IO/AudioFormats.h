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

#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>

namespace gedit::io
{

/** The one place the app's audio formats are set up.

    Owns a juce::AudioFormatManager with JUCE's basic formats registered: WAV, AIFF, FLAC,
    Ogg Vorbis and MP3 (read only), plus whatever the platform adds (Core Audio formats on macOS).
    Everything in io that reads or writes audio goes through it, and the engine and UI get their
    format manager from here rather than registering formats themselves.

    Owned by the app (not a singleton) and must outlive everything that uses it. Formats are only
    registered in the constructor, so after construction the object is never modified and its
    methods may be called from any thread (message or background; not the audio thread, as
    creating readers allocates and does file I/O). */
class AudioFormats
{
public:
    /** Registers the basic formats. Message thread. */
    AudioFormats();

    /** The underlying manager, for JUCE APIs that need one (thumbnails, transport sources).
        Don't register more formats on it. Any thread. */
    juce::AudioFormatManager& getManager() noexcept { return manager; }

    /** A wildcard such as "*.wav;*.aif;*.flac;..." matching every readable extension, for file
        choosers and browsers. Any thread. */
    juce::String getReadWildcard() const;

    /** True if `file` is an existing file whose extension belongs to a readable format. Only the
        name is checked (cheap enough for file lists); the file isn't opened, so decoding can still
        fail. Any thread. */
    bool isReadable(const juce::File& file) const;

    /** The format for a file extension (with or without the dot, case ignored), or nullptr.
        Any thread. */
    juce::AudioFormat* findFormatForExtension(const juce::String& extension) const;

    /** Opens `file` for reading, or returns nullptr if it can't be opened or no format
        understands it. Any thread. */
    std::unique_ptr<juce::AudioFormatReader> createReaderFor(const juce::File& file);

private:
    juce::AudioFormatManager manager;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioFormats)
};

} // namespace gedit::io
