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

/** GEdit Studio's palette and type. Dense, flat and dark, in the spirit of a DAW arrangement view.
    Everything visual should pull from here rather than hard-coding colours. */
namespace gedit::ui::theme
{

// Surfaces, darkest to lightest.
inline const juce::Colour background{0xff16181c};  // window / gaps between panels
inline const juce::Colour panel{0xff23262b};       // panel bodies
inline const juce::Colour panelRaised{0xff2d3137}; // headers, control bar, track header
inline const juce::Colour control{0xff3a3f46};     // button / field fill
inline const juce::Colour controlHover{0xff464c55};
inline const juce::Colour outline{0xff0f1013}; // 1px separators between panels

// Arrangement lanes.
inline const juce::Colour laneBackground{0xff1d2024};
inline const juce::Colour laneBackgroundAlt{0xff202328}; // alternate bars
inline const juce::Colour gridBar{0x50ffffff};
inline const juce::Colour gridBeat{0x1effffff};
inline const juce::Colour gridSub{0x0dffffff};

// Text.
inline const juce::Colour text{0xffd9dde3};
inline const juce::Colour textDim{0xff8b929c};
inline const juce::Colour textOnAccent{0xff111214};

// Accents.
inline const juce::Colour accent{0xffffa53d}; // active toggles, selection outline, focus
inline const juce::Colour play{0xff6fdc8c};   // play button when running
inline const juce::Colour record{0xffff5a5a};
inline const juce::Colour loop{0xffffa53d};      // loop brace when on
inline const juce::Colour loopOff{0xff6b7079};   // loop brace when off
inline const juce::Colour selection{0x40a9c8ff}; // time selection overlay
inline const juce::Colour playhead{0xffffffff};
inline const juce::Colour insertMarker{0xffffa53d};
inline const juce::Colour trackOn{0xfff2c94c}; // track activator (not muted), like Ableton's yellow
inline const juce::Colour solo{0xff5aa9ff};    // solo button when on
inline const juce::Colour meterLow{0xff6fdc8c};
inline const juce::Colour meterMid{0xfff2d35e};
inline const juce::Colour meterHigh{0xffff5a5a};

// Metrics.
constexpr int controlBarHeight = 34;
constexpr int statusBarHeight = 22;
constexpr int panelHeaderHeight = 22;
constexpr int rulerHeight = 22;
constexpr int clipTitleHeight = 15;
constexpr int trackHeaderWidth = 150;
constexpr int defaultTrackHeight = 84; // a new track's lane height when there are several
constexpr int minTrackHeight = 40;
constexpr int mixerStripWidth = 78;
constexpr int panelGap = 2;
constexpr float cornerRadius = 2.0f;

inline juce::Font font(float height = 13.0f, bool bold = false)
{
    return juce::Font(juce::FontOptions(height, bold ? juce::Font::bold : juce::Font::plain));
}

inline juce::Font monoFont(float height = 12.0f)
{
    return juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), height, juce::Font::plain));
}

} // namespace gedit::ui::theme
