/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
 * Modified: 2026-12-07
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "LookAndFeel.h"
#include "Theme.h"

namespace gedit::ui
{

namespace
{
constexpr float tooltipFontHeight = 12.0f;
constexpr float tooltipMaxWidth = 320.0f;

/** Body colour for a flat control in its current interaction state. */
juce::Colour interactiveFill(juce::Colour base, bool highlighted, bool down, bool enabled)
{
    if (down)
        base = base.brighter(0.2f);
    else if (highlighted)
        base = base.brighter(0.1f);
    return enabled ? base : base.withMultipliedAlpha(0.5f);
}

/** Flat rounded field with a 1px dark outline: the basic GEdit control shape. */
void drawField(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, juce::Colour outline)
{
    r = r.reduced(0.5f);
    g.setColour(fill);
    g.fillRoundedRectangle(r, theme::cornerRadius);
    g.setColour(outline);
    g.drawRoundedRectangle(r, theme::cornerRadius, 1.0f);
}

juce::TextLayout layoutTooltip(const juce::String& text, juce::Colour colour)
{
    juce::AttributedString s;
    s.setJustification(juce::Justification::centredLeft);
    s.append(text, theme::font(tooltipFontHeight), colour);

    juce::TextLayout tl;
    tl.createLayoutWithBalancedLineLengths(s, tooltipMaxWidth);
    return tl;
}
} // namespace

GEditLookAndFeel::GEditLookAndFeel()
{
    setColourScheme({theme::background,   // windowBackground
                     theme::control,      // widgetBackground
                     theme::panel,        // menuBackground
                     theme::outline,      // outline
                     theme::text,         // defaultText
                     theme::accent,       // defaultFill
                     theme::textOnAccent, // highlightedText
                     theme::accent,       // highlightedFill
                     theme::text});       // menuText

    // Explicit colours for the widgets we use most, so they don't depend on the scheme mapping.
    setColour(juce::ResizableWindow::backgroundColourId, theme::background);
    setColour(juce::DocumentWindow::textColourId, theme::text);

    setColour(juce::TextButton::buttonColourId, theme::control);
    setColour(juce::TextButton::buttonOnColourId, theme::accent);
    setColour(juce::TextButton::textColourOffId, theme::text);
    setColour(juce::TextButton::textColourOnId, theme::textOnAccent);

    setColour(juce::ToggleButton::textColourId, theme::text);
    setColour(juce::ToggleButton::tickColourId, theme::textOnAccent);
    setColour(juce::ToggleButton::tickDisabledColourId, theme::textDim);

    setColour(juce::ComboBox::backgroundColourId, theme::control);
    setColour(juce::ComboBox::textColourId, theme::text);
    setColour(juce::ComboBox::outlineColourId, theme::outline);
    setColour(juce::ComboBox::buttonColourId, theme::control);
    setColour(juce::ComboBox::arrowColourId, theme::textDim);
    setColour(juce::ComboBox::focusedOutlineColourId, theme::accent);

    setColour(juce::PopupMenu::backgroundColourId, theme::panel);
    setColour(juce::PopupMenu::textColourId, theme::text);
    setColour(juce::PopupMenu::headerTextColourId, theme::textDim);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, theme::accent);
    setColour(juce::PopupMenu::highlightedTextColourId, theme::textOnAccent);

