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

#include "ColourSwatch.h"

#include "Model/Edit.h"
#include "UI/Theme.h"

namespace gedit::ui
{

namespace
{
/** One-line popup grid of the clip palette. Dismisses its CallOutBox when a colour is picked. */
class ColourGrid : public juce::Component
{
public:
    static constexpr int columns = 4, rows = 2, cell = 18, gap = 3;

    ColourGrid(juce::Colour current, std::function<void(juce::Colour)> chosen)
        : currentColour(current),
          onChosen(std::move(chosen))
    {
        setSize(columns * cell + (columns + 1) * gap, rows * cell + (rows + 1) * gap);
    }

    void paint(juce::Graphics& g) override
    {
        for (int i = 0; i < columns * rows; ++i)
        {
            const auto r = cellBounds(i).toFloat();
            const auto c = model::clipColourForIndex(i);
            g.setColour(c);
            g.fillRoundedRectangle(r, theme::cornerRadius);

            if (c == currentColour || i == hovered)
            {
                g.setColour(c == currentColour ? theme::text : theme::text.withAlpha(0.5f));
                g.drawRoundedRectangle(r.reduced(0.5f), theme::cornerRadius, 1.5f);
            }
        }
    }

    void mouseMove(const juce::MouseEvent& e) override { setHovered(indexAt(e.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override { setHovered(-1); }

    void mouseUp(const juce::MouseEvent& e) override
    {
        const auto i = indexAt(e.getPosition());
        if (i < 0)
            return;

        if (onChosen)
            onChosen(model::clipColourForIndex(i));
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    }

private:
    juce::Rectangle<int> cellBounds(int i) const
    {
        const auto col = i % columns, row = i / columns;
        return {gap + col * (cell + gap), gap + row * (cell + gap), cell, cell};
    }

    int indexAt(juce::Point<int> p) const
    {
        for (int i = 0; i < columns * rows; ++i)
            if (cellBounds(i).contains(p))
                return i;
        return -1;
    }

    void setHovered(int i)
    {
        if (i != hovered)
        {
            hovered = i;
            repaint();
        }
    }

    juce::Colour currentColour;
    std::function<void(juce::Colour)> onChosen;
    int hovered = -1;
};
} // namespace

ColourSwatch::ColourSwatch()
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTooltip("Colour");
}

void ColourSwatch::setSwatchColour(juce::Colour c)
{
    if (c != colour)
    {
        colour = c;
        repaint();
    }
}

void ColourSwatch::paint(juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(colour);
    g.fillRoundedRectangle(r, theme::cornerRadius);
    g.setColour(isMouseOver() ? theme::text : theme::outline);
    g.drawRoundedRectangle(r, theme::cornerRadius, 1.0f);
}

void ColourSwatch::mouseUp(const juce::MouseEvent& e)
{
    if (!e.mouseWasClicked())
        return;

    auto grid = std::make_unique<ColourGrid>(colour,
                                             [safe = juce::Component::SafePointer<ColourSwatch>(this)](juce::Colour c)
                                             {
                                                 if (safe != nullptr && safe->onColourChosen)
                                                     safe->onColourChosen(c);
                                             });
    juce::CallOutBox::launchAsynchronously(std::move(grid), getScreenBounds(), nullptr);
}

} // namespace gedit::ui
