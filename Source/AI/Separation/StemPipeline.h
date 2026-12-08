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

#include "AI/Separation/Separator.h"
#include "AI/Stems.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>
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
    The final stems only go out when the last pass is done, so the first member's first pass can be
    streamed out as a draft (setDraftWriter()) for live previews, and setMemberListener() hears
    each member start.

    A member is either a live separator or a factory with the model id, rate and stems it will
    have. A factory member is created just before its passes and destroyed before the next member
    is created, so a pipeline of large models holds only one of them at a time.

    All members must run at the same sample rate, on a two-channel mix. Worker thread, one separate()
    at a time. */
class StemPipeline final : public Separator
{
public:
    /** Creates a member's separator when its turn comes; returns nullptr and sets the Result on
        failure. Worker thread. */
    using Factory = std::function<std::unique_ptr<Separator>(juce::Result& error)>;

    /** One model in the pipeline: a live `separator`, or (when that is null) a `factory` and what
        the separator it makes will be (`modelId`, `sampleRate`, `stems`, `providerDescription`). */
    struct Member
    {
        std::unique_ptr<Separator> separator;
        bool testTimeAugmentation = false;
        std::vector<std::pair<Stem, float>> weights; // per-stem ensemble weight; unlisted stems weigh 1

        Factory factory;                  // used when `separator` is null
        juce::String modelId;             // the factory's separator's getModelId()
        double sampleRate = 44100.0;      // ... its getSampleRate(), checked when it is created
        std::vector<Stem> stems;          // ... its getStems(), checked when it is created
        juce::String providerDescription; // ... where it will run, for logs

        /** The weight of this member's `stem` (1 unless listed in `weights`). */
        float getWeight(Stem stem) const;

        /** Neither a separator nor a factory. */
        bool isEmpty() const { return separator == nullptr && !factory; }

        /** The separator's values, or the declared ones for a factory member. */
        juce::String getModelId() const;
        double getSampleRate() const;
        std::vector<Stem> getStems() const;
        juce::String getProviderDescription() const;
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

    /** The number of members (models) one run goes through. */
    int getNumMembers() const { return static_cast<int>(members.size()); }

    /** Takes the first member's stems while its first pass streams, as a draft of the result (the
        final stems only go out once every member is done): in order from sample 0, `numSamples`
        new samples of every one of `stems` (the member's getStems()), at `startSample` of the
        matching two-channel buffer in `blocks`, valid during the call only. They are the member's
        raw output, whatever its weights (BS-RoFormer SW's vocals included). A failed Result stops
        the separation. Worker thread. */
    using DraftWriter =
        std::function<juce::Result(const std::vector<Stem>& stems, const std::vector<juce::AudioBuffer<float>>& blocks,
                                   int startSample, int numSamples)>;

    /** Told that member `index` (0-based) of `count` is about to start, before its model is
        created. Worker thread. */
    using MemberListener = std::function<void(int index, int count)>;

    /** Optional; set before separate() / separateStream(). */
    void setDraftWriter(DraftWriter writer) { draftWriter = std::move(writer); }
    void setMemberListener(MemberListener listener) { memberListener = std::move(listener); }

private:
    /** Fails if there are no members, a member is empty or the members' rates differ. */
    juce::Result checkMembers() const;

    /** True if some member produces `stem` with a positive weight. */
    bool isProduced(Stem stem) const;

    std::vector<Member> members;
    std::vector<Stem> outputs;
    juce::String modelId;
    DraftWriter draftWriter;
    MemberListener memberListener;
};

} // namespace gedit::ai
