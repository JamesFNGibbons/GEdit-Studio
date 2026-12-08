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
#include <juce_data_structures/juce_data_structures.h>

#include <optional>

namespace gedit::model
{

/** A juce::ValueTree held by value in the document: compared by content (isEquivalentTo), so a
    Source holding one still compares, saves and undoes like plain data. Never modified in place:
    a change replaces the whole tree. */
struct StoredTree
{
    juce::ValueTree tree;

    bool operator==(const StoredTree& other) const { return tree.isEquivalentTo(other.tree); }
};

/** A file's musical key as stored in the document: the tonic's pitch class and major or minor.
    dsp::analysis::MusicalKey gives it its names ("A minor", "8A"). */
struct SourceKey
{
    int tonic = 0; ///< pitch class, 0 = C ... 11 = B
    bool isMinor = false;

    /** The key moved by `semitones` (a transposed clip's key, issue #33). Any thread. */
    SourceKey transposedBy(int semitones) const noexcept { return {((tonic + semitones) % 12 + 12) % 12, isMinor}; }

    bool operator==(const SourceKey&) const = default;
};

/** An audio file used by the edit. Clips refer to it by id.

    `bpm` and `firstBeatSeconds` describe the file itself (its own tempo and where its bar 1 is), as
    detected or set by the user. They are stored apart from the project grid, which never overwrites
    them (see Edit::getSourceGrid for the grid a file of unknown tempo uses). They place the file's
    clips on the grid. An unwarped clip of a source whose bpm differs from the project tempo plays at
    its own speed; a warped one is time-stretched to the project tempo from this bpm (see ClipTiming). */
struct Source
{
    juce::Uuid id;
    juce::File file;
    double lengthSeconds = 0.0;
    double bpm = 0.0; ///< the file's own tempo; 0 = unknown
    double firstBeatSeconds = 0.0;
    /** Where the file's sound starts (io::DecodedAudio::soundStartSeconds), measured when it is
        decoded; 0 if unknown. Whole beats of silence before bar 1 are left out of the file's first
        clip, so a silent lead-in doesn't push its bar 1 onto the timeline's bar 2. Not saved. */
    double soundStartSeconds = 0.0;
    /** The file's key as detected (Edit::setSourceKey); nullopt until it is known. */
    std::optional<SourceKey> key = std::nullopt;
    /** How sure the detection was of `key`, 0..1; below about 0.15 it is a guess. */
    double keyConfidence = 0.0;
    /** A restored version of another source (issue #90, "Original and restored versions"): the id of
        the original it was restored from, which the edit keeps so the user can switch back
        (Edit::useSourceVersion). Null for an ordinary file. */
    juce::Uuid restoredFrom = juce::Uuid::null();
    /** The restoration settings that made this file (dsp::RestorationSettings::toValueTree()); an
        invalid tree unless restoredFrom is set. */
    StoredTree restoration = {};

    /** True for a restored version of another source. */
    bool isRestored() const noexcept { return !restoredFrom.isNull(); }

    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
    bool operator==(const Source&) const = default;
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE
};

} // namespace gedit::model
