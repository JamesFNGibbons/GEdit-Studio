#include "BeatGrid.h"

#include <cmath>

namespace gedit
{

BeatGrid::BeatGrid(double newBpm, double firstBeat, int beats) : firstBeatSeconds(firstBeat)
{
    setBpm(newBpm);
    setBeatsPerBar(beats);
}

void BeatGrid::setBpm(double newBpm)
{
    jassert(newBpm > 0.0);
    bpm = juce::jlimit(20.0, 999.0, newBpm);
}

void BeatGrid::setBeatsPerBar(int beats)
{
    jassert(beats > 0);
    beatsPerBar = juce::jmax(1, beats);
}

double BeatGrid::beatToSeconds(double beat) const noexcept
{
    return firstBeatSeconds + beat * secondsPerBeat();
}

double BeatGrid::secondsToBeat(double seconds) const noexcept
{
    return (seconds - firstBeatSeconds) / secondsPerBeat();
}

double BeatGrid::snap(double seconds, double division) const noexcept
{
    if (division <= 0.0)
        return seconds;

    const auto steps = std::round(secondsToBeat(seconds) / division);
    return beatToSeconds(steps * division);
}

bool BeatGrid::isDownbeat(double beat) const noexcept
{
    const auto rounded = std::round(beat);
    if (std::abs(beat - rounded) > 1.0e-6)
        return false;

    const auto b = static_cast<long long>(rounded);
    return ((b % beatsPerBar) + beatsPerBar) % beatsPerBar == 0;
}

} // namespace gedit
