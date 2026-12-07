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

#include "SourceThumbnails.h"

namespace gedit::ui
{

SourceThumbnails::SourceThumbnails(juce::AudioFormatManager& f) : formats(f) {}

SourceThumbnails::~SourceThumbnails()
{
    for (auto& [path, thumb] : thumbnails)
        thumb->removeChangeListener(this);
}

juce::AudioThumbnail* SourceThumbnails::get(const juce::File& file)
{
    if (file == juce::File())
        return nullptr;

    const auto key = file.getFullPathName();
    if (const auto it = thumbnails.find(key); it != thumbnails.end())
        return it->second.get();

    if (!file.existsAsFile())
        return nullptr;

    auto thumb = std::make_unique<juce::AudioThumbnail>(256, formats, cache);
    thumb->addChangeListener(this);
    thumb->setSource(new juce::FileInputSource(file));
    return (thumbnails[key] = std::move(thumb)).get();
}

void SourceThumbnails::drawRange(juce::Graphics& g, const juce::File& file, juce::Rectangle<int> area,
                                 double startSeconds, double endSeconds, float verticalZoom)
{
    if (endSeconds <= startSeconds || area.isEmpty())
        return;
    if (auto* thumb = get(file); thumb != nullptr && thumb->getNumChannels() > 0)
        thumb->drawChannels(g, area, startSeconds, endSeconds, verticalZoom);
}

bool SourceThumbnails::isLoaded(const juce::File& file)
{
    const auto* thumb = get(file);
    return thumb != nullptr && thumb->getNumChannels() > 0;
}

void SourceThumbnails::retainOnly(const juce::Array<juce::File>& files)
{
    for (auto it = thumbnails.begin(); it != thumbnails.end();)
    {
        if (files.contains(juce::File(it->first)))
        {
            ++it;
            continue;
        }
        it->second->removeChangeListener(this);
        it = thumbnails.erase(it);
    }
}

} // namespace gedit::ui
