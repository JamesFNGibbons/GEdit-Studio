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

#pragma once

#include "DSP/Framework/EffectRegistry.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <vector>

namespace gedit::ui
{

/** The device browser on the left of the device view: the registered audio effects (EQ, Compressor,
    Multiband, Width, Saturation, Limiter, Gain...). Drag one onto the device view, a track header or
    a track lane to add it there; double-click to add it to the chain on show. Collapses to a thin strip.
    Message thread. */
class DeviceBrowser : public juce::Component, public juce::TooltipClient
{
public:
    explicit DeviceBrowser(const dsp::EffectRegistry& registry = dsp::EffectRegistry::instance());

    /** The drag description for a device type, and back (nullopt for other drags). */
    static juce::String dragDescriptionFor(const juce::String& typeId) { return "gedit-device:" + typeId; }
    static std::optional<juce::String> typeIdFromDrag(const juce::var& description);

    /** Double-click on a device: add it to the chain being shown. */
    std::function<void(const juce::String& typeId)> onAddRequested;
    /** The collapse arrow was clicked; the owner lays out again. */
    std::function<void()> onCollapseToggled;

    bool isCollapsed() const noexcept { return collapsed; }
    void setCollapsed(bool shouldCollapse);

    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    juce::String getTooltip() override;

private:
    int rowAt(juce::Point<int> position) const noexcept;
    juce::Rectangle<int> getHeaderArea() const;

    std::vector<dsp::EffectDescriptor> devices;
    int hoverRow = -1, pressedRow = -1;
    bool collapsed = false, dragStarted = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DeviceBrowser)
};

} // namespace gedit::ui
