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

#include "ArrangementRenderer.h"

#include <cmath>

namespace gedit::engine
{

// =============================================================================================
std::shared_ptr<const ArrangementSnapshot> ArrangementSnapshot::fromEdit(const model::Edit& edit)
{
    return create(edit.getClips(), edit.getBeatGrid(), edit.getLoop());
}

std::shared_ptr<const ArrangementSnapshot> ArrangementSnapshot::create(const std::vector<model::Clip>& clips,
                                                                       const model::BeatGrid& grid,
                                                                       const model::LoopRegion& loop)
{
    auto s = std::make_shared<ArrangementSnapshot>();
    s->secondsPerBeat = grid.secondsPerBeat();
    s->beatsPerBar = juce::jmax(1, grid.getBeatsPerBar());
    s->loop = loop;
    s->regions.reserve(clips.size());

    for (const auto& c : clips)
    {
        if (c.getSourceLengthSeconds() <= 0.0)
            continue;

        Region r;
        r.sourceStartSeconds = c.sourceStartSeconds;
        r.sourceEndSeconds = c.sourceEndSeconds;
        r.timelineStartSeconds = c.timelineStartBeats * s->secondsPerBeat;
        r.gain = juce::Decibels::decibelsToGain(c.gainDb, -100.0f);
        s->regions.push_back(r);
    }

    // Two clips that butt up against each other on the timeline and continue the same audio at the
    // same gain (e.g. an untouched split) play as one: no fades between them, so the split is silent.
    constexpr double tolerance = 1.0e-7;
    for (size_t i = 1; i < s->regions.size(); ++i)
    {
        auto& prev = s->regions[i - 1];
        auto& cur = s->regions[i];
        const auto prevEnd = prev.timelineStartSeconds + (prev.sourceEndSeconds - prev.sourceStartSeconds);
        const bool seamless = std::abs(prevEnd - cur.timelineStartSeconds) < tolerance &&
                              std::abs(prev.sourceEndSeconds - cur.sourceStartSeconds) < tolerance &&
                              juce::approximatelyEqual(prev.gain, cur.gain);
        if (seamless)
        {
            prev.fadeOut = false;
            cur.fadeIn = false;
        }
    }

    return s;
}

// =============================================================================================
double ArrangementRenderer::render(const ArrangementSnapshot& snapshot, const SourceAudio* source,
                                   juce::AudioBuffer<float>& out, int startSample, int numSamples, double positionBeats,
                                   const Options& options) noexcept
{
    const auto sr = options.sampleRate;
    const auto spb = snapshot.secondsPerBeat;
    if (sr <= 0.0 || spb <= 0.0 || numSamples <= 0)
        return positionBeats;

    const auto samplesPerBeat = spb * sr;
    double t = juce::jmax(0.0, positionBeats) * samplesPerBeat; // timeline position in samples

    const auto loopStart = snapshot.loop.range.start * samplesPerBeat;
    const auto loopEnd = snapshot.loop.range.end * samplesPerBeat;
    const bool looping = snapshot.loop.enabled && loopEnd - loopStart >= 1.0;

    int done = 0;
    while (done < numSamples)
    {
        const int remaining = numSamples - done;

        // Ableton-style: once the playhead is before the loop end, it wraps when it reaches it.
        if (looping && t < loopEnd)
        {
            // Output samples t, t+1, ... play while they are < loopEnd.
            const auto toEnd = juce::jmax(1, static_cast<int>(std::ceil(loopEnd - t - 1.0e-6)));
            if (toEnd <= remaining)
            {
                renderSegment(snapshot, source, out, startSample + done, toEnd, t, options);
                done += toEnd;
                t = loopStart + (t + toEnd - loopEnd);
                continue;
            }
        }

        renderSegment(snapshot, source, out, startSample + done, remaining, t, options);
        t += remaining;
        done = numSamples;
    }

    return t / samplesPerBeat;
}

void ArrangementRenderer::renderSegment(const ArrangementSnapshot& snapshot, const SourceAudio* source,
                                        juce::AudioBuffer<float>& out, int startSample, int numSamples, double t0,
                                        const Options& options) noexcept
{
    const auto sr = options.sampleRate;
    const int numOutChannels = juce::jmin(2, out.getNumChannels());
    if (numOutChannels == 0)
        return;

    float* outL = out.getWritePointer(0, startSample);
    float* outR = numOutChannels > 1 ? out.getWritePointer(1, startSample) : nullptr;
    const auto t1 = t0 + numSamples;

    // --- clips --------------------------------------------------------------------------------
    if (source != nullptr && source->buffer.getNumSamples() > 1 && source->sampleRate > 0.0)
    {
        const auto& src = source->buffer;
        const int srcLen = src.getNumSamples();
        const float* srcL = src.getReadPointer(0);
        const float* srcR = src.getNumChannels() > 1 ? src.getReadPointer(1) : srcL;
        const auto rateRatio = source->sampleRate / sr; // source samples per output sample
        const auto fadeLen = fadeSeconds * sr;

        for (const auto& r : snapshot.regions)
        {
            const auto cs = r.timelineStartSeconds * sr;
            const auto ce = cs + (r.sourceEndSeconds - r.sourceStartSeconds) * sr;
            if (ce <= t0)
                continue;
            if (cs >= t1)
                break; // regions are sorted

            const int i0 = juce::jmax(0, static_cast<int>(std::ceil(cs - t0)));
            const int i1 = juce::jmin(numSamples, static_cast<int>(std::ceil(ce - t0)));
            const auto srcBase = r.sourceStartSeconds * source->sampleRate;

            for (int i = i0; i < i1; ++i)
            {
                const auto T = t0 + i;
                const auto d = T - cs; // output samples into the clip

                auto g = r.gain;
                if (r.fadeIn && d < fadeLen)
                    g *= static_cast<float>(d / fadeLen);
                if (r.fadeOut && ce - T < fadeLen)
                    g *= static_cast<float>((ce - T) / fadeLen);

                const auto pos = srcBase + d * rateRatio;
                const auto idx = static_cast<int>(std::floor(pos));
                if (idx < -1 || idx >= srcLen)
                    continue;
                const auto frac = static_cast<float>(pos - idx);

                const float l0 = idx >= 0 ? srcL[idx] : 0.0f, r0 = idx >= 0 ? srcR[idx] : 0.0f;
                const float l1 = idx + 1 < srcLen ? srcL[idx + 1] : 0.0f;
                const float r1 = idx + 1 < srcLen ? srcR[idx + 1] : 0.0f;

                outL[i] += g * (l0 + frac * (l1 - l0));
                if (outR != nullptr)
                    outR[i] += g * (r0 + frac * (r1 - r0));
            }
        }
    }

    // --- metronome ----------------------------------------------------------------------------
    if (options.metronome)
    {
        const auto samplesPerBeat = snapshot.secondsPerBeat * sr;
        const auto clickLen = clickSeconds * sr;
        auto k = static_cast<long long>(std::ceil((t0 - clickLen) / samplesPerBeat));
        k = juce::jmax(0LL, k);

        for (;; ++k)
        {
            const auto bs = static_cast<double>(k) * samplesPerBeat;
            if (bs >= t1)
                break;

            const bool downbeat = k % snapshot.beatsPerBar == 0;
            const auto freq = downbeat ? 1568.0 : 1046.5;
            const auto level = downbeat ? clickLevel : clickLevel * 0.7f;

            const int i0 = juce::jmax(0, static_cast<int>(std::ceil(bs - t0)));
            const int i1 = juce::jmin(numSamples, static_cast<int>(std::ceil(bs + clickLen - t0)));
            for (int i = i0; i < i1; ++i)
            {
                const auto sec = (t0 + i - bs) / sr;
                const auto v = level * static_cast<float>(std::exp(-sec / 0.006) *
                                                          std::sin(juce::MathConstants<double>::twoPi * freq * sec));
                outL[i] += v;
                if (outR != nullptr)
                    outR[i] += v;
            }
        }
    }
}

} // namespace gedit::engine
