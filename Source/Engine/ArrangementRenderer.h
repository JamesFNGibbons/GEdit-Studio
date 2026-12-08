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

#pragma once

#include "DSP/Primitives/Fade.h"
#include "DSP/Stretch/Stretcher.h"
#include "Model/Edit.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace gedit::engine
{

class DeviceChain;

/** Decoded source audio held in memory. Stereo. */
struct SourceAudio
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0;
};

/** The audio a render plays, indexed like ArrangementSnapshot::sources. A null entry (or a missing
    one) renders that source's clips as silence. */
using SourceAudioList = std::span<const SourceAudio* const>;

/** Length of the short linear fade at every hard cut, so clip edges don't click. */
inline constexpr double antiClickFadeSeconds = 0.003;

/** Immutable copy of everything the audio thread needs from the Edit to render the arrangement.
    Built on the message thread on every edit change, then handed to the audio thread.

    Crossfades: where a clip starts exactly where the previous clip on its track ends and either
    has a fade at that boundary, the two crossfade. The left clip's fade-out (length A, inside it)
    and the right clip's fade-in (length B, inside it) make one crossfade over [boundary - A,
    boundary + B]: the left clip plays on past its end for B from its source, and the right clip
    starts A early from its source, so each fades across the whole stretch with the same curve
    (the longer fade's; the incoming one's on a tie). Where a source has less audio than that
    beyond the clip's edge, that clip extends only as far as it can and fades over the shorter
    stretch, so nothing ever cuts off mid-fade. The model keeps clips non-overlapping; only the
    snapshot's regions overlap.

    Warped and transposed clips (issues #32 and #33): a region plays its source at `playbackRate`
    (source seconds per timeline second, from model::ClipTiming) and `pitchScale`. Its times and fades
    are in timeline seconds; source times are in source seconds. A clip with warp markers becomes one
    region per stretch of constant rate, joined without fades, and played by one continuous stretch
    voice (see Region::warpSegment). */
struct ArrangementSnapshot
{
    /** A source the arrangement uses. Regions refer to it by its index in `sources`. */
    struct SourceRef
    {
        juce::Uuid id;
        juce::File file;
    };

    /** What the renderer plays for one clip. Its times include any crossfade overlap (see create()),
        and its fades are resolved: a clip's own fade, the anti-click fade at a hard cut, or none
        where a clip seamlessly continues its neighbour. */
    struct Region
    {
        int sourceIndex = 0; // into ArrangementSnapshot::sources
        double sourceStartSeconds = 0.0;
        double sourceEndSeconds = 0.0;
        double timelineStartSeconds = 0.0;
        float gain = 1.0f; // linear (the clip gain)
        /** Fade-in from the region's start: 0 when the clip seamlessly continues the previous one. */
        double fadeInSeconds = antiClickFadeSeconds;
        dsp::FadeShape fadeInShape = dsp::FadeShape::linear;
        /** Fade-out ending at the region's end: 0 when the next clip seamlessly continues this one. */
        double fadeOutSeconds = antiClickFadeSeconds;
        dsp::FadeShape fadeOutShape = dsp::FadeShape::linear;

        /** The clip it plays (several regions share one when the clip has warp markers). */
        juce::Uuid clipId;
        /** Seconds of source audio per second of timeline: exactly 1 for a clip at source speed. */
        double playbackRate = 1.0;
        /** Frequency ratio of the pitch shift: exactly 1 for none. */
        double pitchScale = 1.0;
        bool preserveFormants = false;
        /** Played through a dsp::Stretcher (the rate isn't 1 or the pitch is shifted); otherwise read
            straight from the source, as before stretching existed. The regions of one clip with warp
            markers are all stretched if any is. */
        bool stretched = false;

        /** A clip with warp markers (issue #34) plays as a run of regions in a row, one per stretch of
            constant rate: this region's place in its run, and the run's length (1 for any other clip).
            One stretch voice plays the whole run and changes its ratio as its input reaches each
            marker, rather than starting again, so markers don't click. */
        int warpSegment = 0;
        int warpSegments = 1;
        /** Identifies the run's whole mapping (each region's source start, timeline start and rate,
            the pitch and formants): a stretch voice keeps playing it only while this is unchanged. */
        std::uint64_t mappingId = 0;

        /** Seconds of timeline the region covers. */
        double getTimelineLengthSeconds() const noexcept
        {
            return (sourceEndSeconds - sourceStartSeconds) / playbackRate;
        }
        double getEndSeconds() const noexcept { return timelineStartSeconds + getTimelineLengthSeconds(); }
    };

    /** One track: its clips and mixer settings, resolved for the renderer. */
    struct Track
    {
        juce::Uuid id;
        /** Sorted by timeline start. Only regions crossfading at a shared boundary overlap. */
        std::vector<Region> regions;
        float gain = 1.0f;   // linear, from the track volume (0 at or below TrackMix::minVolumeDb)
        float pan = 0.0f;    // -1 (left) .. +1 (right); see ArrangementRenderer::panGains
        bool audible = true; // model::Edit::isAudible: mute and solo already applied
        /** The track's devices (processed pre-fader). The snapshot only carries the settings: the
            running effects are DeviceChains, passed to the renderer in Options::trackChains. */
        model::EffectChainState devices;
    };

