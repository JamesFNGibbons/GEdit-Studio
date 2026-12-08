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

#include "AI/Runtime.h"

#include <onnxruntime_cxx_api.h>

#include <exception>
#include <memory>

namespace gedit::ai
{

namespace
{

/** Everything load() sets up, once. */
struct LoadedRuntime
{
    LoadedRuntime() : status(open()) {}

    juce::Result open()
    {
        for (const auto& file : Runtime::getLibraryCandidates())
            if (file.existsAsFile() && library.open(file.getFullPathName()))
                break;

        if (library.getNativeHandle() == nullptr)
            return juce::Result::fail("The AI engine (ONNX Runtime) isn't installed with this copy of GEdit Studio, "
                                      "or this computer can't run it"
#if JUCE_MAC
                                      " (it needs macOS 14 or later)"
#endif
                                      ".");

        using GetApiBase = const OrtApiBase*(ORT_API_CALL*)();
        const auto getApiBase = reinterpret_cast<GetApiBase>(library.getFunction("OrtGetApiBase"));
        const auto* apiBase = getApiBase != nullptr ? getApiBase() : nullptr;
        if (apiBase == nullptr)
            return juce::Result::fail("The AI engine (ONNX Runtime) library is damaged.");

        const juce::String loadedVersion(apiBase->GetVersionString());
        const auto* api = apiBase->GetApi(ORT_API_VERSION);
        if (api == nullptr)
            return juce::Result::fail("The AI engine (ONNX Runtime " + loadedVersion +
                                      ") is older than this version of GEdit Studio needs (" +
                                      GEDIT_ONNXRUNTIME_VERSION + ").");

        // The C++ API was compiled with ORT_API_MANUAL_INIT: point it at the library just loaded.
        Ort::InitApi(api);

        try
        {
            env = std::make_unique<Ort::Env>(ORT_LOGGING_LEVEL_ERROR, "GEdit Studio");
            for (const auto& provider : Ort::GetAvailableProviders())
                providers.add(provider);
        }
        catch (const std::exception& e)
        {
            env.reset();
            return juce::Result::fail("The AI engine (ONNX Runtime) couldn't start: " + juce::String(e.what()));
        }

        version = loadedVersion;
        return juce::Result::ok();
    }

    juce::DynamicLibrary library;
    std::unique_ptr<Ort::Env> env;
    juce::String version;
    juce::StringArray providers;
    juce::Result status; // last: set by open(), after the members above
};

LoadedRuntime& getLoaded()
{
    // Thread-safe one-time initialisation. Deliberately never destroyed: unloading ONNX Runtime
    // while the process exits (its own static destructors and thread pools still running) is a
    // common source of crashes at quit, and the OS reclaims everything anyway.
    static auto* loaded = new LoadedRuntime();
    return *loaded;
}

} // namespace

juce::Result Runtime::load() { return getLoaded().status; }

juce::String Runtime::getVersion() { return getLoaded().version; }

juce::StringArray Runtime::getAvailableProviders() { return getLoaded().providers; }

bool Runtime::isCoreMLAvailable() { return getAvailableProviders().contains("CoreMLExecutionProvider"); }

bool Runtime::isWebGpuAvailable() { return getAvailableProviders().contains("WebGpuExecutionProvider"); }

Ort::Env* Runtime::getEnv() { return getLoaded().env.get(); }

juce::Array<juce::File> Runtime::getLibraryCandidates()
{
    const auto folder = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
    const juce::String name(GEDIT_ONNXRUNTIME_LIBRARY_NAME);

    juce::Array<juce::File> candidates;
#if JUCE_MAC
    // Inside an app bundle the executable is in Contents/MacOS and libraries in Contents/Frameworks.
    candidates.add(folder.getSiblingFile("Frameworks").getChildFile(name));
#endif
    candidates.add(folder.getChildFile(name));
    return candidates;
}

} // namespace gedit::ai
