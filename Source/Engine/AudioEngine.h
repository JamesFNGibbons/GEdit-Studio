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

#include "IO/AudioDecoder.h"
#include "IO/AudioFormats.h"
#include "Model/Edit.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <atomic>
#include <memory>
#include <optional>

namespace gedit::engine
{

/** Plays the Edit's arrangement through the audio device, plus browser previews and a metronome.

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
        playing. On success stops playback and moves to beat 0. Message thread. */
    juce::Result loadSource(const juce::File& file);

    /** Decode `file` and add it to the edit on a new track (Edit::addTrackWithFile, undoable). Bar 1 of
        the file lands on `downbeatAtBeats` if given, otherwise on the first bar line it fits. Into an
        empty edit this behaves like loadSource but keeps undo history. On success `newTrackId` (if
        given) receives the track's id. Message thread. */
    juce::Result addTrackFromFile(const juce::File& file, std::optional<double> downbeatAtBeats = std::nullopt,
                                  std::optional<int> insertIndex = std::nullopt, juce::Uuid* newTrackId = nullptr);

    /** Decode every source a project uses, before Edit::loadProjectState. Each source's lengthSeconds
        is replaced with the decoded length. On failure nothing changes and the message names the
        file. Stops playback. Message thread. */
    juce::Result prepareProject(model::Edit::ProjectState& project);

    void play();
    void stop();
    bool isPlaying() const noexcept;

    /** Current playhead. Safe to call from any thread. */
    double getPositionBeats() const noexcept;
    void setPositionBeats(double beats);

    void setMetronomeEnabled(bool enabled);
    bool isMetronomeEnabled() const noexcept;

    /** Audition a file from the browser, mixed over the arrangement. */
    void previewFile(const juce::File& file);
    void stopPreview();
    bool isPreviewing() const noexcept;

    /** Output peak level for meters, 0..1 (linear), decaying. channel 0 = left, 1 = right. */
    float getOutputLevel(int channel) const noexcept;
    /** A track's post-fader peak level for meters, 0..1 (linear), decaying. 0 for unknown tracks
        and for tracks that aren't heard. channel 0 = left, 1 = right. Any thread. */
    float getTrackLevel(const juce::Uuid& trackId, int channel) const noexcept;
    /** Audio callback CPU load, 0..1. */
    double getCpuUsage() const;

private:
    void editChanged() override;

    model::Edit& edit;
    io::AudioFormats& formats;
    io::AudioDecoder decoder;
    juce::AudioDeviceManager deviceManager;

    // Implementation detail; the engine implementation owns everything below.
    std::atomic<double> positionBeats{0.0};
    std::atomic<bool> playing{false}, metronome{false}, previewing{false};

    /** Audio callback, snapshot publishing, source decoding and preview playback (AudioEngine.cpp). */
    class Impl;
    std::unique_ptr<Impl> impl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioEngine)
};

} // namespace gedit::engine
