/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

#include <juce_core/juce_core.h>

#include <array>
#include <cstddef>
#include <optional>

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

/** How hard separation works. Ultra (the default) combines several models; balanced runs one larger model
    (SCNet XL) and fast one quick model (HT Demucs). Fast and balanced give drums, bass, other and vocals;
    guitar and piano come only from ultra.

    The numbers are fixed: fast and ultra keep the 0 and 1 they had when there were only two qualities, so
    anything that stored one as a number reads back the same quality. Balanced, added later, is 2. Don't
    rely on the order of the values: use getStemQualities() to list them. */
enum class StemQuality
{
    fast = 0,
    balanced = 2,
    ultra = 1
};

/** Every quality, quickest first: fast, balanced, ultra. */
inline constexpr std::array<StemQuality, 3> getStemQualities() noexcept
{
    return {StemQuality::fast, StemQuality::balanced, StemQuality::ultra};
}

/** The quality's position in getStemQualities() (fast 0, balanced 1, ultra 2), for arrays indexed by
    quality. */
inline constexpr size_t getStemQualityIndex(StemQuality quality) noexcept
{
    switch (quality)
    {
        case StemQuality::fast: return 0;
        case StemQuality::balanced: return 1;
        case StemQuality::ultra: return 2;
    }
    return 2;
}

/** The quality's stable name for settings files: "fast", "balanced" or "ultra". */
inline juce::String getStemQualityId(StemQuality quality)
{
    switch (quality)
    {
        case StemQuality::fast: return "fast";
        case StemQuality::balanced: return "balanced";
        case StemQuality::ultra: return "ultra";
    }
    return "ultra";
}

/** Reads a stored quality: a name from getStemQualityId() (any case), or the number an older version
    stored ("0" fast, "1" ultra; "2" balanced). nullopt for anything else. */
inline std::optional<StemQuality> stemQualityFromId(const juce::String& text)
{
    const auto id = text.trim().toLowerCase();
    if (id == "fast" || id == "0")
        return StemQuality::fast;
    if (id == "balanced" || id == "2")
        return StemQuality::balanced;
    if (id == "ultra" || id == "1")
        return StemQuality::ultra;
    return std::nullopt;
}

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

/** True if separating at `quality` can give `stem`: everything at ultra; all but guitar and piano at
    fast and balanced (their models make drums, bass, other and vocals; the instrumental is the mix
    minus the vocals). */
inline bool isStemAvailable(StemQuality quality, Stem stem) noexcept
{
    return quality == StemQuality::ultra || (stem != Stem::guitar && stem != Stem::piano);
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
