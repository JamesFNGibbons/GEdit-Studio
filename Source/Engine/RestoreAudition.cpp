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

#include "Engine/RestoreAudition.h"

namespace gedit::engine
{

RestoreAudition::RestoreAudition(std::shared_ptr<const RestorePreviewAudio> audioToPlay, Switch versionSwitchToUse)
    : audio(std::move(audioToPlay)),
      versionSwitch(std::move(versionSwitchToUse))
{
    if (versionSwitch == nullptr)
        versionSwitch = makeSwitch(RestoreVersion::restored);
}

RestoreAudition::Switch RestoreAudition::makeSwitch(RestoreVersion version)
{
    return std::make_shared<std::atomic<int>>(static_cast<int>(version));
}

void RestoreAudition::setVersion(const Switch& versionSwitchToSet, RestoreVersion version) noexcept
{
    if (versionSwitchToSet != nullptr)
        versionSwitchToSet->store(static_cast<int>(version));
}

void RestoreAudition::prepareToPlay(int, double) {}

const juce::AudioBuffer<float>& RestoreAudition::bufferFor(int version) const noexcept
{
    if (version == static_cast<int>(RestoreVersion::restored))
        return audio->restored;
    // A preview made without the difference plays silence for it, at the same length.
    if (version == static_cast<int>(RestoreVersion::difference) &&
        audio->difference.getNumSamples() == audio->getLength())
        return audio->difference;
    return audio->original;
}

void RestoreAudition::getNextAudioBlock(const juce::AudioSourceChannelInfo& info)
{
    auto& out = *info.buffer;
    const auto length = audio != nullptr ? static_cast<juce::int64>(audio->getLength()) : 0;
    if (length <= 0)
    {
        info.clearActiveBufferRegion();
        return;
    }

    const auto wanted = versionSwitch->load();
    const auto from = playing < 0 ? wanted : playing;
    const auto silentDifference = wanted == static_cast<int>(RestoreVersion::difference) &&
                                  audio->difference.getNumSamples() != audio->getLength();
    const auto& next = bufferFor(wanted);
    const auto& previous = bufferFor(from);
    const bool fading = from != wanted;
    const auto fadeLength = static_cast<float>(juce::jmax(1, info.numSamples));

    auto pos = position.load() % length;
    for (int i = 0; i < info.numSamples; ++i)
    {
        const auto index = static_cast<int>(pos);
        const auto t = fading ? static_cast<float>(i + 1) / fadeLength : 1.0f;
        for (int ch = 0; ch < out.getNumChannels(); ++ch)
        {
            const auto source = juce::jmin(ch, 1);
            const auto now = silentDifference ? 0.0f : next.getSample(source, index);
            const auto value = fading ? previous.getSample(source, index) * (1.0f - t) + now * t : now;
            out.setSample(ch, info.startSample + i, value);
        }
        pos = pos + 1 >= length ? 0 : pos + 1;
    }
    position.store(pos);
    playing = wanted;
}

void RestoreAudition::setNextReadPosition(juce::int64 newPosition)
{
    const auto length = audio != nullptr ? static_cast<juce::int64>(audio->getLength()) : 0;
    position.store(length > 0 ? ((newPosition % length) + length) % length : 0);
}

juce::int64 RestoreAudition::getNextReadPosition() const { return position.load(); }

juce::int64 RestoreAudition::getTotalLength() const
{
    return audio != nullptr ? static_cast<juce::int64>(audio->getLength()) : 0;
}

} // namespace gedit::engine
