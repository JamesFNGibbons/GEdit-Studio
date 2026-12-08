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
#include <cstdint>
#include <cstring>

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

/** Folds a value into a hash (Region::mappingId): its exact bits, so any change gives another id. */
std::uint64_t mixHash(std::uint64_t hash, double value) noexcept
{
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    hash ^= bits + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2);
    return hash * 0x100000001b3ull;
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

StretchSettings StretchSettings::forOfflineRender(const ArrangementSnapshot& snapshot, double sampleRate) noexcept
{
    StretchSettings settings;
    settings.engine = dsp::Stretcher::Engine::finer;
    settings.sampleRate = sampleRate;
    settings.voices =
        snapshot.hasStretchedRegions() ? juce::jlimit(2, 32, 2 * static_cast<int>(snapshot.tracks.size())) : 0;
    return settings;
}

bool ArrangementSnapshot::hasStretchedRegions() const noexcept
{
    for (const auto& t : tracks)
        for (const auto& r : t.regions)
            if (r.stretched)
                return true;
    return false;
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

    const model::ClipTiming timing(grid);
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

            // One region per stretch of constant rate: the whole clip unless it has warp markers. A clip
            // at source speed has a rate of exactly 1, so its region is what it was before stretching.
            const auto pitchScale =
                c.isTransposed() ? dsp::Stretcher::pitchScaleFor(c.transposeSemitones, c.cents) : 1.0;
            timing.forEachSegment(c,
                                  [&](const model::ClipTiming::Segment& segment)
                                  {
                                      const auto rate = segment.sourceSecondsPerBeat / s->secondsPerBeat;
                                      Region r;
                                      r.sourceIndex = index;
                                      r.clipId = c.id;
                                      r.sourceStartSeconds = segment.sourceStartSeconds;
                                      r.sourceEndSeconds = segment.sourceEndSeconds;
                                      r.timelineStartSeconds = segment.timelineStartBeats * s->secondsPerBeat;
                                      r.gain = juce::Decibels::decibelsToGain(c.gainDb, -100.0f);
                                      r.playbackRate = std::abs(rate - 1.0) < 1.0e-12 || !(rate > 0.0) ? 1.0 : rate;
                                      r.pitchScale = pitchScale;
                                      r.preserveFormants = c.preserveFormants;
                                      r.stretched = !juce::exactlyEqual(r.playbackRate, 1.0) || c.isTransposed();

                                      // The clip's fades are seconds of its audio; the region's are seconds of timeline.
                                      // Between the regions of one clip there are none.
                                      if (segment.sourceStartSeconds <= c.sourceStartSeconds)
                                          setFade(r.fadeInSeconds, r.fadeInShape, c.fadeIn.seconds / r.playbackRate,
                                                  toShape(c.fadeIn.curve));
                                      else
                                          r.fadeInSeconds = 0.0;
                                      if (segment.sourceEndSeconds >= c.sourceEndSeconds)
                                          setFade(r.fadeOutSeconds, r.fadeOutShape, c.fadeOut.seconds / r.playbackRate,
                                                  toShape(c.fadeOut.curve));
                                      else
                                          r.fadeOutSeconds = 0.0;
                                      track.regions.push_back(r);
                                      regionClips.push_back(&c);
                                  });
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
            if (&prevClip == &curClip)
                continue; // two stretches of one warped clip: already joined without fades

            // In timeline seconds (a clip's fades are seconds of its audio).
            const auto outgoing = prevClip.fadeOut.seconds / prev.playbackRate; // inside prev, before the boundary
            const auto incoming = curClip.fadeIn.seconds / cur.playbackRate;    // inside cur, after the boundary

            if (outgoing <= 0.0 && incoming <= 0.0)
            {
                // Two clips that continue the same audio at the same gain and stretch (e.g. an untouched
                // split) play as one: no fades between them, so the split is silent.
                const bool seamless = prev.sourceIndex == cur.sourceIndex &&
                                      std::abs(prev.sourceEndSeconds - cur.sourceStartSeconds) < tolerance &&
                                      juce::approximatelyEqual(prev.gain, cur.gain) &&
                                      juce::exactlyEqual(prev.playbackRate, cur.playbackRate) &&
                                      juce::exactlyEqual(prev.pitchScale, cur.pitchScale) &&
                                      prev.preserveFormants == cur.preserveFormants;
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
            // The audio each source has beyond the clip's edge, as timeline seconds at the clip's rate.
            const auto tail =
                juce::jmax(0.0, sourceLengthOf(prev.sourceIndex) - prev.sourceEndSeconds) / prev.playbackRate;
            const auto head = juce::jmax(0.0, cur.sourceStartSeconds) / cur.playbackRate;
            const auto after = juce::jmin(incoming, tail);
            const auto before = juce::jmin(outgoing, head);

            prev.sourceEndSeconds += after * prev.playbackRate;
            setFade(prev.fadeOutSeconds, prev.fadeOutShape, outgoing + after, shape);
            cur.sourceStartSeconds -= before * cur.playbackRate;
            cur.timelineStartSeconds -= before;
            setFade(cur.fadeInSeconds, cur.fadeInShape, before + incoming, shape);
        }

        // Runs of one warped clip's regions: one voice plays a run straight through (see
        // Region::warpSegment), so every region of it is stretched if any is, and they share an id
        // for the whole mapping.
        for (size_t first = 0; first < track.regions.size();)
        {
            auto end = first + 1;
            while (end < track.regions.size() && regionClips[end] == regionClips[first])
                ++end;

            const auto& head = track.regions[first];
            auto id = mixHash(mixHash(0xcbf29ce484222325ull, head.pitchScale), head.preserveFormants ? 1.0 : 0.0);
            id = mixHash(id, static_cast<double>(head.sourceIndex));
            bool anyStretched = false;
            for (auto k = first; k < end; ++k)
            {
                const auto& r = track.regions[k];
                id = mixHash(mixHash(mixHash(id, r.sourceStartSeconds), r.timelineStartSeconds), r.playbackRate);
                anyStretched = anyStretched || r.stretched;
            }
            for (auto k = first; k < end; ++k)
            {
                auto& r = track.regions[k];
                r.warpSegment = static_cast<int>(k - first);
                r.warpSegments = static_cast<int>(end - first);
                r.mappingId = id;
                r.stretched = anyStretched;
            }
            first = end;
        }

        s->tracks.push_back(std::move(track));
    }

    return s;
}

