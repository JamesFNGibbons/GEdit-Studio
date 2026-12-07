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

#include "SourceThumbnails.h"

#include "Engine/ArrangementRenderer.h"
#include "Engine/AudioEngine.h"

#include <algorithm>
#include <cmath>

namespace gedit::ui
{

SourceThumbnails::SourceThumbnails(engine::AudioEngine& e, const juce::File& cacheFolder)
    : engine(e),
      cache(cacheFolder)
{
}

SourceThumbnails::~SourceThumbnails() { jobs.cancelAll(); }

SourceThumbnails::Entry* SourceThumbnails::get(const juce::File& file)
{
    if (file == juce::File())
        return nullptr;

    const auto key = file.getFullPathName();
    if (const auto it = entries.find(key); it != entries.end())
        return &it->second;

    if (!file.existsAsFile())
        return nullptr;

    auto job = std::make_unique<engine::PeakBuildJob>(engine.getAudioFormats(), &cache, file);
    auto& entry = entries[key];
    entry.output = job->getOutput();

    // The callbacks look the entry up again: it may have been dropped by retainOnly meanwhile.
    const auto output = entry.output;
    const auto refresh = [this, key, output](bool finished, bool failed)
    {
        const auto it = entries.find(key);
        if (it == entries.end() || it->second.output != output)
            return;
        it->second.peaks = output->getPeaks();
        it->second.preview = output->getPreview();
        if (finished)
        {
            it->second.job = 0;
            it->second.failed = failed;
        }
        sendChangeMessage();
    };

    entry.job = jobs.add(
        std::move(job), [refresh](const juce::Result& result)
        { refresh(true, result.failed() && !core::Job::isCancelledResult(result)); },
        [refresh](double, const juce::String&) { refresh(false, false); });
    return &entry;
}

const io::PeakData* SourceThumbnails::getShape(const Entry& entry)
{
    return entry.peaks != nullptr ? entry.peaks.get() : entry.preview.get();
}

bool SourceThumbnails::isLoaded(const juce::File& file)
{
    const auto* entry = get(file);
    return entry != nullptr && getShape(*entry) != nullptr;
}

bool SourceThumbnails::isComplete(const juce::File& file)
{
    const auto* entry = get(file);
    return entry != nullptr && entry->peaks != nullptr && entry->peaks->isComplete();
}

bool SourceThumbnails::hasFailed(const juce::File& file)
{
    const auto* entry = get(file);
    return entry != nullptr && entry->failed;
}

std::optional<double> SourceThumbnails::getLengthSeconds(const juce::File& file)
{
    const auto* entry = get(file);
    const auto* shape = entry != nullptr ? getShape(*entry) : nullptr;
    if (shape == nullptr)
        return std::nullopt;
    return shape->getLengthSeconds();
}

void SourceThumbnails::retainOnly(const juce::Array<juce::File>& files)
{
    for (auto it = entries.begin(); it != entries.end();)
    {
        const juce::File file(it->first);
        if (files.contains(file) || file == previewFile)
        {
            ++it;
            continue;
        }
        if (it->second.job != 0)
            jobs.cancel(it->second.job);
        it = entries.erase(it);
    }
}

void SourceThumbnails::drawRange(juce::Graphics& g, const juce::File& file, juce::Rectangle<int> area,
                                 double startSeconds, double endSeconds, float verticalZoom)
{
    draw(g, file, area, startSeconds, endSeconds, verticalZoom, true);
}

void SourceThumbnails::drawRangeOverlaid(juce::Graphics& g, const juce::File& file, juce::Rectangle<int> area,
                                         double startSeconds, double endSeconds, float verticalZoom)
{
    draw(g, file, area, startSeconds, endSeconds, verticalZoom, false);
}

void SourceThumbnails::draw(juce::Graphics& g, const juce::File& file, juce::Rectangle<int> area, double startSeconds,
                            double endSeconds, float verticalZoom, bool stacked)
{
    if (endSeconds <= startSeconds || area.isEmpty())
        return;

    const auto* entry = get(file);
    const auto* shape = entry != nullptr ? getShape(*entry) : nullptr;
    if (shape == nullptr)
        return;
    const auto* exact = entry->peaks.get();
    const auto* preview = exact == nullptr || !exact->isComplete() ? entry->preview.get() : nullptr;

    // Only the columns being repainted.
    const auto visible = area.getIntersection(g.getClipBounds());
    if (visible.isEmpty())
        return;

    const auto secondsPerPixel = (endSeconds - startSeconds) / area.getWidth();
    const auto visibleStart = startSeconds + secondsPerPixel * (visible.getX() - area.getX());
    const auto visibleEnd = visibleStart + secondsPerPixel * visible.getWidth();
    const auto visibleArea = area.withX(visible.getX()).withWidth(visible.getWidth());
    const auto numChannels = shape->getNumChannels();

    // Past the finest level: the decoded samples, if the engine has them.
    if (secondsPerPixel * shape->getSampleRate() < io::PeakData::levelSamplesPerPeak[0] &&
        drawDecoded(g, file, visibleArea, visibleStart, visibleEnd, verticalZoom, stacked, numChannels))
        return;

    const auto numColumns = visibleArea.getWidth();
    if (static_cast<int>(columns.size()) < numColumns)
        columns.resize(static_cast<size_t>(numColumns));
    if (preview != nullptr && static_cast<int>(previewColumns.size()) < numColumns)
        previewColumns.resize(static_cast<size_t>(numColumns));

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto row = stacked ? visibleArea.withHeight(area.getHeight() / numChannels)
                                       .withY(area.getY() + ch * area.getHeight() / numChannels)
                                 : visibleArea;
        if (exact != nullptr)
            exact->getColumns(ch, visibleStart, secondsPerPixel, columns.data(), numColumns);
        else
            std::fill_n(columns.begin(), numColumns, io::PeakData::Column{});

        // The preview where the exact peaks don't reach yet.
        if (preview != nullptr)
        {
            preview->getColumns(ch, visibleStart, secondsPerPixel, previewColumns.data(), numColumns);
            for (size_t i = 0; i < static_cast<size_t>(numColumns); ++i)
                if (!columns[i].valid)
                    columns[i] = previewColumns[i];
        }
        fillColumns(g, row, verticalZoom, numColumns);
    }
}

