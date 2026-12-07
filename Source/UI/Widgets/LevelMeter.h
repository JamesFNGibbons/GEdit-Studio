#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

namespace gedit
{

/** Compact stereo peak meter: two thin horizontal bars (left on top, right below), coloured
    green -> yellow -> red by level using theme::meterLow/Mid/High, with a peak-hold tick that
    holds for a moment and then falls.

    It has no timer of its own: the owner calls setLevels() at its UI refresh rate (~30 Hz). */
class LevelMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    LevelMeter() = default;

    /** Linear peak levels (0..1, can exceed 1 when clipping) for the left and right channels. */
    void setLevels(float left, float right);

    void paint(juce::Graphics&) override;

    /** Lowest level shown, in dB. */
    static constexpr float minDb = -60.0f;

private:
    struct Channel
    {
        float level = 0.0f;        // displayed level, as a 0..1 proportion of the meter
        float peak = 0.0f;         // peak-hold position, 0..1
        double peakTimeMs = 0.0;   // when the peak was last raised
    };

    static float toProportion(float linear) noexcept;
    void drawBar(juce::Graphics&, juce::Rectangle<float> area, const Channel&) const;

    std::array<Channel, 2> channels;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LevelMeter)
};

} // namespace gedit