// =============================================================================================
void RenderScratch::prepare(int maxBlockSize, int numTrackSlots, const StretchSettings& stretch)
{
    const auto block = juce::jmax(1, maxBlockSize);
    trackBuffer.setSize(2, block, false, true, false);
    tracks.assign(static_cast<size_t>(juce::jmax(0, numTrackSlots)), TrackMixState{});
    masterBuffer.setSize(2, block, false, true, false);
    masterGain = 0.0f;
    masterStarted = false;

    // Stretch voices: kept if they match (Stretcher::prepare then only resets them), so restarting the
    // audio device doesn't rebuild them.
    stretchVoices.resize(static_cast<size_t>(juce::jmax(0, stretch.voices)));
    for (auto& voice : stretchVoices)
    {
        if (voice == nullptr)
            voice = std::make_unique<StretchVoice>();
        voice->stretcher.prepare(block, 2, stretch.sampleRate, stretch.engine);
        voice->owner = StretchVoice::noOwner;
        voice->clipId = juce::Uuid::null();
        voice->nextTimelineSample = -1.0;
        voice->lastUsed = 0;
    }
    stretchBuffer.setSize(2, stretchVoices.empty() ? 1 : block, false, true, false);
    blockCounter = 0;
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
    ++scratch.blockCounter; // stretch voices used in this block aren't reused by another region in it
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
        const auto owner = slot >= 0 ? slot : -1 - static_cast<int>(i);
        forEachSegment(
            snapshot, t, numSamples, samplesPerBeat, [&](int offset, int n, double t0)
            { renderRegions(track, sources, scratch, owner, trackLeft + offset, trackRight + offset, n, t0, sr); });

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

namespace
{
/** A region's gain at output sample T, `d` samples into it: its clip gain and its fades. The fade-out
    is measured back from the region's end, mirroring the fade-in, so the two sides of a crossfade
    (which share the same stretch) are exact complements. */
inline float regionGainAt(const ArrangementSnapshot::Region& r, double d, double toEnd, double fadeInLen,
                          double fadeOutLen) noexcept
{
    auto g = r.gain;
    if (d < fadeInLen)
        g *= dsp::fadeGainAt(r.fadeInShape, d, fadeInLen);
    if (toEnd < fadeOutLen)
        g *= dsp::fadeGainAt(r.fadeOutShape, toEnd, fadeOutLen);
    return g;
}

/** Feeds a stretcher from a source's audio, from a position that moves on as it reads (silence
    outside the audio). */
struct SourceReader final : dsp::Stretcher::SampleSource
{
    SourceReader(const float* leftChannel, const float* rightChannel, int numSourceSamples,
                 juce::int64& readPosition) noexcept
        : left(leftChannel),
          right(rightChannel),
          length(numSourceSamples),
          position(readPosition)
    {
    }

    void read(float* const* channels, int numChannels, int numSamples) noexcept override
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const auto p = position + i;
            const bool inside = p >= 0 && p < length;
            const auto index = inside ? static_cast<int>(p) : 0;
            channels[0][i] = inside ? left[index] : 0.0f;
            if (numChannels > 1)
                channels[1][i] = inside ? right[index] : 0.0f;
        }
        position += numSamples;
    }

    /** For a warped clip's run of regions (Region::warpSegment): the stretch follows the region the
        input has reached. Rubber Band applies a ratio to the input it analyses next, which trails what
        has been read by about the lead-in, so the ratio changes when that point crosses a marker. */
    int prepareRead(dsp::Stretcher& stretcher, int numSamples) noexcept override
    {
        if (run == nullptr || runLength <= 1)
            return numSamples;

        const auto analysed = static_cast<double>(position - trail);
        auto k = juce::jlimit(0, runLength - 1, *segment);
        while (k + 1 < runLength && analysed >= startSampleOf(k + 1))
            ++k;
        while (k > 0 && analysed < startSampleOf(k))
            --k;
        *segment = k;
        stretcher.setTimeRatio(outputRate / (sourceRate * run[k].playbackRate));

        // Read no further than the next marker, so the change lands on it.
        if (k + 1 < runLength)
        {
            const auto toNext = static_cast<int>(std::ceil(startSampleOf(k + 1) - analysed));
            if (toNext >= 1)
                return juce::jmin(numSamples, toNext);
        }
        return numSamples;
    }

    /** Follow a warped clip's run of `count` regions from `first` (see prepareRead). */
    void followRun(const ArrangementSnapshot::Region* first, int count, double sourceSampleRate,
                   double outputSampleRate, int analysisTrail, int& segmentHint) noexcept
    {
        run = first;
        runLength = count;
        sourceRate = sourceSampleRate;
        outputRate = outputSampleRate;
        trail = analysisTrail;
        segment = &segmentHint;
    }

    const float* left;
    const float* right;
    int length;
    juce::int64& position;

private:
    double startSampleOf(int k) const noexcept { return run[k].sourceStartSeconds * sourceRate; }

    const ArrangementSnapshot::Region* run = nullptr;
    int runLength = 0;
    double sourceRate = 44100.0, outputRate = 44100.0;
    int trail = 0;
    int* segment = nullptr;
};

