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

#include "DSP/Restoration/Restoration.h"

#include <juce_core/juce_core.h>

#include <array>
#include <cmath>

// The words and small lookups the Restore view and the Restore section share: module and mode
// lists, what each module's badge says the analysis found, and how serious a finding is.
namespace gedit::ui
{

/** The restoration modules in the order the Restore view shows them. */
inline const std::array<dsp::RestoreModule, 5>& getRestoreModules()
{
    static const std::array<dsp::RestoreModule, 5> modules{dsp::RestoreModule::declick, dsp::RestoreModule::decrackle,
                                                           dsp::RestoreModule::dehiss, dsp::RestoreModule::dehum,
                                                           dsp::RestoreModule::declip};
    return modules;
}

/** The restoration modes in the order of the mode chips. */
inline const std::array<dsp::RestoreMode, 7>& getRestoreModes()
{
    static const std::array<dsp::RestoreMode, 7> modes{
        dsp::RestoreMode::automatic, dsp::RestoreMode::vinyl,  dsp::RestoreMode::tape,  dsp::RestoreMode::oldMp3,
        dsp::RestoreMode::cdDigital, dsp::RestoreMode::gentle, dsp::RestoreMode::custom};
    return modes;
}

/** One module's settings within `settings`. */
inline dsp::RestoreModuleSettings& getModuleSettings(dsp::RestorationSettings& settings, dsp::RestoreModule module)
{
    switch (module)
    {
        case dsp::RestoreModule::declick: return settings.declick;
        case dsp::RestoreModule::decrackle: return settings.decrackle;
        case dsp::RestoreModule::dehiss: return settings.dehiss;
        case dsp::RestoreModule::dehum: return settings.dehum;
        case dsp::RestoreModule::declip: return settings.declip;
    }
    return settings.declick;
}

inline const dsp::RestoreModuleSettings& getModuleSettings(const dsp::RestorationSettings& settings,
                                                           dsp::RestoreModule module)
{
    return getModuleSettings(const_cast<dsp::RestorationSettings&>(settings), module);
}

/** A mode chip's short label ("Auto", "Old MP3", "CD"). */
inline juce::String getModeChipName(dsp::RestoreMode mode)
{
    switch (mode)
    {
        case dsp::RestoreMode::automatic: return "Auto";
        case dsp::RestoreMode::vinyl: return "Vinyl";
        case dsp::RestoreMode::tape: return "Tape";
        case dsp::RestoreMode::oldMp3: return "Old MP3";
        case dsp::RestoreMode::cdDigital: return "CD / Digital";
        case dsp::RestoreMode::gentle: return "Gentle";
        case dsp::RestoreMode::custom: return "Custom";
    }
    return {};
}

/** A mode chip's tooltip. */
inline juce::String getModeTooltip(dsp::RestoreMode mode)
{
    switch (mode)
    {
        case dsp::RestoreMode::automatic:
            return "Automatic: modules and strengths chosen from the analysis of this track.";
        case dsp::RestoreMode::vinyl: return "Vinyl: clicks, crackle and surface noise from a record rip.";
        case dsp::RestoreMode::tape: return "Tape: hiss and hum from a cassette or reel-to-reel transfer.";
        case dsp::RestoreMode::oldMp3: return "Old MP3: a low-bitrate file's swirl and dull top end, gently.";
        case dsp::RestoreMode::cdDigital: return "CD / Digital: clipping and digital clicks in a loud master.";
        case dsp::RestoreMode::gentle: return "Gentle: a light touch of each fix, for material that is nearly clean.";
        case dsp::RestoreMode::custom: return "Custom: your own choice of modules and strengths.";
    }
    return {};
}

/** A module card's short title ("De-click"). */
inline juce::String getModuleTitle(dsp::RestoreModule module) { return dsp::getModuleName(module); }

/** What the analysis found for a module, for its badge: "~40/min", "50 Hz", "0.3% clipped"; empty
    when it found nothing for it. */
inline juce::String getModuleBadge(dsp::RestoreModule module, const dsp::QualityReport& report)
{
    switch (module)
    {
        case dsp::RestoreModule::declick:
            return report.clicksPerMinute >= 0.5f
                       ? "~" + juce::String(juce::roundToInt(report.clicksPerMinute)) + "/min"
                       : juce::String();
        case dsp::RestoreModule::decrackle:
            // crackleLevel is 0..1.
            return report.crackleLevel >= 0.01f
                       ? juce::String(juce::roundToInt(report.crackleLevel * 100.0f)) + "% crackle"
                       : juce::String();
        case dsp::RestoreModule::dehiss:
            return report.hissLevel > 0.0f || report.noiseFloorDb > -90.0f
                       ? juce::String(juce::roundToInt(report.noiseFloorDb)) + " dB floor"
                       : juce::String();
        case dsp::RestoreModule::dehum:
            return report.humFrequency > 0.0f ? juce::String(juce::roundToInt(report.humFrequency)) + " Hz"
                                              : juce::String();
        case dsp::RestoreModule::declip:
            // clippedPercent is a percentage (0..100).
            return report.clippedPercent > 0.0f ? juce::String(report.clippedPercent, 1) + "% clipped" : juce::String();
    }
    return {};
}

/** How much a finding matters, for its dot. */
enum class FindingSeverity
{
    info,
    minor,
    major
};

/** How serious one of the report's findings is, judged from the measurement it talks about (found
    from its words: "click", "hiss"...). Findings about nothing measured are info. */
inline FindingSeverity getFindingSeverity(const juce::String& finding, const dsp::QualityReport& report)
{
    const auto text = finding.toLowerCase();
    const auto grade = [](bool major, bool minor)
    {
        return major ? FindingSeverity::major : minor ? FindingSeverity::minor : FindingSeverity::info;
    };

    if (text.contains("click"))
        return grade(report.clicksPerMinute > 20.0f, report.clicksPerMinute > 3.0f);
    if (text.contains("crackle"))
        return grade(report.crackleLevel > 0.3f, report.crackleLevel > 0.05f);
    if (text.contains("hiss") || text.contains("noise"))
        return grade(report.noiseFloorDb > -50.0f, report.noiseFloorDb > -66.0f);
    if (text.contains("hum"))
        return grade(report.humLevelDb > -50.0f, report.humLevelDb > -70.0f);
    if (text.contains("clip"))
        return grade(report.clippedPercent > 0.5f, report.clippedPercent > 0.01f);
    if (text.contains("lossy") || text.contains("mp3") || text.contains("bandwidth"))
        return grade(report.bandwidthHz > 0.0f && report.bandwidthHz < 11000.0f, report.likelyLossy);
    if (text.contains("dc"))
        return grade(std::abs(report.dcOffset) > 0.05f, std::abs(report.dcOffset) > 0.005f);
    return FindingSeverity::info;
}

/** The score's word: "Excellent", "Good", "Fair", "Poor" (score 0..100). */
inline juce::String getScoreWord(float score)
{
    if (score >= 85.0f)
        return "Excellent";
    if (score >= 70.0f)
        return "Good";
    if (score >= 50.0f)
        return "Fair";
    return "Poor";
}

} // namespace gedit::ui
