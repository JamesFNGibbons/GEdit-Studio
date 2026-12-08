/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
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

#include "Bench/BenchResults.h"
#include "Core/MemoryGuard.h"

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

/** `GEditTests` runs the unit tests (category "GEdit").
    `GEditTests --bench [--json <file>] [--budgets <file>]` runs the benchmarks instead (category
    "GEditBench", see Bench/BenchResults.h): prints a table, optionally writes JSON and fails when a
    budget is broken. Benchmarks are only meaningful in a Release build. */
int main(int argc, char* argv[])
{
    const juce::StringArray args(argv + 1, argc - 1);
    const bool bench = args.contains("--bench");

    // Message manager for components that post async messages (e.g. ChangeBroadcaster); torn down cleanly.
    juce::ScopedJuceInitialiser_GUI juce;

    // Results mustn't depend on how much memory the machine has free; the guard's own tests turn it
    // back on with an injected probe (core::MemoryGuard::ScopedOverride).
    gedit::core::MemoryGuard::setEnabled(false);

    ConsoleTestRunner runner;
    runner.setAssertOnFailure(false);
    runner.runTestsInCategory(bench ? gedit::bench::benchCategory : "GEdit");

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
    {
        const auto* result = runner.getResult(i);
        failures += result->failures;
        if (result->failures > 0)
            std::cout << "FAILED: " << result->unitTestName << " / " << result->subcategoryName << " ("
                      << result->failures << ")" << std::endl;
    }

    if (bench)
        return gedit::bench::finishBenchmarks(args, failures, std::cout);
    return failures > 0 ? 1 : 0;
}
