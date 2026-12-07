#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit
{

/** Ableton-style value field: drag up/down to change (Shift for fine), double-click to type,
    Backspace/Delete resets to default. Calls onValueChange as the value moves and
    onDragStart/onDragEnd around a drag so callers can group it into one undo step. */
class NumberBox : public juce::Component, public juce::SettableTooltipClient
{
public:
    NumberBox();

    void setRange(double minimum, double maximum, double interval = 0.0);
    void setDefaultValue(double v) { defaultValue = v; }
    /** Value units per pixel of vertical drag. */
    void setDragSensitivity(double perPixel) { sensitivity = perPixel; }
    void setNumDecimalPlaces(int places) { decimals = places; }
    void setSuffix(const juce::String& s) { suffix = s; repaint(); }
    /** Overrides the default number formatting/parsing. */
    std::function<juce::String(double)> formatValue;
    std::function<double(const juce::String&)> parseText;

    double getValue() const noexcept { return value; }
    void setValue(double v, juce::NotificationType = juce::sendNotificationSync);

    std::function<void(double)> onValueChange;
    std::function<void()> onDragStart;
    std::function<void()> onDragEnd;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    double constrain(double v) const;
    juce::String getText() const;
    void showEditor();
    void hideEditor(bool commit);

    double value = 0.0, defaultValue = 0.0;
    double minValue = 0.0, maxValue = 1.0, step = 0.0, sensitivity = 0.01;
    int decimals = 2;
    juce::String suffix;

    double valueAtDragStart = 0.0;
    bool dragging = false;
    std::unique_ptr<juce::TextEditor> editor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NumberBox)
};

} // namespace gedit
