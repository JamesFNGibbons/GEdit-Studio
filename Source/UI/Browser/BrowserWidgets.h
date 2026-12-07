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

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit::ui
{
class SourceThumbnails;
}

namespace gedit::ui::browser
{

/** Header toggle that turns file preview on/off, drawn as a pair of headphones. */
class PreviewButton : public juce::Button
{
public:
    PreviewButton();
    void paintButton(juce::Graphics&, bool isHighlighted, bool isDown) override;
};

/** Thin waveform strip at the bottom of the browser showing the selected file, drawn from the app's
    shared SourceThumbnails (so previewed files land in the peak cache too). Message thread. */
class PreviewStrip : public juce::Component, private juce::ChangeListener
{
public:
    explicit PreviewStrip(SourceThumbnails&);
    ~PreviewStrip() override;

    /** Show a file's waveform; pass a default File (or a non-audio one) to clear. */
    void setFile(const juce::File&);

    void paint(juce::Graphics&) override;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }

    SourceThumbnails& thumbnails;
    juce::File file;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PreviewStrip)
};

} // namespace gedit::ui::browser
