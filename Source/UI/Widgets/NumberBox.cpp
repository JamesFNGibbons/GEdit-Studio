#include "NumberBox.h"
#include "UI/Theme.h"

#include <cmath>

namespace gedit
{

NumberBox::NumberBox()
{
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
}

void NumberBox::setRange(double minimum, double maximum, double interval)
{
    minValue = minimum;
    maxValue = juce::jmax(minimum, maximum);
    step = interval;
    setValue(value, juce::dontSendNotification);
}

double NumberBox::constrain(double v) const
{
    if (step > 0.0)
        v = minValue + std::round((v - minValue) / step) * step;
    return juce::jlimit(minValue, maxValue, v);
}

void NumberBox::setValue(double v, juce::NotificationType notification)
{
    v = constrain(v);
    if (juce::approximatelyEqual(v, value))
        return;

    value = v;
    repaint();

    if (notification != juce::dontSendNotification && onValueChange)
        onValueChange(value);
}

juce::String NumberBox::getText() const
{
    return formatValue ? formatValue(value) : juce::String(value, decimals) + suffix;
}

void NumberBox::paint(juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(dragging || hasKeyboardFocus(false) ? theme::controlHover : theme::control);
    g.fillRoundedRectangle(r, theme::cornerRadius);
    g.setColour(theme::outline); // 1px dark outline, matching buttons and other fields
    g.drawRoundedRectangle(r, theme::cornerRadius, 1.0f);

    if (editor == nullptr)
    {
        g.setColour(isEnabled() ? theme::text : theme::textDim);
        g.setFont(theme::font(12.0f));
        g.drawFittedText(getText(), getLocalBounds().reduced(3, 0), juce::Justification::centred, 1);
    }
}

void NumberBox::resized()
{
    if (editor != nullptr)
        editor->setBounds(getLocalBounds());
}

void NumberBox::mouseDown(const juce::MouseEvent&)
{
    valueAtDragStart = value;
    dragging = false;
}

void NumberBox::mouseDrag(const juce::MouseEvent& e)
{
    if (!dragging)
    {
        if (e.getDistanceFromDragStartY() == 0)
            return;
        dragging = true;
        if (onDragStart)
            onDragStart();
    }

    const auto fine = e.mods.isShiftDown() ? 0.1 : 1.0;
    setValue(valueAtDragStart - e.getDistanceFromDragStartY() * sensitivity * fine);
}

void NumberBox::mouseUp(const juce::MouseEvent&)
{
    if (dragging)
    {
        dragging = false;
        repaint();
        if (onDragEnd)
            onDragEnd();
    }
}

void NumberBox::mouseDoubleClick(const juce::MouseEvent&) { showEditor(); }

void NumberBox::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto unit = step > 0.0 ? step : sensitivity * 4.0;
    const auto fine = e.mods.isShiftDown() ? 0.1 : 1.0;
    setValue(value + (wheel.deltaY > 0 ? unit : -unit) * fine);
}

bool NumberBox::keyPressed(const juce::KeyPress& key)
{
    const auto unit = step > 0.0 ? step : sensitivity * 10.0;

    if (key == juce::KeyPress::upKey) { setValue(value + unit); return true; }
    if (key == juce::KeyPress::downKey) { setValue(value - unit); return true; }
    if (key == juce::KeyPress::returnKey) { showEditor(); return true; }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        setValue(defaultValue);
        return true;
    }
    return false;
}

void NumberBox::showEditor()
{
    if (editor != nullptr)
        return;

    editor = std::make_unique<juce::TextEditor>();
    editor->setFont(theme::font(12.0f));
    editor->setJustification(juce::Justification::centred);
    editor->setColour(juce::TextEditor::backgroundColourId, theme::background);
    editor->setColour(juce::TextEditor::textColourId, theme::text);
    editor->setColour(juce::TextEditor::outlineColourId, theme::accent);
    editor->setColour(juce::TextEditor::focusedOutlineColourId, theme::accent);
    editor->setText(formatValue ? formatValue(value) : juce::String(value, decimals), false);
    editor->selectAll();
    editor->onReturnKey = [this] { hideEditor(true); };
    editor->onEscapeKey = [this] { hideEditor(false); };
    editor->onFocusLost = [this] { hideEditor(true); };
    addAndMakeVisible(*editor);
    editor->setBounds(getLocalBounds());
    editor->grabKeyboardFocus();
    repaint();
}

void NumberBox::hideEditor(bool commit)
{
    if (editor == nullptr)
        return;

    // Move the editor out of the member first so callbacks fired below can't re-enter on it.
    auto ed = std::move(editor);
    const auto text = ed->getText();
    ed->onFocusLost = nullptr;
    removeChildComponent(ed.get());
    juce::MessageManager::callAsync([e = std::shared_ptr<juce::TextEditor>(std::move(ed))] {});

    if (commit && text.trim().isNotEmpty())
        setValue(parseText ? parseText(text) : text.getDoubleValue());

    repaint();
}

} // namespace gedit
