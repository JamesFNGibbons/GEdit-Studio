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

#include "Engine/MasterBus.h"
#include "Engine/Mastering/MasteringAssistant.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>
#include <vector>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

/** Formatting shared by the loudness views. */
namespace loudness
{
/** "-14.2" (with a proper minus), or an em dash for silence / no reading. */
juce::String formatLufs(float lufs);
/** True if the reading holds a real level (finite and above the -70 LUFS gate). */
bool hasReading(float lufs) noexcept;
/** The colour of a loudness value against a target: on target, near it, or off. */
juce::Colour colourFor(float value, float target, bool isCeiling);
} // namespace loudness

/** The master bus's loudness at a glance: Integrated, Short-term, Momentary, True Peak and LRA, coloured
    against the target (if set). Polls AudioEngine::getMasterMeters() at theme::loudnessRefreshHz while
    showing.

    Two layouts: `stacked` (a column of labelled values, for the right edge of the master device chain)
    and `compact` (one row: integrated and true peak, for the control bar). Click to reset the
    measurement. Message thread. */
class LoudnessReadout : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    enum class Layout
    {
        stacked,
        compact
    };

    LoudnessReadout(engine::AudioEngine& engine, Layout layout);

    /** The target to colour against (LUFS and dBTP), or none. */
    void setTarget(std::optional<engine::MasteringTarget> target);

    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;

private:
    void timerCallback() override;
    void updateTimer();

    engine::AudioEngine& engine;
    const Layout layout;
    engine::MasterMeters meters;
    std::optional<engine::MasteringTarget> target;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LoudnessReadout)
};

/** A scrolling strip of short-term loudness over the last theme::loudnessHistorySeconds: the mastered
    mix as a filled line, the original as a faint line, the target as a dashed marker. The owner pushes
    a reading at theme::loudnessHistoryRateHz. Message thread. */
class LoudnessHistory : public juce::Component, public juce::SettableTooltipClient
{
public:
    LoudnessHistory();

    /** Add the latest short-term readings (LUFS; -inf or below -70 for silence). */
    void push(float masteredLufs, float originalLufs);
    void clear();
    void setTargetLufs(std::optional<float> lufs);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    float yFor(float lufs) const noexcept;
    void rebuildPaths();

    std::vector<float> mastered, original; // ring buffers
    size_t head = 0, count = 0;
    std::optional<float> targetLufs;
    juce::Path masteredPath, masteredFill, originalPath; // rebuilt on push, so paint() doesn't allocate

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LoudnessHistory)
};

/** A vertical gain-reduction meter: 0 dB at the top, filling downwards to -12 dB, with a slow release
    so short reductions stay visible. Message thread. */
class GainReductionMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    GainReductionMeter();
    /** The current reduction in dB (0 or negative). */
    void setReduction(float db);
    void paint(juce::Graphics&) override;

private:
    float shownDb = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GainReductionMeter)
};

} // namespace gedit::ui
