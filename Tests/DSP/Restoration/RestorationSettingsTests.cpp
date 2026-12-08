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

#include "DSP/Restoration/Restoration.h"

namespace gedit::dsp
{

class RestorationSettingsTests : public juce::UnitTest
{
public:
    RestorationSettingsTests() : juce::UnitTest("RestorationSettings", "GEdit") {}

    static int countEnabled(const RestorationSettings& s)
    {
        int n = 0;
        for (auto module : {RestoreModule::declick, RestoreModule::decrackle, RestoreModule::dehiss,
                            RestoreModule::dehum, RestoreModule::declip})
            if (s.get(module).enabled)
                ++n;
        return n;
    }

    void runTest() override
    {
        beginTest("ValueTree round trip");
        {
            RestorationSettings s;
            s.declick = {true, 0.7f};
            s.decrackle = {false, 0.2f};
            s.dehiss = {true, 0.35f};
            s.dehum = {true, 0.9f};
            s.declip = {false, 0.1f};
            s.humFrequency = 60.0f;
            s.preserveTransients = false;
            s.outputTrimDb = -1.5f;

            const auto loaded = RestorationSettings::fromValueTree(s.toValueTree());
            for (auto module : {RestoreModule::declick, RestoreModule::decrackle, RestoreModule::dehiss,
                                RestoreModule::dehum, RestoreModule::declip})
            {
                expect(loaded.get(module).enabled == s.get(module).enabled, getModuleName(module));
                expectWithinAbsoluteError(loaded.get(module).strength, s.get(module).strength, 1.0e-6f);
            }
            expectWithinAbsoluteError(loaded.humFrequency, 60.0f, 1.0e-6f);
            expect(!loaded.preserveTransients);
            expectWithinAbsoluteError(loaded.outputTrimDb, -1.5f, 1.0e-6f);

            // XML survives too (how projects store it).
            const auto xml = s.toValueTree().createXml();
            expect(xml != nullptr);
            const auto fromXml = RestorationSettings::fromValueTree(juce::ValueTree::fromXml(*xml));
            expectWithinAbsoluteError(fromXml.dehum.strength, 0.9f, 1.0e-6f);
        }

        beginTest("Missing or out-of-range values fall back or clamp");
        {
            const auto defaults = RestorationSettings::fromValueTree({});
            expectEquals(countEnabled(defaults), 0);
            expect(defaults.preserveTransients);

            juce::ValueTree tree("RestorationSettings");
            tree.setProperty("dehissStrength", 7.0, nullptr);
            tree.setProperty("outputTrimDb", "nonsense", nullptr);
            const auto loaded = RestorationSettings::fromValueTree(tree);
            expectWithinAbsoluteError(loaded.dehiss.strength, 1.0f, 1.0e-6f);
            expectWithinAbsoluteError(loaded.outputTrimDb, 0.0f, 1.0e-6f);
        }

        beginTest("Every mode has a name and a sensible preset");
        {
            for (auto mode : {RestoreMode::automatic, RestoreMode::vinyl, RestoreMode::tape, RestoreMode::oldMp3,
                              RestoreMode::cdDigital, RestoreMode::gentle, RestoreMode::custom})
            {
                expect(getModeName(mode).isNotEmpty());
                const auto s = getSettingsForMode(mode);
                for (auto module : {RestoreModule::declick, RestoreModule::decrackle, RestoreModule::dehiss,
                                    RestoreModule::dehum, RestoreModule::declip})
                {
                    expect(s.get(module).strength >= 0.0f && s.get(module).strength <= 1.0f);
                    expect(getModuleName(module).isNotEmpty());
                    expect(getModuleDescription(module).isNotEmpty());
                }
                if (mode == RestoreMode::custom)
                    expectEquals(countEnabled(s), 0);
                else
                    expectGreaterThan(countEnabled(s), 0);
            }

            expect(getSettingsForMode(RestoreMode::vinyl).declick.enabled);
            expect(getSettingsForMode(RestoreMode::vinyl).decrackle.enabled);
            expect(getSettingsForMode(RestoreMode::tape).dehiss.enabled);
            expect(getSettingsForMode(RestoreMode::cdDigital).declip.enabled);
            expect(!getSettingsForMode(RestoreMode::gentle).decrackle.enabled);
        }

        beginTest("Automatic follows the assessment");
        {
            QualityReport report;
            report.clicksPerMinute = 80.0f;
            report.humFrequency = 59.8f;
            report.humLevelDb = -40.0f;
            report.clippedPercent = 1.0f;
            report.clippedRegions = 300;
            const auto s = getSettingsForMode(RestoreMode::automatic, &report);
            expect(s.declick.enabled);
            expect(s.dehum.enabled);
            expectWithinAbsoluteError(s.humFrequency, 60.0f, 1.0e-6f);
            expect(s.declip.enabled);
            expect(!s.decrackle.enabled);
            expect(!s.dehiss.enabled);

            const QualityReport clean{};
            expectEquals(countEnabled(getSettingsForMode(RestoreMode::automatic, &clean)), 0);
        }
    }
};

static RestorationSettingsTests restorationSettingsTests;

} // namespace gedit::dsp
