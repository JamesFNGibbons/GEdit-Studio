#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit
{

/** One-line bar along the bottom of the window, in the spirit of Ableton's Info View.

    Left: the tooltip of whatever is under the mouse (any component that is, or sits inside, a
    juce::TooltipClient with a non-empty tooltip), or a temporary message set with setMessage().
    Right: a short list of keyboard hints.

    Preferred height: theme::statusBarHeight. */
class StatusBar : public juce::Component, private juce::Timer
{
public:
    StatusBar();
    ~StatusBar() override;

    /** Show a temporary message (e.g. "Split clip") for ~3 s, then go back to hover help. */
    void setMessage(const juce::String&);

    /** Replace the keyboard hints shown on the right. */
    void setHintText(const juce::String&);

    void paint(juce::Graphics&) override;

private:
    /** Receives every mouse event in the app (Desktop global listener). Kept separate from the
        StatusBar's own MouseListener so the bar's own mouse handling is unaffected. */
    struct GlobalMouseWatcher : public juce::MouseListener
    {
        explicit GlobalMouseWatcher(StatusBar& o) : owner(o) {}
        void mouseMove(const juce::MouseEvent&) override { owner.updateHoverText(); }
        void mouseEnter(const juce::MouseEvent&) override { owner.updateHoverText(); }
        void mouseExit(const juce::MouseEvent&) override { owner.updateHoverText(); }
        void mouseDrag(const juce::MouseEvent&) override { owner.updateHoverText(); }
        void mouseUp(const juce::MouseEvent&) override { owner.updateHoverText(); }
        StatusBar& owner;
    };

    void timerCallback() override;
    void updateHoverText();
    static juce::String findTooltipFor(juce::Component*);

    GlobalMouseWatcher watcher{*this};
    juce::String hoverText, message, hints;
    double messageExpiryMs = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StatusBar)
};

} // namespace gedit
