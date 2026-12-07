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

#include "Core/Jobs/JobQueue.h"
#include "Engine/PeakBuildJob.h"
#include "IO/Peaks/PeakCache.h"
#include "IO/Peaks/PeakData.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace gedit::engine
{
class AudioEngine;
}

namespace gedit::ui
{

/** Waveforms of every audio file the app shows (arrangement clips, the clip detail view, the
    browser's preview strip), one per file, shared by every view that draws them.

    A file's waveform comes from io::PeakData: multi-resolution min/max peaks, loaded from the
    on-disk io::PeakCache or built by an engine::PeakBuildJob on this object's own job queue the first
    time the file is drawn (so it never waits behind an export or a tempo analysis). While a file is
    being read, the part that's ready is drawn, the job's quick preview fills in the rest, and the
    views are told to repaint as it grows.

    Drawing reads about one peak per pixel from the level that suits the zoom, so it costs the same
    at any zoom. Zoomed in past the finest level (fewer than 128 samples per pixel) it draws the
    engine's decoded audio of the file instead: a min/max column per pixel, or a line through the
    samples when there is less than one per pixel. A file the engine hasn't decoded (e.g. in the
    browser) keeps using the finest level.

    Listen to it (ChangeBroadcaster) to repaint as waveforms load. Owned by the main component;
    message thread only. */
class SourceThumbnails : public juce::ChangeBroadcaster
{
public:
    /** `engine` supplies the formats and the decoded audio for deep zoom; it must outlive this.
        `cacheFolder` is where peaks are cached on disk. */
    explicit SourceThumbnails(engine::AudioEngine& engine,
                              const juce::File& cacheFolder = io::PeakCache::getDefaultFolder());
    ~SourceThumbnails() override;

    /** Draw `file` between two times (channels stacked top to bottom) in the current colour; starts
        loading it if needed. */
    void drawRange(juce::Graphics&, const juce::File& file, juce::Rectangle<int> area, double startSeconds,
                   double endSeconds, float verticalZoom = 1.0f);

    /** Like drawRange, but every channel drawn over the whole area (for small strips). */
    void drawRangeOverlaid(juce::Graphics&, const juce::File& file, juce::Rectangle<int> area, double startSeconds,
                           double endSeconds, float verticalZoom = 1.0f);

    /** True once some of the file's waveform is available to draw. Starts loading it if needed. */
    bool isLoaded(const juce::File& file);

    /** True once the file's whole waveform is available. */
    bool isComplete(const juce::File& file);

    /** True if the file's waveform couldn't be read (not audio, unreadable). */
    bool hasFailed(const juce::File& file);

    /** The file's length in seconds, once some of its waveform is available. */
    std::optional<double> getLengthSeconds(const juce::File& file);

    /** Forget the waveforms of files that aren't in `files` (e.g. after a track was deleted), apart
        from the one set with setPreviewFile. Their files stay in the disk cache. */
    void retainOnly(const juce::Array<juce::File>& files);

    /** The file the browser is previewing, kept by retainOnly(). */
    void setPreviewFile(const juce::File& file) { previewFile = file; }

    /** The disk cache in use. */
    const io::PeakCache& getCache() const noexcept { return cache; }

private:
    struct Entry
    {
        std::shared_ptr<engine::PeakBuildJob::Output> output;
        std::shared_ptr<const io::PeakData> peaks;   // the newest seen on the message thread
        std::shared_ptr<const io::PeakData> preview; // approximate, until `peaks` is complete
        core::JobQueue::JobId job = 0;
        bool failed = false;
    };

    Entry* get(const juce::File& file);
    void draw(juce::Graphics&, const juce::File&, juce::Rectangle<int> area, double startSeconds, double endSeconds,
              float verticalZoom, bool stacked);
    /** Min/max columns from decoded audio, or a line through the samples. False if there's none. */
    bool drawDecoded(juce::Graphics&, const juce::File&, juce::Rectangle<int> area, double startSeconds,
                     double endSeconds, float verticalZoom, bool stacked, int numChannels);
    void fillColumns(juce::Graphics&, juce::Rectangle<int> row, float verticalZoom, int numColumns);
    /** The peaks or the preview, whichever exists, for the file's shape (rate, channels, length). */
    static const io::PeakData* getShape(const Entry&);

    engine::AudioEngine& engine;
    io::PeakCache cache;
    std::map<juce::String, Entry> entries; // by full path
    juce::File previewFile;

    // Reused between paints so drawing doesn't allocate once warmed up.
    std::vector<io::PeakData::Column> columns, previewColumns;
    juce::RectangleList<float> rects;
    juce::Path line;

    // Last, so it is destroyed (and its jobs stopped) first. Two workers, so a long file being read
    // doesn't hold up a short one.
    core::JobQueue jobs{2};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SourceThumbnails)
};

} // namespace gedit::ui
