#pragma once

#include "Model/Edit.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <atomic>
#include <memory>

namespace gedit
{

/** Plays the Edit's arrangement through the audio device, plus browser previews and a metronome.

    Public API is the contract the UI relies on: all methods are called from the message thread
    unless noted. Positions are timeline beats (0 = bar 1). */
class AudioEngine : private Edit::Listener
{
public:
    explicit AudioEngine(Edit& edit);
    ~AudioEngine() override;

    juce::AudioFormatManager& getFormatManager() noexcept { return formatManager; }
    juce::AudioDeviceManager& getDeviceManager() noexcept { return deviceManager; }

    /** Decode the whole file into memory and make it the edit's source (calls edit.setSource).
        Returns false if the file can't be read. Stops playback and moves to beat 0. */
    bool loadSource(const juce::File& file);

    void play();
    void stop();
    bool isPlaying() const noexcept;

    /** Current playhead. Safe to call from any thread. */
    double getPositionBeats() const noexcept;
    void setPositionBeats(double beats);

    void setMetronomeEnabled(bool enabled);
    bool isMetronomeEnabled() const noexcept;

    /** Audition a file from the browser, mixed over the arrangement. */
    void previewFile(const juce::File& file);
    void stopPreview();
    bool isPreviewing() const noexcept;

    /** Output peak level for meters, 0..1 (linear), decaying. channel 0 = left, 1 = right. */
    float getOutputLevel(int channel) const noexcept;
    /** Audio callback CPU load, 0..1. */
    double getCpuUsage() const;

private:
    void editChanged() override;

    Edit& edit;
    juce::AudioFormatManager formatManager;
    juce::AudioDeviceManager deviceManager;

    // Implementation detail; the engine implementation owns everything below.
    std::atomic<double> positionBeats{0.0};
    std::atomic<bool> playing{false}, metronome{false}, previewing{false};

    /** Audio callback, snapshot publishing, source decoding and preview playback (AudioEngine.cpp). */
    class Impl;
    std::unique_ptr<Impl> impl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioEngine)
};

} // namespace gedit
