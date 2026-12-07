#include "LevelMeter.h"
#include "UI/Theme.h"

#include <cmath>

namespace gedit
{

namespace
{
constexpr double peakHoldMs = 1500.0;   // how long the peak tick stays put
constexpr float peakFallPerUpdate = 0.02f; // then how fast it falls, per setLevels() call

// Zone boundaries as proportions of the meter: below -18 dB green, -18..-6 dB yellow, above red.
constexpr float midZone = (-18.0f - LevelMeter::minDb) / -LevelMeter::minDb;
constexpr float highZone = (-6.0f - LevelMeter::minDb) / -LevelMeter::minDb;

juce::Colour zoneColour(float proportion)
{
    if (proportion >= highZone)
        return theme::meterHigh;
    if (proportion >= midZone)
        return theme::meterMid;
    return theme::meterLow;
}
} // namespace

float LevelMeter::toProportion(float linear) noexcept
{
    const auto db = linear > 0.0f ? juce::jmax(minDb, 20.0f * std::log10(linear)) : minDb;
    return juce::jlimit(0.0f, 1.0f, (db - minDb) / -minDb);
}

void LevelMeter::setLevels(float left, float right)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const std::array<float, 2> input{left, right};
    bool changed = false;

    for (size_t i = 0; i < channels.size(); ++i)
    {
        auto& ch = channels[i];
        const auto level = toProportion(input[i]);

        auto peak = ch.peak;
        if (level >= peak)
        {
            peak = level;
            ch.peakTimeMs = now;
        }
        else if (now - ch.peakTimeMs > peakHoldMs)
        {
            peak = juce::jmax(level, peak - peakFallPerUpdate);
        }

        if (!juce::approximatelyEqual(level, ch.level) || !juce::approximatelyEqual(peak, ch.peak))
            changed = true;

        ch.level = level;
        ch.peak = peak;
    }

    if (changed)
        repaint();
}

void LevelMeter::drawBar(juce::Graphics& g, juce::Rectangle<float> area, const Channel& ch) const
{
    g.setColour(theme::background);
    g.fillRect(area);

    // Filled part, split into the three colour zones.
    const auto w = area.getWidth();
    const auto fillTo = ch.level * w;
    const std::array<std::pair<float, float>, 3> zones{{{0.0f, midZone}, {midZone, highZone}, {highZone, 1.0f}}};
    const std::array<juce::Colour, 3> colours{theme::meterLow, theme::meterMid, theme::meterHigh};

    for (size_t z = 0; z < zones.size(); ++z)
    {
        const auto x0 = zones[z].first * w;
        const auto x1 = juce::jmin(zones[z].second * w, fillTo);
        if (x1 > x0)
        {
            g.setColour(colours[z]);
            g.fillRect(area.getX() + x0, area.getY(), x1 - x0, area.getHeight());
        }
    }

    // Peak-hold tick.
    if (ch.peak > 0.0f)
    {
        const auto x = area.getX() + juce::jmax(0.0f, ch.peak * w - 1.5f);
        g.setColour(zoneColour(ch.peak));
        g.fillRect(x, area.getY(), 1.5f, area.getHeight());
    }
}

void LevelMeter::paint(juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();

    g.setColour(theme::outline);
    g.fillRoundedRectangle(r, theme::cornerRadius);

    r = r.reduced(1.0f);
    const auto barHeight = (r.getHeight() - 1.0f) * 0.5f;
    drawBar(g, r.removeFromTop(barHeight), channels[0]);
    r.removeFromTop(1.0f);
    drawBar(g, r, channels[1]);
}

} // namespace gedit
