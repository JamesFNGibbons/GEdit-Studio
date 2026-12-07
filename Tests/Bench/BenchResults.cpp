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

#include "BenchResults.h"

#include "IO/AtomicFileWriter.h"

#include <algorithm>
#include <cmath>
#include <ostream>

namespace gedit::bench
{

Stats Stats::of(std::vector<double> samples)
{
    Stats stats;
    if (samples.empty())
        return stats;
    std::sort(samples.begin(), samples.end());
    const auto at = [&](double proportion)
    {
        const auto index = static_cast<size_t>(std::ceil(proportion * static_cast<double>(samples.size()))) - 1;
        return samples[std::min(index, samples.size() - 1)];
    };
    stats.median = at(0.5);
    stats.p99 = at(0.99);
    stats.max = samples.back();
    double sum = 0.0;
    for (const auto s : samples)
        sum += s;
    stats.mean = sum / static_cast<double>(samples.size());
    return stats;
}

Results& Results::get()
{
    static Results results;
    return results;
}

void Results::add(const juce::String& name, double value, const juce::String& unit, const juce::String& description)
{
    metrics.push_back({name, value, unit, description});
}

const Metric* Results::find(const juce::String& name) const noexcept
{
    const auto it = std::find_if(metrics.begin(), metrics.end(), [&](const Metric& m) { return m.name == name; });
    return it == metrics.end() ? nullptr : &*it;
}

namespace
{
juce::String format(double value)
{
    const auto magnitude = std::abs(value);
    if (magnitude < 1.0e9 && std::abs(value - std::round(value)) < 1.0e-9)
        return juce::String(static_cast<juce::int64>(std::round(value))); // counts
    return juce::String(value, magnitude >= 100.0 ? 1 : (magnitude >= 1.0 ? 2 : 4));
}

juce::String getBuildType()
{
#if JUCE_DEBUG
    return "Debug";
#else
    return "Release";
#endif
}

/** The value of `--option value` in `args`, or empty. */
juce::String getOption(const juce::StringArray& args, const juce::String& option)
{
    const auto index = args.indexOf(option);
    return index >= 0 && index + 1 < args.size() ? args[index + 1] : juce::String();
}

void printTable(const std::vector<Metric>& metrics, std::ostream& out)
{
    int nameWidth = 6;
    for (const auto& m : metrics)
        nameWidth = std::max(nameWidth, m.name.length());

    out << "\nGEdit Studio benchmarks (" << getBuildType() << " build, " << juce::SystemStats::getOperatingSystemName()
        << ", " << juce::SystemStats::getCpuModel() << ")\n\n";
    out << juce::String("Metric").paddedRight(' ', nameWidth + 2) << juce::String("Value").paddedLeft(' ', 12)
        << "  Unit      Description\n";
    for (const auto& m : metrics)
        out << m.name.paddedRight(' ', nameWidth + 2) << format(m.value).paddedLeft(' ', 12) << "  "
            << m.unit.paddedRight(' ', 8) << "  " << m.description << "\n";
    out << std::endl;
}

/** Checks every budget in `budgets` ({"budgets": {name: {"max": x} or {"min": x}}}); adds a
    {name: {value, limit, kind, ok}} entry per budget to `verdicts`. Returns the number broken. */
int checkBudgets(const juce::var& budgets, juce::DynamicObject& verdicts, std::ostream& out)
{
    int broken = 0;
    const auto* entries = budgets["budgets"].getDynamicObject();
    if (entries == nullptr)
    {
        out << "Budgets file has no \"budgets\" object." << std::endl;
        return 1;
    }

    out << "Budgets:\n";
    for (const auto& entry : entries->getProperties())
    {
        const auto name = entry.name.toString();
        const auto& budget = entry.value;
        const bool isMax = budget.hasProperty("max");
        const double limit = isMax ? static_cast<double>(budget["max"]) : static_cast<double>(budget["min"]);
        const auto* metric = Results::get().find(name);

        auto verdict = std::make_unique<juce::DynamicObject>();
        verdict->setProperty("limit", limit);
        verdict->setProperty("kind", isMax ? "max" : "min");

        bool ok = false;
        juce::String line;
        if (metric == nullptr)
            line = "MISSING  " + name + ": no such metric was measured";
        else
        {
            ok = isMax ? metric->value <= limit : metric->value >= limit;
            verdict->setProperty("value", metric->value);
            line = juce::String(ok ? "ok       " : "BROKEN   ") + name + " = " + format(metric->value) + " " +
                   metric->unit + (isMax ? "  (max " : "  (min ") + format(limit) + ")";
        }
        verdict->setProperty("ok", ok);
        verdicts.setProperty(entry.name, juce::var(verdict.release()));
        out << "  " << line << "\n";
        if (!ok)
            ++broken;
    }
    out << (broken == 0 ? "All budgets met." : juce::String(broken) + " budget(s) broken.") << std::endl;
    return broken;
}
} // namespace

int finishBenchmarks(const juce::StringArray& args, int testFailures, std::ostream& out)
{
    const auto& metrics = Results::get().getMetrics();
    printTable(metrics, out);
    int exitCode = testFailures > 0 ? 1 : 0;

#if JUCE_DEBUG
    out << "Note: this is a Debug build, so the numbers say little; budgets are meant for Release builds.\n";
#endif

    auto verdicts = std::make_unique<juce::DynamicObject>();
    if (const auto budgetsPath = getOption(args, "--budgets"); budgetsPath.isNotEmpty())
    {
        const juce::File budgetsFile = juce::File::getCurrentWorkingDirectory().getChildFile(budgetsPath);
        juce::var budgets;
        if (const auto parsed = juce::JSON::parse(budgetsFile.loadFileAsString(), budgets); parsed.failed())
        {
            out << "Couldn't read the budgets file " << budgetsFile.getFullPathName() << ": "
                << parsed.getErrorMessage() << std::endl;
            exitCode = 1;
        }
        else if (checkBudgets(budgets, *verdicts, out) > 0)
            exitCode = 1;
    }

    if (const auto jsonPath = getOption(args, "--json"); jsonPath.isNotEmpty())
    {
        auto root = std::make_unique<juce::DynamicObject>();
        root->setProperty("build", getBuildType());
        root->setProperty("os", juce::SystemStats::getOperatingSystemName());
        root->setProperty("cpu", juce::SystemStats::getCpuModel());
        root->setProperty("cores", juce::SystemStats::getNumCpus());
        root->setProperty("benchmarkFailures", testFailures);

        auto values = std::make_unique<juce::DynamicObject>();
        for (const auto& m : metrics)
        {
            auto metric = std::make_unique<juce::DynamicObject>();
            metric->setProperty("value", m.value);
            metric->setProperty("unit", m.unit);
            metric->setProperty("description", m.description);
            values->setProperty(m.name, juce::var(metric.release()));
        }
        root->setProperty("metrics", juce::var(values.release()));
        root->setProperty("budgets", juce::var(verdicts.release()));

        const juce::File jsonFile = juce::File::getCurrentWorkingDirectory().getChildFile(jsonPath);
        if (const auto written =
                io::AtomicFileWriter::writeText(jsonFile, juce::JSON::toString(juce::var(root.release())));
            written.failed())
        {
            out << "Couldn't write " << jsonFile.getFullPathName() << ": " << written.getErrorMessage() << std::endl;
            exitCode = 1;
        }
        else
            out << "Wrote " << jsonFile.getFullPathName() << std::endl;
    }

    if (testFailures > 0)
        out << testFailures << " benchmark check(s) failed." << std::endl;
    return exitCode;
}

} // namespace gedit::bench
