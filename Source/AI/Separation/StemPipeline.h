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

#include "AI/Separation/Separator.h"
#include "AI/Stems.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <memory>
#include <utility>
#include <vector>

namespace gedit::ai
{

/** A Separator built from other Separators: the "ultra" quality.

    - Test-time augmentation (per member): the member runs on the mix, on the polarity-inverted mix
      (its output inverted back) and on the channel-swapped mix (its output swapped back), and the
      three passes are averaged. Every pass stays sample-aligned with the mix.
    - Ensemble: each stem is the weighted average of every member that produces it. Weights are per
      member and stem (1 unless set; 0 or less leaves the member out of that stem).
    - Derived stems: if the instrumental is wanted and no member produces it, it is mix - vocals.
      Any other wanted stem that no member produces makes separate() fail before any work is done.
    - Null sum: when the outputs hold a full set, the residual mix - sum(set) is added to one stem of
      it so the set sums exactly to the mix: {vocals, instrumental} into the instrumental, and
      {vocals, drums, bass, other} (plus guitar and piano if present) into other.

    Passes run one at a time and stream straight into the accumulated stems (see separateStream());
    beyond the mix and those, only the current member's window is held. Cancel is
    passed to every member and checked between passes; progress is split evenly across the passes.

    All members must run at the same sample rate, on a two-channel mix. Worker thread, one separate()
    at a time. */
class StemPipeline final : public Separator
{
public:
    /** One model in the pipeline. */
    struct Member
    {
        std::unique_ptr<Separator> separator;
        bool testTimeAugmentation = false;
        std::vector<std::pair<Stem, float>> weights; // per-stem ensemble weight; unlisted stems weigh 1

        /** The weight of this member's `stem` (1 unless listed in `weights`). */
        float getWeight(Stem stem) const;
    };

    /** `outputs` are the stems separate() writes, in order; empty means every stem a member produces,
        in order of first appearance. `modelId` names the pipeline for cache keys; empty builds one
        from the members ("pipeline[mdx-kim-vocal-2+tta]"). */
    explicit StemPipeline(std::vector<Member> members, std::vector<Stem> outputs = {}, juce::String modelId = {});

    juce::String getModelId() const override { return modelId; }
    double getSampleRate() const override;
    std::vector<Stem> getStems() const override { return outputs; }
    juce::String getProviderDescription() const override;
    /** separateStream() over a buffer. On failure `stems` is empty. */
    juce::Result separate(const juce::AudioBuffer<float>& mix, std::vector<juce::AudioBuffer<float>>& stems,
                          const std::atomic<bool>* cancel, const Progress& progress) override;

    /** Every pass needs the whole mix, so it is read once and held, with one buffer per accumulated
        stem; the members stream their passes (separateStream) straight into those sums, and the
        results go out in blocks. So it holds the mix and the accumulated stems at the model's rate,
        not every pass's output or a transformed copy of the mix. */
    juce::Result separateStream(int length, const MixReader& readMix, const StemWriter& writeStems,
                                const std::atomic<bool>* cancel, const Progress& progress) override;

    /** The number of member separate() calls one run makes (3 for a member with TTA, else 1). */
    int getNumPasses() const;

private:
    /** Fails if there are no members, a member slot is empty or the members' rates differ. */
    juce::Result checkMembers() const;

    /** True if some member produces `stem` with a positive weight. */
    bool isProduced(Stem stem) const;

    std::vector<Member> members;
    std::vector<Stem> outputs;
    juce::String modelId;
};

} // namespace gedit::ai
