#pragma once

#include "Model/Edit.h"
#include "Model/EditorState.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit
{

/** Placeholder while the panels are built. Gets replaced by the full window layout. */
class MainComponent : public juce::Component
{
public:
    MainComponent();
    void paint(juce::Graphics&) override;

private:
    Edit edit;
    EditorState editorState;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};

} // namespace gedit
