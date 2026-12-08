/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

#include "ArrangementRenderer.h"

#include "DSP/Primitives/Gain.h"
#include "Engine/DeviceChain.h"

#include <cmath>

namespace gedit::engine
{

namespace
{
/** Splits a block at the loop end (Ableton-style: once the playhead is before the loop end, it wraps
    when it reaches it). Calls fn(offset, length, timelineStartSample) for each stretch that plays
    straight through, and returns the timeline position (in samples) after the block. */
template <typename Fn>
double forEachSegment(const ArrangementSnapshot& snapshot, double t, int numSamples, double samplesPerBeat,
                      Fn&& fn) noexcept
{
    const auto loopStart = snapshot.loop.range.start * samplesPerBeat;
    const auto loopEnd = snapshot.loop.range.end * samplesPerBeat;
    const bool looping = snapshot.loop.enabled && loopEnd - loopStart >= 1.0;

    int done = 0;
    while (done < numSamples)
    {
        const int remaining = numSamples - done;

        if (looping && t < loopEnd)
        {
            // Output samples t, t+1, ... play while they are < loopEnd.
            const auto toEnd = juce::jmax(1, static_cast<int>(std::ceil(loopEnd - t - 1.0e-6)));
            if (toEnd <= remaining)
            {
                fn(done, toEnd, t);
                done += toEnd;
                t = loopStart + (t + toEnd - loopEnd);
                continue;
            }
        }

        fn(done, remaining, t);
        t += remaining;
        done = numSamples;
    }
    return t;
}

dsp::FadeShape toShape(model::FadeCurve curve) noexcept
{
    return curve == model::FadeCurve::equalPower ? dsp::FadeShape::equalPower : dsp::FadeShape::linear;
}

/** A region edge's fade: the given one, or the linear anti-click fade if it is shorter than that. */
void setFade(double& seconds, dsp::FadeShape& shape, double wantedSeconds, dsp::FadeShape wantedShape) noexcept
{
    const bool tooShort = wantedSeconds < antiClickFadeSeconds;
    seconds = tooShort ? antiClickFadeSeconds : wantedSeconds;
    shape = tooShort ? dsp::FadeShape::linear : wantedShape;
}

/** The RenderScratch::tracks entry a snapshot track uses, or -1. */
int slotFor(size_t trackIndex, const ArrangementRenderer::Options& options, const RenderScratch& scratch) noexcept
{
    int slot = -1;
    if (options.trackSlots.empty())
        slot = static_cast<int>(trackIndex);
    else if (trackIndex < options.trackSlots.size())
        slot = options.trackSlots[trackIndex];
    return juce::isPositiveAndBelow(slot, static_cast<int>(scratch.tracks.size())) ? slot : -1;
}

/** The running devices of a snapshot track, or null. */
DeviceChain* chainFor(size_t trackIndex, const ArrangementRenderer::Options& options) noexcept
{
    return trackIndex < options.trackChains.size() ? options.trackChains[trackIndex] : nullptr;
}
} // namespace

// =============================================================================================
double ArrangementSnapshot::getEndSeconds() const noexcept
{
    double end = 0.0;
    for (const auto& t : tracks)
        for (const auto& r : t.regions)
            end = juce::jmax(end, r.getEndSeconds());
    return end;
}

int ArrangementSnapshot::indexOfTrack(const juce::Uuid& id) const noexcept
{
    for (size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].id == id)
            return static_cast<int>(i);
    return -1;
}

std::shared_ptr<const ArrangementSnapshot> ArrangementSnapshot::fromEdit(const model::Edit& edit)
{
    return create(edit.getSources(), edit.getTracks(), edit.getBeatGrid(), edit.getLoop(), edit.getMaster());
}

