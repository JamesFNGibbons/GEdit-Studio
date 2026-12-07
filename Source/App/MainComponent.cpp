#include "MainComponent.h"
#include "UI/Theme.h"

namespace gedit
{

MainComponent::MainComponent() { setSize(1400, 860); }

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(theme::background);
    g.setColour(theme::textDim);
    g.setFont(theme::font(14.0f));
    g.drawText("GEdit Studio", getLocalBounds(), juce::Justification::centred);
}

} // namespace gedit
