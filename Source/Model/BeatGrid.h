#pragma once

#include <juce_core/juce_core.h>

namespace gedit
{

/** Musical grid laid over a source track: tempo, where beat 1 lands, and bar length.
    All times are in seconds relative to the start of the source audio. */
class BeatGrid
{
public:
    BeatGrid() = default;
    BeatGrid(double bpm, double firstBeatSeconds = 0.0, int beatsPerBar = 4);

    double getBpm() const noexcept { return bpm; }
    void setBpm(double newBpm);

    double getFirstBeatSeconds() const noexcept { return firstBeatSeconds; }
    void setFirstBeatSeconds(double seconds) noexcept { firstBeatSeconds = seconds; }

    int getBeatsPerBar() const noexcept { return beatsPerBar; }
    void setBeatsPerBar(int beats);

    double secondsPerBeat() const noexcept { return 60.0 / bpm; }
    double secondsPerBar() const noexcept { return secondsPerBeat() * beatsPerBar; }

    double beatToSeconds(double beat) const noexcept;
    double secondsToBeat(double seconds) const noexcept;
    double barToSeconds(double bar) const noexcept { return beatToSeconds(bar * beatsPerBar); }

    /** Snap a time to the nearest grid line. `division` is beats per grid step:
        1.0 = beat, 0.25 = 1/16th note, 4.0 = bar (in 4/4). */
    double snap(double seconds, double division = 1.0) const noexcept;

    bool isDownbeat(double beat) const noexcept;

    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
    bool operator==(const BeatGrid&) const = default;
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE

private:
    double bpm = 120.0;
    double firstBeatSeconds = 0.0;
    int beatsPerBar = 4;
};

} // namespace gedit
