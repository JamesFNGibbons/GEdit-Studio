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

#include "AI/Runtime.h"

namespace gedit::ai
{

class RuntimeTests : public juce::UnitTest
{
public:
    RuntimeTests() : juce::UnitTest("Runtime", "GEdit") {}

    void runTest() override
    {
        beginTest("ONNX Runtime loads from next to the executable");
        {
            const auto loaded = Runtime::load();
            expect(loaded.wasOk(), loaded.getErrorMessage());
            expect(Runtime::isAvailable());
            expect(Runtime::getEnv() != nullptr);
            expectEquals(Runtime::getVersion(), juce::String(GEDIT_ONNXRUNTIME_VERSION));
            logMessage("ONNX Runtime " + Runtime::getVersion() +
                       ", providers: " + Runtime::getAvailableProviders().joinIntoString(", "));
        }

        beginTest("The CPU provider is always there, and CoreML is there on macOS");
        {
            expect(Runtime::getAvailableProviders().contains("CPUExecutionProvider"));
#if JUCE_MAC
            expect(Runtime::isCoreMLAvailable());
#else
            expect(!Runtime::isCoreMLAvailable());
#endif
        }

        beginTest("Loading twice gives the same environment");
        {
            auto* env = Runtime::getEnv();
            expect(Runtime::load().wasOk());
            expect(Runtime::getEnv() == env);
        }

        beginTest("The library is looked for next to the executable");
        {
            const auto candidates = Runtime::getLibraryCandidates();
            expect(!candidates.isEmpty());
            const auto exeFolder =
                juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
            expect(candidates.contains(exeFolder.getChildFile(GEDIT_ONNXRUNTIME_LIBRARY_NAME)));
        }
    }
};

static RuntimeTests runtimeTests;

} // namespace gedit::ai