    std::vector<SourceRef> sources;
    std::vector<Track> tracks; // in the edit's order
    double secondsPerBeat = 0.5;
    int beatsPerBar = 4;
    model::LoopRegion loop;
    float masterGain = 1.0f; // linear, from the master volume (0 at or below TrackMix::minVolumeDb)
    /** The master devices and the A/B switch (true: the chain is bypassed), as settings. */
    model::EffectChainState masterDevices;
    bool masterChainBypassed = false;

    /** End of the last region on any track (audible or not), in timeline seconds. */
    double getEndSeconds() const noexcept;
    /** Index of a track in `tracks`, or -1. */
    int indexOfTrack(const juce::Uuid& id) const noexcept;
    /** True if any region is played through a stretcher (so a render needs stretch voices). */
    bool hasStretchedRegions() const noexcept;

    static std::shared_ptr<const ArrangementSnapshot> fromEdit(const model::Edit& edit);
    /** Clips whose source isn't in `sources`, and empty clips, are left out. */
    static std::shared_ptr<const ArrangementSnapshot> create(const std::vector<model::Source>& sources,
                                                             const std::vector<model::Track>& tracks,
                                                             const model::BeatGrid& grid, const model::LoopRegion& loop,
                                                             const model::MasterMix& master = {});
};

/** Per-track state the renderer carries from one block to the next: the gains it last applied (so
    volume, pan and mute changes ramp instead of stepping) and the track's peak in the last render()
    call. Lives in RenderScratch. */
struct TrackMixState
{
    float gainLeft = 0.0f, gainRight = 0.0f;
    bool started = false;                  // false: the next block starts at its target gains, no ramp
    std::array<float, 2> peak{0.0f, 0.0f}; // post-fader peak of the last render() call, linear
};

/** How a RenderScratch prepares its stretch voices (see RenderScratch::stretchVoices). */
struct StretchSettings
{
    /** How many stretched regions can play at once (two per crossfade between stretched clips).
        0: none, so stretched regions play varispeed (rate and pitch change together). Each voice is a
        Rubber Band instance of a few megabytes. */
    int voices = 0;
    /** The playback setting (engine.stretchEngine) chooses; export always uses finer. */
    dsp::Stretcher::Engine engine = dsp::Stretcher::Engine::finer;
    /** The rate the render runs at. */
    double sampleRate = 44100.0;

    /** For an offline render (export, previews) of `snapshot`: the finer engine, and voices for two
        stretched regions per track (a crossfade), up to 32; none if nothing is stretched. Any thread. */
    static StretchSettings forOfflineRender(const ArrangementSnapshot& snapshot, double sampleRate) noexcept;
};

/** A stretcher playing one region for one track, and where it has got to. Lives in RenderScratch. */
struct StretchVoice
{
    dsp::Stretcher stretcher;

    // The region it is playing (a region with the same values in a new snapshot carries on).
    static constexpr int noOwner = std::numeric_limits<int>::min();
    int owner = noOwner; ///< the track slot (or -1 - track index for a track without one)
    juce::Uuid clipId;
    int sourceIndex = -1;
    double sourceStartSeconds = 0.0;
    double timelineStartSeconds = 0.0;
    double playbackRate = 1.0;
    double pitchScale = 1.0;
    bool preserveFormants = false;
    /** The Region::mappingId of the region (or run of a warped clip's regions) it plays. */
    std::uint64_t mappingId = 0;
    /** Which region of that run its input is in (a hint for the next search). */
    int warpSegment = 0;

    /** The timeline sample its next output sample plays at; anything else (a seek, a loop wrap) re-primes it. */
    double nextTimelineSample = -1.0;
    /** The source sample its next input sample is read from. */
    juce::int64 readPosition = 0;
    /** RenderScratch::blockCounter when it last played: the least recently used voice is reused. */
    juce::uint64 lastUsed = 0;
};

/** Working memory for ArrangementRenderer::render, allocated up front (prepare) so rendering never
    allocates. One per render path (the audio callback has one, each offline render its own). Owned by
    whoever drives the renderer; use from one thread at a time. */
struct RenderScratch
{
    /** A track's audio before it is mixed in. render() works in chunks of at most this many samples. */
    juce::AudioBuffer<float> trackBuffer;
    /** Mix state per track slot (see ArrangementRenderer::Options::trackSlots). */
    std::vector<TrackMixState> tracks;
    /** The master gain applied by the last block, so master volume changes ramp too. */
    float masterGain = 0.0f;
    bool masterStarted = false; ///< false: the next block starts at the target master gain, no ramp
    /** The track mix of one chunk, when the master is processed (Options::master). */
    juce::AudioBuffer<float> masterBuffer;

    /** The stretchers for warped and transposed regions: a pool shared by every track, each voice
        taken by the region it plays and given back when that region stops playing (the least recently
        used is reused), so a region keeps its stretcher from block to block. A pool rather than one
        per track slot: the engine has 256 slots, and a stretcher is a few megabytes. */
    std::vector<std::unique_ptr<StretchVoice>> stretchVoices;
    /** One chunk of a stretcher's output, before its gain and fades. */
    juce::AudioBuffer<float> stretchBuffer;
    /** Counts renderBlock calls, for StretchVoice::lastUsed. */
    juce::uint64 blockCounter = 0;

