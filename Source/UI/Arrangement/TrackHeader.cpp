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

#include "TrackHeader.h"

#include "UI/Theme.h"

namespace gedit::ui
{

TrackHeader::TrackHeader(model::Edit& e) : edit(e) { setOpaque(true); }

void TrackHeader::paint(juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.fillAll(theme::panelRaised);

    // 1 px separator against the lane on the left.
    g.setColour(theme::outline);
    g.fillRect(r.removeFromLeft(1));
    g.fillRect(r.removeFromBottom(1));

    // Title bar in the track colour, like Ableton's track header.
    const auto& clips = edit.getClips();
    const auto trackColour = clips.empty() ? theme::control : clips.front().colour;
    auto title = r.removeFromTop(theme::clipTitleHeight + 3);
    g.setColour(trackColour);
    g.fillRect(title);

    const auto name = edit.hasSource() ? edit.getSourceFile().getFileNameWithoutExtension() : juce::String("1 Audio");
    g.setColour(edit.hasSource() ? theme::textOnAccent : theme::text);
    g.setFont(theme::font(12.0f, true));
    g.drawText(name, title.reduced(6, 0), juce::Justification::centredLeft, true);

    r.reduce(6, 4);
    g.setFont(theme::font(11.5f));
    g.setColour(theme::textDim);

    if (!edit.hasSource())
    {
        g.drawText("No audio", r.removeFromTop(16), juce::Justification::centredLeft, true);
        return;
    }

    const auto n = static_cast<int>(clips.size());
    g.drawText(juce::String(n) + (n == 1 ? " clip" : " clips"), r.removeFromTop(16), juce::Justification::centredLeft,
               true);

    const auto bpm = edit.getBeatGrid().getBpm();
    g.drawText(juce::String(bpm, 2) + " BPM", r.removeFromTop(16), juce::Justification::centredLeft, true);

    const auto secs = edit.getLengthBeats() * edit.secondsPerBeat();
    const auto total = static_cast<int>(std::lround(secs));
    g.drawText("Length " + juce::String(total / 60) + ":" + juce::String(total % 60).paddedLeft('0', 2),
               r.removeFromTop(16), juce::Justification::centredLeft, true);
}

} // namespace gedit::ui
