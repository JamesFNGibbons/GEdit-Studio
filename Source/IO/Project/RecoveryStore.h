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

#include "IO/Project/ProjectSerialiser.h"

#include <juce_core/juce_core.h>

#include <memory>

namespace gedit::io
{

/** Autosave files for crash recovery.

    Each running instance of the app owns one RecoveryStore, which writes its unsaved work to
    `<folder>/<session id>.gedit` and holds a cross-process lock named after the session while it
    lives. Destroying the store (a normal quit) deletes the file. If the app crashes, the file stays
    behind with nobody holding its lock: findOrphans() on the next launch offers it back.

    Recovery files are ordinary project files with an extra "recovery" object naming the project
    they belong to. Message thread only. */
class RecoveryStore
{
public:
    /** A recovery file left behind by a session that didn't close normally. */
    struct Orphan
    {
        juce::File recoveryFile;
        juce::File projectFile; ///< the project it was autosaving, or empty if never saved
        juce::Time savedAt;

        /** "My Edit" or the source file's name, for prompts. */
        juce::String getDisplayName() const;
    };

    /** `folder` defaults to "Recovery" next to the app's settings file. */
    explicit RecoveryStore(const juce::File& folder = getDefaultFolder());
    ~RecoveryStore();

    static juce::File getDefaultFolder();

    /** Autosave `project` (which belongs to `projectFile`, empty if unsaved) for this session. */
    juce::Result save(const model::Edit::ProjectState& project, const juce::File& projectFile);

    /** Delete this session's recovery file (after a save, or when the work is discarded). */
    void clear();

    /** This session's recovery file (it may not exist yet). */
    juce::File getSessionFile() const { return sessionFile; }

    /** Recovery files from sessions that are no longer running, newest first. */
    juce::Array<Orphan> findOrphans() const;

    /** Read an orphan's project. Fails if it is damaged. */
    static juce::Result load(const Orphan& orphan, model::Edit::ProjectState& out, ProjectLoadReport& report);

    /** Delete an orphan's file. */
    static void discard(const Orphan& orphan);

private:
    static juce::String lockNameFor(const juce::String& sessionId);

    juce::File folder;
    juce::String sessionId;
    juce::File sessionFile;
    std::unique_ptr<juce::InterProcessLock> sessionLock;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RecoveryStore)
};

} // namespace gedit::io
