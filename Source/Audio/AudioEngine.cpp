// STUB: compiles and keeps state but makes no sound. Replaced by the real engine.
#include "AudioEngine.h"

namespace gedit
{

AudioEngine::AudioEngine(Edit& e) : edit(e)
{
    formatManager.registerBasicFormats();
    edit.addListener(this);
}

AudioEngine::~AudioEngine() { edit.removeListener(this); }

bool AudioEngine::loadSource(const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (reader == nullptr)
        return false;
    stop();
    positionBeats = 0.0;
    edit.setSource(file, static_cast<double>(reader->lengthInSamples) / reader->sampleRate);
    return true;
}

void AudioEngine::play() { playing = true; }
void AudioEngine::stop() { playing = false; }
bool AudioEngine::isPlaying() const noexcept { return playing; }
double AudioEngine::getPositionBeats() const noexcept { return positionBeats; }
void AudioEngine::setPositionBeats(double b) { positionBeats = juce::jmax(0.0, b); }
void AudioEngine::setMetronomeEnabled(bool b) { metronome = b; }
bool AudioEngine::isMetronomeEnabled() const noexcept { return metronome; }
void AudioEngine::previewFile(const juce::File&) { previewing = true; }
void AudioEngine::stopPreview() { previewing = false; }
bool AudioEngine::isPreviewing() const noexcept { return previewing; }
float AudioEngine::getOutputLevel(int) const noexcept { return 0.0f; }
double AudioEngine::getCpuUsage() const { return 0.0; }
void AudioEngine::editChanged() {}

} // namespace gedit
