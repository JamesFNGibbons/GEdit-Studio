#include "TrackHeader.h"

#include "UI/Theme.h"

namespace gedit
{

TrackHeader::TrackHeader(Edit& e) : edit(e)
{
    setOpaque(true);
}

void TrackHeader::paint(juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.fillAll(theme::panelRaised);

    // 1 px separator against the lane on the left.
    g.setColour(theme::outline);
    g.fillRect(r.removeFromLeft(1));
    g.fillRect(r.removeFromBottom(1));

    // Title bar in the track colour, like Ableton's track header.
    const auto& clips = edit.getClips();
    const auto trackColour = clips.empty() ? theme::control : clips.front().colour;
    auto title = r.removeFromTop(theme::clipTitleHeight + 3);
    g.setColour(trackColour);
    g.fillRect(title);

    const auto name = edit.hasSource() ? edit.getSourceFile().getFileNameWithoutExtension() : juce::String("1 Audio");
    g.setColour(edit.hasSource() ? theme::textOnAccent : theme::text);
    g.setFont(theme::font(12.0f, true));
    g.drawText(name, title.reduced(6, 0), juce::Justification::centredLeft, true);

    r.reduce(6, 4);
    g.setFont(theme::font(11.5f));
    g.setColour(theme::textDim);

    if (!edit.hasSource())
    {
        g.drawText("No audio", r.removeFromTop(16), juce::Justification::centredLeft, true);
        return;
    }

    const auto n = static_cast<int>(clips.size());
    g.drawText(juce::String(n) + (n == 1 ? " clip" : " clips"), r.removeFromTop(16),
               juce::Justification::centredLeft, true);

    const auto bpm = edit.getBeatGrid().getBpm();
    g.drawText(juce::String(bpm, 2) + " BPM", r.removeFromTop(16), juce::Justification::centredLeft, true);

    const auto secs = edit.getLengthBeats() * edit.secondsPerBeat();
    const auto total = static_cast<int>(std::lround(secs));
    g.drawText("Length " + juce::String(total / 60) + ":" + juce::String(total % 60).paddedLeft('0', 2),
               r.removeFromTop(16), juce::Justification::centredLeft, true);
}

} // namespace gedit
