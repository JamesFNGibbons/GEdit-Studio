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

#include "IO/Downloader.h"

#include "Core/Jobs/Job.h"
#include "IO/Sha256Hasher.h"

#include <vector>

namespace gedit::io
{

namespace
{
constexpr int chunkSize = 64 * 1024;

bool isCancelled(const Downloader::Options& options)
{
    return options.cancelFlag != nullptr && options.cancelFlag->load();
}

/** Feeds the bytes already in `part` into `hasher`. Returns how many there were, or -1 if cancelled
    or unreadable. */
juce::int64 hashExisting(const juce::File& part, Sha256Hasher& hasher, const Downloader::Options& options)
{
    juce::FileInputStream in(part);
    if (!in.openedOk())
        return -1;

    std::vector<char> chunk(chunkSize);
    juce::int64 total = 0;
    for (;;)
    {
        if (isCancelled(options))
            return -1;
        const auto read = in.read(chunk.data(), chunkSize);
        if (read <= 0)
            break;
        hasher.update(chunk.data(), static_cast<size_t>(read));
        total += read;
    }
    return total;
}

/** Opens `url` for download(): file:// URLs seek to resume, http(s) sends a Range header. */
std::unique_ptr<juce::InputStream> openUrl(const juce::URL& url, int timeoutMs, const juce::String& name,
                                           juce::int64 resumeFrom, bool& resumed, juce::int64& totalBytes,
                                           juce::String& error)
{
    resumed = false;
    totalBytes = 0;

    if (url.isLocalFile())
    {
        auto stream = url.getLocalFile().createInputStream();
        if (stream == nullptr)
        {
            error = "Couldn't open " + url.getLocalFile().getFullPathName() + ".";
            return nullptr;
        }
        totalBytes = stream->getTotalLength();
        if (resumeFrom > 0 && resumeFrom <= totalBytes && stream->setPosition(resumeFrom))
            resumed = true;
        return stream;
    }

    for (const auto useRange : {resumeFrom > 0, false})
    {
        int status = 0;
        juce::StringPairArray headers;
        auto stream = url.createInputStream(
            juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                .withConnectionTimeoutMs(timeoutMs)
                .withNumRedirectsToFollow(8)
                .withStatusCode(&status)
                .withResponseHeaders(&headers)
                .withExtraHeaders(useRange ? "Range: bytes=" + juce::String(resumeFrom) + "-" : juce::String()));
        if (stream == nullptr)
        {
            error = "Couldn't connect to download " + name + ". Check your internet connection and try again.";
            return nullptr;
        }
        if (useRange && status == 416)
            continue; // the range doesn't fit the file (it changed?): start again from the beginning
        if (status >= 400)
        {
            error = "The server refused the download of " + name + " (HTTP " + juce::String(status) + ").";
            return nullptr;
        }

        const auto length = stream->getTotalLength();
        resumed = useRange && status == 206;
        totalBytes = length > 0 ? (resumed ? resumeFrom + length : length) : 0;
        return stream;
    }
    error = "The download of " + name + " couldn't be started.";
    return nullptr;
}
} // namespace

juce::File Downloader::getPartFile(const juce::File& target)
{
    return target.getSiblingFile(target.getFileName() + ".part");
}

juce::Result Downloader::download(const juce::URL& url, const juce::File& target, const Options& options)
{
    const auto timeoutMs = options.connectionTimeoutMs;
    const auto name = target.getFileName();
    const StreamOpener open =
        [url, timeoutMs, name](juce::int64 resumeFrom, bool& resumed, juce::int64& totalBytes, juce::String& error)
    { return openUrl(url, timeoutMs, name, resumeFrom, resumed, totalBytes, error); };
    return download(open, target, options);
}

juce::Result Downloader::download(const StreamOpener& open, const juce::File& target, const Options& options)
{
    if (target == juce::File())
        return juce::Result::fail("No file to download to.");

    const auto part = getPartFile(target);
    const auto name = target.getFileName();
    if (const auto created = target.getParentDirectory().createDirectory(); created.failed())
        return juce::Result::fail("Couldn't create the folder for " + name + ": " + created.getErrorMessage());

    // Pick up where an earlier download stopped.
    Sha256Hasher hasher;
    juce::int64 done = 0;
    if (part.existsAsFile() && part.getSize() > 0)
    {
        done = hashExisting(part, hasher, options);
        if (done < 0)
            return isCancelled(options) ? core::Job::cancelledResult()
                                        : juce::Result::fail("Couldn't read the partial download of " + name + ".");
        if (options.expectedSize > 0 && done > options.expectedSize)
        {
            part.deleteFile();
            hasher = Sha256Hasher();
            done = 0;
        }
    }

    bool resumed = false;
    juce::int64 total = 0;
    juce::String error;
    auto stream = open(done, resumed, total, error);
    if (stream == nullptr)
        return juce::Result::fail(error.isNotEmpty() ? error : "Couldn't start the download of " + name + ".");

    if (!resumed && done > 0)
    {
        hasher = Sha256Hasher();
        done = 0;
    }
    if (total <= 0)
        total = options.expectedSize;

    {
        juce::FileOutputStream out(part); // opens at the end, ready to append
        if (!out.openedOk())
            return juce::Result::fail("Couldn't write " + part.getFullPathName() + ": " +
                                      out.getStatus().getErrorMessage());
        if (done == 0 && (!out.setPosition(0) || out.truncate().failed()))
            return juce::Result::fail("Couldn't write " + part.getFullPathName() + ".");

        if (options.onProgress)
            options.onProgress(done, total);

        std::vector<char> chunk(chunkSize);
        for (;;)
        {
            if (isCancelled(options))
            {
                out.flush();
                return core::Job::cancelledResult(); // the .part stays, for a resume
            }
            const auto read = stream->read(chunk.data(), chunkSize);
            if (read <= 0)
                break;
            if (!out.write(chunk.data(), static_cast<size_t>(read)))
                return juce::Result::fail("Couldn't save the download of " + name +
                                          ". Check there is enough free disk space.");
            hasher.update(chunk.data(), static_cast<size_t>(read));
            done += read;
            if (options.onProgress)
                options.onProgress(done, total);
        }

        out.flush();
        if (out.getStatus().failed())
            return juce::Result::fail("Couldn't save the download of " + name + ": " +
                                      out.getStatus().getErrorMessage());
    }

    if (total > 0 && done < total)
        return juce::Result::fail("The download of " + name + " stopped early. Try again to resume it.");

    if (options.expectedSize > 0 && done != options.expectedSize)
    {
        part.deleteFile();
        return juce::Result::fail("The download of " + name + " was the wrong size, so it was discarded.");
    }

    if (options.expectedSha256.isNotEmpty() && hasher.getHexDigest() != options.expectedSha256.trim().toLowerCase())
    {
        part.deleteFile();
        return juce::Result::fail("The download of " + name + " didn't match its checksum, so it was discarded.");
    }

    if (!part.moveFileTo(target))
        return juce::Result::fail("Couldn't move the download of " + name + " into place.");
    return juce::Result::ok();
}

} // namespace gedit::io
