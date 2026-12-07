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

#include "IO/AudioFormats.h"

namespace gedit::io
{

AudioFormats::AudioFormats() { manager.registerBasicFormats(); }

juce::String AudioFormats::getReadWildcard() const { return manager.getWildcardForAllFormats(); }

bool AudioFormats::isReadable(const juce::File& file) const
{
    return file.existsAsFile() && findFormatForExtension(file.getFileExtension()) != nullptr;
}

juce::AudioFormat* AudioFormats::findFormatForExtension(const juce::String& extension) const
{
    return extension.isEmpty() ? nullptr : manager.findFormatForFileExtension(extension);
}

std::unique_ptr<juce::AudioFormatReader> AudioFormats::createReaderFor(const juce::File& file)
{
    return std::unique_ptr<juce::AudioFormatReader>(manager.createReaderFor(file));
}

} // namespace gedit::io
