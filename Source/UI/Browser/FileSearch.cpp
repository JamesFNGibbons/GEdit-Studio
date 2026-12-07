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

#include "FileSearch.h"

#include <algorithm>

namespace gedit::ui::browser
{

FileSearch::FileSearch() : juce::Thread("GEdit browser search") {}

FileSearch::~FileSearch() { cancel(); }

void FileSearch::start(const juce::File& rootFolder, const juce::String& query, const juce::String& audioWildcard,
                       int maxResults)
{
    cancel();

    root = rootFolder;
    words = juce::StringArray::fromTokens(query, true);
    words.removeEmptyStrings();
    wildcard = audioWildcard;
    limit = juce::jmax(1, maxResults);
    limitReached = false;

    {
        const juce::ScopedLock sl(lock);
        pending.clearQuick();
    }

    if (root.isDirectory() && !words.isEmpty())
        startThread(juce::Thread::Priority::low);
}

void FileSearch::cancel()
{
    // The iterator checks threadShouldExit() between entries, so this returns quickly.
    stopThread(4000);
}

bool FileSearch::takeNewResults(juce::Array<juce::File>& dest)
{
    const juce::ScopedLock sl(lock);
    if (pending.isEmpty())
        return false;

    dest.addArray(pending);
    pending.clearQuick();
    return true;
}

void FileSearch::run()
{
    int found = 0;
    const auto what = juce::File::findFiles | juce::File::ignoreHiddenFiles;
    const juce::WildcardFileFilter audioFilter(wildcard, {}, {});

    // Iterate every file (not just matching ones) so threadShouldExit() is checked often even in
    // big folders that contain no audio at all; cancelling stays quick.
    for (const auto& entry : juce::RangedDirectoryIterator(root, true, "*", what, juce::File::FollowSymlinks::noCycles))
    {
        if (threadShouldExit())
            return;

        const auto name = entry.getFile().getFileName();
        if (!audioFilter.isFileSuitable(entry.getFile()))
            continue;

        const bool matches =
            std::all_of(words.begin(), words.end(), [&](const juce::String& w) { return name.containsIgnoreCase(w); });
        if (!matches)
            continue;

        {
            const juce::ScopedLock sl(lock);
            pending.add(entry.getFile());
        }

        if (++found >= limit)
        {
            limitReached = true;
            return;
        }
    }
}

} // namespace gedit::ui::browser
