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

#include "TimelineStrip.h"

namespace gedit::ui
{

/** min:sec ruler under the lane. Timeline seconds = beats * seconds-per-beat (clips play at the
    source's own tempo). Clicking it sets the insert marker like the bar ruler. */
class TimeRuler : public TimelineStrip
{
public:
    TimeRuler(model::Edit&, model::EditorState&, TimelineZoom&);

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;

    /** Called on click with the snapped beat, so the owner can move the engine too. */
    std::function<void(double)> onPositionClicked;

private:
    static juce::String format(double seconds, double step);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimeRuler)
};

} // namespace gedit::ui
