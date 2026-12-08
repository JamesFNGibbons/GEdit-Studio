/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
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

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_data_structures/juce_data_structures.h>

#include <functional>
#include <utility>
#include <vector>

/** Audio restoration: the public face of Source/DSP/Restoration.

    Restoration is offline: a background job (core::Job) streams a file through
    RestorationProcessor, which renders a restored copy. Every module is deterministic (same input,
    same output, whatever the block sizes), cancellable through the keepGoing callback, and
    memory-bounded (each module keeps a few seconds of working audio at most).

    The modules, in processing order (each in its own class and file):
    - declip (Declipper): constrained least-squares AR interpolation of clipped runs.
    - declick (Declicker): AR excitation detection, LSAR interpolation of clicks and pops.
    - decrackle (Decrackler): sensitive short-gap detection plus an excitation limiter.
    - dehum (Dehummer): tracking notch cascade on 50/60 Hz and harmonics.
    - dehiss (Dehisser): MMSE-LSA spectral noise reduction with minimum-statistics noise tracking.
    then the output trim. QualityAssessor measures what a file needs. */
namespace gedit::dsp
{

enum class RestoreModule
{
    declick,
    decrackle,
    dehiss,
    dehum,
    declip
};

struct RestoreModuleSettings
{
    bool enabled = false;
    float strength = 0.5f; // 0..1, the one knob the UI shows
};

/** Everything a restoration render needs. A plain value; any thread. */
struct RestorationSettings
{
    RestoreModuleSettings declick, decrackle, dehiss, dehum, declip;
    float humFrequency = 0.0f; // 0 = auto (50/60 detected)
    bool preserveTransients = true;
    float outputTrimDb = 0.0f;

    /** Saves to a ValueTree of type "RestorationSettings" (properties: <module>Enabled,
        <module>Strength, humFrequency, preserveTransients, outputTrimDb). */
    juce::ValueTree toValueTree() const;
    /** Loads from toValueTree()'s format; missing or invalid properties keep their defaults, and
        values are clamped to their ranges. */
    static RestorationSettings fromValueTree(const juce::ValueTree&);

    /** The settings of one module. */
    RestoreModuleSettings& get(RestoreModule) noexcept;
    const RestoreModuleSettings& get(RestoreModule) const noexcept;
};

enum class RestoreMode
{
    automatic,
    vinyl,
    tape,
    oldMp3,
    cdDigital,
    gentle,
    custom
};

struct QualityReport;

/** Preset module settings per mode; automatic uses the assessment. */
RestorationSettings getSettingsForMode(RestoreMode, const struct QualityReport* assessment = nullptr);
juce::String getModeName(RestoreMode);
juce::String getModuleName(RestoreModule);
juce::String getModuleDescription(RestoreModule);

/** What QualityAssessor found. Plain value. */
struct QualityReport
{
    float clicksPerMinute = 0.0f;
    float crackleLevel = 0.0f;    // 0..1
    float noiseFloorDb = -160.0f; // dBFS
    float hissLevel = 0.0f;       // 0..1
    float humFrequency = 0.0f;    // 0 if none
    float humLevelDb = -160.0f;   // relative to signal
    int clippedRegions = 0;
    float clippedPercent = 0.0f;
    float bandwidthHz = 0.0f; // effective upper cut-off (a lossy/old-source tell)
    bool likelyLossy = false; // MP3/AAC shelf at 16 kHz etc.
    float dcOffset = 0.0f;
    float stereoCorrelation = 1.0f;
    juce::String sourceGuess;                            // "Vinyl", "Tape", "Lossy MP3", "Digital"
    float overallScore = 100.0f;                         // 0..100, higher = cleaner
    std::vector<juce::String> findings;                  // plain-English lines for the UI
    std::vector<std::pair<float, float>> problemRegions; // seconds, for the overview
};

/** Measures a file's condition in one streamed pass. */
class QualityAssessor
{
public:
    /** Reads the whole stream in blocks through `read` (which fills the first numSamples samples of
        the buffer it is given, sized at least numChannels x numSamples) and measures it. keepGoing
        is called with the progress (0..1) after every block; when it returns false the assessment
        stops and the report covers what was read, with a "cancelled" finding. Deterministic.
        Worker thread. */
    static QualityReport
    assess(const std::function<juce::Result(juce::AudioBuffer<float>&, juce::int64 start, int numSamples)>& read,
           juce::int64 totalSamples, int numChannels, double sampleRate,
           const std::function<bool(float progress)>& keepGoing);
};

/** Renders a restored copy of a stream: the enabled modules in the order declip, declick,
    decrackle, dehum, dehiss, then the output gain.

    Output gain: outputTrimDb, times a headroom gain when declip is enabled. Declipping restores
    peaks above the old clip level, which would clip again in a fixed-point file, so process() first
    measures the declipped peak (a scan for the clip levels plus a declip-only pass, both cheap) and,
    if it would exceed -0.2 dBFS, lowers the whole output uniformly to fit. The applied reduction is
    reported in getLastStats().headroomDb. Without declip there are no extra passes.

    Not thread-safe; one render at a time on a worker thread. */
class RestorationProcessor
{
public:
    using ReadFunction = std::function<juce::Result(juce::AudioBuffer<float>&, juce::int64 start, int numSamples)>;
    using WriteFunction =
        std::function<juce::Result(const juce::AudioBuffer<float>&, juce::int64 start, int numSamples)>;

