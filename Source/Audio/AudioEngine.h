#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

namespace gedit
{

/** Owns the audio device and plays the loaded source file.
    For now this streams the whole source; rendering the Edit's clip arrangement
    is the next step (see README roadmap). */
class AudioEngine
{
public:
    AudioEngine();
    ~AudioEngine();

    juce::AudioFormatManager& getFormatManager() noexcept { return formatManager; }
    juce::AudioDeviceManager& getDeviceManager() noexcept { return deviceManager; }

    /** Load a file for playback. Returns false if the format isn't supported. */
    bool loadFile(const juce::File& file);

    double getLengthSeconds() const;

    void play();
    void stop();
    bool isPlaying() const;

    double getPositionSeconds() const;
    void setPositionSeconds(double seconds);

private:
    juce::AudioFormatManager formatManager;
    juce::AudioDeviceManager deviceManager;
    juce::AudioSourcePlayer sourcePlayer;
    juce::AudioTransportSource transport;
    std::unique_ptr<juce::AudioFormatReaderSource> readerSource;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioEngine)
};

} // namespace gedit
