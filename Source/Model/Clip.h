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

#include <juce_graphics/juce_graphics.h>

#include <algorithm>

namespace gedit::model
{

/** Shape of a clip fade. Mirrors dsp::FadeShape (the model can't use the dsp layer); the engine maps one to the
    other. Saved in project files by name ("linear", "equalPower"). */
enum class FadeCurve
{
    linear,
    equalPower ///< quarter-sine: a crossfade between unrelated material keeps constant power
};

/** One edge's fade: its length and curve. A zero length means no fade (the renderer still applies its 3 ms
    anti-click fade at a hard cut). */
struct ClipFade
{
    double seconds = 0.0; ///< seconds of the clip's audio (clips play at source speed), so tempo changes keep it
    FadeCurve curve = FadeCurve::linear;

    bool isActive() const noexcept { return seconds > 0.0; }

    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
    bool operator==(const ClipFade&) const = default;
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE
};

/** Which end of a clip a fade is at. */
enum class FadeEdge
{
    in, ///< at the clip's start
    out ///< at the clip's end
};

/** A region of a source file placed on a track's timeline.

    Source times are seconds into the source file. The timeline position is in beats
    (beat 0 = bar 1, beat 1) so clips stay on the grid. Playback is at the source's own
    tempo, so a clip's length in beats is its source length divided by seconds-per-beat. That
    mapping lives in ClipTiming only.

    Each clip has a fade-in and a fade-out that together never exceed the clip's length (Edit
    keeps this with clampFades() after every change). Where a clip starts exactly where the
    previous clip on its track ends, the fades at that boundary form a crossfade: each side plays on
    past the boundary from its source under the other's fade (see engine::ArrangementSnapshot). */
struct Clip
{
    juce::Uuid id;
    juce::Uuid sourceId; ///< the model::Source it plays
    juce::String name;
    juce::Colour colour;
    double sourceStartSeconds = 0.0;
    double sourceEndSeconds = 0.0;
    double timelineStartBeats = 0.0;
    float gainDb = 0.0f;
    ClipFade fadeIn;
    ClipFade fadeOut;

    double getSourceLengthSeconds() const noexcept { return sourceEndSeconds - sourceStartSeconds; }

    ClipFade& fade(FadeEdge edge) noexcept { return edge == FadeEdge::in ? fadeIn : fadeOut; }
    const ClipFade& fade(FadeEdge edge) const noexcept { return edge == FadeEdge::in ? fadeIn : fadeOut; }

    /** Keeps the fades valid: not negative, and together no longer than the clip. When they don't
        fit (e.g. after a trim) both shrink in proportion. Any thread. */
    void clampFades() noexcept
    {
        const auto length = std::max(0.0, getSourceLengthSeconds());
        fadeIn.seconds = std::clamp(fadeIn.seconds, 0.0, length);
        fadeOut.seconds = std::clamp(fadeOut.seconds, 0.0, length);
        const auto total = fadeIn.seconds + fadeOut.seconds;
        if (total > length)
        {
            fadeIn.seconds *= length / total;
            fadeOut.seconds = std::max(0.0, length - fadeIn.seconds);
        }
    }

    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
    bool operator==(const Clip&) const = default;
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE
};

} // namespace gedit::model