    RestorationProcessor(RestorationSettings, double sampleRate, int numChannels);
    ~RestorationProcessor();

    /** Streams the whole file: reads blocks, writes restored blocks in order. Deterministic.
        `read` fills the first numSamples samples of the buffer it gets; `write` is given a buffer
        whose first numSamples samples are the output for [start, start + numSamples). Every
        output sample is written exactly once, in order. Returns the first failed read/write
        result, or a failure "Cancelled" when keepGoing returns false. Worker thread. */
    juce::Result process(const ReadFunction& read, const WriteFunction& write, juce::int64 totalSamples,
                         const std::function<bool(float progress)>& keepGoing);

    /** Same chain on an in-memory region (for A/B previews of a few seconds), in place. The buffer
        must have the processor's channel count. Worker thread. */
    juce::Result processRegion(juce::AudioBuffer<float>& audio);

    int getLatencySamples() const noexcept; // 0 if process() compensates internally (preferred)

    /** Also produce what was REMOVED (the "difference" listen in RX) when set: the output becomes
        (input - restored) * outputGain, which is exactly input - restored when the output gain is
        unity. */
    void setOutputDifference(bool);

    /** Uses the noise spectrum of `noiseOnly` (e.g. a selected gap between tracks) for de-hiss
        instead of estimating it continuously. At most the first 10 s are kept. Optional. */
    void setNoiseProfile(const juce::AudioBuffer<float>& noiseOnly);

    /** The number of samples process() reads and writes per call (default 65536). The output does
        not depend on it. */
    void setBlockSize(int samples);

    /** What the last process() did. */
    struct Stats
    {
        int clicksRepaired = 0;
        int clickFallbacks = 0; // click repairs that fell back to a straight line
        int cracklesRepaired = 0;
        juce::int64 crackleSamplesLimited = 0;
        int clippedRunsRepaired = 0;
        float headroomDb = 0.0f;   // gain reduction applied for declip headroom (<= 0)
        float humFrequency = 0.0f; // the hum frequency tracked at the end (0 if none)
        /** Click regions repaired, [start, end) in file samples (the first 100000). */
        std::vector<std::pair<juce::int64, juce::int64>> clickRegions;
    };
    const Stats& getLastStats() const noexcept { return stats; }

private:
    RestorationSettings settings;
    double sampleRate;
    int numChannels;
    bool outputDifference = false;
    int blockSize = 65536;
    juce::AudioBuffer<float> noiseProfile;
    Stats stats;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RestorationProcessor)
};

} // namespace gedit::dsp