bool playsRegion(const StretchVoice& v, int owner, const ArrangementSnapshot::Region& r) noexcept
{
    // The mapping id covers the run's positions, rates, pitch and formants.
    return v.owner == owner && v.clipId == r.clipId && v.sourceIndex == r.sourceIndex && v.mappingId == r.mappingId;
}

/** The stretch voice playing a region: the one already playing it, or the least recently used one
    not used in this block, taken over for it. Null if every voice is busy. */
StretchVoice* voiceFor(RenderScratch& scratch, int owner, const ArrangementSnapshot::Region& r) noexcept
{
    StretchVoice* spare = nullptr;
    for (auto& voice : scratch.stretchVoices)
    {
        if (playsRegion(*voice, owner, r))
            return voice.get();
        if (voice->lastUsed < scratch.blockCounter && (spare == nullptr || voice->lastUsed < spare->lastUsed))
            spare = voice.get();
    }
    if (spare == nullptr || !spare->stretcher.isPrepared())
        return nullptr;

    spare->owner = owner;
    spare->clipId = r.clipId;
    spare->sourceIndex = r.sourceIndex;
    spare->sourceStartSeconds = r.sourceStartSeconds;
    spare->timelineStartSeconds = r.timelineStartSeconds;
    spare->playbackRate = r.playbackRate;
    spare->pitchScale = r.pitchScale;
    spare->preserveFormants = r.preserveFormants;
    spare->mappingId = r.mappingId;
    spare->warpSegment = r.warpSegment;
    spare->nextTimelineSample = -1.0; // primed on first use
    return spare;
}
} // namespace

