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

#pragma once

#include "Engine/RestorePreviewJob.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <memory>

namespace gedit::engine
{

/** Which version of an A/B preview is heard. */
enum class RestoreVersion
{
    original,
    restored,
    difference
};

/** Plays a RestorePreviewAudio in a loop, for AudioEngine::previewSource. Which version is heard
    comes from a shared atomic the Restore view sets (setVersion() on the shared switch), so the A/B
    changes at the same place in the loop without restarting: the next block crossfades from the old
    version to the new one, so a switch never clicks. (The engine reads ahead a little, so a switch is
    heard within a fraction of a second.)

    Read on the preview player's read-ahead thread; allocation-free after construction. */
class RestoreAudition final : public juce::PositionableAudioSource
{
public:
    /** The version switch shared by the view and every audition it starts. Any thread. */
    using Switch = std::shared_ptr<std::atomic<int>>;

    /** Any thread. */
    RestoreAudition(std::shared_ptr<const RestorePreviewAudio> audio, Switch versionSwitch);

    /** Makes a switch set to `version`. Any thread. */
    static Switch makeSwitch(RestoreVersion version);
    /** Sets the version `versionSwitch` plays. Any thread. */
    static void setVersion(const Switch& versionSwitch, RestoreVersion version) noexcept;

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override {}
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override;
    void setNextReadPosition(juce::int64 newPosition) override;
    juce::int64 getNextReadPosition() const override;
    juce::int64 getTotalLength() const override;
    bool isLooping() const override { return true; }
    void setLooping(bool) override {}

private:
    const juce::AudioBuffer<float>& bufferFor(int version) const noexcept;

    std::shared_ptr<const RestorePreviewAudio> audio;
    Switch versionSwitch;
    std::atomic<juce::int64> position{0};
    int playing = -1; // the version heard in the last block; -1 before the first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RestoreAudition)
};

} // namespace gedit::engine
