/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
 * Modified: 2026-12-08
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

#include "ControlBar.h"
#include "UI/Theme.h"
#include "UI/Widgets/Icons.h"

#include <array>
#include <cmath>

namespace gedit::ui
{

namespace
{
constexpr double minBpm = 20.0, maxBpm = 999.0;
constexpr double tapResetMs = 2000.0; // taps further apart than this start a new measurement
constexpr int maxTaps = 5;            // 5 taps = the last 4 intervals averaged
constexpr int refreshHz = 30;

constexpr int controlHeight = 20;
constexpr int spacing = 3;   // between controls inside a group
constexpr int groupGap = 12; // between sub-groups (with a divider line)
constexpr int margin = 8;    // left / right edges

struct GridChoice
{
    const char* name;
    double beats;
};

// ComboBox item ids are index + 1.
constexpr std::array<GridChoice, 6> gridChoices{
    {{"1 Bar", 4.0}, {"1/2", 2.0}, {"1/4", 1.0}, {"1/8", 0.5}, {"1/16", 0.25}, {"1/32", 0.125}}};
} // namespace

ControlBar::ControlBar(model::Edit& e, model::EditorState& es, engine::AudioEngine& ae)
    : edit(e),
      editorState(es),
      engine(ae),
      halveButton(juce::String::fromUTF8("\xc3\xb7"
                                         "2")), // U+00F7 division sign
      doubleButton(juce::String::fromUTF8("\xc3\x97"
                                          "2")), // U+00D7 multiplication sign
      metronomeButton("Metronome", icons::metronome()),
      playButton("Play", icons::play()),
      stopButton("Stop", icons::stop()),
      loopButton("Loop", icons::loop())
{
    // --- left group: tempo, time signature, metronome, grid -------------------------------------
    tapButton.setTooltip("Tap Tempo: click in time with the music to set the tempo (averages the last 4 taps).");
    tapButton.onClick = [this] { tapTempo(); };

    tempoBox.setRange(minBpm, maxBpm, 0.01);
    tempoBox.setNumDecimalPlaces(2);
    tempoBox.setDragSensitivity(0.1);
    tempoBox.setDefaultValue(120.0);
    tempoBox.setTooltip("Tempo (BPM). Drag up/down to change, Shift for fine, double-click to type.");
    tempoBox.onDragStart = [this]
    {
        tempoDragging = true;
        tempoBeforeDrag = edit.getBeatGrid().getBpm();
        edit.beginGesture("Change Tempo");
    };
    tempoBox.onDragEnd = [this]
    {
        tempoDragging = false;
        edit.endGesture();
        const auto now = edit.getBeatGrid().getBpm();
        if (onTempoChangedByUser != nullptr && !juce::exactlyEqual(now, tempoBeforeDrag))
            onTempoChangedByUser(tempoBeforeDrag, now);
    };
    tempoBox.onValueChange = [this](double bpm) { changeTempo(bpm); };

    halveButton.setTooltip("Halve the tempo.");
    halveButton.onClick = [this] { scaleTempo(0.5); };
    doubleButton.setTooltip("Double the tempo.");
    doubleButton.onClick = [this] { scaleTempo(2.0); };

    timeSignature.setFont(theme::font(12.0f));
    timeSignature.setJustificationType(juce::Justification::centred);
    timeSignature.setColour(juce::Label::backgroundColourId, theme::control);
    timeSignature.setColour(juce::Label::outlineColourId, theme::outline);
    timeSignature.setColour(juce::Label::textColourId, theme::textDim);
    timeSignature.setTooltip("Time signature, taken from the source's beat grid.");

    metronomeButton.setClickingTogglesState(true);
    metronomeButton.setOnColours(theme::accent, theme::textOnAccent);
    metronomeButton.setIconScale(0.6f);
    metronomeButton.setTooltip("Metronome: click on every beat during playback.");
    metronomeButton.onClick = [this] { engine.setMetronomeEnabled(metronomeButton.getToggleState()); };

    for (size_t i = 0; i < gridChoices.size(); ++i)
        gridBox.addItem(gridChoices[i].name, static_cast<int>(i) + 1);
    gridBox.setTooltip("Grid size: the step that selections, clip moves, trims, the loop and the insert "
                       "marker snap to while quantise is on.");

    quantiseButton.setClickingTogglesState(true);
    quantiseButton.setTooltip("Quantise (Cmd+4): snap all editing to the grid so cuts stay in time. "
                              "Hold Cmd while dragging to bypass it once.");
    quantiseButton.onClick = [this] { editorState.setQuantiseEnabled(quantiseButton.getToggleState()); };

    crossfadeButton.setClickingTogglesState(true);
    crossfadeButton.setTooltip("Crossfade drops: a clip dragged over the end or start of another crossfades into it "
                               "(the overlap becomes the fade) instead of just overwriting it.");
    crossfadeButton.onClick = [this] { editorState.setCrossfadeDropEnabled(crossfadeButton.getToggleState()); };
    gridBox.onChange = [this]
    {
        const auto index = gridBox.getSelectedId() - 1;
        if (juce::isPositiveAndBelow(index, static_cast<int>(gridChoices.size())))
            editorState.setGridDivisionBeats(gridChoices[static_cast<size_t>(index)].beats);
    };

    // --- centre group: position, transport, loop -----------------------------------------------
    positionField.setTooltip("Arrangement position (bars. beats. sixteenths). "
                             "Drag up/down to move by bars, Shift by sixteenths, double-click to type.");
    positionField.onValueChange = [this](double beats)
    {
        // While stopped, scrubbing moves the insert marker, which is where playback starts.
        if (!engine.isPlaying())
            editorState.setInsertMarkerBeats(beats);
        engine.setPositionBeats(beats);
    };

    playButton.setOnColours(std::nullopt, theme::play);
    playButton.setTooltip("Play (Space).");
    playButton.onClick = [this]
    {
        if (onPlay)
            onPlay();
        else
            engine.play();
        refreshTransport();
    };

    stopButton.setTooltip("Stop (Space).");
    stopButton.onClick = [this]
    {
        if (onStop)
            onStop();
        else
            engine.stop();
        refreshTransport();
    };

    loopButton.setOnColours(theme::loop, theme::textOnAccent);
    loopButton.setIconScale(0.55f);
    loopButton.setTooltip("Loop: repeat the loop region during playback.");
    loopButton.onClick = [this] { edit.setLoopEnabled(!edit.getLoop().enabled); };

    loopStartField.setDragStepBeats(1.0);
    loopStartField.setRange(0.0, 1.0e5);
    loopStartField.setTooltip("Loop start (bars. beats. sixteenths). Drag to move by beats, Shift by sixteenths.");
    loopStartField.onDragStart = [this] { edit.beginGesture("Move Loop"); };
    loopStartField.onDragEnd = [this] { edit.endGesture(); };
    loopStartField.onValueChange = [this](double start) { setLoopFromFields(start, loopLengthField.getValueBeats()); };

    loopLengthField.setDragStepBeats(1.0);
    loopLengthField.setRange(0.25, 1.0e5);
    loopLengthField.setTooltip("Loop length (bars. beats. sixteenths). Drag to change by beats, Shift by sixteenths.");
    loopLengthField.onDragStart = [this] { edit.beginGesture("Change Loop Length"); };
    loopLengthField.onDragEnd = [this] { edit.endGesture(); };
    loopLengthField.onValueChange = [this](double length)
    { setLoopFromFields(loopStartField.getValueBeats(), length); };

    // --- right group: follow, CPU, meter --------------------------------------------------------
    followButton.setClickingTogglesState(true);
    followButton.setTooltip("Follow: scroll the arrangement to keep the playhead in view.");
    followButton.onClick = [this] { editorState.setFollowEnabled(followButton.getToggleState()); };

    cpuLabel.setFont(theme::font(11.0f));
    cpuLabel.setJustificationType(juce::Justification::centredRight);
    cpuLabel.setColour(juce::Label::textColourId, theme::textDim);
    cpuLabel.setTooltip("CPU load of the audio engine.");

    meter.setTooltip("Output level (left / right).");
    addAndMakeVisible(loudness);

    sectionSwitcher.onSectionChosen = [this](Section section)
    {
        if (onSectionChosen)
            onSectionChosen(section);
    };

    for (auto* c : std::initializer_list<juce::Component*>{
             &tapButton, &tempoBox, &halveButton, &doubleButton, &timeSignature, &metronomeButton, &quantiseButton,
             &gridBox, &crossfadeButton, &positionField, &playButton, &stopButton, &loopButton, &loopStartField,
             &loopLengthField, &sectionSwitcher, &followButton, &cpuLabel, &meter})
        addAndMakeVisible(c);

    // Transport buttons shouldn't steal keyboard focus (Space must keep reaching the app).
    for (auto* b : std::initializer_list<juce::Button*>{&tapButton, &halveButton, &doubleButton, &metronomeButton,
                                                        &quantiseButton, &crossfadeButton, &playButton, &stopButton,
                                                        &loopButton, &followButton})
        b->setWantsKeyboardFocus(false);

    edit.addListener(this);
    editorState.addChangeListener(this);

    refreshFromEdit();
    refreshFromEditorState();
    timerCallback(); // fills in transport state, CPU and meters straight away
    startTimerHz(refreshHz);
}

ControlBar::~ControlBar()
{
    stopTimer();
    editorState.removeChangeListener(this);
    edit.removeListener(this);
}

void ControlBar::setSection(Section section) { sectionSwitcher.setSection(section); }

// --- model sync ---------------------------------------------------------------------------------

void ControlBar::editChanged() { refreshFromEdit(); }

void ControlBar::changeListenerCallback(juce::ChangeBroadcaster*) { refreshFromEditorState(); }

void ControlBar::refreshFromEdit()
{
    const auto& grid = edit.getBeatGrid();
    const auto bpb = grid.getBeatsPerBar();

    tempoBox.setValue(grid.getBpm(), juce::dontSendNotification);
    timeSignature.setText(juce::String(bpb) + " / 4", juce::dontSendNotification);

    positionField.setBeatsPerBar(bpb);
    positionField.setDragStepBeats(static_cast<double>(bpb));
    loopStartField.setBeatsPerBar(bpb);
    loopLengthField.setBeatsPerBar(bpb);

    const auto& loop = edit.getLoop();
    loopStartField.setValueBeats(loop.range.start);
    loopLengthField.setValueBeats(loop.range.length());
    loopButton.setToggleState(loop.enabled, juce::dontSendNotification);
}

void ControlBar::refreshFromEditorState()
{
    const auto division = editorState.getGridDivisionBeats();
    int id = 0;
    for (size_t i = 0; i < gridChoices.size(); ++i)
        if (std::abs(gridChoices[i].beats - division) < 1.0e-6)
            id = static_cast<int>(i) + 1;
    gridBox.setSelectedId(id, juce::dontSendNotification);
    quantiseButton.setToggleState(editorState.isQuantiseEnabled(), juce::dontSendNotification);
    crossfadeButton.setToggleState(editorState.isCrossfadeDropEnabled(), juce::dontSendNotification);

    followButton.setToggleState(editorState.isFollowEnabled(), juce::dontSendNotification);

    if (!engine.isPlaying() && !positionField.isInteracting())
        positionField.setValueBeats(getDisplayPositionBeats());
}

double ControlBar::getDisplayPositionBeats() const
{
    return engine.isPlaying() ? engine.getPositionBeats() : editorState.getInsertMarkerBeats();
}

void ControlBar::refreshTransport()
{
    const bool playing = engine.isPlaying();
    playButton.setToggleState(playing, juce::dontSendNotification);
    metronomeButton.setToggleState(engine.isMetronomeEnabled(), juce::dontSendNotification);

    if (!positionField.isInteracting())
        positionField.setValueBeats(getDisplayPositionBeats());
}

void ControlBar::timerCallback()
{
    refreshTransport();

    const auto cpu = juce::roundToInt(juce::jlimit(0.0, 1.0, engine.getCpuUsage()) * 100.0);
    if (cpu != lastCpuPercent)
    {
        lastCpuPercent = cpu;
        cpuLabel.setText("CPU " + juce::String(cpu) + "%", juce::dontSendNotification);
    }

    meter.setLevels(engine.getOutputLevel(0), engine.getOutputLevel(1));
}

// --- actions ------------------------------------------------------------------------------------

void ControlBar::tapTempo()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();