    setColour(juce::Label::textColourId, theme::text);
    setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Label::textWhenEditingColourId, theme::text);
    setColour(juce::Label::backgroundWhenEditingColourId, theme::background);
    setColour(juce::Label::outlineWhenEditingColourId, theme::accent);

    setColour(juce::TextEditor::backgroundColourId, theme::background);
    setColour(juce::TextEditor::textColourId, theme::text);
    setColour(juce::TextEditor::highlightColourId, theme::accent.withAlpha(0.35f));
    setColour(juce::TextEditor::highlightedTextColourId, theme::text);
    setColour(juce::TextEditor::outlineColourId, theme::outline);
    setColour(juce::TextEditor::focusedOutlineColourId, theme::accent);
    setColour(juce::CaretComponent::caretColourId, theme::accent);

    setColour(juce::ScrollBar::backgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::ScrollBar::trackColourId, juce::Colours::transparentBlack);
    setColour(juce::ScrollBar::thumbColourId, theme::control);

    setColour(juce::Slider::backgroundColourId, theme::control);
    setColour(juce::Slider::trackColourId, theme::accent);
    setColour(juce::Slider::thumbColourId, theme::text);
    setColour(juce::Slider::rotarySliderFillColourId, theme::accent);
    setColour(juce::Slider::rotarySliderOutlineColourId, theme::control);
    setColour(juce::Slider::textBoxTextColourId, theme::text);
    setColour(juce::Slider::textBoxBackgroundColourId, theme::control);
    setColour(juce::Slider::textBoxOutlineColourId, theme::outline);
    setColour(juce::Slider::textBoxHighlightColourId, theme::accent.withAlpha(0.35f));

    setColour(juce::TooltipWindow::backgroundColourId, theme::panelRaised);
    setColour(juce::TooltipWindow::textColourId, theme::text);
    setColour(juce::TooltipWindow::outlineColourId, theme::outline);

    setColour(juce::ListBox::backgroundColourId, theme::panel);
    setColour(juce::ListBox::outlineColourId, theme::outline);
    setColour(juce::ListBox::textColourId, theme::text);
    setColour(juce::TreeView::backgroundColourId, theme::panel);
    setColour(juce::TreeView::linesColourId, theme::textDim);
    setColour(juce::TreeView::selectedItemBackgroundColourId, theme::accent.withAlpha(0.3f));
    setColour(juce::DirectoryContentsDisplayComponent::highlightColourId, theme::accent.withAlpha(0.3f));
    setColour(juce::DirectoryContentsDisplayComponent::textColourId, theme::text);
    setColour(juce::DirectoryContentsDisplayComponent::highlightedTextColourId, theme::text);

    setColour(juce::GroupComponent::outlineColourId, theme::control);
    setColour(juce::GroupComponent::textColourId, theme::textDim);
    setColour(juce::HyperlinkButton::textColourId, theme::accent);
    setColour(juce::AlertWindow::backgroundColourId, theme::panel);
    setColour(juce::AlertWindow::textColourId, theme::text);
    setColour(juce::AlertWindow::outlineColourId, theme::outline);
}

// --- buttons ------------------------------------------------------------------------------------

juce::Font GEditLookAndFeel::getTextButtonFont(juce::TextButton&, int buttonHeight)
{
    return theme::font(juce::jlimit(10.0f, 12.0f, static_cast<float>(buttonHeight) * 0.6f));
}

void GEditLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                            const juce::Colour& backgroundColour, bool shouldDrawButtonAsHighlighted,
                                            bool shouldDrawButtonAsDown)
{
    // TextButton already passes buttonOnColourId when toggled on, buttonColourId otherwise.
    // Off-state hover uses the theme's hover colour so all controls light up identically.
    auto base = backgroundColour;
    if (shouldDrawButtonAsHighlighted && !shouldDrawButtonAsDown && !button.getToggleState())
        base = theme::controlHover;
    else
        base = interactiveFill(base, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown, true);

    if (!button.isEnabled())
        base = base.withMultipliedAlpha(0.5f);

    drawField(g, button.getLocalBounds().toFloat(), base, theme::outline);
}

void GEditLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    const auto font = getTextButtonFont(button, button.getHeight());
    auto colour = button.findColour(button.getToggleState() ? juce::TextButton::textColourOnId
                                                            : juce::TextButton::textColourOffId);
    if (!button.isEnabled())
        colour = colour.withMultipliedAlpha(0.45f);

    g.setFont(font);
    g.setColour(colour);
    g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(3, 0), juce::Justification::centred, 1,
                     0.8f);
}

void GEditLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                        bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    const auto h = static_cast<float>(button.getHeight());
    const auto boxSize = juce::jmin(12.0f, h - 4.0f);

    drawTickBox(g, button, 2.0f, (h - boxSize) * 0.5f, boxSize, boxSize, button.getToggleState(), button.isEnabled(),
                shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);

    auto colour = button.findColour(juce::ToggleButton::textColourId);
    if (!button.isEnabled())
        colour = colour.withMultipliedAlpha(0.45f);

    g.setColour(colour);
    g.setFont(theme::font(juce::jmin(12.0f, h * 0.7f)));
    g.drawFittedText(button.getButtonText(),
                     button.getLocalBounds().withTrimmedLeft(juce::roundToInt(boxSize) + 7).withTrimmedRight(2),
                     juce::Justification::centredLeft, 1);
}

void GEditLookAndFeel::drawTickBox(juce::Graphics& g, juce::Component&, float x, float y, float w, float h, bool ticked,
                                   bool isEnabled, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    const juce::Rectangle<float> box(x, y, w, h);
    const auto fill = ticked ? theme::accent : (shouldDrawButtonAsHighlighted ? theme::controlHover : theme::control);
    drawField(g, box, interactiveFill(fill, false, shouldDrawButtonAsDown, isEnabled), theme::outline);

    if (ticked)
    {
        g.setColour(isEnabled ? theme::textOnAccent : theme::textOnAccent.withMultipliedAlpha(0.5f));
        const auto tick = getTickShape(0.6f);
        g.fillPath(tick, tick.getTransformToScaleToFit(box.reduced(w * 0.22f), true));
    }
}

// --- combo box & popup menu ---------------------------------------------------------------------

void GEditLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown, int, int, int, int,
                                    juce::ComboBox& box)
{
    const juce::Rectangle<float> r(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
    const bool over = box.isMouseOver(true);
    auto fill = box.findColour(juce::ComboBox::backgroundColourId);
    if (over && !isButtonDown)
        fill = theme::controlHover;
    fill = interactiveFill(fill, false, isButtonDown, box.isEnabled());

    const auto outline = box.hasKeyboardFocus(true) ? box.findColour(juce::ComboBox::focusedOutlineColourId)
                                                    : box.findColour(juce::ComboBox::outlineColourId);
    drawField(g, r, fill, outline);

    // Small down-pointing triangle at the right.
    const auto cx = r.getRight() - 7.5f;
    const auto cy = r.getCentreY();
    juce::Path arrow;
    arrow.addTriangle(cx - 3.0f, cy - 1.5f, cx + 3.0f, cy - 1.5f, cx, cy + 2.0f);
    g.setColour(over ? theme::text : box.findColour(juce::ComboBox::arrowColourId));
    g.fillPath(arrow);
}

juce::Font GEditLookAndFeel::getComboBoxFont(juce::ComboBox& box)
{
    return theme::font(juce::jlimit(10.0f, 12.0f, static_cast<float>(box.getHeight()) * 0.6f));
}

void GEditLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(1, 1, box.getWidth() - 15, box.getHeight() - 2);
    label.setBorderSize({0, 4, 0, 0});
    label.setFont(getComboBoxFont(box));
    label.setJustificationType(juce::Justification::centredLeft);
}

juce::Font GEditLookAndFeel::getPopupMenuFont() { return theme::font(12.5f); }

int GEditLookAndFeel::getPopupMenuBorderSize() { return 2; }

void GEditLookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    g.fillAll(findColour(juce::PopupMenu::backgroundColourId));
    g.setColour(theme::outline);
    g.drawRect(0, 0, width, height, 1);
}

void GEditLookAndFeel::getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                                 int& idealWidth, int& idealHeight)
{
    if (isSeparator)
    {
        idealWidth = 50;
        idealHeight = 7;
        return;
    }

    // Compact rows, but never smaller than comfortable to hit.
    idealHeight = juce::jlimit(18, 22, standardMenuItemHeight > 0 ? standardMenuItemHeight : 19);
    idealWidth = juce::GlyphArrangement::getStringWidthInt(getPopupMenuFont(), text) + idealHeight * 2 + 12;
}

