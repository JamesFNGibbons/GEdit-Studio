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

#include <atomic>

namespace gedit::ui::browser
{

/** Recursive filename search on a background thread.

    start() cancels any running search and begins a new one; the message thread collects hits in
    batches with takeNewResults() (e.g. from a timer), so the UI never blocks on the file system.
    A query matches a file when every whitespace-separated word appears in its name (case ignored). */
class FileSearch : private juce::Thread
{
public:
    FileSearch();
    ~FileSearch() override;

    void start(const juce::File& root, const juce::String& query, const juce::String& audioWildcard,
               int maxResults = 2000);
    void cancel();

    /** Moves hits found since the last call into `dest`. Returns true if any were added. */
    bool takeNewResults(juce::Array<juce::File>& dest);

    bool isSearching() const { return isThreadRunning(); }
    /** True when the search stopped early because it reached maxResults. */
    bool reachedLimit() const noexcept { return limitReached.load(); }

private:
    void run() override;

    juce::File root;
    juce::StringArray words;
    juce::String wildcard;
    int limit = 2000;

    juce::CriticalSection lock;
    juce::Array<juce::File> pending; // guarded by lock
    std::atomic<bool> limitReached{false};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FileSearch)
};

} // namespace gedit::ui::browser
