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

#include "UI/Master/EqEditor.h"

#include "DSP/Mastering/ParametricEqEffect.h"
#include "UI/Theme.h"

namespace gedit::ui
{

class EqEditorTests : public juce::UnitTest
{
public:
    EqEditorTests() : juce::UnitTest("EQ editor", "GEdit") {}

    void runTest() override
    {
        beginTest("Pixels map to frequency and gain and back");
        {
            EqGraphMapping m;
            m.area = {10.0f, 20.0f, 300.0f, 180.0f};
            m.rangeDb = 18.0f;

            expectWithinAbsoluteError(m.xForFrequency(20.0), 10.0f, 1.0e-4f);
            expectWithinAbsoluteError(m.xForFrequency(20000.0), 310.0f, 1.0e-3f);
            // 20 Hz to 20 kHz is three decades: 200 Hz and 2 kHz sit at a third and two thirds.
            expectWithinAbsoluteError(m.xForFrequency(200.0), 110.0f, 1.0e-3f);
            expectWithinAbsoluteError(m.xForFrequency(2000.0), 210.0f, 1.0e-3f);
            for (const auto hz : {20.0, 63.0, 440.0, 1000.0, 8000.0, 20000.0})
                expectWithinAbsoluteError(m.frequencyForX(m.xForFrequency(hz)), hz, hz * 1.0e-5);
            for (const auto x : {10.0f, 55.5f, 160.0f, 309.0f})
                expectWithinAbsoluteError(m.xForFrequency(m.frequencyForX(x)), x, 1.0e-3f);

            expectWithinAbsoluteError(m.yForGain(18.0f), 20.0f, 1.0e-4f);
            expectWithinAbsoluteError(m.yForGain(0.0f), 110.0f, 1.0e-4f);
            expectWithinAbsoluteError(m.yForGain(-18.0f), 200.0f, 1.0e-4f);
            for (const auto db : {-18.0f, -6.5f, 0.0f, 3.0f, 18.0f})
                expectWithinAbsoluteError(m.gainForY(m.yForGain(db)), db, 1.0e-4f);
        }

        beginTest("A click finds the nearest node within reach");
        {
            const std::vector<EqEditor::Node> nodes{{0, {100.0f, 50.0f}}, {3, {108.0f, 50.0f}}, {5, {200.0f, 90.0f}}};
            expectEquals(EqEditor::hitTestNode(nodes, {101.0f, 50.0f}, 11.0f), 0);
            expectEquals(EqEditor::hitTestNode(nodes, {106.0f, 51.0f}, 11.0f), 3); // nearer to band 4's node
            expectEquals(EqEditor::hitTestNode(nodes, {205.0f, 95.0f}, 11.0f), 5);
            expectEquals(EqEditor::hitTestNode(nodes, {150.0f, 50.0f}, 11.0f), -1);
            expectEquals(EqEditor::hitTestNode({}, {0.0f, 0.0f}, 11.0f), -1);
        }

        beginTest("The wheel and Alt-drag change Q within its range");
        {
            expect(EqEditor::qAfterWheel(1.0f, 0.1f) > 1.0f);
            expect(EqEditor::qAfterWheel(1.0f, -0.1f) < 1.0f);
            expectWithinAbsoluteError(EqEditor::qAfterWheel(1.0f, 0.0f), 1.0f, 1.0e-6f);
            expectEquals(EqEditor::qAfterWheel(17.0f, 5.0f), EqEditor::maxQ);
            expectEquals(EqEditor::qAfterWheel(0.2f, -5.0f), EqEditor::minQ);
            expectWithinAbsoluteError(EqEditor::qAfterDrag(1.0f, 40.0f), 2.0f, 1.0e-5f);
            expectEquals(EqEditor::qAfterDrag(1.0f, -10000.0f), EqEditor::minQ);
        }

        beginTest("Band types and frequency text");
        {
            expect(EqEditor::typeHasGain(0) && EqEditor::typeHasGain(1) && EqEditor::typeHasGain(2));
            expect(!EqEditor::typeHasGain(3) && !EqEditor::typeHasGain(5));
            expect(EqEditor::typeHasSlope(3) && EqEditor::typeHasSlope(4) && !EqEditor::typeHasSlope(0));
            expectEquals(EqEditor::formatFrequency(85.2), juce::String("85 Hz"));
            expectEquals(EqEditor::formatFrequency(1200.0), juce::String("1.20 kHz"));
            expectEquals(EqEditor::formatFrequency(12000.0), juce::String("12.0 kHz"));
        }

        beginTest("Only enabled bands get nodes, placed at their frequency and gain");
        {
            dsp::ParametricEqEffect eq;
            EqEditor editor(eq);
            editor.setSize(360, theme::eqEditorHeight);
            expect(editor.getNodes().empty()); // every band starts off

            const auto id = [](int band, const char* name)
            { return dsp::ParametricEqEffect::bandParameterId(band, name); };
            eq.parameters().find(id(2, "enabled"))->setValue(1.0f);
            eq.parameters().find(id(2, "type"))->setValue(0.0f);
            eq.parameters().find(id(2, "freq"))->setValue(1000.0f);
            eq.parameters().find(id(2, "gain"))->setValue(6.0f);
            eq.parameters().find(id(7, "enabled"))->setValue(1.0f); // a high cut: no gain, sits on 0 dB
            editor.refresh();

            const auto& nodes = editor.getNodes();
            expectEquals(static_cast<int>(nodes.size()), 2);
            const auto m = editor.getMapping();
            expectEquals(nodes[0].band, 2);
            expectWithinAbsoluteError(nodes[0].position.x, m.xForFrequency(1000.0), 0.01f);
            expectWithinAbsoluteError(nodes[0].position.y, m.yForGain(6.0f), 0.01f);
            expectEquals(nodes[1].band, 7);
            expectWithinAbsoluteError(nodes[1].position.y, m.yForGain(0.0f), 0.01f);
            expectEquals(
                EqEditor::hitTestNode(nodes, nodes[0].position.translated(3.0f, -2.0f), theme::eqNodeHitRadius), 2);
        }
    }
};

static EqEditorTests eqEditorTests;

} // namespace gedit::ui