void ArrangementRenderer::renderRegions(const ArrangementSnapshot::Track& track, SourceAudioList sources,
                                        RenderScratch& scratch, int owner, float* outL, float* outR, int numSamples,
                                        double t0, double sampleRate) noexcept
{
    const auto sr = sampleRate;
    const auto t1 = t0 + numSamples;

    for (const auto& r : track.regions)
    {
        const auto cs = r.timelineStartSeconds * sr;
        const auto ce = cs + (r.sourceEndSeconds - r.sourceStartSeconds) / r.playbackRate * sr;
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
        if (i1 <= i0)
            continue;

        // --- stretched: through a stretch voice, its output faded in timeline time ---------------
        auto* voice = r.stretched ? voiceFor(scratch, owner, r) : nullptr;
        if (voice != nullptr)
        {
            const auto first = t0 + i0;
            // Within a warped clip's run the next region carries straight on from the last (their
            // edges may round to neighbouring samples).
            const auto continuity = r.warpSegment > 0 ? 1.0 + 1.0e-6 : 1.0e-6;
            if (!(std::abs(voice->nextTimelineSample - first) < continuity))
            {
                // A new region, a seek or a loop wrap: start again from the source position under
                // `first`. The stretcher's lead-in comes from the audio before it, so it starts cleanly.
                const auto sourceSeconds = r.sourceStartSeconds + (first - cs) / sr * r.playbackRate;
                // Rubber Band keeps the source's sample rate: its output is read at the output rate, so
                // the time ratio and pitch make up the difference.
                const auto timeRatio = sr / (source->sampleRate * r.playbackRate);
                const auto pitch = r.pitchScale * source->sampleRate / sr;
                const auto leadIn = voice->stretcher.reset(timeRatio, pitch, r.preserveFormants);
                voice->readPosition =
                    static_cast<juce::int64>(std::llround(sourceSeconds * source->sampleRate)) - leadIn;
                voice->warpSegment = r.warpSegment;
            }

            SourceReader reader(srcL, srcR, srcLen, voice->readPosition);
            // A warped clip's run: the regions sit together in the track, this one warpSegment along.
            const auto index = static_cast<int>(&r - track.regions.data());
            if (r.warpSegments > 1 && r.warpSegment <= index &&
                index - r.warpSegment + r.warpSegments <= static_cast<int>(track.regions.size()))
                reader.followRun(&r - r.warpSegment, r.warpSegments, source->sampleRate, sr,
                                 voice->stretcher.getLeadIn(), voice->warpSegment);
            const auto piece =
                juce::jmax(1, juce::jmin(scratch.stretchBuffer.getNumSamples(), voice->stretcher.getMaxBlockSize()));
            float* stretched[] = {scratch.stretchBuffer.getWritePointer(0), scratch.stretchBuffer.getWritePointer(1)};
            for (int done = i0; done < i1;)
            {
                const auto n = juce::jmin(piece, i1 - done);
                voice->stretcher.process(stretched, n, reader);
                for (int k = 0; k < n; ++k)
                {
                    const auto i = done + k;
                    const auto T = t0 + i;
                    const auto g = regionGainAt(r, T - cs, ce - T, fadeInLen, fadeOutLen);
                    outL[i] += g * stretched[0][k];
                    outR[i] += g * stretched[1][k];
                }
                done += n;
            }
            voice->nextTimelineSample = t0 + i1;
            voice->lastUsed = scratch.blockCounter;
            continue;
        }

        // --- straight from the source (a stretched region with no voice free plays varispeed) ----
        const auto step = rateRatio * r.playbackRate; // source samples per output sample
        for (int i = i0; i < i1; ++i)
        {
            const auto T = t0 + i;
            const auto d = T - cs; // output samples into the clip
            const auto g = regionGainAt(r, d, ce - T, fadeInLen, fadeOutLen);

            const auto pos = srcBase + d * step;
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
