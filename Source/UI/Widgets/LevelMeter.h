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

#include <array>

namespace gedit::ui
{

/** Compact stereo peak meter: two thin bars, horizontal (left on top, right below) or vertical
    (left beside right, filling upwards; see setVertical), coloured
    green -> yellow -> red by level using theme::meterLow/Mid/High, with a peak-hold tick that
    holds for a moment and then falls.

    It has no timer of its own: the owner calls setLevels() at its UI refresh rate (~30 Hz). */
class LevelMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    LevelMeter() = default;

    /** Linear peak levels (0..1, can exceed 1 when clipping) for the left and right channels. */
    void setLevels(float left, float right);

    /** Draw the bars upright, filling from the bottom (mixer strips, track headers). */
    void setVertical(bool shouldBeVertical)
    {
        vertical = shouldBeVertical;
        repaint();
    }

    void paint(juce::Graphics&) override;

    /** Lowest level shown, in dB. */
    static constexpr float minDb = -60.0f;

private:
    struct Channel
    {
        float level = 0.0f;      // displayed level, as a 0..1 proportion of the meter
        float peak = 0.0f;       // peak-hold position, 0..1
        double peakTimeMs = 0.0; // when the peak was last raised
    };

    static float toProportion(float linear) noexcept;
    void drawBar(juce::Graphics&, juce::Rectangle<float> area, const Channel&) const;

    std::array<Channel, 2> channels;
    bool vertical = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LevelMeter)
};

} // namespace gedit::ui
