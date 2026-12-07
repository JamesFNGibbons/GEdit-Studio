#pragma once

#include "TimelineStrip.h"

namespace gedit
{

class AudioEngine;

/** Beat-time ruler along the top of the arrangement: bar numbers, beat/grid ticks, the loop
    brace and the insert marker / playhead flag.

    Mouse:
      - drag the loop brace body to move it, its ends to resize it (snapped; Cmd = no snap);
      - double-click the brace to toggle the loop;
      - click elsewhere to set the insert marker and playhead (snapped);
      - drag elsewhere: up/down zooms around the click point, left/right scrolls (like Ableton). */
class BarRuler : public TimelineStrip
{
public:
    BarRuler(Edit&, EditorState&, TimelineZoom&, AudioEngine&);

    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    enum class Zone { none, braceBody, braceStart, braceEnd };
    enum class Drag { none, brace, scrub };

    Zone zoneAt(juce::Point<int> p) const;
    juce::Rectangle<float> braceBounds() const;

    AudioEngine& engine;

    Drag drag = Drag::none;
    Zone dragZone = Zone::none;
    Zone hoverZone = Zone::none;
    LoopRegion loopAtDown;
    double beatAtDown = 0.0;
    double ppbAtDown = 1.0;
    bool scrubMoved = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BarRuler)
};

} // namespace gedit
