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

#include "Model/Edit.h"

#include <juce_core/juce_core.h>

namespace gedit::io
{

/** An audio file a project uses that couldn't be found. */
struct MissingSource
{
    juce::Uuid sourceId;
    juce::File file; ///< the saved (absolute) path, which the loaded state still refers to
};

/** Problems found while loading a project that don't stop it opening. */
struct ProjectLoadReport
{
    /** Source files that couldn't be found at their saved path or next to the project, so the app
        can offer to relink them. */
    juce::Array<MissingSource> missingSources;
    /** Restored versions whose files couldn't be found while their originals could: their clips play
        the original again, and they aren't in missingSources. */
    int restoredVersionsDropped = 0;
};

/** Saves and loads `.gedit` project files.

    A project is UTF-8 JSON:
    - `format` "gedit-project" and an integer `version` (currentVersion when saved). Loading accepts
      every older version through migrate(); a newer version is refused with a clear message.
    - Audio files ("sources") are referenced, never copied: both the absolute path and the path
      relative to the project file are stored. On load the relative path wins, so a project folder
      can be moved or shared together with its audio.
    - Tracks hold their mixer settings and clips; clips refer to sources by id.
    - `master` holds the master channel's settings (`volumeDb`). It is optional: files saved before
      it existed load at 0 dB, so adding it didn't need a new version.
    - Device chains: each track and `master` may hold `devices`, a list of {`id`, `type` (the effect id),
      `enabled`, `state`} where `state` is the effect's saved ValueTree as JSON ({`type`, `properties`,
      `children`}). `master` also has `chainBypassed` (the A/B switch). Both are optional: older files
      load with empty chains, so adding them didn't need a new version.
    - A source's detected `key` ({`tonic` 0..11, `minor`, `confidence`}) is optional too: files saved
      before keys were detected load with no key.
    - A restored version of a source (issue #90) has `restoredFrom` (the original's id) and
      `restoration` (the settings tree as {`type`, `properties`, `children`}). Both are optional;
      files saved before restoration load as before. A restored file that is missing while its
      original is found is dropped on load and its clips play the original.
    - Everything is stored as plain numbers and strings, so the files diff well in version control.

    - Clips (version 3, issues #32 and #33) have `warp`, `warpMarkers` (a list of {`sourceSeconds`,
      `beat`}), `transposeSemitones`, `cents` and `preserveFormants`. Missing fields load as their
      defaults; migrating a version 2 file sets `warp` to false on every clip, so it sounds the same.

    Version history: 1 = one source and one list of clips; 2 = sources and tracks; 3 = clip warp and
    pitch.

    Saving goes through AtomicFileWriter, so a crash never leaves a half-written project.
    All functions are stateless; call them from the message thread or a background thread. */
class ProjectSerialiser
{
public:
    static constexpr const char* fileExtension = ".gedit";
    static constexpr const char* formatName = "gedit-project";
    static constexpr int currentVersion = 3;

    /** The project as JSON. Source paths are made relative to `projectFile`'s folder. */
    static juce::var toJson(const model::Edit::ProjectState& project, const juce::File& projectFile);

    /** Parse JSON produced by toJson (any supported version). Relative paths resolve against
        `projectFile`'s folder. Fails with a user-readable message if the data is invalid. */
    static juce::Result fromJson(const juce::var& json, const juce::File& projectFile, model::Edit::ProjectState& out,
                                 ProjectLoadReport& report);

    /** Write `project` to `projectFile` atomically. */
    static juce::Result save(const model::Edit::ProjectState& project, const juce::File& projectFile);

    /** Read `projectFile`. `out` and `report` are only changed on success. */
    static juce::Result load(const juce::File& projectFile, model::Edit::ProjectState& out, ProjectLoadReport& report);

private:
    /** Upgrade a project saved by an older version to the current layout, in place. */
    static juce::Result migrate(juce::DynamicObject& root, int fromVersion);
};

} // namespace gedit::io
