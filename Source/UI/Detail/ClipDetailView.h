#pragma once

#include "ClipPropertyBoxes.h"
#include "SampleEditor.h"

#include "Model/Edit.h"
#include "Model/EditorState.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit
{

class AudioEngine;
class SourceThumbnail;

/** Bottom panel showing the focused clip, in the spirit of Ableton's Clip View.

    Left: compact "Clip" (name, colour, gain) and "Sample" (file facts, BPM, ÷2/×2, Start/End,
    Set 1.1.1, first-beat nudge) property boxes. Right: the SampleEditor with the whole source
    waveform, grid, the clip's region handles and the first-downbeat marker.

    Shows a dim hint when no clip is focused. Follows Edit (including undo/redo), EditorState and
    SourceThumbnail changes. */
class ClipDetailView : public juce::Component, private Edit::Listener, private juce::ChangeListener
{
public:
    ClipDetailView(Edit&, EditorState&, AudioEngine&, SourceThumbnail&);
    ~ClipDetailView() override;

    /** Height the panel is designed for (title + five property rows). */
    static constexpr int preferredHeight = 150;
    /** Below this height the property boxes start clipping. */
    static constexpr int minimumHeight = 132;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void editChanged() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    /** Pull everything from the model into the child components. */
    void refresh();
    void updateSourceInfo();

    Edit& edit;
    EditorState& editorState;
    AudioEngine& engine;
    SourceThumbnail& thumbnail;

    ClipBox clipBox;
    SampleBox sampleBox;
    SampleEditor sampleEditor;

    bool hasClip = false;
    juce::File infoFile; // file sourceInfo was read from
    SourceInfo sourceInfo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClipDetailView)
};

} // namespace gedit
