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

#include <juce_audio_utils/juce_audio_utils.h>

namespace gedit::ui
{

/** One waveform overview of the source file, shared by every view that draws it
    (arrangement clips, clip detail view). Listen to it to repaint when loading progresses. */
class SourceThumbnail : public juce::ChangeBroadcaster, private juce::ChangeListener
{
public:
    explicit SourceThumbnail(juce::AudioFormatManager& formats) : thumbnail(256, formats, cache)
    {
        thumbnail.addChangeListener(this);
    }

    ~SourceThumbnail() override { thumbnail.removeChangeListener(this); }

    void setSource(const juce::File& file)
    {
        thumbnail.setSource(file.existsAsFile() ? new juce::FileInputSource(file) : nullptr);
        sendChangeMessage();
    }

    juce::AudioThumbnail& get() noexcept { return thumbnail; }
    bool isEmpty() const { return thumbnail.getNumChannels() == 0; }

    /** Draw the source between two times (channels stacked top to bottom). */
    void drawRange(juce::Graphics& g, juce::Rectangle<int> area, double startSeconds, double endSeconds,
                   float verticalZoom = 1.0f)
    {
        if (!isEmpty() && endSeconds > startSeconds && !area.isEmpty())
            thumbnail.drawChannels(g, area, startSeconds, endSeconds, verticalZoom);
    }

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { sendChangeMessage(); }

    juce::AudioThumbnailCache cache{4};
    juce::AudioThumbnail thumbnail;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SourceThumbnail)
};

} // namespace gedit::ui
