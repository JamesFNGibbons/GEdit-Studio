/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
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

#include "Engine/StemPreview.h"

#include "IO/SampleSpool.h"

#include <algorithm>

namespace gedit::engine
{

namespace
{
/** Plays a spool from frame 0 up to `length` (the end of the ready stretch it was made for), then
    silence. Reads the spool's file in getNextAudioBlock: for the preview's read-ahead thread only. */
class SpoolAudioSource final : public juce::PositionableAudioSource
{
public:
    SpoolAudioSource(std::shared_ptr<const io::SampleSpool> spool, juce::int64 lengthToPlay)
        : reader(std::move(spool)),
          length(lengthToPlay)
    {
    }

    void prepareToPlay(int, double) override {}
    void releaseResources() override {}

    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
    {
        auto& buffer = *info.buffer;
        const auto remaining = std::max(static_cast<juce::int64>(0), length - position);
        const auto count = static_cast<int>(std::min(static_cast<juce::int64>(info.numSamples), remaining));
        const auto got = count > 0 ? reader.read(position, buffer, info.startSample, count) : 0;
        if (got < info.numSamples)
            buffer.clear(info.startSample + got, info.numSamples - got);
        position += info.numSamples;
    }

    void setNextReadPosition(juce::int64 newPosition) override
    {
        position = std::max(static_cast<juce::int64>(0), newPosition);
    }
    juce::int64 getNextReadPosition() const override { return position; }
    juce::int64 getTotalLength() const override { return length; }
    bool isLooping() const override { return false; }

private:
    io::SampleSpool::Reader reader;
    const juce::int64 length;
    juce::int64 position = 0;