    /** Allocate for chunks of up to `maxBlockSize` samples and `numTrackSlots` tracks, and reset every
        track's state; `stretch` says how many stretch voices to make, with which engine and at what
        rate (existing voices with the same settings are kept, just reset). Not on the audio thread. */
    void prepare(int maxBlockSize, int numTrackSlots, const StretchSettings& stretch = StretchSettings());
};

/** Processes the master bus: the sum of every track after the master volume, before the metronome.
    The audio callback's implementation also meters it and runs the A/B switch; an offline render's just
    runs the master DeviceChain. Called by ArrangementRenderer once per chunk. */
struct MasterProcessor
{
    virtual ~MasterProcessor() = default;
    /** Process the first `numSamples` samples of the stereo `mix` in place. Real-time safe. */
    virtual void processMaster(juce::AudioBuffer<float>& mix, int numSamples) noexcept = 0;
};

/** Renders and mixes the arrangement into a buffer. Pure and allocation-free: everything it needs
    comes in as arguments, so it can run on the audio thread and be unit-tested offline, and offline
    rendering (OfflineRenderer) runs exactly the same code as playback.

    Each track is rendered into RenderScratch::trackBuffer, scaled by its volume and pan, measured
    (post-fader peak, into its TrackMixState) and added to the output scaled by the master volume
    (so track meters don't move with the master fader). Gain changes between calls ramp linearly
    across the next call's samples, so moving a fader or muting a track doesn't click; a track that
    isn't heard ramps down once and is then skipped. The metronome is not affected by the master
    volume. */
class ArrangementRenderer
{
public:
    static constexpr double fadeSeconds = antiClickFadeSeconds;
    static constexpr double clickSeconds = 0.03;
    static constexpr float clickLevel = 0.35f;

    struct Options
    {
        double sampleRate = 44100.0;
        bool metronome = false;
        /** Which RenderScratch::tracks entry each snapshot track uses (-1 or out of range: none, so no
            ramp and no peak). Empty means track i uses entry i. The audio engine keeps each track in
            the same slot across snapshots so its ramp and meter carry over when tracks are added,
            removed or moved. */
        std::span<const int> trackSlots{};
        /** The running devices of each snapshot track (parallel to snapshot.tracks; null or missing:
            none). Each track's chain runs on its audio before the volume and pan. */
        std::span<DeviceChain* const> trackChains{};
        /** The master bus processor, or null for none (the mix goes straight to the output). */
        MasterProcessor* master = nullptr;
    };

    /** The pan law: dsp::constantPowerBalance, a stereo balance built on the sin/cos constant-power
        law (the same one GainEffect uses). At the centre both channels are at exactly unity (0 dB).
        Panning leaves the near channel at unity and fades the opposite one along the constant-power
        curve scaled to unity at the centre: sqrt(2) * cos((|pan| + 1) * pi/4), so about -5.3 dB at
        half pan and silent at hard pan. It never boosts, so a centred track at 0 dB plays exactly as
        its clips. Returns {left gain, right gain}. Any thread. */
    static std::pair<float, float> panGains(float pan) noexcept;

    /** Linear gain for a track volume in dB: 0 at or below model::TrackMix::minVolumeDb. Any thread. */
    static float volumeGain(float volumeDb) noexcept;

    /** Adds `numSamples` samples of the mixed arrangement, starting at `positionBeats`, into channels
        0 and 1 of `out` (from `startSample`; a mono `out` gets the left channel), and stores each
        track's post-fader peak over the whole call in its TrackMixState. `scratch` must have been
        prepared. Handles loop wrapping sample-accurately. Returns the playhead position after the
        block. Real-time safe. */
    static double render(const ArrangementSnapshot& snapshot, SourceAudioList sources, RenderScratch& scratch,
                         juce::AudioBuffer<float>& out, int startSample, int numSamples, double positionBeats,
                         const Options& options) noexcept;

private:
    /** render() for at most scratch.trackBuffer's length. */
    static double renderBlock(const ArrangementSnapshot&, SourceAudioList, RenderScratch&,
                              juce::AudioBuffer<float>& out, int startSample, int numSamples, double positionBeats,
                              const Options&) noexcept;

    /** Adds a track's regions for a stretch with no loop wrap: output sample i is timeline sample
        t0 + i. Stretched regions play through the scratch's stretch voices, owned by `owner` (see
        StretchVoice::owner). */
    static void renderRegions(const ArrangementSnapshot::Track&, SourceAudioList, RenderScratch&, int owner,
                              float* outL, float* outR, int numSamples, double t0, double sampleRate) noexcept;

    /** Adds metronome clicks for a stretch with no loop wrap. outR may be null. */
    static void renderMetronome(const ArrangementSnapshot&, float* outL, float* outR, int numSamples, double t0,
                                double sampleRate) noexcept;
};

} // namespace gedit::engine
