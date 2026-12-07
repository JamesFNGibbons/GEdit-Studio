#include "Model/BeatGrid.h"

namespace gedit
{

class BeatGridTests : public juce::UnitTest
{
public:
    BeatGridTests() : juce::UnitTest("BeatGrid", "GEdit") {}

    void runTest() override
    {
        beginTest("Beat <-> seconds at 120 BPM");
        {
            BeatGrid grid(120.0);
            expectWithinAbsoluteError(grid.secondsPerBeat(), 0.5, 1e-9);
            expectWithinAbsoluteError(grid.beatToSeconds(8.0), 4.0, 1e-9);
            expectWithinAbsoluteError(grid.secondsToBeat(2.0), 4.0, 1e-9);
            expectWithinAbsoluteError(grid.barToSeconds(2.0), 4.0, 1e-9);
        }

        beginTest("First beat offset");
        {
            BeatGrid grid(128.0, 0.25);
            expectWithinAbsoluteError(grid.beatToSeconds(0.0), 0.25, 1e-9);
            expectWithinAbsoluteError(grid.secondsToBeat(grid.beatToSeconds(17.0)), 17.0, 1e-9);
        }

        beginTest("Snapping");
        {
            BeatGrid grid(120.0);
            expectWithinAbsoluteError(grid.snap(1.2, 1.0), 1.0, 1e-9);
            expectWithinAbsoluteError(grid.snap(1.3, 1.0), 1.5, 1e-9);
            expectWithinAbsoluteError(grid.snap(1.3, 4.0), 2.0, 1e-9);
            expectWithinAbsoluteError(grid.snap(0.07, 0.25), 0.125, 1e-9);
        }

        beginTest("Downbeats");
        {
            BeatGrid grid(120.0);
            expect(grid.isDownbeat(0.0));
            expect(grid.isDownbeat(8.0));
            expect(grid.isDownbeat(-4.0));
            expect(!grid.isDownbeat(3.0));
            expect(!grid.isDownbeat(4.5));
        }
    }
};

static BeatGridTests beatGridTests;

} // namespace gedit
