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

#include "Model/Edit.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <memory>
#include <vector>

namespace gedit::engine
{

/** Decoded source audio held in memory. Stereo. */
struct SourceAudio
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0;
};

/** Immutable copy of everything the audio thread needs from the Edit to render the arrangement.
    Built on the message thread on every edit change, then handed to the audio thread. */
struct ArrangementSnapshot
{
    struct Region
    {
        double sourceStartSeconds = 0.0;
        double sourceEndSeconds = 0.0;
        double timelineStartSeconds = 0.0;
        float gain = 1.0f;   // linear
        bool fadeIn = true;  // false when the clip seamlessly continues the previous one
        bool fadeOut = true; // false when the next clip seamlessly continues this one
    };

    std::vector<Region> regions; // sorted by timeline start, non-overlapping
    double secondsPerBeat = 0.5;
    int beatsPerBar = 4;
    model::LoopRegion loop;

    static std::shared_ptr<const ArrangementSnapshot> fromEdit(const model::Edit& edit);
    static std::shared_ptr<const ArrangementSnapshot>
    create(const std::vector<model::Clip>& clips, const model::BeatGrid& grid, const model::LoopRegion& loop);
};

/** Renders the arrangement into a buffer. Pure and allocation-free: everything it needs comes in
    as arguments, so it can run on the audio thread and be unit-tested offline. */
class ArrangementRenderer
{
public:
    static constexpr double fadeSeconds = 0.003;
    static constexpr double clickSeconds = 0.03;
    static constexpr float clickLevel = 0.35f;

    struct Options
    {
        double sampleRate = 44100.0;
        bool metronome = false;
    };

    /** Adds `numSamples` samples of the arrangement, starting at `positionBeats`, into channels
        0 and 1 of `out` (from `startSample`). `source` may be null (renders silence / clicks only).
        Handles loop wrapping sample-accurately. Returns the playhead position after the block. */
    static double render(const ArrangementSnapshot& snapshot, const SourceAudio* source, juce::AudioBuffer<float>& out,
                         int startSample, int numSamples, double positionBeats, const Options& options) noexcept;

private:
    /** Renders a stretch with no loop wrap: output sample i is timeline sample t0 + i. */
    static void renderSegment(const ArrangementSnapshot&, const SourceAudio*, juce::AudioBuffer<float>& out,
                              int startSample, int numSamples, double t0, const Options&) noexcept;
};

} // namespace gedit::engine
