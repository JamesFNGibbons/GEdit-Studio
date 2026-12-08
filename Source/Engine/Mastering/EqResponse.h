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

#include "DSP/Framework/Effect.h"

#include <vector>

namespace gedit::engine::mastering
{

/** The filter shape of one EQ band. */
enum class EqShape
{
    peak,
    lowShelf,
    highShelf,
    lowCut,  ///< high-pass
    highCut, ///< low-pass
    notch
};

/** One EQ band's settings, as the response curve needs them. */
struct EqBand
{
    EqShape shape = EqShape::peak;
    float frequencyHz = 1000.0f;
    float gainDb = 0.0f;
    float q = 0.707f;
    bool enabled = true;
};

/** The bands of an EQ effect, read through its parameters (see findEqBand). A band without a type
    parameter is a low shelf if it is the first of three or more, a high shelf if it is the last, and
    a peak otherwise. Message thread (reads parameter values and formats text). */
std::vector<EqBand> readEqBands(const dsp::Effect& eq);

/** The shape named by a band's type parameter text ("Low Shelf", "High Cut", "Bell", ...). Any thread. */
EqShape eqShapeFromText(const juce::String& text);

/** The magnitude response of one band at `frequencyHz`, in dB, from the RBJ biquad (Audio EQ Cookbook)
    the band would use at `sampleRate`. Any thread. */
float bandResponseDb(const EqBand& band, double frequencyHz, double sampleRate) noexcept;

/** The sum of every enabled band's response at `frequencyHz`, in dB. Any thread. */
float eqResponseDb(const std::vector<EqBand>& bands, double frequencyHz, double sampleRate = 48000.0) noexcept;

} // namespace gedit::engine::mastering
