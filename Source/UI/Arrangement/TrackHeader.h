#pragma once

#include "Model/Edit.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit
{

/** Track header on the right of the lane (Ableton keeps them there): track name (source
    file name), clip count, tempo and length. Purely informational. */
class TrackHeader : public juce::Component
{
public:
    explicit TrackHeader(Edit&);

    void paint(juce::Graphics&) override;

private:
    Edit& edit;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrackHeader)
};

} // namespace gedit
