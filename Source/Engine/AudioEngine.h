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

#include "Engine/ArrangementRenderer.h"
#include "Engine/DecodeJob.h"
#include "Engine/MasterBus.h"
#include "IO/AudioDecoder.h"
#include "IO/AudioFormats.h"
#include "Model/Edit.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <atomic>
#include <memory>
#include <optional>
#include <vector>

namespace gedit::engine
{

/** Plays the Edit's arrangement through the audio device, plus browser previews and a metronome.

    Each track runs through its devices (model::Track::devices) before its volume and pan, and the mix
    through the master devices after the master volume (see MasterBus for the meters and A/B). The
    devices are built off the audio thread and published with the arrangement; changing a device's
    settings updates the running effects in place.

    Every track is mixed with its volume, pan (see ArrangementRenderer::panGains), mute and solo;
    mixer changes ramp over one audio block so they don't click. Each source file is decoded into
    memory at the device rate; the engine keeps that audio for as long as the edit's undo history
    could bring a removed track back, so undo and redo play straight away.

    Public API is the contract the UI relies on: all methods are called from the message thread
    unless noted. Positions are timeline beats (0 = bar 1). */
class AudioEngine : private model::Edit::Listener
{
public:
    /** `formats` is the app's shared format registry; it must outlive the engine. */
    AudioEngine(model::Edit& edit, io::AudioFormats& formats);
    ~AudioEngine() override;

    /** The app's shared audio format registry (readers, wildcards, the manager thumbnails need). */
    io::AudioFormats& getAudioFormats() noexcept { return formats; }
    juce::AudioDeviceManager& getDeviceManager() noexcept { return deviceManager; }

    /** Decode the whole file into memory and make it the edit's source (calls edit.setSource).
        On failure returns a Result with a message to show the user and leaves the current source
        playing. On success stops playback and moves to beat 0. Decodes on the calling thread, so it
        blocks for a long file: the app loads files with TrackLoader instead. Message thread. */
    juce::Result loadSource(const juce::File& file);

    /** Decode `file` and add it to the edit on a new track (Edit::addTrackWithFile, undoable). Bar 1 of
        the file lands on `downbeatAtBeats` if given, otherwise on the first bar line it fits. Into an
        empty edit this behaves like loadSource (stops and moves to beat 0) but keeps undo history;
        otherwise playback carries on. On success `newTrackId` (if given) receives the track's id. On
        failure nothing changes and the message names the file. Decodes on the calling thread (see
        loadSource); the app uses TrackLoader. Message thread. */
    juce::Result addTrackFromFile(const juce::File& file, std::optional<double> downbeatAtBeats = std::nullopt,
                                  std::optional<int> insertIndex = std::nullopt, juce::Uuid* newTrackId = nullptr);

    /** A job that decodes `file` at the device rate, to run on a core::JobQueue. If the engine
        already has the file decoded at that rate the job is handed the audio and finishes at once.
        Message thread. */
    std::unique_ptr<DecodeJob> createDecodeJob(const juce::File& file) const;

    /** loadSource() with audio a DecodeJob made: keeps the audio, stops, moves to beat 0 and makes
        `file` the edit's only source (edit.setSource, which clears undo history). Message thread. */
    void loadDecodedSource(const juce::File& file, const DecodedSource& decoded);

    /** addTrackFromFile() with audio a DecodeJob made: keeps the audio and adds the track
        (Edit::addTrackWithFile, undoable). `insertIndex` must be in range. Returns the track's id.
        Into an empty edit it stops and moves to beat 0, like addTrackFromFile. Message thread. */
    juce::Uuid addDecodedTrack(const juce::File& file, const DecodedSource& decoded,
                               std::optional<double> downbeatAtBeats = std::nullopt,
                               std::optional<int> insertIndex = std::nullopt);

    /** Keep audio a DecodeJob made for `file`, so a source the caller is about to add to the edit plays
        without decoding again (e.g. stems: StemImporter). Changes nothing in the edit. Message thread. */
    void keepDecodedAudio(const juce::File& file, const DecodedSource& decoded);

    /** Decode every source a project uses, before Edit::loadProjectState. Each source's lengthSeconds
        and soundStartSeconds are replaced with the decoded ones. On failure nothing changes and the message names the
        file. Stops playback. Message thread. */
    juce::Result prepareProject(model::Edit::ProjectState& project);

    /** Starts the transport. From stop, the master loudness measurements start again
        (MasterBus::requestAutoReset). */
    void play();
    void stop();
    bool isPlaying() const noexcept;

    /** Current playhead. Safe to call from any thread. */
    double getPositionBeats() const noexcept;
    void setPositionBeats(double beats);

    void setMetronomeEnabled(bool enabled);
    bool isMetronomeEnabled() const noexcept;

