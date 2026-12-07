#include "AudioEngine.h"

namespace gedit
{

AudioEngine::AudioEngine()
{
    formatManager.registerBasicFormats();

    const auto error = deviceManager.initialiseWithDefaultDevices(0, 2);
    if (error.isNotEmpty())
        DBG("Audio device init failed: " << error);

    sourcePlayer.setSource(&transport);
    deviceManager.addAudioCallback(&sourcePlayer);
}

AudioEngine::~AudioEngine()
{
    deviceManager.removeAudioCallback(&sourcePlayer);
    sourcePlayer.setSource(nullptr);
    transport.setSource(nullptr);
}

bool AudioEngine::loadFile(const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (reader == nullptr)
        return false;

    const auto sampleRate = reader->sampleRate;
    auto newSource = std::make_unique<juce::AudioFormatReaderSource>(reader.release(), true);

    transport.stop();
    transport.setSource(newSource.get(), 0, nullptr, sampleRate);
    readerSource = std::move(newSource);
    return true;
}

double AudioEngine::getLengthSeconds() const { return transport.getLengthInSeconds(); }

void AudioEngine::play() { transport.start(); }
void AudioEngine::stop() { transport.stop(); }
bool AudioEngine::isPlaying() const { return transport.isPlaying(); }

double AudioEngine::getPositionSeconds() const { return transport.getCurrentPosition(); }
void AudioEngine::setPositionSeconds(double seconds) { transport.setPosition(seconds); }

} // namespace gedit
