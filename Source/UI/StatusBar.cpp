#include "StatusBar.h"
#include "Theme.h"

namespace gedit
{

namespace
{
constexpr double messageDurationMs = 3000.0;
} // namespace

StatusBar::StatusBar()
{
    setInterceptsMouseClicks(false, false);

    // UTF-8 escapes keep the source ASCII: U+00B7 middle dot, U+2318 Command key symbol.
    const auto dot = juce::String::fromUTF8("  \xc2\xb7  ");
    const auto cmd = juce::String::fromUTF8("\xe2\x8c\x98");
    hints = "Space: Play/Stop" + dot + cmd + "E: Split" + dot + cmd + "D: Duplicate" + dot + cmd + "Z: Undo";
    juce::Desktop::getInstance().addGlobalMouseListener(&watcher);
}

StatusBar::~StatusBar() { juce::Desktop::getInstance().removeGlobalMouseListener(&watcher); }

void StatusBar::setMessage(const juce::String& text)
{
    message = text;
    messageExpiryMs = juce::Time::getMillisecondCounterHiRes() + messageDurationMs;
    startTimer(100);
    repaint();
}

void StatusBar::setHintText(const juce::String& text)
{
    hints = text;
    repaint();
}

void StatusBar::timerCallback()
{
    if (juce::Time::getMillisecondCounterHiRes() >= messageExpiryMs)
    {
        stopTimer();
        message.clear();
        updateHoverText();
        repaint();
    }
}

juce::String StatusBar::findTooltipFor(juce::Component* c)
{
    for (; c != nullptr; c = c->getParentComponent())
        if (auto* client = dynamic_cast<juce::TooltipClient*>(c))
            if (auto tip = client->getTooltip(); tip.isNotEmpty())
                return tip;

    return {};
}

void StatusBar::updateHoverText()
{
    auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    auto text = findTooltipFor(under);

    if (text != hoverText)
    {
        hoverText = std::move(text);
        if (message.isEmpty())
            repaint();
    }
}

void StatusBar::paint(juce::Graphics& g)
{
    g.fillAll(theme::panelRaised);
    g.setColour(theme::outline);
    g.fillRect(0, 0, getWidth(), 1);

    auto area = getLocalBounds().withTrimmedTop(1).reduced(8, 0);
    const auto font = theme::font(11.5f);
    g.setFont(font);

    // Hints on the right get their natural width (but never more than half the bar).
    if (hints.isNotEmpty())
    {
        const auto hintWidth = juce::jmin(area.getWidth() / 2,
                                          juce::GlyphArrangement::getStringWidthInt(font, hints) + 4);
        g.setColour(theme::textDim);
        g.drawText(hints, area.removeFromRight(hintWidth), juce::Justification::centredRight, true);
        area.removeFromRight(16);
    }

    // Temporary message wins over hover help.
    if (message.isNotEmpty())
    {
        g.setColour(theme::accent);
        g.drawText(message, area, juce::Justification::centredLeft, true);
    }
    else if (hoverText.isNotEmpty())
    {
        g.setColour(theme::text);
        g.drawText(hoverText, area, juce::Justification::centredLeft, true);
    }
}

} // namespace gedit
