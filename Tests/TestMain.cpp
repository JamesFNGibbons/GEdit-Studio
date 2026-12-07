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

#include <juce_events/juce_events.h>

#include <iostream>

namespace
{
// juce::Logger only reaches OutputDebugString on Windows, so ctest would show nothing there; print to
// stdout on every platform instead.
class ConsoleTestRunner final : public juce::UnitTestRunner
{
    void logMessage(const juce::String& message) override { std::cout << message << std::endl; }
};
} // namespace

int main(int argc, char** argv)
{
    // Message manager for components that post async messages (e.g. ChangeBroadcaster); torn down cleanly.
    juce::ScopedJuceInitialiser_GUI juce;

    ConsoleTestRunner runner;
    runner.setAssertOnFailure(false);
    // `GEditTests --bench` runs the slow benchmarks (category "GEditBench") instead of the unit tests.
    const bool bench = argc > 1 && juce::String(argv[1]) == "--bench";
    runner.runTestsInCategory(bench ? "GEditBench" : "GEdit");

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
    {
        const auto* result = runner.getResult(i);
        failures += result->failures;
        if (result->failures > 0)
            std::cout << "FAILED: " << result->unitTestName << " / " << result->subcategoryName << " ("
                      << result->failures << ")" << std::endl;
    }

    return failures > 0 ? 1 : 0;
}
