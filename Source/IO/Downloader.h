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
#include <functional>
#include <memory>

namespace gedit::io
{

/** Downloads one file (a model) to disk, safely and resumably.

    The bytes stream into "<target>.part" next to the target, hashed (SHA-256) as they arrive. Only
    when the download is complete and the hash matches is the .part renamed onto the target in one
    step, so the target is either absent, the old file or the whole verified new one. A hash mismatch
    deletes the .part and fails. A cancelled or interrupted download keeps the .part, and the next
    download of the same target resumes from it (an HTTP Range request; file:// URLs seek), hashing
    the bytes already there first.

    Networking is juce::URL (NSURLSession on macOS). Static only. Any thread except the message and
    audio threads (it blocks for the whole download); two downloads to the same target at once aren't
    supported. */
class Downloader
{
public:
    /** Called (on the downloading thread) with the bytes on disk so far and the full size, or 0 when
        the size isn't known yet. */
    using ProgressCallback = std::function<void(juce::int64 bytesDone, juce::int64 totalBytes)>;

    struct Options
    {
        juce::String expectedSha256;                   ///< hex; empty skips the check
        juce::int64 expectedSize = 0;                  ///< bytes, if known (0 = unknown); a mismatch fails
        const std::atomic<bool>* cancelFlag = nullptr; ///< polled every chunk
        ProgressCallback onProgress;
        int connectionTimeoutMs = 30'000;
    };

    /** Opens the source for a download that already has `resumeFrom` bytes. Set `resumed` if the
        stream starts at `resumeFrom` (else it must start at 0), and `totalBytes` to the whole file's
        size if known. On failure return nullptr with `error` set. */
    using StreamOpener = std::function<std::unique_ptr<juce::InputStream>(
        juce::int64 resumeFrom, bool& resumed, juce::int64& totalBytes, juce::String& error)>;

    /** Downloads `url` (https, or file:// in tests) to `target`. A cancelled download returns
        core::Job::cancelledResult(). */
    static juce::Result download(const juce::URL& url, const juce::File& target, const Options& options);

    /** Downloads whatever `open` returns to `target`: the core of download(), for any stream. */
    static juce::Result download(const StreamOpener& open, const juce::File& target, const Options& options);

    /** "<target>.part", where a download in progress is kept. */
    static juce::File getPartFile(const juce::File& target);

private:
    Downloader() = delete;
};

} // namespace gedit::io
