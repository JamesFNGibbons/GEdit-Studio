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

#include "DSP/Analysis/MusicalKey.h"

#include <juce_core/juce_core.h>

#include <array>

namespace gedit::dsp::analysis
{

struct AnalysisFeatures;

/** Key profiles (expected pitch-class weights for a key) that KeyDetector can match against. */
enum class KeyProfile
{
    krumhanslKessler, ///< Krumhansl & Kessler (1982) probe-tone ratings
    temperley         ///< Temperley (1999), revised Krumhansl-Kessler weights
};

/** Result of KeyDetector::detect. */
struct KeyEstimate
{
    MusicalKey key;

    /** How clearly `key` beats the alternatives, 0..1 (correlation scaled by its margin over the runner-up). */
    double confidence = 0.0;

    /** Correlation with each key's profile: index tonic for major keys, 12 + tonic for minor keys. */
    std::array<double, 24> correlations{};

    /** False when there was no usable pitch content (silence, pure noise or drums only). */
    bool valid = false;

    bool isValid() const noexcept { return valid; }
};

/** Detects the key of a track from its chroma profile: Pearson correlation with the chosen key profile rotated to
    all 24 major and minor keys.

    Stateless apart from its options. Any thread except the audio thread. */
class KeyDetector
{
public:
    KeyDetector() = default;
    explicit KeyDetector(KeyProfile profileToUse) : profile(profileToUse) {}

    /** Detects the key from the features' accumulated chroma. Any thread except the audio thread. */
    KeyEstimate detect(const AnalysisFeatures& features) const;

    /** Detects the key from a 12-bin pitch-class profile (index 0 = C). Any thread except the audio thread. */
    KeyEstimate detect(const std::array<double, 12>& chroma) const;

private:
    KeyProfile profile = KeyProfile::krumhanslKessler;
};

} // namespace gedit::dsp::analysis