    if (!tapTimesMs.isEmpty() && now - tapTimesMs.getLast() > tapResetMs)
        tapTimesMs.clearQuick();

    tapTimesMs.add(now);
    while (tapTimesMs.size() > maxTaps)
        tapTimesMs.remove(0);

    if (tapTimesMs.size() >= 2)
    {
        const auto averageMs = (tapTimesMs.getLast() - tapTimesMs.getFirst()) / (tapTimesMs.size() - 1);
        if (averageMs > 0.0)
            changeTempo(juce::jlimit(minBpm, maxBpm, 60000.0 / averageMs));
    }
}

void ControlBar::scaleTempo(double factor)
{
    changeTempo(juce::jlimit(minBpm, maxBpm, edit.getBeatGrid().getBpm() * factor));
}

void ControlBar::changeTempo(double bpm)
{
    const auto before = edit.getBeatGrid().getBpm();
    edit.setBpm(bpm);
    const auto after = edit.getBeatGrid().getBpm();
    if (!tempoDragging && onTempoChangedByUser != nullptr && !juce::exactlyEqual(before, after))
        onTempoChangedByUser(before, after);
}

void ControlBar::setLoopFromFields(double start, double length)
{
    auto loop = edit.getLoop();
    loop.range = {start, start + length};
    edit.setLoop(loop);
}

