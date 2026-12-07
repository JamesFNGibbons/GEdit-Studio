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

#include "UI/Widgets/ToggleTextButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <utility>

namespace gedit::model
{
class Edit;
}

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

/** The box above the track headers, beside the overview strip: names the strip, shows how much of the
    mix has played and how much is left (from the playhead to the end of the last clip) on a row under
    the name (beside it when the box is too short), and switches
    the strip between showing the whole mix and following the arrangement's zoom. The times are polled
    from the engine a few times a second. Owned by the main component; the edit and engine must outlive
    it. Message thread only. */
class OverviewHeader : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    OverviewHeader(const model::Edit& edit, const engine::AudioEngine& engine);
    ~OverviewHeader() override;

    /** "1:05.3" played and "-2:41.0" left, for a playhead at `positionSeconds` in a mix
        `lengthSeconds` long. Both are empty when the mix is empty. Any thread. */
    static std::pair<juce::String, juce::String> formatTimes(double positionSeconds, double lengthSeconds);

    juce::String getTooltip() override;

    /** Show which mode is on; doesn't call onModeChosen. */
    void setFollowsView(bool follow);
    /** The user picked a mode: true = follow the arrangement, false = whole mix. */
    std::function<void(bool follow)> onModeChosen;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::Rectangle<int> titleRow() const;

    const model::Edit& edit;
    const engine::AudioEngine& engine;
    ToggleTextButton wholeButton, followButton;
    juce::String elapsedText, remainingText;
    juce::Rectangle<int> timesArea; // their own row under "Mix", or the title row when space is short
    bool timesOnOwnRow = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OverviewHeader)
};

} // namespace gedit::ui
