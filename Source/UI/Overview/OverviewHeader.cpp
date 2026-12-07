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

#include "UI/Overview/OverviewHeader.h"

#include "Core/TimeFormat.h"
#include "Engine/AudioEngine.h"
#include "Model/Edit.h"
#include "UI/Theme.h"

#include <cmath>

namespace gedit::ui
{

OverviewHeader::OverviewHeader(const model::Edit& e, const engine::AudioEngine& audioEngine)
    : edit(e),
      engine(audioEngine),
      wholeButton("Whole", theme::accent),
      followButton("Follow", theme::accent)
{
    wholeButton.setTooltip("Show the whole mix in the overview, with a box for the part the arrangement shows");
    followButton.setTooltip("Show the same bars as the arrangement in the overview, at the same zoom");
    wholeButton.onClick = [this]
    {
        if (onModeChosen)
            onModeChosen(false);
    };
    followButton.onClick = [this]
    {
        if (onModeChosen)
            onModeChosen(true);
    };
    addAndMakeVisible(wholeButton);
    addAndMakeVisible(followButton);

    timerCallback();
    startTimerHz(theme::overviewTimeRefreshHz);
}

OverviewHeader::~OverviewHeader() { stopTimer(); }

std::pair<juce::String, juce::String> OverviewHeader::formatTimes(double positionSeconds, double lengthSeconds)
{
    if (lengthSeconds <= 0.0)
        return {};

    using core::timeformat::Precision;
    const auto played = juce::jlimit(0.0, lengthSeconds, positionSeconds);
    return {core::timeformat::formatMinSec(played, Precision::tenths),
            "-" + core::timeformat::formatMinSec(lengthSeconds - played, Precision::tenths)};
}

void OverviewHeader::timerCallback()
{
    const auto spb = edit.secondsPerBeat();
    auto [elapsed, remaining] = formatTimes(engine.getPositionBeats() * spb, edit.getLengthBeats() * spb);
    if (elapsed != elapsedText || remaining != remainingText)
    {
        elapsedText = std::move(elapsed);
        remainingText = std::move(remaining);
        repaint(titleRow());
    }
}

juce::Rectangle<int> OverviewHeader::titleRow() const
{
    return getLocalBounds().reduced(theme::overviewHeaderPadding).removeFromTop(theme::overviewHeaderRow);
}

juce::String OverviewHeader::getTooltip()
{
    if (titleRow().contains(getMouseXYRelative()) && elapsedText.isNotEmpty())
        return "Time played and time left in the whole mix, from the playhead to the end of the last clip";
    return {};
}

void OverviewHeader::setFollowsView(bool follow)
{
    wholeButton.setToggleState(!follow, juce::dontSendNotification);
    followButton.setToggleState(follow, juce::dontSendNotification);
}

void OverviewHeader::paint(juce::Graphics& g)
{
    g.fillAll(theme::panel);
    g.setColour(theme::text);
    g.setFont(theme::font(12.0f, true));
    auto row = titleRow();
    g.drawText("Mix", row, juce::Justification::centredLeft, true);

    if (elapsedText.isEmpty())
        return;

    // Right-aligned: played, then what's left, dimmer, so the two read as a pair.
    const auto font = theme::monoFont(theme::overviewTimeFontHeight);
    const auto widthOf = [&font](const juce::String& text)
    { return juce::roundToInt(std::ceil(juce::GlyphArrangement::getStringWidth(font, text))) + 1; };
    g.setFont(font);
    g.setColour(theme::textDim);
    g.drawText(remainingText, row.removeFromRight(widthOf(remainingText)), juce::Justification::centredRight, false);
    row.removeFromRight(theme::overviewHeaderPadding * 2);
    g.setColour(theme::text);
    g.drawText(elapsedText, row.removeFromRight(widthOf(elapsedText)), juce::Justification::centredRight, false);
}

void OverviewHeader::resized()
{
    auto r = getLocalBounds().reduced(theme::overviewHeaderPadding);
    r.removeFromTop(theme::overviewHeaderRow + theme::overviewHeaderPadding);
    auto row = r.removeFromTop(theme::overviewHeaderRow);
    const auto half = (row.getWidth() - theme::overviewHeaderPadding) / 2;
    wholeButton.setBounds(row.removeFromLeft(half));
    row.removeFromLeft(theme::overviewHeaderPadding);
    followButton.setBounds(row);
}

} // namespace gedit::ui
