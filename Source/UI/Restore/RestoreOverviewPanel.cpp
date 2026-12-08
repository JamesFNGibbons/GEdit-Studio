/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
 * Modified: 2026-12-08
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

#include "UI/Restore/RestoreOverviewPanel.h"

#include "UI/Theme.h"

#include <initializer_list>

namespace gedit::ui
{

namespace
{
constexpr int titleHeight = 34, subtitleHeight = 20, gap = 14, buttonWidth = 120, statusHeight = 18;
constexpr int scoreWidth = 120, stateWidth = 130;
} // namespace

RestoreOverviewPanel::RestoreOverviewPanel()
{
    analyseAllButton.setTooltip("Analyse every track's audio that hasn't been analysed yet.");
    analyseAllButton.onClick = [this]
    {
        if (onAnalyseAll && !busy)
            onAnalyseAll();
    };
    restoreAllButton.setColour(juce::TextButton::buttonColourId, theme::accent);
    restoreAllButton.setColour(juce::TextButton::textColourOffId, theme::textOnAccent);
    restoreAllButton.setTooltip("Restore every track in Auto mode (each from its own analysis), one after another. "
                                "Each becomes one undo step, and each can be switched back to its original.");
    restoreAllButton.onClick = [this]
    {
        if (onRestoreAll && !busy)
            onRestoreAll();
    };
    cancelButton.setTooltip("Stop the batch. Tracks already restored stay restored.");
    cancelButton.onClick = [this]
    {
        if (onCancel)
            onCancel();
    };
    for (auto* b : {&analyseAllButton, &restoreAllButton, &cancelButton})
    {
        b->setWantsKeyboardFocus(false);
        addChildComponent(b);
    }
    updateControls();
}

void RestoreOverviewPanel::setRows(std::vector<Row> newRows)
{
    if (newRows == rows)
        return;
    rows = std::move(newRows);
    updateControls();
    repaint();
}

void RestoreOverviewPanel::setBusy(bool nowBusy, const juce::String& newStatus)
{
    busy = nowBusy;
    status = newStatus;
    updateControls();
    repaint();
}

void RestoreOverviewPanel::updateControls()
{
    const bool any = !rows.empty();
    analyseAllButton.setVisible(any && !busy);
    restoreAllButton.setVisible(any && !busy);
    cancelButton.setVisible(any && busy);
}

void RestoreOverviewPanel::resized()
{
    const auto width = juce::jmin(theme::restoreOverviewWidth, getWidth() - 40);
    auto column = getLocalBounds().withSizeKeepingCentre(width, getHeight()).withTrimmedTop(28).withTrimmedBottom(20);
    titleArea = column.removeFromTop(titleHeight);
    subtitleArea = column.removeFromTop(subtitleHeight);
    column.removeFromTop(gap);
    auto buttons = column.removeFromTop(theme::stemsRowHeight);
    restoreAllButton.setBounds(buttons.removeFromRight(buttonWidth));
    buttons.removeFromRight(8);
    analyseAllButton.setBounds(buttons.removeFromRight(buttonWidth));
    cancelButton.setBounds(restoreAllButton.getBounds());
    statusArea = buttons;
    column.removeFromTop(gap);
    listArea = column;
}

int RestoreOverviewPanel::rowAt(juce::Point<int> p) const
{
    if (!listArea.contains(p))
        return -1;
    const auto index = (p.y - listArea.getY()) / theme::restoreOverviewRowHeight;
    return index < static_cast<int>(rows.size()) ? index : -1;
}

void RestoreOverviewPanel::mouseUp(const juce::MouseEvent& e)
{
    if (const auto index = rowAt(e.getPosition()); index >= 0 && onOpenTrack && e.mouseWasClicked())
        onOpenTrack(rows[static_cast<size_t>(index)].trackId);
}

void RestoreOverviewPanel::mouseMove(const juce::MouseEvent& e)
{
    if (const auto index = rowAt(e.getPosition()); index != hoverRow)
    {
        hoverRow = index;
        repaint(listArea);
    }
}

void RestoreOverviewPanel::mouseExit(const juce::MouseEvent&)
{
    hoverRow = -1;
    repaint(listArea);
}

juce::String RestoreOverviewPanel::getTooltip()
{
    if (const auto index = rowAt(getMouseXYRelative()); index >= 0)
        return "Open " + rows[static_cast<size_t>(index)].name + " in the Restore view under the arrangement.";
    return {};
}

void RestoreOverviewPanel::paint(juce::Graphics& g)
{
    g.fillAll(theme::stemsBackground);

    g.setColour(theme::text);
    g.setFont(theme::font(theme::restoreOverviewTitleHeight, true));
    g.drawText("Restore", titleArea, juce::Justification::bottomLeft, true);
    g.setColour(theme::textDim);
    g.setFont(theme::font(theme::stemsTextHeight));
    g.drawText("Every track at a glance. Click one to work on it in the Restore view under the arrangement.",
               subtitleArea, juce::Justification::centredLeft, true);

    if (status.isNotEmpty())
    {
        g.setFont(theme::font(theme::stemsHintHeight));
        g.drawText(status, statusArea, juce::Justification::centredLeft, true);
    }

    if (rows.empty())
    {
        g.setFont(theme::font(theme::stemsTextHeight));
        g.drawText("Add audio in Studio to restore it here.", listArea.withHeight(40), juce::Justification::centred,
                   true);
        return;
    }

    auto list = listArea;
    for (size_t i = 0; i < rows.size() && list.getHeight() >= theme::restoreOverviewRowHeight; ++i)
    {
        const auto& row = rows[i];
        auto area = list.removeFromTop(theme::restoreOverviewRowHeight).withTrimmedBottom(4);
        const auto card = area.toFloat();
        g.setColour(static_cast<int>(i) == hoverRow ? theme::panelRaised : theme::restoreCard);
        g.fillRoundedRectangle(card, theme::cornerRadius * 2.0f);
        g.setColour(theme::restoreCardOutline);
        g.drawRoundedRectangle(card.reduced(0.5f), theme::cornerRadius * 2.0f, 1.0f);

        area.reduce(10, 4);
        g.setColour(row.colour);
        g.fillRoundedRectangle(area.removeFromLeft(4).toFloat(), 2.0f);
        area.removeFromLeft(10);

        // Right: the version played, then the score.
        const auto state = area.removeFromRight(stateWidth);
        g.setFont(theme::font(theme::restoreTextHeight));
        g.setColour(row.usingRestored ? theme::restoreScoreGood : theme::textDim);
        g.drawText(row.usingRestored ? "Using Restored"
                   : row.hasRestored ? "Using Original"
                                     : "Original",
                   state, juce::Justification::centredRight, true);

        auto score = area.removeFromRight(scoreWidth);
        if (row.analysing)
        {
            g.setColour(theme::textDim);
            g.drawText("Analysing...", score, juce::Justification::centredLeft, true);
        }
        else if (row.score)
        {
            const auto value = juce::jlimit(0.0f, 100.0f, *row.score);
            const auto colour = value >= 70.0f   ? theme::restoreScoreGood
                                : value >= 50.0f ? theme::restoreScoreFair
                                                 : theme::restoreScorePoor;
            const auto dot = score.removeFromLeft(14).toFloat().withSizeKeepingCentre(8.0f, 8.0f);
            g.setColour(colour);
            g.fillEllipse(dot);
            g.setColour(theme::text);
            g.setFont(theme::font(theme::restoreTextHeight, true));
            g.drawText(juce::String(juce::roundToInt(value)) + " / 100", score, juce::Justification::centredLeft, true);
        }
        else
        {
            g.setColour(theme::textDim);
            g.drawText("Not analysed", score, juce::Justification::centredLeft, true);
        }

        g.setColour(theme::text);
        g.setFont(theme::font(theme::restoreTextHeight + 1.0f, true));
        g.drawText(row.name, area.removeFromTop(area.getHeight() / 2), juce::Justification::bottomLeft, true);
        g.setColour(theme::textDim);
        g.setFont(theme::font(theme::restoreSmallHeight + 0.5f));
        const auto detail = row.sourceGuess.isNotEmpty()
                                ? row.fileName + juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + row.sourceGuess
                                : row.fileName;
        g.drawText(detail, area, juce::Justification::topLeft, true);
    }
}

} // namespace gedit::ui
