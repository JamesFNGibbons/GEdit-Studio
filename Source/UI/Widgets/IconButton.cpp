#include "IconButton.h"
#include "Icons.h"
#include "UI/Theme.h"

namespace gedit
{

IconButton::IconButton(const juce::String& name, juce::Path iconPath)
    : juce::Button(name), icon(std::move(iconPath)), onIcon(theme::accent)
{
}

void IconButton::setIcon(juce::Path iconPath)
{
    icon = std::move(iconPath);
    repaint();
}

void IconButton::setOnColours(std::optional<juce::Colour> fill, juce::Colour iconColour)
{
    onFill = fill;
    onIcon = iconColour;
    repaint();
}

void IconButton::setIconScale(float proportionOfHeight)
{
    iconScale = juce::jlimit(0.1f, 1.0f, proportionOfHeight);
    repaint();
}

void IconButton::paintButton(juce::Graphics& g, bool isMouseOver, bool isButtonDown)
{
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    const bool on = getToggleState();

    // Body.
    auto fill = (on && onFill.has_value()) ? *onFill : theme::control;
    if (isButtonDown)
        fill = fill.brighter(0.2f);
    else if (isMouseOver)
        fill = (on && onFill.has_value()) ? fill.brighter(0.1f) : theme::controlHover;
    if (!isEnabled())
        fill = fill.withMultipliedAlpha(0.5f);

    g.setColour(fill);
    g.fillRoundedRectangle(bounds, theme::cornerRadius);
    g.setColour(theme::outline);
    g.drawRoundedRectangle(bounds, theme::cornerRadius, 1.0f);

    // Icon, centred in a square proportional to the button height.
    auto iconColour = on ? onIcon : theme::text;
    if (!isEnabled())
        iconColour = iconColour.withMultipliedAlpha(0.4f);

    const auto size = bounds.getHeight() * iconScale;
    g.setColour(iconColour);
    icons::draw(g, icon, juce::Rectangle<float>(size, size).withCentre(bounds.getCentre()));
}

} // namespace gedit
