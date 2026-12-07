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

#include "Model/EditorState.h"

namespace gedit::model
{

class EditorStateTests : public juce::UnitTest
{
public:
    EditorStateTests() : juce::UnitTest("EditorState", "GEdit") {}

    void runTest() override
    {
        beginTest("Quantise is on by default and snaps to the grid");
        {
            EditorState s;
            expect(s.isQuantiseEnabled());
            s.setGridDivisionBeats(1.0);
            expectWithinAbsoluteError(s.snap(2.4), 2.0, 1e-9);
            expectWithinAbsoluteError(s.snap(2.6), 3.0, 1e-9);
            s.setGridDivisionBeats(4.0);
            expectWithinAbsoluteError(s.snap(5.9), 4.0, 1e-9);
            expectWithinAbsoluteError(s.snapDown(7.9), 4.0, 1e-9);
        }

        beginTest("Quantise off leaves positions alone but keeps the grid size");
        {
            EditorState s;
            s.setGridDivisionBeats(0.25);
            s.setQuantiseEnabled(false);
            expectWithinAbsoluteError(s.snap(1.13), 1.13, 1e-9);
            expectWithinAbsoluteError(s.getSnapDivisionBeats(), 0.0, 1e-9);
            expectWithinAbsoluteError(s.getGridDivisionBeats(), 0.25, 1e-9);
            s.setQuantiseEnabled(true);
            expectWithinAbsoluteError(s.snap(1.13), 1.25, 1e-9);
        }

        beginTest("Track selection");
        {
            EditorState s;
            expect(!s.getSelectedTrack().has_value());
            const juce::Uuid a, b;
            s.setSelectedTracks({a, b});
            expect(s.getSelectedTrack() == a);
            expect(s.isTrackSelected(b));
            s.selectTrack(b);
            expect(s.getSelectedTracks().size() == 1 && s.isTrackSelected(b) && !s.isTrackSelected(a));
            s.clearTrackSelection();
            expect(s.getSelectedTracks().isEmpty());
        }
    }
};

static EditorStateTests editorStateTests;

} // namespace gedit::model
