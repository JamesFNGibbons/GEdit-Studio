#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

namespace gedit
{

/** One waveform overview of the source file, shared by every view that draws it
    (arrangement clips, clip detail view). Listen to it to repaint when loading progresses. */
class SourceThumbnail : public juce::ChangeBroadcaster, private juce::ChangeListener
{
public:
    explicit SourceThumbnail(juce::AudioFormatManager& formats) : thumbnail(256, formats, cache)
    {
        thumbnail.addChangeListener(this);
    }

    ~SourceThumbnail() override { thumbnail.removeChangeListener(this); }

    void setSource(const juce::File& file)
    {
        thumbnail.setSource(file.existsAsFile() ? new juce::FileInputSource(file) : nullptr);
        sendChangeMessage();
    }

    juce::AudioThumbnail& get() noexcept { return thumbnail; }
    bool isEmpty() const { return thumbnail.getNumChannels() == 0; }

    /** Draw the source between two times (channels stacked top to bottom). */
    void drawRange(juce::Graphics& g, juce::Rectangle<int> area, double startSeconds, double endSeconds,
                   float verticalZoom = 1.0f)
    {
        if (!isEmpty() && endSeconds > startSeconds && !area.isEmpty())
            thumbnail.drawChannels(g, area, startSeconds, endSeconds, verticalZoom);
    }

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { sendChangeMessage(); }

    juce::AudioThumbnailCache cache{4};
    juce::AudioThumbnail thumbnail;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SourceThumbnail)
};

} // namespace gedit