void GEditLookAndFeel::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator,
                                         bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                                         const juce::String& text, const juce::String& shortcutKeyText,
                                         const juce::Drawable* icon, const juce::Colour* textColour)
{
    if (isSeparator)
    {
        g.setColour(theme::control);
        g.fillRect(area.reduced(6, 0).withSizeKeepingCentre(area.getWidth() - 12, 1));
        return;
    }

    auto r = area.reduced(1, 0);
    const bool lit = isHighlighted && isActive;

    if (lit)
    {
        g.setColour(findColour(juce::PopupMenu::highlightedBackgroundColourId));
        g.fillRoundedRectangle(r.toFloat(), theme::cornerRadius);
    }

    auto colour = lit ? findColour(juce::PopupMenu::highlightedTextColourId)
                      : (textColour != nullptr ? *textColour : findColour(juce::PopupMenu::textColourId));
    if (!isActive)
        colour = colour.withMultipliedAlpha(0.4f);
    g.setColour(colour);

    // Left column: icon or tick.
    auto iconArea = r.removeFromLeft(r.getHeight()).toFloat().reduced(5.0f);
    if (icon != nullptr)
    {
        icon->drawWithin(g, iconArea, juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize,
                         1.0f);
    }
    else if (isTicked)
    {
        const auto tick = getTickShape(1.0f);
        g.fillPath(tick, tick.getTransformToScaleToFit(iconArea.reduced(1.0f), true));
    }

    // Right edge: submenu arrow.
    if (hasSubMenu)
    {
        const auto arrowArea = r.removeFromRight(r.getHeight()).toFloat();
        const auto cx = arrowArea.getCentreX();
        const auto cy = arrowArea.getCentreY();
        juce::Path arrow;
        arrow.addTriangle(cx - 2.0f, cy - 3.5f, cx - 2.0f, cy + 3.5f, cx + 2.5f, cy);
        g.fillPath(arrow);
    }
    else
    {
        r.removeFromRight(6);
    }

    g.setFont(getPopupMenuFont());
    g.drawFittedText(text, r, juce::Justification::centredLeft, 1);

    if (shortcutKeyText.isNotEmpty())
    {
        g.setFont(theme::font(11.5f));
        g.setColour(lit ? colour : theme::textDim);
        g.drawText(shortcutKeyText, r, juce::Justification::centredRight, true);
    }
}

juce::Font GEditLookAndFeel::getMenuBarFont(juce::MenuBarComponent&, int, const juce::String&)
{
    return theme::font(13.0f);
}

void GEditLookAndFeel::drawMenuBarBackground(juce::Graphics& g, int width, int height, bool, juce::MenuBarComponent&)
{
    g.fillAll(theme::panelRaised);
    g.setColour(theme::outline);
    g.fillRect(0, height - 1, width, 1);
}

// --- label & text editor ------------------------------------------------------------------------

void GEditLookAndFeel::drawLabel(juce::Graphics& g, juce::Label& label)
{
    g.fillAll(label.findColour(juce::Label::backgroundColourId));

    if (!label.isBeingEdited())
    {
        const auto font = getLabelFont(label);
        auto colour = label.findColour(juce::Label::textColourId);
        if (!label.isEnabled())
            colour = colour.withMultipliedAlpha(0.5f);

        g.setColour(colour);
        g.setFont(font);

        const auto textArea = getLabelBorderSize(label).subtractedFrom(label.getLocalBounds());
        g.drawFittedText(label.getText(), textArea, label.getJustificationType(),
                         juce::jmax(1, static_cast<int>(static_cast<float>(textArea.getHeight()) / font.getHeight())),
                         label.getMinimumHorizontalScale());

        g.setColour(label.findColour(juce::Label::outlineColourId));
    }
    else
    {
        g.setColour(label.findColour(juce::Label::outlineWhenEditingColourId));
    }

    g.drawRect(label.getLocalBounds());
}

void GEditLookAndFeel::fillTextEditorBackground(juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    g.setColour(editor.findColour(juce::TextEditor::backgroundColourId));
    g.fillRect(0, 0, width, height);
}

void GEditLookAndFeel::drawTextEditorOutline(juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    if (!editor.isEnabled())
        return;

    const bool focused = editor.hasKeyboardFocus(true) && !editor.isReadOnly();
    g.setColour(
        editor.findColour(focused ? juce::TextEditor::focusedOutlineColourId : juce::TextEditor::outlineColourId));
    g.drawRect(0, 0, width, height, 1);
}

