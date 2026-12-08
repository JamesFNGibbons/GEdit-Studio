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

#include "DSP/Framework/EffectRegistry.h"
#include "DSP/Mastering/MasteringAnalysis.h"
#include "Model/EffectChainState.h"

#include <juce_core/juce_core.h>

#include <array>
#include <optional>
#include <vector>

namespace gedit::engine
{

/** A mastering style: what the assistant aims the tone, dynamics and loudness at. */
enum class MasteringStyle
{
    club,             ///< -8 LUFS, -1 dBTP, tight mono low end
    streaming,        ///< -14 LUFS, -1 dBTP
    loudAndPunchy,    ///< -9 LUFS, punchy compression, a little drive
    warmVinyl,        ///< -12 LUFS, darker tilt, saturation, mono bass for cutting
    transparent,      ///< minimal: tiny EQ moves, gentle glue only if very dynamic
    preserveDynamics, ///< no added compression: gain and the limiter only
};

/** The loudness to reach: integrated LUFS and the true-peak ceiling (dBTP). */
struct MasteringTarget
{
    float lufs = -14.0f;
    float truePeakDb = -1.0f;
};

/** A style's name, description and default target. */
struct MasteringStyleInfo
{
    MasteringStyle style;
    const char* id; ///< stable, for settings
    const char* name;
    const char* description;
    MasteringTarget target;
};

/** What the assistant decided, in plain numbers, before it becomes devices (see toChain). */
struct MasteringPlan
{
    enum class BandShape
    {
        lowShelf,
        peak,
        highShelf
    };
    struct EqMove
    {
        BandShape shape = BandShape::peak;
        float frequencyHz = 1000.0f;
        float gainDb = 0.0f; ///< within ±MasteringAssistant::maxEqDb
        float q = 0.7f;
        const char* label = ""; ///< "air", "mud", ... for the summary
    };

    std::vector<EqMove> eq; ///< broad moves only; empty: no EQ

    bool compressor = false;
    float compThresholdDb = 0.0f;
    float compRatio = 1.0f;
    float compAttackMs = 30.0f;
    float compReleaseMs = 150.0f;

    bool multiband = false;
    float multibandAmount = 0.0f; ///< 0..1

    float bassMonoHz = 0.0f; ///< 0: leave the low end's stereo alone
    float width = 1.0f;      ///< 1: unchanged

    bool saturation = false;
    float saturationDriveDb = 0.0f;
    float saturationMix = 0.0f; ///< 0..1

    float limiterGainDb = 0.0f; ///< into the limiter, to reach the target loudness
    float limiterCeilingDb = -1.0f;
};

/** The mastering assistant's maths: from a dsp::MasteringAnalysis report, a style and a target to a
    plan, a device chain and a plain-English summary. Pure and static (tested against synthetic
    reports); MasteringAssistantJob does the rendering and the loudness passes around it. */
class MasteringAssistant
{
public:
    /** The largest EQ move the assistant makes either way, in dB. */
    static constexpr float maxEqDb = 3.0f;
    static constexpr int numBands = 31;

    /** Every style, in the order the UI lists them. Any thread. */
    static const std::array<MasteringStyleInfo, 6>& getStyles();
    static const MasteringStyleInfo& getStyleInfo(MasteringStyle style);

    /** Centre frequencies of the 31 third-octave bands (20 Hz .. 20 kHz) the analysis spectrum uses. */
    static const std::array<float, numBands>& getBandCentres();

    /** The style's reference tilt: the shape (dB, 0 at 1 kHz) a mix's third-octave spectrum is moved
        towards. */
    static std::array<float, numBands> getReferenceTilt(MasteringStyle style);

    /** The plan for `report` in `style` aiming at `target`. Any thread. */
    static MasteringPlan suggest(const dsp::MasteringAnalysis::Report& report, MasteringStyle style,
                                 MasteringTarget target);

    /** The limiter gain for the next loudness pass: the current gain plus what's missing, limited to
        a sane range. Any thread. */
    static float nextLimiterGain(float currentGainDb, float measuredLufs, float targetLufs) noexcept;

    /** True when `measuredLufs` is close enough to `targetLufs` to stop iterating. */
    static bool isOnTarget(float measuredLufs, float targetLufs) noexcept;

    /** The plan as a master chain, in the default order (EQ, Compressor, Multiband, Width, Saturation,
        Limiter; the devices the plan doesn't use are left out). Parameters are set by meaning (see
        engine::mastering). Without a limiter in this build, a Gain device sets the loudness instead.
        Message thread or a worker (creates effects to save their state). */
    static model::EffectChainState toChain(const MasteringPlan& plan,
                                           const dsp::EffectRegistry& registry = dsp::EffectRegistry::instance());

    /** Sets the loudness gain in a chain built by toChain (the limiter's gain, or the Gain device's).
        Returns false if the chain has neither. */
    static bool setChainLoudnessGain(model::EffectChainState& chain, float gainDb,
                                     const dsp::EffectRegistry& registry = dsp::EffectRegistry::instance());

    /** One line per decision, e.g. "Lifted 10 kHz air by 1.5 dB", then the loudness line ("Set the
        limiter to reach -14.0 LUFS, true peak -1.0 dBTP") using what the last pass measured. */
    static juce::StringArray summarise(const MasteringPlan& plan, MasteringTarget target,
                                       std::optional<float> achievedLufs = std::nullopt,
                                       std::optional<float> achievedTruePeakDb = std::nullopt);

private:
    MasteringAssistant() = delete;
};

} // namespace gedit::engine