void SourceThumbnails::fillColumns(juce::Graphics& g, juce::Rectangle<int> row, float verticalZoom, int numColumns)
{
    const auto half = static_cast<float>(row.getHeight()) * 0.5f;
    const auto centre = static_cast<float>(row.getY()) + half;
    const auto top = static_cast<float>(row.getY()), bottom = static_cast<float>(row.getBottom());

    rects.clear();
    for (int i = 0; i < numColumns; ++i)
    {
        const auto& c = columns[static_cast<size_t>(i)];
        if (!c.valid)
            continue;
        const auto y1 = juce::jlimit(top, bottom, centre - c.max * half * verticalZoom);
        const auto y2 = juce::jlimit(top, bottom, centre - c.min * half * verticalZoom);
        rects.addWithoutMerging({static_cast<float>(row.getX() + i), y1, 1.0f, juce::jmax(1.0f, y2 - y1)});
    }
    g.fillRectList(rects);
}

bool SourceThumbnails::drawDecoded(juce::Graphics& g, const juce::File& file, juce::Rectangle<int> area,
                                   double startSeconds, double endSeconds, float verticalZoom, bool stacked,
                                   int numChannels)
{
    const auto playback = engine.getPlaybackAudio();
    if (playback.snapshot == nullptr)
        return false;

    const engine::SourceAudio* audio = nullptr;
    for (size_t i = 0; i < playback.snapshot->sources.size() && i < playback.audio.size(); ++i)
        if (playback.snapshot->sources[i].file == file && playback.audio[i] != nullptr)
            audio = playback.audio[i].get();
    if (audio == nullptr || audio->sampleRate <= 0.0)
        return false;

    const auto& buffer = audio->buffer;
    const auto rate = audio->sampleRate;
    const auto length = buffer.getNumSamples();
    numChannels = juce::jmin(numChannels, buffer.getNumChannels());
    const auto width = area.getWidth();
    const auto samplesPerPixel = (endSeconds - startSeconds) * rate / width;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto row = stacked ? area.withHeight(area.getHeight() / numChannels)
                                       .withY(area.getY() + ch * area.getHeight() / numChannels)
                                 : area;
        const auto* data = buffer.getReadPointer(ch);

        if (samplesPerPixel >= 1.0)
        {
            // A min/max column per pixel, straight from the samples.
            if (static_cast<int>(columns.size()) < width)
                columns.resize(static_cast<size_t>(width));
            for (int i = 0; i < width; ++i)
            {
                const auto a = juce::jmax(0, static_cast<int>(std::floor((startSeconds * rate) + samplesPerPixel * i)));
                const auto b =
                    juce::jmin(length, static_cast<int>(std::floor((startSeconds * rate) + samplesPerPixel * (i + 1))));
                auto& c = columns[static_cast<size_t>(i)];
                c = {};
                if (b > a)
                {
                    const auto range = juce::FloatVectorOperations::findMinAndMax(data + a, b - a);
                    c = {range.getStart(), range.getEnd(), true};
                }
            }
            fillColumns(g, row, verticalZoom, width);
            continue;
        }

        // Fewer samples than pixels: a line through them.
        const auto half = static_cast<float>(row.getHeight()) * 0.5f;
        const auto centre = static_cast<float>(row.getY()) + half;
        const auto first = juce::jmax(0, static_cast<int>(std::floor(startSeconds * rate)) - 1);
        const auto last = juce::jmin(length - 1, static_cast<int>(std::ceil(endSeconds * rate)) + 1);
        line.clear();
        for (auto s = first; s <= last; ++s)
        {
            const auto x = static_cast<float>(area.getX()) +
                           static_cast<float>((s / rate - startSeconds) / (endSeconds - startSeconds) * width);
            const auto y = juce::jlimit(static_cast<float>(row.getY()), static_cast<float>(row.getBottom()),
                                        centre - data[s] * half * verticalZoom);
            if (s == first)
                line.startNewSubPath(x, y);
            else
                line.lineTo(x, y);
        }
        g.strokePath(line, juce::PathStrokeType(1.0f));
    }
    return true;
}

} // namespace gedit::ui