    JUCE_DECLARE_NON_COPYABLE(SpoolAudioSource)
};
} // namespace

StemPreview::StemPreview(std::vector<ai::Stem> stemsToShow, juce::File folder)
    : stems(std::move(stemsToShow)),
      spoolFolder(std::move(folder))
{
    for (size_t i = 0; i < stems.size(); ++i)
        lanes.push_back(std::make_unique<Lane>());
}

StemPreview::~StemPreview() = default;

juce::File StemPreview::getDefaultSpoolFolder()
{
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("GEdit Studio Stem Previews");
}

// --- ranges -------------------------------------------------------------------------------------
void StemPreview::addRange(std::vector<Range>& ranges, Range range)
{
    if (range.end <= range.start)
        return;

    // The first range that ends at or after the new start can merge with it; so can every range
    // after it that starts at or before the new end.
    auto first = std::lower_bound(ranges.begin(), ranges.end(), range.start,
                                  [](const Range& r, juce::int64 start) { return r.end < start; });
    auto last = first;
    while (last != ranges.end() && last->start <= range.end)
    {
        range.start = std::min(range.start, last->start);
        range.end = std::max(range.end, last->end);
        ++last;
    }
    const auto at = ranges.erase(first, last);
    ranges.insert(at, range);
}

std::vector<StemPreview::Range> StemPreview::getUncovered(const std::vector<Range>& ranges, Range range)
{
    std::vector<Range> gaps;
    auto from = range.start;
    for (const auto& r : ranges)
    {
        if (r.end <= from)
            continue;
        if (r.start >= range.end)
            break;
        if (r.start > from)
            gaps.push_back({from, r.start});
        from = std::max(from, r.end);
        if (from >= range.end)
            break;
    }
    if (from < range.end)
        gaps.push_back({from, range.end});
    return gaps;
}

std::optional<StemPreview::Range> StemPreview::findRange(const std::vector<Range>& ranges, juce::int64 sample)
{
    for (const auto& r : ranges)
        if (r.contains(sample))
            return r;
    return std::nullopt;
}

bool StemPreview::isPeakCovered(const std::vector<Range>& ranges, int index, juce::int64 length)
{
    const auto start = static_cast<juce::int64>(index) * samplesPerPeak;
    const auto end = std::min(length, start + samplesPerPeak);
    if (index < 0 || start >= end)
        return false;
    const auto found = findRange(ranges, start);
    return found.has_value() && found->end >= end;
}

// --- readers ------------------------------------------------------------------------------------
juce::int64 StemPreview::getLength() const noexcept { return hasStarted() ? totalLength : 0; }

double StemPreview::getSampleRate() const noexcept { return hasStarted() ? rate : 0.0; }

std::optional<ai::SeparationPhase> StemPreview::getPhase() const noexcept
{
    const auto value = phase.load(std::memory_order_acquire);
    if (value < 0)
        return std::nullopt;
    return static_cast<ai::SeparationPhase>(value);
}

int StemPreview::getNumPeaks() const noexcept { return hasStarted() ? numPeaks : 0; }

int StemPreview::getNumPeaksReady(size_t stem) const noexcept
{
    return hasStarted() && stem < lanes.size() ? lanes[stem]->peaksReady.load(std::memory_order_acquire) : 0;
}

StemPreview::Peak StemPreview::getPeak(size_t stem, int index) const noexcept
{
    if (!hasStarted() || stem >= lanes.size() || !juce::isPositiveAndBelow(index, numPeaks))
    {
        jassertfalse;
        return {};
    }
    return lanes[stem]->peaks[static_cast<size_t>(index)];
}

juce::int64 StemPreview::getNumSamplesReady(size_t stem) const noexcept
{
    return hasStarted() && stem < lanes.size() ? lanes[stem]->samplesReady.load(std::memory_order_acquire) : 0;
}

std::vector<StemPreview::Range> StemPreview::getReadyRanges(size_t stem) const
{
    if (!hasStarted() || stem >= lanes.size())
        return {};
    const std::lock_guard lock(lanes[stem]->rangesLock);
    return lanes[stem]->ranges;
}

juce::int64 StemPreview::getLastWrittenEnd(size_t stem) const noexcept
{
    return hasStarted() && stem < lanes.size() ? lanes[stem]->edge.load(std::memory_order_acquire) : -1;
}

bool StemPreview::isComplete() const noexcept
{
    if (!hasStarted())
        return false;
    for (size_t s = 0; s < lanes.size(); ++s)
        if (getNumSamplesReady(s) < totalLength)
            return false;
    return true;
}

juce::int64 StemPreview::getNumSamplesAudible(size_t stem) const noexcept
{
    if (!hasStarted() || stem >= lanes.size() || lanes[stem]->spool == nullptr)
        return 0;
    return lanes[stem]->audible.load(std::memory_order_acquire);
}

std::optional<StemPreview::Range> StemPreview::getAudibleRange(size_t stem, juce::int64 sample) const
{
    if (getNumSamplesAudible(stem) <= 0)
        return std::nullopt;
    const auto ranges = getReadyRanges(stem);
    if (ranges.empty())
        return std::nullopt;
    if (const auto found = findRange(ranges, sample))
        return found;
    for (const auto& r : ranges)
        if (r.start > sample)
            return r;
    return ranges.front();
}

std::unique_ptr<juce::PositionableAudioSource> StemPreview::createAudition(size_t stem, juce::int64 fromSample) const
{
    if (getNumSamplesAudible(stem) <= 0)
        return nullptr;
    const auto found = findRange(getReadyRanges(stem), fromSample);
    if (!found.has_value())
        return nullptr;
    return std::make_unique<SpoolAudioSource>(lanes[stem]->spool, found->end);
}

// --- the worker ---------------------------------------------------------------------------------
void StemPreview::separationStarted(const std::vector<ai::Stem>& stemsStarted, int length, double sampleRate)
{
    if (hasStarted() || length < 0 || sampleRate <= 0.0)
    {
        jassertfalse; // once per preview, with a real track
        return;
    }
    jassert(stemsStarted == stems); // the panel's rows are the request's stems, in its order
    juce::ignoreUnused(stemsStarted);

    totalLength = length;
    rate = sampleRate;
    numPeaks = (length + samplesPerPeak - 1) / samplesPerPeak;

    // Unique names, so several previews (and a crashed run's leftovers) never share a file.
    const auto prefix = juce::Uuid().toString();
    for (size_t s = 0; s < lanes.size(); ++s)
    {
        auto& lane = *lanes[s];
        lane.peaks = std::make_unique<Peak[]>(static_cast<size_t>(numPeaks));
        lane.covered.assign(static_cast<size_t>(numPeaks), 0);
        if (spoolFolder != juce::File())
        {
            const auto name = prefix + "-" + juce::String(static_cast<int>(s)) + "-" +
                              ai::getStemName(stems[s]).toLowerCase() + ".f32";
            auto error = juce::Result::ok();
            lane.spool = io::SampleSpool::create(spoolFolder.getChildFile(name), 2, error);
            if (lane.spool == nullptr)
                DBG("StemPreview: no audition for " << ai::getStemName(stems[s]) << ": " << error.getErrorMessage());
        }
    }
    started.store(true, std::memory_order_release);
}

void StemPreview::stemWritten(size_t index, const juce::AudioBuffer<float>& audio, int startSample, int numSamples)
{
    if (!hasStarted() || index >= lanes.size() || numSamples <= 0)
        return;
    auto& lane = *lanes[index];
    const auto position = lane.cursor;
    lane.cursor += numSamples;
    write(lane, audio, startSample, position, numSamples);
}

void StemPreview::stemRangeWritten(size_t index, const juce::AudioBuffer<float>& audio, int startSample,
                                   juce::int64 position, int numSamples)
{
    if (!hasStarted() || index >= lanes.size())
        return;
    write(*lanes[index], audio, startSample, position, numSamples);
}

void StemPreview::phaseChanged(ai::SeparationPhase newPhase, bool onGpu)
{
    gpu.store(onGpu, std::memory_order_release);
    phase.store(static_cast<int>(newPhase), std::memory_order_release);
}

void StemPreview::separationRestarted()
{
    // The in-order writes start from sample 0 again; what is already ready stays as it is.
    for (auto& lane : lanes)
        lane->cursor = 0;
}

void StemPreview::write(Lane& lane, const juce::AudioBuffer<float>& audio, int startSample, juce::int64 position,
                        int numSamples)
{
    if (numSamples <= 0 || startSample < 0 || startSample + numSamples > audio.getNumSamples())
        return;

    // Within the stem, and only what isn't ready yet: ready samples are never written again.
    const Range wanted{std::max<juce::int64>(0, position), std::min(totalLength, position + numSamples)};
    if (wanted.end <= wanted.start)
        return;
    std::vector<Range> gaps;
    {
        const std::lock_guard lock(lane.rangesLock);
        gaps = getUncovered(lane.ranges, wanted);
    }

    const auto numChannels = std::min(audio.getNumChannels(), 2);
    for (const auto& gap : gaps)
    {
        const auto offset = startSample + static_cast<int>(gap.start - position);
        const auto count = static_cast<int>(gap.getLength());

        // The audio first, so a stem is never drawn where it can't be played.
        bool audible = false;
        if (lane.spool != nullptr && !lane.spoolFailed)
        {
            lane.spoolFailed = lane.spool->writeAt(gap.start, audio, offset, count).failed();
            audible = !lane.spoolFailed;
        }

        // Peaks: merged into while their samples arrive; final once all of them have.
        for (auto at = gap.start; at < gap.end;)
        {
            const auto peakIndex = static_cast<size_t>(at / samplesPerPeak);
            const auto peakEnd = std::min(gap.end, static_cast<juce::int64>(peakIndex + 1) * samplesPerPeak);
            const auto n = static_cast<int>(peakEnd - at);
            const auto from = offset + static_cast<int>(at - gap.start);

            Peak range{0.0f, 0.0f};
            for (int c = 0; c < numChannels; ++c)
            {
                const auto found = juce::FloatVectorOperations::findMinAndMax(audio.getReadPointer(c, from), n);
                range = c == 0
                            ? Peak{found.getStart(), found.getEnd()}
                            : Peak{std::min(range.minimum, found.getStart()), std::max(range.maximum, found.getEnd())};
            }
            auto& peak = lane.peaks[peakIndex];
            if (lane.covered[peakIndex] == 0)
                peak = range;
            else
                peak = {std::min(peak.minimum, range.minimum), std::max(peak.maximum, range.maximum)};
            lane.covered[peakIndex] = static_cast<std::uint16_t>(lane.covered[peakIndex] + n);
            at = peakEnd;
        }

        // Then publish: the stretch, the ready prefix (samples before peaks, so a reader never sees
        // a peak ahead of its samples), the audible total and the edge.
        juce::int64 prefix = 0;
        {
            const std::lock_guard lock(lane.rangesLock);
            addRange(lane.ranges, gap);
            if (!lane.ranges.empty() && lane.ranges.front().start == 0)
                prefix = lane.ranges.front().end;
        }
        lane.samplesReady.store(prefix, std::memory_order_release);

        auto ready = lane.peaksReady.load(std::memory_order_relaxed);
        while (ready < numPeaks)
        {
            const auto peakStart = static_cast<juce::int64>(ready) * samplesPerPeak;
            const auto size = std::min<juce::int64>(samplesPerPeak, totalLength - peakStart);
            if (static_cast<juce::int64>(lane.covered[static_cast<size_t>(ready)]) < size)
                break;
            ++ready;
        }
        lane.peaksReady.store(ready, std::memory_order_release);

        if (audible)
            lane.audible.store(lane.audible.load(std::memory_order_relaxed) + gap.getLength(),
                               std::memory_order_release);
        lane.edge.store(gap.end, std::memory_order_release);
    }
}

} // namespace gedit::engine