std::shared_ptr<const ArrangementSnapshot>
ArrangementSnapshot::create(const std::vector<model::Source>& sources, const std::vector<model::Track>& tracks,
                            const model::BeatGrid& grid, const model::LoopRegion& loop, const model::MasterMix& master)
{
    auto s = std::make_shared<ArrangementSnapshot>();
    s->secondsPerBeat = grid.secondsPerBeat();
    s->beatsPerBar = juce::jmax(1, grid.getBeatsPerBar());
    s->loop = loop;
    s->masterGain = ArrangementRenderer::volumeGain(master.volumeDb);
    s->masterDevices = master.devices;
    s->masterChainBypassed = master.chainBypassed;

    s->sources.reserve(sources.size());
    for (const auto& src : sources)
        s->sources.push_back({src.id, src.file});

    const auto sourceIndex = [&](const juce::Uuid& id)
    {
        for (size_t i = 0; i < sources.size(); ++i)
            if (sources[i].id == id)
                return static_cast<int>(i);
        return -1;
    };
    const auto sourceLengthOf = [&](int index) { return sources[static_cast<size_t>(index)].lengthSeconds; };

    [[maybe_unused]] const model::ClipTiming timing(grid);
    s->tracks.reserve(tracks.size());
    for (const auto& t : tracks)
    {
        Track track;
        track.id = t.id;
        track.gain = ArrangementRenderer::volumeGain(t.mix.volumeDb);
        track.pan = juce::jlimit(-1.0f, 1.0f, t.mix.pan);
        track.audible = model::Edit::isAudible(t, tracks);
        track.devices = t.devices;
        track.regions.reserve(t.clips.size());
        std::vector<const model::Clip*> regionClips; // the clip each region plays
        regionClips.reserve(t.clips.size());

        for (const auto& c : t.clips)
        {
            const auto index = sourceIndex(c.sourceId);
            if (c.getSourceLengthSeconds() <= 0.0 || index < 0)
                continue;

            // A region plays its source at the source's own speed, so a second of source audio is a second
            // of timeline (the region and crossfade maths below rely on it). Time-stretching changes this.
            jassert(juce::approximatelyEqual(timing.playbackRate(c), 1.0));

            Region r;
            r.sourceIndex = index;
            r.sourceStartSeconds = c.sourceStartSeconds;
            r.sourceEndSeconds = c.sourceEndSeconds;
            r.timelineStartSeconds = c.timelineStartBeats * s->secondsPerBeat;
            r.gain = juce::Decibels::decibelsToGain(c.gainDb, -100.0f);
            setFade(r.fadeInSeconds, r.fadeInShape, c.fadeIn.seconds, toShape(c.fadeIn.curve));
            setFade(r.fadeOutSeconds, r.fadeOutShape, c.fadeOut.seconds, toShape(c.fadeOut.curve));
            track.regions.push_back(r);
            regionClips.push_back(&c);
        }

        constexpr double tolerance = 1.0e-7;
        for (size_t i = 1; i < track.regions.size(); ++i)
        {
            auto& prev = track.regions[i - 1];
            auto& cur = track.regions[i];
            if (std::abs(prev.getEndSeconds() - cur.timelineStartSeconds) >= tolerance)
                continue; // a gap: each edge keeps its own fade

            const auto& prevClip = *regionClips[i - 1];
            const auto& curClip = *regionClips[i];
            const auto outgoing = prevClip.fadeOut.seconds; // inside prev, before the boundary
            const auto incoming = curClip.fadeIn.seconds;   // inside cur, after the boundary

            if (outgoing <= 0.0 && incoming <= 0.0)
            {
                // Two clips that continue the same audio at the same gain (e.g. an untouched split)
                // play as one: no fades between them, so the split is silent.
                const bool seamless = prev.sourceIndex == cur.sourceIndex &&
                                      std::abs(prev.sourceEndSeconds - cur.sourceStartSeconds) < tolerance &&
                                      juce::approximatelyEqual(prev.gain, cur.gain);
                if (seamless)
                {
                    prev.fadeOutSeconds = 0.0;
                    cur.fadeInSeconds = 0.0;
                }
                continue;
            }

            // A crossfade (see the class comment): each side plays on into the other from the audio
            // its source has beyond the clip's edge.
            const auto shape = toShape(incoming >= outgoing ? curClip.fadeIn.curve : prevClip.fadeOut.curve);
            const auto tail = juce::jmax(0.0, sourceLengthOf(prev.sourceIndex) - prev.sourceEndSeconds);
            const auto head = juce::jmax(0.0, cur.sourceStartSeconds);
            const auto after = juce::jmin(incoming, tail);
            const auto before = juce::jmin(outgoing, head);

            prev.sourceEndSeconds += after;
            setFade(prev.fadeOutSeconds, prev.fadeOutShape, outgoing + after, shape);
            cur.sourceStartSeconds -= before;
            cur.timelineStartSeconds -= before;
            setFade(cur.fadeInSeconds, cur.fadeInShape, before + incoming, shape);
        }

        s->tracks.push_back(std::move(track));
    }

    return s;
}

// =============================================================================================
void RenderScratch::prepare(int maxBlockSize, int numTrackSlots)
{
    trackBuffer.setSize(2, juce::jmax(1, maxBlockSize), false, true, false);
    tracks.assign(static_cast<size_t>(juce::jmax(0, numTrackSlots)), TrackMixState{});
    masterBuffer.setSize(2, juce::jmax(1, maxBlockSize), false, true, false);
    masterGain = 0.0f;
    masterStarted = false;
}

// =============================================================================================
std::pair<float, float> ArrangementRenderer::panGains(float pan) noexcept
{
    const auto gains = dsp::constantPowerBalance(pan);
    // At hard pan float cos(pi/2) leaves a tiny negative gain; make the far side exactly silent.
    return {juce::jmax(0.0f, gains.left), juce::jmax(0.0f, gains.right)};
}