// --- scroll bar ---------------------------------------------------------------------------------

int GEditLookAndFeel::getDefaultScrollbarWidth() { return 8; }

void GEditLookAndFeel::drawScrollbar(juce::Graphics& g, juce::ScrollBar& bar, int x, int y, int width, int height,
                                     bool isScrollbarVertical, int thumbStartPosition, int thumbSize, bool isMouseOver,
                                     bool isMouseDown)
{
    g.setColour(bar.findColour(juce::ScrollBar::trackColourId));
    g.fillRect(x, y, width, height);

    if (thumbSize <= 0)
        return;

    const auto thumb = (isScrollbarVertical ? juce::Rectangle<int>(x, thumbStartPosition, width, thumbSize)
                                            : juce::Rectangle<int>(thumbStartPosition, y, thumbSize, height))
                           .toFloat()
                           .reduced(2.0f);

    auto colour = bar.findColour(juce::ScrollBar::thumbColourId);
    if (isMouseDown)
        colour = theme::textDim;
    else if (isMouseOver)
        colour = theme::controlHover.brighter(0.1f);

    g.setColour(colour);
    g.fillRoundedRectangle(thumb, juce::jmin(thumb.getWidth(), thumb.getHeight()) * 0.5f);
}

// --- sliders ------------------------------------------------------------------------------------

void GEditLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                        float sliderPosProportional, float rotaryStartAngle, float rotaryEndAngle,
                                        juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat().reduced(2.0f);
    const auto radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto lineW = juce::jmax(1.5f, radius * 0.16f);
    const auto arcRadius = radius - lineW * 0.5f;
    const auto centre = bounds.getCentre();
    const auto toAngle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);
    const juce::PathStrokeType stroke(lineW, juce::PathStrokeType::curved, juce::PathStrokeType::butt);

    // Track arc.
    juce::Path track;
    track.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour(slider.findColour(juce::Slider::rotarySliderOutlineColourId));
    g.strokePath(track, stroke);

    // Value arc: from the centre for bipolar ranges (e.g. pan, gain around 0 dB), else from the start.
    if (slider.isEnabled())
    {
        const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
        const auto fromAngle = bipolar ? rotaryStartAngle + static_cast<float>(slider.valueToProportionOfLength(0.0)) *
                                                                (rotaryEndAngle - rotaryStartAngle)
                                       : rotaryStartAngle;
        juce::Path value;
        value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, juce::jmin(fromAngle, toAngle),
                            juce::jmax(fromAngle, toAngle), true);
        g.setColour(slider.findColour(juce::Slider::rotarySliderFillColourId));
        g.strokePath(value, stroke);
    }

    // Pointer from near the centre out to the arc.
    const auto pointerLength = arcRadius - lineW * 0.5f;
    const auto tip = centre.getPointOnCircumference(pointerLength, toAngle);
    const auto base = centre.getPointOnCircumference(pointerLength * 0.25f, toAngle);
    g.setColour(slider.isEnabled() ? slider.findColour(juce::Slider::thumbColourId) : theme::textDim);
    g.drawLine({base, tip}, juce::jmax(1.5f, lineW * 0.8f));
}

void GEditLookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                        float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle style,
                                        juce::Slider& slider)
{
    if (slider.isTwoValue() || slider.isThreeValue())
    {
        juce::LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style,
                                               slider);
        return;
    }

    const auto area = juce::Rectangle<int>(x, y, width, height).toFloat();
    const auto valueColour = slider.isEnabled() ? slider.findColour(juce::Slider::trackColourId) : theme::textDim;

    if (slider.isBar())
    {
        // Ableton-style bar: the field fills up from one side.
        drawField(g, slider.getLocalBounds().toFloat(), slider.findColour(juce::Slider::backgroundColourId),
                  theme::outline);
        const auto fill =
            style == juce::Slider::LinearBarVertical ? area.withTop(sliderPos) : area.withRight(sliderPos);
        g.setColour(valueColour.withMultipliedAlpha(0.85f));
        g.fillRect(fill.reduced(1.0f));
        return;
    }

    const bool vertical = slider.isVertical();
    const auto trackW = 2.0f;

    // Track, then the value part of it, then a small rectangular thumb.
    const juce::Point<float> start = vertical ? juce::Point<float>(area.getCentreX(), area.getBottom())
                                              : juce::Point<float>(area.getX(), area.getCentreY());
    const juce::Point<float> end = vertical ? juce::Point<float>(area.getCentreX(), area.getY())
                                            : juce::Point<float>(area.getRight(), area.getCentreY());
    const juce::Point<float> thumbPos =
        vertical ? juce::Point<float>(area.getCentreX(), sliderPos) : juce::Point<float>(sliderPos, area.getCentreY());

    g.setColour(slider.findColour(juce::Slider::backgroundColourId));
    g.drawLine({start, end}, trackW);
    g.setColour(valueColour);
    g.drawLine({start, thumbPos}, trackW);

    const auto thumb = vertical ? juce::Rectangle<float>(12.0f, 6.0f) : juce::Rectangle<float>(6.0f, 12.0f);
    drawField(g, thumb.withCentre(thumbPos),
              slider.isEnabled() ? slider.findColour(juce::Slider::thumbColourId) : theme::textDim, theme::outline);
}

int GEditLookAndFeel::getSliderThumbRadius(juce::Slider& slider)
{
    return slider.isRotary() ? juce::LookAndFeel_V4::getSliderThumbRadius(slider) : 6;
}

juce::Font GEditLookAndFeel::getSliderPopupFont(juce::Slider&) { return theme::font(12.0f); }

// --- tooltips -----------------------------------------------------------------------------------

juce::Rectangle<int> GEditLookAndFeel::getTooltipBounds(const juce::String& tipText, juce::Point<int> screenPos,
                                                        juce::Rectangle<int> parentArea)
{
    const auto tl = layoutTooltip(tipText, theme::text);
    const auto w = static_cast<int>(tl.getWidth() + 14.0f);
    const auto h = static_cast<int>(tl.getHeight() + 8.0f);

    // Below and to the right of the pointer, flipped to stay on screen.
    return juce::Rectangle<int>(screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 8) : screenPos.x + 12,
                                screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6) : screenPos.y + 14, w, h)
        .constrainedWithin(parentArea);
}

void GEditLookAndFeel::drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height)
{
    const juce::Rectangle<float> r(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
    g.setColour(findColour(juce::TooltipWindow::backgroundColourId));
    g.fillRect(r);
    g.setColour(findColour(juce::TooltipWindow::outlineColourId));
    g.drawRect(r, 1.0f);

    layoutTooltip(text, findColour(juce::TooltipWindow::textColourId)).draw(g, r.reduced(7.0f, 4.0f));
}

// --- separators / resizers ----------------------------------------------------------------------

void GEditLookAndFeel::drawStretchableLayoutResizerBar(juce::Graphics& g, int w, int h, bool isVerticalBar,
                                                       bool isMouseOver, bool isMouseDragging)
{
    // A thin dark gap between panels; a faint accent line appears while hovering / dragging.
    g.fillAll(theme::background);

    if (isMouseOver || isMouseDragging)
    {
        g.setColour(theme::accent.withAlpha(isMouseDragging ? 0.8f : 0.45f));
        if (isVerticalBar)
            g.fillRect(w / 2, 0, 1, h);
        else
            g.fillRect(0, h / 2, w, 1);
    }
}

void GEditLookAndFeel::drawResizableFrame(juce::Graphics& g, int w, int h, const juce::BorderSize<int>&)
{
    g.setColour(theme::outline);
    g.drawRect(0, 0, w, h, 1);
}

// --- alert windows ------------------------------------------------------------------------------

juce::Font GEditLookAndFeel::getAlertWindowTitleFont() { return theme::font(14.0f, true); }
juce::Font GEditLookAndFeel::getAlertWindowMessageFont() { return theme::font(13.0f); }
juce::Font GEditLookAndFeel::getAlertWindowFont() { return theme::font(12.0f); }

} // namespace gedit::ui
