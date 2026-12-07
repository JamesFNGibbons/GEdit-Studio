#include "Model/EditorState.h"

namespace gedit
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
    }
};

static EditorStateTests editorStateTests;

} // namespace gedit