    /** The Rubber Band engine warped and transposed clips play through: finer (R3, the default) or
        faster (R2, lighter on the CPU). Export always uses finer. A change restarts the audio device,
        which makes the stretchers. Message thread. */
    void setPlaybackStretchEngine(dsp::Stretcher::Engine engine);
    dsp::Stretcher::Engine getPlaybackStretchEngine() const noexcept;
    /** Warped or transposed regions that can play at once during playback (each a few megabytes). */
    static constexpr int playbackStretchVoices = 8;

    /** Audition a file from the browser, mixed over the arrangement. */
    void previewFile(const juce::File& file);
    /** Audition `source` (audio at `sourceSampleRate`) from `startSeconds`, mixed over the
        arrangement, in place of any preview; it stops by itself at the source's end. The source is
        read ahead on the preview thread, never the audio thread, so it may read files (e.g. a stem
        still being separated: StemPreview::createAudition). Returns false, playing nothing, without
        a source or an audio device. */
    bool previewSource(std::unique_ptr<juce::PositionableAudioSource> source, double sourceSampleRate,
                       double startSeconds = 0.0);
    void stopPreview();
    bool isPreviewing() const noexcept;
    /** Where the preview is, in seconds into its source (0 when nothing is previewing). */
    double getPreviewPosition() const;
    /** Changes every time a preview starts (previewFile or previewSource), so a caller can tell
        whether the preview playing now is the one it started. */
    juce::uint32 getPreviewSerial() const noexcept;

    /** Output peak level for meters, 0..1 (linear), decaying. channel 0 = left, 1 = right. */
    float getOutputLevel(int channel) const noexcept;
    /** A track's post-fader (after volume and pan) peak level for meters, linear (1 = 0 dBFS; it can
        go above 1 when a track is turned up), decaying like getOutputLevel. 0 for unknown tracks,
        for tracks that aren't heard (muted, or not soloed while another track is) and while the
        device is stopped. channel 0 = left, 1 = right. Any thread except the audio thread. */
    float getTrackLevel(const juce::Uuid& trackId, int channel) const noexcept;
    /** Loudness of the master bus while playing: the mastered output (after the master devices) and the
        original mix (before them), the devices' gain reduction and the A/B level-match gain. Any thread. */
    MasterMeters getMasterMeters() const noexcept;
    /** Start the master loudness measurements (integrated, range, true peak) again. They also restart by
        themselves on play from stop and, debounced, when the master chain changes. Any thread. */
    void resetMasterMeters() noexcept;
    /** Level-match the master A/B comparison (on by default; see MasterBus). Any thread. */
    void setLevelMatchEnabled(bool enabled) noexcept;
    bool isLevelMatchEnabled() const noexcept;
    /** Copy master samples into the spectrum taps (only while an analyser shows them). Any thread. */
    void setMasterSpectrumTapEnabled(bool enabled) noexcept;
    /** The newest `numSamples` mono samples going into (preChain) or coming out of (postChain) the
        master devices; false if not available this time (see MasterBus::readSpectrumTap). Any thread
        except the audio thread. */
    bool readMasterSpectrum(MasterBus::TapPoint point, float* destination, int numSamples) const noexcept;
    /** The sample rate the master bus runs at. Any thread. */
    double getMasterSampleRate() const noexcept;
    /** The gain reduction of the master device in slot `slotIndex` (dB, 0 or negative). Any thread. */
    float getMasterDeviceGainReductionDb(int slotIndex) const noexcept;
    /** Audio callback CPU load, 0..1. */
    double getCpuUsage() const;

    /** The arrangement exactly as playback renders it: the snapshot last handed to the audio thread
        and the decoded audio of each of its sources. Lets offline views of the mix (the overview)
        drive the same renderer without decoding anything again. */
    struct PlaybackAudio
    {
        std::shared_ptr<const ArrangementSnapshot> snapshot;
        /** Parallel to snapshot->sources; null where a file couldn't be decoded. */
        std::vector<std::shared_ptr<const SourceAudio>> audio;
    };
    /** See PlaybackAudio. Up to date with the edit once its listeners have heard of a change.
        Message thread. */
    PlaybackAudio getPlaybackAudio() const;

private:
    void editChanged() override;

    model::Edit& edit;
    io::AudioFormats& formats;
    io::AudioDecoder decoder;
    juce::AudioDeviceManager deviceManager;

    // Implementation detail; the engine implementation owns everything below.
    std::atomic<double> positionBeats{0.0};
    std::atomic<bool> playing{false}, metronome{false}, previewing{false};
    std::atomic<bool> fasterStretch{false};

    /** Audio callback, snapshot publishing, source decoding and preview playback (AudioEngine.cpp). */
    class Impl;
    std::unique_ptr<Impl> impl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioEngine)
};

} // namespace gedit::engine
