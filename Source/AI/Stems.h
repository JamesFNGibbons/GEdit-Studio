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

#include <juce_core/juce_core.h>

namespace gedit::ai
{

/** The shared vocabulary of stem separation, used by the separators (ai), the separation and model install
    jobs (engine) and the Stems panel (ui). Plain values: any thread. */

/** A part of a mix that a separator can extract. */
enum class Stem
{
    vocals,
    instrumental, // everything but the vocals
    drums,
    bass,
    other,
    guitar,
    piano
};

/** How hard separation works. Ultra (the default) combines several models with test-time augmentation and a
    clean-up pass; fast runs one model once. */
enum class StemQuality
{
    fast,
    ultra
};

/** The stem's display name ("Vocals", "Drums" ...). */
inline juce::String getStemName(Stem stem)
{
    switch (stem)
    {
        case Stem::vocals: return "Vocals";
        case Stem::instrumental: return "Instrumental";
        case Stem::drums: return "Drums";
        case Stem::bass: return "Bass";
        case Stem::other: return "Other";
        case Stem::guitar: return "Guitar";
        case Stem::piano: return "Piano";
    }
    return {};
}

/** One downloadable model file. It is stored in io::ModelStore under `fileName`. */
struct ModelInfo
{
    juce::String id;          // stable identifier, e.g. "bs-roformer-sw"
    juce::String displayName; // shown in the UI
    juce::String fileName;    // name in io::ModelStore, e.g. "bs-roformer-sw.onnx"
    juce::String url;         // where to download it from (https). Empty: installed by hand, not downloadable.
    juce::String sha256;      // lowercase hex digest of the whole file; empty means unchecked
    juce::int64 sizeBytes = 0;
};

} // namespace gedit::ai
