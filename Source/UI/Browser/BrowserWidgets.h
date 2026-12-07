#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

namespace gedit::browser
{

/** Header toggle that turns file preview on/off, drawn as a pair of headphones. */
class PreviewButton : public juce::Button
{
public:
    PreviewButton();
    void paintButton(juce::Graphics&, bool isHighlighted, bool isDown) override;
};

/** Thin waveform strip at the bottom of the browser showing the selected file. */
class PreviewStrip : public juce::Component, private juce::ChangeListener
{
public:
    explicit PreviewStrip(juce::AudioFormatManager&);
    ~PreviewStrip() override;

    /** Show a file's waveform; pass a default File (or a non-audio one) to clear. */
    void setFile(const juce::File&);

    void paint(juce::Graphics&) override;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }

    juce::AudioThumbnailCache cache{8};
    juce::AudioThumbnail thumbnail;
    juce::File file;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PreviewStrip)
};

} // namespace gedit::browser
