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

#include "DSP/Framework/Effect.h"
#include "DSP/Framework/EffectRegistry.h"
#include "Model/EffectChainState.h"

#include <functional>
#include <initializer_list>
#include <optional>
#include <vector>

/** The mastering devices by meaning: their effect ids, and their parameters found by what they do
    ("the limiter's ceiling") rather than by exact id, so the mastering assistant, loudness-normalised
    export and the EQ card's curve work through the generic dsp::Effect / ParameterSet API.

    This is the one table that ties GEdit's mastering code to the effects' parameter ids: each role
    lists the ids (or names) it accepts, matched with case and punctuation ignored. Any thread except
    the audio thread. */
namespace gedit::engine::mastering
{

inline constexpr const char* eqId = "gedit.eq";
inline constexpr const char* compressorId = "gedit.compressor";
inline constexpr const char* multibandId = "gedit.multiband";
inline constexpr const char* widthId = "gedit.width";
inline constexpr const char* saturationId = "gedit.saturation";
inline constexpr const char* limiterId = "gedit.limiter";
inline constexpr const char* gainId = "gedit.gain";

/** A parameter's job on one of the mastering devices. */
enum class Role
{
    limiterGain,       ///< dB of gain into the limiter (loudness)
    limiterCeiling,    ///< output ceiling, dBTP
    compThreshold,     ///< dB
    compRatio,         ///< n:1
    compAttack,        ///< ms
    compRelease,       ///< ms
    compMakeup,        ///< dB
    multibandAmount,   ///< 0..1 (or %)
    widthAmount,       ///< 1 = unchanged (or 100 %)
    bassMonoFrequency, ///< Hz below which the width device makes the signal mono
    bassMonoEnabled,   ///< on/off for the above
    saturationDrive,   ///< dB
    saturationMix,     ///< 0..1 (or %)
    gain               ///< the Gain device's gain, dB
};

/** The parameter for `role` on `effect`, or nullptr if the effect has none. */
dsp::Parameter* find(const dsp::Effect& effect, Role role);

/** Sets the parameter for `role` to a plain value (clamped by the parameter). Proportions (mix,
    amount, width) are given 0..1 (width 1 = unchanged) and scaled for parameters shown in percent.
    Returns false if the effect has no such parameter. */
bool set(dsp::Effect& effect, Role role, float value);

/** One field of an EQ band. Bands are numbered from 1. */
enum class EqField
{
    frequency,
    gain,
    q,
    type,
    enabled
};

/** The parameter for `field` of band `band` (1-based) on an EQ, or nullptr. Parameters are recognised
    by a band number in their id ("band2Freq", "b2_gain", "q2") and a word for the field. */
dsp::Parameter* findEqBand(const dsp::Effect& eq, int band, EqField field);

/** How many bands an EQ has (the highest band number with a frequency parameter). */
int countEqBands(const dsp::Effect& eq);

/** For a stepped (choice) parameter: sets the step whose text contains every word in one of the
    alternatives, e.g. {{"low", "shelf"}, {"lowshelf"}}. Returns false if none matches. */
bool setChoiceByText(dsp::Parameter& parameter, std::initializer_list<std::initializer_list<const char*>> alternatives);

/** A device slot of type `typeId`: a fresh effect from `registry`, changed by `configure`, saved with
    dsp::Effect::getState. nullopt if the registry doesn't know the type. */
std::optional<model::EffectSlot> makeSlot(const juce::String& typeId,
                                          const std::function<void(dsp::Effect&)>& configure,
                                          const dsp::EffectRegistry& registry = dsp::EffectRegistry::instance());

/** Changes a slot's saved settings through a fresh effect (its state loaded, `configure` run, saved
    again). Returns false, changing nothing, if the registry doesn't know the slot's type. */
bool configureSlot(model::EffectSlot& slot, const std::function<void(dsp::Effect&)>& configure,
                   const dsp::EffectRegistry& registry = dsp::EffectRegistry::instance());

/** The default mastering chain: EQ, Compressor, Multiband, Width, Saturation, Limiter at their defaults
    (types this build doesn't have are left out). */
model::EffectChainState defaultMasterChain(const dsp::EffectRegistry& registry = dsp::EffectRegistry::instance());

} // namespace gedit::engine::mastering
