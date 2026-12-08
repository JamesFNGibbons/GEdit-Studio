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

#include "Engine/Mastering/MasteringAssistant.h"

#include "Engine/Mastering/MasteringDevices.h"

#include <cmath>

namespace gedit::engine
{

namespace
{
/** How a style shapes its reference tilt: an overall slope through 1 kHz, a low-end lift below about
    120 Hz and an air lift above about 8 kHz. */
struct TiltShape
{
    float slopePerOctave;
    float lowDb;
    float airDb;
};

TiltShape tiltOf(MasteringStyle style) noexcept
{
    switch (style)
    {
        case MasteringStyle::club: return {-1.8f, 3.0f, 0.0f};
        case MasteringStyle::streaming: return {-1.5f, 1.0f, 0.5f};
        case MasteringStyle::loudAndPunchy: return {-1.5f, 2.0f, 1.0f};
        case MasteringStyle::warmVinyl: return {-2.2f, 1.5f, -1.5f};
        case MasteringStyle::transparent:
        case MasteringStyle::preserveDynamics: return {-1.5f, 1.0f, 0.0f};
    }
    return {-1.5f, 1.0f, 0.0f};
}

/** A broad EQ region: the bands whose centres lie in [lowHz, highHz] decide one move. */
struct Region
{
    MasteringPlan::BandShape shape;
    float centreHz;
    float q;
    float lowHz, highHz;
    const char* label;
};

constexpr std::array<Region, 5> regions{{
    {MasteringPlan::BandShape::lowShelf, 100.0f, 0.7f, 31.0f, 126.0f, "low end"},
    {MasteringPlan::BandShape::peak, 250.0f, 1.0f, 159.0f, 401.0f, "mud"},
    {MasteringPlan::BandShape::peak, 1000.0f, 0.9f, 629.0f, 1601.0f, "mids"},
    {MasteringPlan::BandShape::peak, 3150.0f, 1.0f, 1999.0f, 5001.0f, "presence"},
    {MasteringPlan::BandShape::highShelf, 10000.0f, 0.7f, 7999.0f, 16001.0f, "air"},
}};

float roundToHalf(float db) noexcept { return std::round(db * 2.0f) / 2.0f; }

bool usable(float lufs) noexcept { return std::isfinite(lufs) && lufs > -70.0f; }

/** "-14.0" with a proper minus sign. */
juce::String signedText(float value, int decimals = 1)
{
    const auto text = juce::String(std::abs(value), decimals);
    return value < 0.0f && text != juce::String(0.0f, decimals)
               ? juce::String(juce::CharPointer_UTF8("\xe2\x88\x92")) + text
               : text;
}

juce::String frequencyText(float hz)
{
    if (hz < 1000.0f)
        return juce::String(juce::roundToInt(hz)) + " Hz";
    const auto kHz = hz / 1000.0f;
    return juce::String(kHz, std::abs(kHz - std::round(kHz)) < 0.05f ? 0 : 1) + " kHz";
}

/** Sets an EQ band's type parameter to `shape`, matching its choices by their text. */
void setShape(dsp::Parameter& type, MasteringPlan::BandShape shape)
{
    switch (shape)
    {
        case MasteringPlan::BandShape::lowShelf:
            mastering::setChoiceByText(type, {{"low", "shelf"}, {"lowshelf"}, {"ls"}});
            break;
        case MasteringPlan::BandShape::highShelf:
            mastering::setChoiceByText(type, {{"high", "shelf"}, {"hi", "shelf"}, {"hs"}});
            break;
        case MasteringPlan::BandShape::peak:
            mastering::setChoiceByText(type, {{"bell"}, {"peak"}, {"parametric"}});
            break;
    }
}
} // namespace

// =============================================================================================
const std::array<MasteringStyleInfo, 6>& MasteringAssistant::getStyles()
{
    static const std::array<MasteringStyleInfo, 6> styles{{
        {MasteringStyle::club, "club", "Club", "Loud for the dancefloor, with a tight mono low end.", {-8.0f, -1.0f}},
        {MasteringStyle::streaming,
         "streaming",
         "Streaming",
         "Balanced for Spotify, Apple Music and YouTube.",
         {-14.0f, -1.0f}},
        {MasteringStyle::loudAndPunchy,
         "loudPunchy",
         "Loud & Punchy",
         "Forward and dense, with punchy compression and a little drive.",
         {-9.0f, -1.0f}},
        {MasteringStyle::warmVinyl,
         "warmVinyl",
         "Warm Vinyl",
         "A darker, warmer tilt with gentle saturation and mono bass.",
         {-12.0f, -1.0f}},
        {MasteringStyle::transparent,
         "transparent",
         "Transparent",
         "Minimal moves: small tone fixes and loudness, nothing you'd notice.",
         {-14.0f, -1.0f}},
        {MasteringStyle::preserveDynamics,
         "preserveDynamics",
         "Preserve Dynamics",
         "No added compression: gain and the limiter only.",
         {-14.0f, -1.0f}},
    }};
    return styles;
}

const MasteringStyleInfo& MasteringAssistant::getStyleInfo(MasteringStyle style)
{
    for (const auto& info : getStyles())
        if (info.style == style)
            return info;
    return getStyles()[1];
}

const std::array<float, MasteringAssistant::numBands>& MasteringAssistant::getBandCentres()
{
    static const std::array<float, numBands> centres{
        20.0f,   25.0f,   31.5f,   40.0f,   50.0f,   63.0f,    80.0f,    100.0f,   125.0f,  160.0f,  200.0f,
        250.0f,  315.0f,  400.0f,  500.0f,  630.0f,  800.0f,   1000.0f,  1250.0f,  1600.0f, 2000.0f, 2500.0f,
        3150.0f, 4000.0f, 5000.0f, 6300.0f, 8000.0f, 10000.0f, 12500.0f, 16000.0f, 20000.0f};
    return centres;
}

std::array<float, MasteringAssistant::numBands> MasteringAssistant::getReferenceTilt(MasteringStyle style)
{
    const auto shape = tiltOf(style);
    std::array<float, numBands> tilt{};
    const auto& centres = getBandCentres();
    for (size_t i = 0; i < centres.size(); ++i)
    {
        const auto f = centres[i];
        const auto low = juce::jlimit(0.0f, 1.0f, std::log2(120.0f / f) / 1.5f);
        const auto air = juce::jlimit(0.0f, 1.0f, std::log2(f / 8000.0f));
        tilt[i] = shape.slopePerOctave * std::log2(f / 1000.0f) + shape.lowDb * low + shape.airDb * air;
    }
    return tilt;
}

MasteringPlan MasteringAssistant::suggest(const dsp::MasteringAnalysis::Report& report, MasteringStyle style,
                                          MasteringTarget target)
{
    MasteringPlan plan;
    const auto loudness = usable(report.integratedLufs) ? report.integratedLufs : -20.0f;

    // --- tone: towards the style's reference tilt, gently and in broad strokes -----------------
    if (style != MasteringStyle::preserveDynamics && report.spectrumDb.size() == static_cast<size_t>(numBands))
    {
        const auto reference = getReferenceTilt(style);
        const auto& centres = getBandCentres();

        // Compare shapes, not levels: both are taken relative to their own mean over 50 Hz..12.5 kHz.
        float meanDifference = 0.0f;
        int counted = 0;
        for (size_t i = 4; i <= 28; ++i)
        {
            meanDifference += report.spectrumDb[i] - reference[i];
            ++counted;
        }
        meanDifference /= static_cast<float>(counted);

        // Move half way to the reference (a third for Transparent), and never more than maxEqDb.
        const auto strength = style == MasteringStyle::transparent ? 0.3f : 0.5f;
        for (const auto& region : regions)
        {
            float correction = 0.0f;
            int bands = 0;
            for (size_t i = 0; i < centres.size(); ++i)
            {
                if (centres[i] < region.lowHz || centres[i] > region.highHz)
                    continue;
                correction += -((report.spectrumDb[i] - reference[i]) - meanDifference);
                ++bands;
            }
            if (bands == 0)
                continue;
            const auto gain =
                roundToHalf(juce::jlimit(-maxEqDb, maxEqDb, strength * correction / static_cast<float>(bands)));
            if (std::abs(gain) >= 0.5f)
                plan.eq.push_back({region.shape, region.centreHz, gain, region.q, region.label});
        }
    }

    // --- dynamics: from the crest factor and peak-to-loudness ratio ------------------------------
    const auto plr = std::isfinite(report.plrDb) ? report.plrDb : 10.0f;
    const auto crest = std::isfinite(report.crestFactorDb) ? report.crestFactorDb : 10.0f;
    if (style == MasteringStyle::transparent)
    {
        if (plr > 15.0f)
        {
            plan.compressor = true;
            plan.compRatio = 1.3f;
            plan.compThresholdDb = loudness + 6.0f;
            plan.compAttackMs = 30.0f;
            plan.compReleaseMs = 200.0f;
        }
    }
    else if (style != MasteringStyle::preserveDynamics)
    {
        const auto amount = juce::jlimit(0.0f, 1.0f, (plr - 8.0f) / 8.0f);
        if (amount > 0.1f)
        {
            plan.compressor = true;
            plan.compRatio = 1.5f + amount * (style == MasteringStyle::loudAndPunchy ? 2.0f : 1.5f);
            plan.compThresholdDb = loudness + 8.0f - amount * 4.0f;
            plan.compAttackMs = style == MasteringStyle::loudAndPunchy ? 30.0f
                                : style == MasteringStyle::club        ? 20.0f
                                : style == MasteringStyle::warmVinyl   ? 15.0f
                                                                       : 25.0f;
            plan.compReleaseMs = style == MasteringStyle::club ? 100.0f : 150.0f;
        }
        if ((style == MasteringStyle::club || style == MasteringStyle::loudAndPunchy) && crest > 12.0f)
        {
            plan.multiband = true;
            plan.multibandAmount = juce::jlimit(0.1f, 1.0f, (crest - 10.0f) / 8.0f);
        }
    }

    // --- stereo: mono low end and width -----------------------------------------------------------
    if (style == MasteringStyle::club)
        plan.bassMonoHz = 120.0f;
    else if (style == MasteringStyle::warmVinyl)
        plan.bassMonoHz = 150.0f;
    else if (style != MasteringStyle::preserveDynamics && std::isfinite(report.lowEndCorrelation) &&
             report.lowEndCorrelation < 0.6f)
        plan.bassMonoHz = 100.0f;

    if (style != MasteringStyle::transparent && style != MasteringStyle::preserveDynamics &&
        std::isfinite(report.correlation))
    {
        if (report.correlation < 0.1f)
            plan.width = 0.85f; // wide enough to fall apart in mono
        else if (report.correlation > 0.9f &&
                 (style == MasteringStyle::streaming || style == MasteringStyle::loudAndPunchy))
            plan.width = 1.1f;
    }

    // --- colour -------------------------------------------------------------------------------------
    if (style == MasteringStyle::club || style == MasteringStyle::loudAndPunchy || style == MasteringStyle::warmVinyl)
    {
        plan.saturation = true;
        plan.saturationDriveDb = style == MasteringStyle::warmVinyl       ? 3.0f
                                 : style == MasteringStyle::loudAndPunchy ? 2.0f
                                                                          : 1.0f;
        plan.saturationMix = style == MasteringStyle::warmVinyl       ? 0.35f
                             : style == MasteringStyle::loudAndPunchy ? 0.25f
                                                                      : 0.2f;
    }

    // --- loudness: a first guess, refined by measuring (MasteringAssistantJob) ----------------------
    plan.limiterCeilingDb = target.truePeakDb;
    plan.limiterGainDb = nextLimiterGain(0.0f, loudness, target.lufs);
    return plan;
}

float MasteringAssistant::nextLimiterGain(float currentGainDb, float measuredLufs, float targetLufs) noexcept
{
    if (!usable(measuredLufs))
        return currentGainDb;
    return juce::jlimit(-12.0f, 30.0f, currentGainDb + (targetLufs - measuredLufs));
}

bool MasteringAssistant::isOnTarget(float measuredLufs, float targetLufs) noexcept
{
    return usable(measuredLufs) && std::abs(measuredLufs - targetLufs) <= 0.3f;
}

// =============================================================================================
model::EffectChainState MasteringAssistant::toChain(const MasteringPlan& plan, const dsp::EffectRegistry& registry)
{
    using namespace mastering;
    model::EffectChainState chain;
    const auto add = [&](const char* typeId, const std::function<void(dsp::Effect&)>& configure)
    {
        if (auto slot = makeSlot(typeId, configure, registry))
            chain.slots.push_back(std::move(*slot));
    };

    if (!plan.eq.empty())
    {
        add(eqId,
            [&plan](dsp::Effect& eq)
            {
                const auto bands = countEqBands(eq);
                for (int b = 1; b <= bands; ++b)
                {
                    const auto index = static_cast<size_t>(b - 1);
                    auto* gain = findEqBand(eq, b, EqField::gain);
                    if (index >= plan.eq.size())
                    {
                        if (gain != nullptr)
                            gain->setValue(0.0f); // unused bands stay flat
                        continue;
                    }
                    const auto& move = plan.eq[index];
                    if (gain != nullptr)
                        gain->setValue(move.gainDb);
                    if (auto* frequency = findEqBand(eq, b, EqField::frequency))
                        frequency->setValue(move.frequencyHz);
                    if (auto* q = findEqBand(eq, b, EqField::q))
                        q->setValue(move.q);
                    if (auto* type = findEqBand(eq, b, EqField::type))
                        setShape(*type, move.shape);
                    if (auto* enabled = findEqBand(eq, b, EqField::enabled))
                        enabled->setValue(1.0f);
                }
            });
    }

    if (plan.compressor)
        add(compressorId,
            [&plan](dsp::Effect& comp)
            {
                set(comp, Role::compThreshold, plan.compThresholdDb);
                set(comp, Role::compRatio, plan.compRatio);
                set(comp, Role::compAttack, plan.compAttackMs);
                set(comp, Role::compRelease, plan.compReleaseMs);
                set(comp, Role::compMakeup, 0.0f);
            });

    if (plan.multiband)
        add(multibandId, [&plan](dsp::Effect& mb) { set(mb, Role::multibandAmount, plan.multibandAmount); });

    if (plan.bassMonoHz > 0.0f || std::abs(plan.width - 1.0f) > 0.01f)
        add(widthId,
            [&plan](dsp::Effect& width)
            {
                set(width, Role::widthAmount, plan.width);
                set(width, Role::bassMonoEnabled, plan.bassMonoHz > 0.0f ? 1.0f : 0.0f);
                if (plan.bassMonoHz > 0.0f)
                    set(width, Role::bassMonoFrequency, plan.bassMonoHz);
            });

    if (plan.saturation)
        add(saturationId,
            [&plan](dsp::Effect& saturation)
            {
                set(saturation, Role::saturationDrive, plan.saturationDriveDb);
                set(saturation, Role::saturationMix, plan.saturationMix);
            });

    const auto before = chain.slots.size();
    add(limiterId,
        [&plan](dsp::Effect& limiter)
        {
            set(limiter, Role::limiterCeiling, plan.limiterCeilingDb);
            set(limiter, Role::limiterGain, plan.limiterGainDb);
        });
    if (chain.slots.size() == before) // no limiter in this build: plain gain sets the loudness
        add(gainId, [&plan](dsp::Effect& gain) { set(gain, Role::gain, plan.limiterGainDb); });

    return chain;
}

bool MasteringAssistant::setChainLoudnessGain(model::EffectChainState& chain, float gainDb,
                                              const dsp::EffectRegistry& registry)
{
    using namespace mastering;
    for (const auto* typeId : {limiterId, gainId})
        for (auto& slot : chain.slots)
            if (slot.typeId == typeId)
                return configureSlot(
                    slot, [gainDb, typeId](dsp::Effect& effect)
                    { set(effect, juce::String(typeId) == limiterId ? Role::limiterGain : Role::gain, gainDb); },
                    registry);
    return false;
}

juce::StringArray MasteringAssistant::summarise(const MasteringPlan& plan, MasteringTarget target,
                                                std::optional<float> achievedLufs,
                                                std::optional<float> achievedTruePeakDb)
{
    juce::StringArray lines;
    for (const auto& move : plan.eq)
        lines.add((move.gainDb > 0.0f ? "Lifted " : "Cut ") + frequencyText(move.frequencyHz) + " " + move.label +
                  " by " + juce::String(std::abs(move.gainDb), 1) + " dB");
    if (plan.compressor)
        lines.add("Added gentle glue compression (" + juce::String(plan.compRatio, 1) + ":1, " +
                  juce::String(juce::roundToInt(plan.compAttackMs)) + " ms attack)");
    if (plan.multiband)
        lines.add("Evened out the dynamics band by band (multiband, " +
                  juce::String(juce::roundToInt(plan.multibandAmount * 100.0f)) + "%)");
    if (plan.bassMonoHz > 0.0f)
        lines.add("Made the low end mono below " + frequencyText(plan.bassMonoHz));
    if (plan.width > 1.01f)
        lines.add("Widened the stereo image slightly");
    else if (plan.width < 0.99f)
        lines.add("Narrowed the stereo image so it holds together in mono");
    if (plan.saturation)
        lines.add("Added warmth with light saturation (" + juce::String(plan.saturationDriveDb, 1) + " dB drive)");

    auto loudnessLine =
        "Set the limiter to reach " + signedText(target.lufs) + " LUFS, true peak " +
        signedText(achievedTruePeakDb ? juce::jmin(*achievedTruePeakDb, target.truePeakDb) : target.truePeakDb) +
        " dBTP";
    if (achievedLufs && !isOnTarget(*achievedLufs, target.lufs))
        loudnessLine += " (it reached " + signedText(*achievedLufs) + " LUFS)";
    lines.add(loudnessLine);

    if (plan.eq.empty() && !plan.compressor && !plan.multiband && plan.bassMonoHz <= 0.0f && !plan.saturation)
        lines.insert(0, "The tone and dynamics already suit this style: only the loudness changes");
    return lines;
}

} // namespace gedit::engine
