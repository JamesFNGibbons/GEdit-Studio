#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit
{

/** Ableton-style musical time field showing "bars. beats. sixteenths" in a monospace font.
    The value is held in beats.

    - Mode::position shows a 1-based timeline position: beat 0 -> "  1. 1. 1".
    - Mode::length shows a 0-based duration: 16 beats in 4/4 -> "  4. 0. 0".

    Drag vertically to change the value in steps of setDragStepBeats() (Shift: 1/16 note steps),
    double-click or Return to type a value ("9.3.1", "9 3", "12"), arrow keys nudge by one step.
    Calls onValueChange for user edits only; onDragStart/onDragEnd bracket a drag so callers can
    fold it into one undo step. */
class TimeField : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Mode { position, length };

    explicit TimeField(Mode);

    void setBeatsPerBar(int beats);
    /** Size of one drag / arrow-key step, in beats (e.g. 4 = a bar in 4/4, 1 = a beat). */
    void setDragStepBeats(double beats) { dragStep = beats; }
    void setRange(double minBeats, double maxBeats);

    double getValueBeats() const noexcept { return value; }
    /** Sets the shown value without calling onValueChange. */
    void setValueBeats(double beats);

    /** True while the user is dragging or typing, so owners can avoid overwriting the value. */
    bool isInteracting() const noexcept { return dragging || editor != nullptr; }

    std::function<void(double)> onValueChange;
    std::function<void()> onDragStart;
    std::function<void()> onDragEnd;

    juce::String format(double beats) const;
    double parse(const juce::String& text) const;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    void setFromUser(double beats);
    void showEditor();
    void hideEditor(bool commit);

    const Mode mode;
    int beatsPerBar = 4;
    double value = 0.0, minValue = 0.0, maxValue = 1.0e6, dragStep = 1.0;

    double valueAtDragStart = 0.0;
    int dragOriginY = 0;      // re-based whenever Shift is pressed/released mid-drag
    bool dragging = false, fineDrag = false;
    std::unique_ptr<juce::TextEditor> editor;

    /** Vertical pixels per drag step. */
    static constexpr int pixelsPerStep = 6;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimeField)
};

} // namespace gedit
