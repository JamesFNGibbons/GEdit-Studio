#pragma once

#include "Model/Edit.h"
#include "UI/Widgets/NumberBox.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

namespace gedit
{

/** Facts about the source file that aren't in the model, read once per file. */
struct SourceInfo
{
    double sampleRate = 0.0;
    int numChannels = 0;
};

/** A titled property box (like Ableton's "Clip" / "Sample" boxes in the Clip View). */
class PropertyBox : public juce::Component
{
public:
    static constexpr int titleHeight = 18;
    static constexpr int rowHeight = 18;
    static constexpr int rowGap = 4;
    static constexpr int padding = 6;

    explicit PropertyBox(juce::String title);
    void paint(juce::Graphics&) override;

protected:
    juce::Rectangle<int> getContentArea() const;
    /** Draw a small dim caption (e.g. "Gain") left-aligned in `area`. */
    static void drawCaption(juce::Graphics&, juce::Rectangle<int> area, const juce::String& text);
    static void styleButton(juce::TextButton&);

private:
    juce::String title;
};

//==============================================================================================
/** Clickable colour chip; opens a small grid of the clip palette. */
class ColourSwatch : public juce::Component, public juce::SettableTooltipClient
{
public:
    ColourSwatch();
    void setSwatchColour(juce::Colour c);
    std::function<void(juce::Colour)> onColourChosen;

    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    juce::Colour colour;
};

//==============================================================================================
/** "Clip" box: name, colour, gain. */
class ClipBox : public PropertyBox
{
public:
    static constexpr int preferredWidth = 156;

    explicit ClipBox(Edit&);
    /** Show this clip's values (call on every edit/selection change; safe mid-drag). */
    void update(const Clip&);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    Edit& edit;
    std::optional<juce::Uuid> clipId;

    ColourSwatch swatch;
    juce::Label nameLabel;
    NumberBox gainBox;
    juce::Rectangle<int> gainCaption;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClipBox)
};

//==============================================================================================
/** "Sample" box: source file facts, tempo (BPM, ÷2 / ×2), the clip's source Start/End, and the
    first downbeat ("Set 1.1.1" + nudge). */
class SampleBox : public PropertyBox
{
public:
    static constexpr int preferredWidth = 206;

    explicit SampleBox(Edit&);
    void update(const Clip&, const SourceInfo&);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    const Clip* getClip() const;
    void nudgeFirstBeat(double direction);
    void wrapInGesture(NumberBox&, const juce::String& name);

    Edit& edit;
    std::optional<juce::Uuid> clipId;

    juce::String fileName, infoText;
    juce::Rectangle<int> fileRow, infoRow, bpmCaption, startCaption, endCaption;

    NumberBox bpmBox, startBox, endBox;
    juce::TextButton halveButton, doubleButton, setFirstBeatButton, nudgeLeftButton, nudgeRightButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleBox)
};

} // namespace gedit
