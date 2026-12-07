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

#include "AI/Stems.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>
#include <vector>

namespace gedit::ai
{

/** Splits a stereo mix into stems. The interface every separation model implements, so the
    separation job (engine) doesn't care which network runs, and tests can substitute a fake.

    A separator works at one sample rate (getSampleRate(), 44.1 kHz for the models we run); the caller
    resamples to and from it. Created and used on a worker thread (inside a core::Job); one separate()
    at a time. */
class Separator
{
public:
    /** Called with the proportion of separate() done, 0..1, on the calling thread. */
    using Progress = std::function<void(double)>;

    Separator() = default;
    virtual ~Separator() = default;

    /** Identifies the model (and its settings), for cache keys: "mdx-kim-vocal-2". Any thread. */
    virtual juce::String getModelId() const = 0;

    /** The rate separate() expects its input at and writes its stems at. Any thread. */
    virtual double getSampleRate() const = 0;

    /** The stems separate() produces, in order. Any thread. */
    virtual std::vector<Stem> getStems() const = 0;

    /** Where the model runs ("CoreML", "CoreML + CPU", "CPU"), for logs. Any thread. */
    virtual juce::String getProviderDescription() const = 0;

    /** Separates `mix` (two channels at getSampleRate()) into `stems`: one buffer per getStems()
        entry, each two channels and exactly as long as `mix`, sample-aligned with it. Returns
        core::Job::cancelledResult() if `cancel` becomes true. Worker thread. */
    virtual juce::Result separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                                  const std::atomic<bool>* cancel, const Progress& progress) = 0;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Separator)
};

} // namespace gedit::ai
