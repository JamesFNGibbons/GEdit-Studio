#pragma once

#include "Audio/AudioEngine.h"
#include "Model/Edit.h"
#include "Model/EditorState.h"
#include "UI/Widgets/IconButton.h"
#include "UI/Widgets/LevelMeter.h"
#include "UI/Widgets/NumberBox.h"
#include "UI/Widgets/TimeField.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace gedit
{

/** The strip across the top of the window, laid out like Ableton's control bar:

    left   TAP | tempo | /2 x2 | time signature | metronome | grid quantise
    centre position | play stop loop | loop start | loop length
    right  follow | CPU | output meter

    Model-backed controls (tempo, loop, grid, follow) refresh from Edit / EditorState
    notifications, so undo/redo shows up immediately. Engine readouts (position, play state,
    CPU, meters) are polled by a ~30 Hz timer.

    Preferred height: theme::controlBarHeight. */
class ControlBar : public juce::Component,
                   private Edit::Listener,
                   private juce::ChangeListener,
                   private juce::Timer
{
public:
    ControlBar(Edit&, EditorState&, AudioEngine&);
    ~ControlBar() override;

    /** Play / Stop button actions. Integration decides the semantics (e.g. start from the insert
        marker). If unset, the buttons call engine.play() / engine.stop() directly. */
    std::function<void()> onPlay;
    std::function<void()> onStop;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    // Model / engine callbacks.
    void editChanged() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void refreshFromEdit();
    void refreshFromEditorState();
    void refreshTransport();

    // Actions.
    void tapTempo();
    void scaleTempo(double factor);
    void setLoopFromFields(double start, double length);
    /** Position shown in the position field: the playhead while playing, else the insert marker. */
    double getDisplayPositionBeats() const;

    Edit& edit;
    EditorState& editorState;
    AudioEngine& engine;

    // Left group.
    juce::TextButton tapButton{"TAP"};
    NumberBox tempoBox;
    juce::TextButton halveButton, doubleButton;
    juce::Label timeSignature;
    IconButton metronomeButton;
    juce::TextButton quantiseButton{"Q"};
    juce::ComboBox gridBox;

    // Centre group.
    TimeField positionField{TimeField::Mode::position};
    IconButton playButton, stopButton, loopButton;
    TimeField loopStartField{TimeField::Mode::position};
    TimeField loopLengthField{TimeField::Mode::length};

    // Right group.
    juce::TextButton followButton{"Follow"};
    juce::Label cpuLabel;
    LevelMeter meter;

    // Group bounds, remembered for painting the subtle dividers between groups.
    juce::Array<int> dividerXs;

    juce::Array<double> tapTimesMs;
    int lastCpuPercent = -1;
    bool tempoDragging = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControlBar)
};

} // namespace gedit
