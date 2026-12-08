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
/** Plays a spool from frame 0 up to `length` (what was separated when it was made), then silence.
    Reads the spool's file in getNextAudioBlock: for the preview's read-ahead thread only. */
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

juce::int64 StemPreview::getLength() const noexcept { return hasStarted() ? totalLength : 0; }

double StemPreview::getSampleRate() const noexcept { return hasStarted() ? rate : 0.0; }

int StemPreview::getNumPeaks() const noexcept { return hasStarted() ? numPeaks : 0; }

int StemPreview::getNumPeaksReady(size_t stem) const noexcept
{
    return hasStarted() && stem < lanes.size() ? lanes[stem]->peaksReady.load(std::memory_order_acquire) : 0;
}

StemPreview::Peak StemPreview::getPeak(size_t stem, int index) const noexcept
{
    if (!juce::isPositiveAndBelow(index, getNumPeaksReady(stem)))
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
    return lanes[stem]->spool->getNumFrames();
}

std::unique_ptr<juce::PositionableAudioSource> StemPreview::createAudition(size_t stem) const
{
    const auto audible = getNumSamplesAudible(stem);
    if (audible <= 0)
        return nullptr;
    return std::make_unique<SpoolAudioSource>(lanes[stem]->spool, audible);
}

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
    if (!hasStarted() || index >= lanes.size() || numSamples <= 0 || startSample < 0 ||
        startSample + numSamples > audio.getNumSamples())
        return;

    auto& lane = *lanes[index];
    const auto count = static_cast<int>(std::min(static_cast<juce::int64>(numSamples), totalLength - lane.written));
    if (count <= 0)
        return;

    // The audio first, so a stem is never drawn further than it can be played.
    if (lane.spool != nullptr && !lane.spoolFailed)
        lane.spoolFailed = lane.spool->append(audio, startSample, count).failed();

    const auto numChannels = std::min(audio.getNumChannels(), 2);
    auto ready = lane.peaksReady.load(std::memory_order_relaxed);
    for (int done = 0; done < count;)
    {
        const auto n = std::min(count - done, samplesPerPeak - lane.pendingCount);
        const bool fresh = lane.pendingCount == 0;
        for (int c = 0; c < numChannels; ++c)
        {
            const auto range =
                juce::FloatVectorOperations::findMinAndMax(audio.getReadPointer(c, startSample + done), n);
            if (fresh && c == 0)
                lane.pending = {range.getStart(), range.getEnd()};
            else
                lane.pending = {std::min(lane.pending.minimum, range.getStart()),
                                std::max(lane.pending.maximum, range.getEnd())};
        }
        if (fresh && numChannels == 0)
            lane.pending = {};

        lane.pendingCount += n;
        lane.written += n;
        done += n;

        // A whole peak, or the last (short) one of the stem: publish it. It is never written again.
        // The samples it covers are published first, so a reader that loads the peak count and then
        // the sample count never sees a peak ahead of its samples.
        if (lane.pendingCount == samplesPerPeak || lane.written == totalLength)
        {
            if (ready < numPeaks)
                lane.peaks[static_cast<size_t>(ready++)] = lane.pending;
            lane.pendingCount = 0;
            lane.samplesReady.store(lane.written, std::memory_order_release);
            lane.peaksReady.store(ready, std::memory_order_release);
        }
    }
    lane.samplesReady.store(lane.written, std::memory_order_release);
}

} // namespace gedit::engine
