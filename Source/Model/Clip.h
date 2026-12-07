#pragma once

#include <juce_graphics/juce_graphics.h>

namespace gedit
{

/** A region of the source audio placed on the arrangement timeline.

    Source times are seconds into the source file. The timeline position is in beats
    (beat 0 = bar 1, beat 1) so clips stay on the grid. Playback is at the source's own
    tempo, so a clip's length in beats is its source length divided by seconds-per-beat. */
struct Clip
{
    juce::Uuid id;
    juce::String name;
    juce::Colour colour;
    double sourceStartSeconds = 0.0;
    double sourceEndSeconds = 0.0;
    double timelineStartBeats = 0.0;
    float gainDb = 0.0f;

    double getSourceLengthSeconds() const noexcept { return sourceEndSeconds - sourceStartSeconds; }

    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wfloat-equal") // exact compare is intended (change detection)
    bool operator==(const Clip&) const = default;
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE
};

} // namespace gedit
