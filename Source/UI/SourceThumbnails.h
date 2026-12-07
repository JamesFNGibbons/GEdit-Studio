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

#include <map>
#include <memory>

namespace gedit::ui
{

/** Waveform overviews of every audio file the edit uses, one per file, shared by every view that
    draws them (arrangement clips, clip detail view). A file's overview is built in the background
    the first time it is drawn. Listen to it to repaint as loading progresses. Message thread. */
class SourceThumbnails : public juce::ChangeBroadcaster, private juce::ChangeListener
{
public:
    explicit SourceThumbnails(juce::AudioFormatManager& formats);
    ~SourceThumbnails() override;

    /** Draw `file` between two times (channels stacked top to bottom); starts loading it if needed. */
    void drawRange(juce::Graphics&, const juce::File& file, juce::Rectangle<int> area, double startSeconds,
                   double endSeconds, float verticalZoom = 1.0f);

    /** True once some of the file's overview is available to draw. */
    bool isLoaded(const juce::File& file);

    /** Forget the overviews of files that aren't in `files` (e.g. after a track was deleted). */
    void retainOnly(const juce::Array<juce::File>& files);

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { sendChangeMessage(); }
    juce::AudioThumbnail* get(const juce::File& file);

    juce::AudioFormatManager& formats;
    juce::AudioThumbnailCache cache{16};
    std::map<juce::String, std::unique_ptr<juce::AudioThumbnail>> thumbnails; // by full path

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SourceThumbnails)
};

} // namespace gedit::ui