float ArrangementRenderer::volumeGain(float volumeDb) noexcept
{
    return dsp::decibelsToGain(volumeDb, model::TrackMix::minVolumeDb);
}

double ArrangementRenderer::render(const ArrangementSnapshot& snapshot, SourceAudioList sources, RenderScratch& scratch,
                                   juce::AudioBuffer<float>& out, int startSample, int numSamples, double positionBeats,
                                   const Options& options) noexcept
{
    if (options.sampleRate <= 0.0 || snapshot.secondsPerBeat <= 0.0 || numSamples <= 0)
        return positionBeats;

    const int chunk = scratch.trackBuffer.getNumSamples();
    if (chunk <= 0 || scratch.trackBuffer.getNumChannels() < 2)
    {
        jassertfalse; // RenderScratch::prepare() wasn't called
        return positionBeats;
    }

    // Peaks cover the whole call, however many chunks it takes.
    for (size_t i = 0; i < snapshot.tracks.size(); ++i)
        if (const auto slot = slotFor(i, options, scratch); slot >= 0)
            scratch.tracks[static_cast<size_t>(slot)].peak = {0.0f, 0.0f};

    for (int done = 0; done < numSamples;)
    {
        const int n = juce::jmin(chunk, numSamples - done);
        positionBeats = renderBlock(snapshot, sources, scratch, out, startSample + done, n, positionBeats, options);
        done += n;
    }
    return positionBeats;
}

double ArrangementRenderer::renderBlock(const ArrangementSnapshot& snapshot, SourceAudioList sources,
                                        RenderScratch& scratch, juce::AudioBuffer<float>& out, int startSample,
                                        int numSamples, double positionBeats, const Options& options) noexcept
{
    const auto sr = options.sampleRate;
    const auto samplesPerBeat = snapshot.secondsPerBeat * sr;
    const double t = juce::jmax(0.0, positionBeats) * samplesPerBeat; // timeline position in samples
    const int numOutChannels = juce::jmin(2, out.getNumChannels());
    auto& trackBuffer = scratch.trackBuffer;

    // --- master gain: ramps from the last block's value like the track gains -------------------
    const auto masterTarget = juce::jmax(0.0f, snapshot.masterGain);
    if (!scratch.masterStarted)
    {
        scratch.masterGain = masterTarget;
        scratch.masterStarted = true;
    }
    const auto masterFrom = scratch.masterGain;
    scratch.masterGain = masterTarget;
    const bool masterSilent = masterFrom <= 0.0f && masterTarget <= 0.0f;

    // With a master processor the tracks are summed into the scratch master bus first, processed, then
    // added to `out`; without one they go straight to `out`.
    auto* master = options.master;
    if (master != nullptr && scratch.masterBuffer.getNumSamples() < numSamples)
    {
        jassertfalse; // RenderScratch::prepare() was given a smaller block size
        master = nullptr;
    }
    auto& mixBus = master != nullptr ? scratch.masterBuffer : out;
    const int mixStart = master != nullptr ? 0 : startSample;
    const int mixChannels = master != nullptr ? 2 : numOutChannels;
    if (master != nullptr)
        scratch.masterBuffer.clear(0, numSamples);

    // --- tracks -------------------------------------------------------------------------------
    for (size_t i = 0; i < snapshot.tracks.size(); ++i)
    {
        const auto& track = snapshot.tracks[i];
        const auto slot = slotFor(i, options, scratch);
        TrackMixState unslotted;
        auto& state = slot >= 0 ? scratch.tracks[static_cast<size_t>(slot)] : unslotted;

        const auto [panLeft, panRight] = panGains(track.pan);
        const std::array<float, 2> target{track.audible ? track.gain * panLeft : 0.0f,
                                          track.audible ? track.gain * panRight : 0.0f};
        if (!state.started)
        {
            state.gainLeft = target[0];
            state.gainRight = target[1];
            state.started = true;
        }
        const std::array<float, 2> from{state.gainLeft, state.gainRight};
        state.gainLeft = target[0];
        state.gainRight = target[1];

        // Silent before and after this block (or nothing to play): skip the work.
        const bool silent = from[0] <= 0.0f && from[1] <= 0.0f && target[0] <= 0.0f && target[1] <= 0.0f;
        if (silent || track.regions.empty() || numOutChannels == 0)
            continue;
        // With the master fully down nothing is heard, but the track meters still show the tracks.

        trackBuffer.clear(0, numSamples);
        float* trackLeft = trackBuffer.getWritePointer(0);
        float* trackRight = trackBuffer.getWritePointer(1);
        forEachSegment(snapshot, t, numSamples, samplesPerBeat, [&](int offset, int n, double t0)
                       { renderRegions(track, sources, trackLeft + offset, trackRight + offset, n, t0, sr); });

        // The track's devices, pre-fader.
        if (auto* chain = chainFor(i, options))
            chain->process(trackBuffer, 0, numSamples);

        for (int ch = 0; ch < 2; ++ch)
        {
            const auto c = static_cast<size_t>(ch);
            trackBuffer.applyGainRamp(ch, 0, numSamples, from[c], target[c]);
            state.peak[c] = juce::jmax(state.peak[c], trackBuffer.getMagnitude(ch, 0, numSamples));
            if (ch < mixChannels && !masterSilent)
                mixBus.addFromWithRamp(ch, mixStart, trackBuffer.getReadPointer(ch), numSamples, masterFrom,
                                       masterTarget);
        }
    }

    // --- master bus -----------------------------------------------------------------------------
    if (master != nullptr)
    {
        master->processMaster(scratch.masterBuffer, numSamples);
        for (int ch = 0; ch < numOutChannels; ++ch)
            out.addFrom(ch, startSample, scratch.masterBuffer, ch, 0, numSamples);
    }

    // --- metronome ----------------------------------------------------------------------------
    const auto end = forEachSegment(snapshot, t, numSamples, samplesPerBeat,
                                    [&](int offset, int n, double t0)
                                    {
                                        if (!options.metronome || numOutChannels == 0)
                                            return;
                                        float* left = out.getWritePointer(0, startSample + offset);
                                        float* right =
                                            numOutChannels > 1 ? out.getWritePointer(1, startSample + offset) : nullptr;
                                        renderMetronome(snapshot, left, right, n, t0, sr);
                                    });

    return end / samplesPerBeat;
}

