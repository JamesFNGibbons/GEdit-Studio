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

#include "UI/Devices/DeviceBrowser.h"

#include "UI/Theme.h"

namespace gedit::ui
{

namespace
{
constexpr const char* devicePrefix = "gedit-device:";
} // namespace

DeviceBrowser::DeviceBrowser(const dsp::EffectRegistry& registry)
{
    // Every registered effect except test fixtures, sorted by category and name.
    for (auto& descriptor : registry.getDescriptors())
        if (descriptor.category != "Test")
            devices.push_back(descriptor);
}

std::optional<juce::String> DeviceBrowser::typeIdFromDrag(const juce::var& description)
{
    const auto text = description.toString();
    if (!text.startsWith(devicePrefix))
        return std::nullopt;
    return text.substringStart(static_cast<int>(juce::String(devicePrefix).length()));
}

void DeviceBrowser::setCollapsed(bool shouldCollapse)
{
    if (collapsed == shouldCollapse)
        return;
    collapsed = shouldCollapse;
    repaint();
    if (onCollapseToggled)
        onCollapseToggled();
}

juce::Rectangle<int> DeviceBrowser::getHeaderArea() const
{
    return getLocalBounds().removeFromTop(theme::deviceViewHeaderHeight);
}

int DeviceBrowser::rowAt(juce::Point<int> position) const noexcept
{
    if (collapsed || position.y < theme::deviceViewHeaderHeight)
        return -1;
    const auto row = (position.y - theme::deviceViewHeaderHeight) / theme::deviceBrowserRowHeight;
    return juce::isPositiveAndBelow(row, static_cast<int>(devices.size())) ? row : -1;
}

void DeviceBrowser::paint(juce::Graphics& g)
{
    g.fillAll(theme::panel);
    auto header = getHeaderArea();
    g.setColour(theme::panelRaised);
    g.fillRect(header);

    // The collapse arrow sits at the header's right end (the whole strip when collapsed).
    g.setColour(theme::textDim);
    g.setFont(theme::font(theme::deviceTitleFontHeight, true));
    const auto arrow = juce::String::fromUTF8(collapsed ? "\xe2\x80\xba" : "\xe2\x80\xb9"); // single guillemets
    g.drawText(arrow, header.removeFromRight(theme::deviceBrowserCollapsedWidth), juce::Justification::centred, false);
    if (collapsed)
        return;

    g.setFont(theme::font(theme::deviceLabelFontHeight, true).withExtraKerningFactor(0.08f));
    g.drawText("AUDIO EFFECTS", header.withTrimmedLeft(8), juce::Justification::centredLeft, false);

    g.setFont(theme::font(theme::deviceTitleFontHeight));
    for (size_t i = 0; i < devices.size(); ++i)
    {
        const auto row =
            juce::Rectangle<int>(0, theme::deviceViewHeaderHeight + static_cast<int>(i) * theme::deviceBrowserRowHeight,
                                 getWidth(), theme::deviceBrowserRowHeight);
        if (static_cast<int>(i) == hoverRow)
        {
            g.setColour(theme::controlHover);
            g.fillRect(row);
        }
        g.setColour(theme::accent);
        g.fillEllipse(static_cast<float>(row.getX()) + 10.0f, static_cast<float>(row.getCentreY()) - 2.5f, 5.0f, 5.0f);
        g.setColour(theme::text);
        g.drawText(devices[i].name, row.withTrimmedLeft(22), juce::Justification::centredLeft, true);
    }
}

void DeviceBrowser::mouseMove(const juce::MouseEvent& e)
{
    if (const auto row = rowAt(e.getPosition()); row != hoverRow)
    {
        hoverRow = row;
        repaint();
    }
}

void DeviceBrowser::mouseExit(const juce::MouseEvent&)
{
    hoverRow = -1;
    repaint();
}

void DeviceBrowser::mouseDown(const juce::MouseEvent& e)
{
    dragStarted = false;
    pressedRow = rowAt(e.getPosition());
    const auto header = getHeaderArea();
    if (collapsed ||
        (header.contains(e.getPosition()) && e.x >= header.getRight() - theme::deviceBrowserCollapsedWidth))
        setCollapsed(!collapsed);
}

void DeviceBrowser::mouseDrag(const juce::MouseEvent& e)
{
    if (dragStarted || pressedRow < 0 || e.getDistanceFromDragStart() < 4)
        return;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
    {
        dragStarted = true;
        container->startDragging(dragDescriptionFor(devices[static_cast<size_t>(pressedRow)].id), this);
    }
}

void DeviceBrowser::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (const auto row = rowAt(e.getPosition()); row >= 0 && onAddRequested)
        onAddRequested(devices[static_cast<size_t>(row)].id);
}

juce::String DeviceBrowser::getTooltip()
{
    if (collapsed)
        return "Show the device browser.";
    const auto position = getMouseXYRelative();
    if (getHeaderArea().contains(position))
        return "Audio effects. Collapse the browser with the arrow.";
    if (const auto row = rowAt(position); row >= 0)
        return devices[static_cast<size_t>(row)].name + " (" + devices[static_cast<size_t>(row)].category +
               "): drag onto the device view, a track header or a track to add it; double-click to add it to the "
               "chain shown.";
    return {};
}

} // namespace gedit::ui