// --- layout & painting --------------------------------------------------------------------------

void ControlBar::resized()
{
    dividerXs.clearQuick();

    const auto y = (getHeight() - controlHeight) / 2;
    int x = margin;

    auto place = [&](juce::Component& c, int width, int gapAfter = spacing)
    {
        c.setBounds(x, y, width, controlHeight);
        x += width + gapAfter;
    };
    auto divider = [&]
    {
        // Called after a control placed with gapAfter = 0: put the line in the middle of the gap.
        dividerXs.add(x + groupGap / 2);
        x += groupGap;
    };

    // Left group.
    place(tapButton, 34);
    place(tempoBox, 56);
    place(halveButton, 24);
    place(doubleButton, 24, 0);
    divider();
    place(timeSignature, 40, 0);
    divider();
    place(metronomeButton, 26, 0);
    divider();
    place(quantiseButton, 24);
    place(gridBox, 64, 0);
    divider();
    place(crossfadeButton, 28, 0);
    const auto leftEnd = x;

    // Right group, laid out from the right edge: the section switcher, then the master loudness, follow, CPU and meter.
    // The switcher shows every section when there's room beside the centre group, otherwise it
    // collapses to a single menu button.
    constexpr int followW = 50, cpuW = 54, meterW = 64, loudnessW = theme::controlBarLoudnessWidth;
    constexpr int timeW = 74, transportW = 26, sectionGap = 8;
    constexpr int centreW = timeW + sectionGap + 3 * transportW + 2 * spacing + sectionGap + timeW + spacing + timeW;
    const auto fixedStart = getWidth() - margin - (loudnessW + spacing + followW + spacing + cpuW + spacing + meterW);
    const auto roomForSwitcher = fixedStart - (leftEnd + groupGap + centreW + groupGap) - groupGap;
    const bool compactSwitcher = roomForSwitcher < SectionSwitcher::getPreferredWidth(false);
    sectionSwitcher.setCompact(compactSwitcher);
    const auto switcherW = SectionSwitcher::getPreferredWidth(compactSwitcher);
    const auto rightStart = fixedStart - groupGap - switcherW;
    x = rightStart;
    place(sectionSwitcher, switcherW, 0);
    divider();
    place(loudness, loudnessW);
    place(followButton, followW);
    place(cpuLabel, cpuW);
    // The meter is shorter than other controls: two 4px bars.
    meter.setBounds(x, (getHeight() - 11) / 2, meterW, 11);

    // Centre group: centred in the window, but pushed aside rather than overlapping its neighbours.
    x = juce::jmax(leftEnd + groupGap, juce::jmin((getWidth() - centreW) / 2, rightStart - groupGap - centreW));
    dividerXs.add(x - groupGap / 2);
    place(positionField, timeW, sectionGap);
    place(playButton, transportW);
    place(stopButton, transportW);
    place(loopButton, transportW, sectionGap);
    place(loopStartField, timeW);
    place(loopLengthField, timeW, 0);
    dividerXs.add(x + groupGap / 2);
}

void ControlBar::paint(juce::Graphics& g)
{
    g.fillAll(theme::panelRaised);

    // Bottom edge separating the bar from the panels below.
    g.setColour(theme::outline);
    g.fillRect(0, getHeight() - 1, getWidth(), 1);

    // Faint dividers between control groups.
    g.setColour(theme::outline.withAlpha(0.7f));
    const auto top = (getHeight() - controlHeight) / 2;
    for (auto dx : dividerXs)
        g.fillRect(dx, top + 2, 1, controlHeight - 4);
}

} // namespace gedit::ui