void ArrangementRenderer::renderRegions(const ArrangementSnapshot::Track& track, SourceAudioList sources, float* outL,
                                        float* outR, int numSamples, double t0, double sampleRate) noexcept
{
    const auto sr = sampleRate;
    const auto t1 = t0 + numSamples;

    for (const auto& r : track.regions)
    {
        const auto cs = r.timelineStartSeconds * sr;
        const auto ce = cs + (r.sourceEndSeconds - r.sourceStartSeconds) * sr;
        if (ce <= t0)
            continue;
        if (cs >= t1)
            break; // regions are sorted

        if (!juce::isPositiveAndBelow(r.sourceIndex, static_cast<int>(sources.size())))
            continue;
        const auto* source = sources[static_cast<size_t>(r.sourceIndex)];
        if (source == nullptr || source->buffer.getNumSamples() <= 1 || source->buffer.getNumChannels() == 0 ||
            source->sampleRate <= 0.0)
            continue;

        const auto& src = source->buffer;
        const int srcLen = src.getNumSamples();
        const float* srcL = src.getReadPointer(0);
        const float* srcR = src.getNumChannels() > 1 ? src.getReadPointer(1) : srcL;
        const auto rateRatio = source->sampleRate / sr; // source samples per output sample

        const int i0 = juce::jmax(0, static_cast<int>(std::ceil(cs - t0)));
        const int i1 = juce::jmin(numSamples, static_cast<int>(std::ceil(ce - t0)));
        const auto srcBase = r.sourceStartSeconds * source->sampleRate;
        const auto fadeInLen = r.fadeInSeconds * sr;
        const auto fadeOutLen = r.fadeOutSeconds * sr;

        for (int i = i0; i < i1; ++i)
        {
            const auto T = t0 + i;
            const auto d = T - cs; // output samples into the clip

            // The fade-out is measured back from the region's end, mirroring the fade-in, so the two
            // sides of a crossfade (which share the same stretch) are exact complements.
            auto g = r.gain;
            if (d < fadeInLen)
                g *= dsp::fadeGainAt(r.fadeInShape, d, fadeInLen);
            if (ce - T < fadeOutLen)
                g *= dsp::fadeGainAt(r.fadeOutShape, ce - T, fadeOutLen);

            const auto pos = srcBase + d * rateRatio;
            const auto idx = static_cast<int>(std::floor(pos));
            if (idx < -1 || idx >= srcLen)
                continue;
            const auto frac = static_cast<float>(pos - idx);

            const float l0 = idx >= 0 ? srcL[idx] : 0.0f, r0 = idx >= 0 ? srcR[idx] : 0.0f;
            const float l1 = idx + 1 < srcLen ? srcL[idx + 1] : 0.0f;
            const float r1 = idx + 1 < srcLen ? srcR[idx + 1] : 0.0f;

            outL[i] += g * (l0 + frac * (l1 - l0));
            outR[i] += g * (r0 + frac * (r1 - r0));
        }
    }
}

void ArrangementRenderer::renderMetronome(const ArrangementSnapshot& snapshot, float* outL, float* outR, int numSamples,
                                          double t0, double sampleRate) noexcept
{
    const auto sr = sampleRate;
    const auto t1 = t0 + numSamples;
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

} // namespace gedit::engine
