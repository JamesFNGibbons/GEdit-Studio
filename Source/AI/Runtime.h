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

#pragma once

#include <juce_core/juce_core.h>

namespace Ort
{
struct Env;
} // namespace Ort

namespace gedit::ai
{

/** The process-wide ONNX Runtime: loads the shared library and owns the one `Ort::Env` that every
    InferenceSession shares.

    The library isn't linked into the app. It is loaded on first use from next to the executable
    (Contents/Frameworks in the macOS app bundle; see cmake/OnnxRuntime.cmake), so a machine that
    can't run it (an older macOS, a missing file) only loses the AI features: load() fails with a
    message a user can understand, and creating an InferenceSession fails with the same message.

    Loading happens once, on the first call to any method, and is thread-safe. Nothing is unloaded
    before the process exits. Static only.

    Any thread except the audio thread: the first call loads a large library. */
class Runtime
{
public:
    /** Loads ONNX Runtime if it isn't loaded yet. Returns ok when it is usable, otherwise the
        (remembered) reason it isn't. Any thread except the audio thread. */
    static juce::Result load();

    /** True if load() succeeds. Any thread except the audio thread. */
    static bool isAvailable() { return load().wasOk(); }

    /** The loaded library's version ("1.32.0"), or an empty string if it isn't available. Any thread
        except the audio thread. */
    static juce::String getVersion();

    /** The execution providers the loaded library was built with, e.g. "CoreMLExecutionProvider" and
        "CPUExecutionProvider". Empty if it isn't available. Any thread except the audio thread. */
    static juce::StringArray getAvailableProviders();

    /** True if the CoreML execution provider is available (Apple platforms). Any thread except the
        audio thread. */
    static bool isCoreMLAvailable();

    /** True if the WebGPU execution provider is available ("WebGpuExecutionProvider": Dawn on Metal
        on macOS). Any thread except the audio thread. */
    static bool isWebGpuAvailable();

    /** The shared environment, or nullptr if the runtime isn't available. Safe to use from several
        sessions and threads at once. For InferenceSession. Any thread except the audio thread. */
    static Ort::Env* getEnv();

    /** The library files load() tries, in order. Any thread. */
    static juce::Array<juce::File> getLibraryCandidates();

private:
    Runtime() = delete;
};

} // namespace gedit::ai
