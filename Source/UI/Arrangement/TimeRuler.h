#pragma once

#include "TimelineStrip.h"

namespace gedit
{

/** min:sec ruler under the lane. Timeline seconds = beats * seconds-per-beat (clips play at the
    source's own tempo). Clicking it sets the insert marker like the bar ruler. */
class TimeRuler : public TimelineStrip
{
public:
    TimeRuler(Edit&, EditorState&, TimelineZoom&);

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;

    /** Called on click with the snapped beat, so the owner can move the engine too. */
    std::function<void(double)> onPositionClicked;

private:
    static juce::String format(double seconds, double step);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimeRuler)
};

} // namespace gedit
