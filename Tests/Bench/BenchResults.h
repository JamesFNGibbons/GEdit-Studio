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

#pragma once

// Performance benchmarks (issue #95). They are juce::UnitTests in the "GEditBench" category, run by
// `GEditTests --bench` (never by plain ctest). Each benchmark records metrics here; afterwards the
// runner prints them as a table, writes them as JSON and checks them against the budgets file.

#include <juce_core/juce_core.h>

#include <chrono>
#include <iosfwd>
#include <vector>

namespace gedit::bench
{

/** The category the benchmarks register in. */
inline constexpr const char* benchCategory = "GEditBench";

/** One measured value, e.g. {"render.tracks32.p99_pct_of_block", 4.2, "%"}. */
struct Metric
{
    juce::String name; ///< dotted, stable: budgets refer to it
    double value = 0.0;
    juce::String unit;
    juce::String description;
};

/** Summary of repeated timings. */
struct Stats
{
    double median = 0.0, p99 = 0.0, max = 0.0, mean = 0.0;

    /** Statistics of `samples` (any order; empty gives zeros). */
    static Stats of(std::vector<double> samples);
};

/** Seconds since `start` on the steady clock. */
inline double secondsSince(std::chrono::steady_clock::time_point start) noexcept
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

/** The metrics of this run, in the order they were added. A process-wide collector, as the
    benchmarks are self-registering UnitTests the runner can't hand anything to. Test thread. */
class Results
{
public:
    static Results& get();

    void add(const juce::String& name, double value, const juce::String& unit, const juce::String& description);
    const std::vector<Metric>& getMetrics() const noexcept { return metrics; }
    const Metric* find(const juce::String& name) const noexcept;

private:
    std::vector<Metric> metrics;
};

/** After the benchmarks have run: prints the table, then, as `args` ask, writes `--json <file>` and
    checks `--budgets <file>` (printing each verdict). Returns the process exit code: 1 if a benchmark
    failed (`testFailures` > 0), a budget was broken or a file couldn't be read or written, else 0. */
int finishBenchmarks(const juce::StringArray& args, int testFailures, std::ostream& out);

} // namespace gedit::bench
