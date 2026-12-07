#include "AudioEngine.h"

#include "ArrangementRenderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace gedit
{

namespace
{
/** Hands immutable objects from the message thread to the audio thread.

    The message thread publishes under a SpinLock; the audio thread only ever try-locks it, so it
    never blocks (if the lock is busy it keeps the object it already has and picks up the new one on
    the next callback). Every published object is also kept in a release pool owned by the message
    thread, so the audio thread never drops the last reference: objects are freed by collect()
    on the message thread once nobody else holds them. */
template <typename T>
class Publisher
{
public:
    // message thread
    void publish(std::shared_ptr<const T> object)
    {
        pool.push_back(object);
        const juce::SpinLock::ScopedLockType sl(lock);
        pending = std::move(object);
    }

    // message thread
    void collect()
    {
        pool.erase(std::remove_if(pool.begin(), pool.end(), [](const auto& p) { return p.use_count() <= 1; }),
                   pool.end());
    }

    // audio thread: refresh `current` if a newer object is available and the lock is free.
    void fetch(std::shared_ptr<const T>& current) noexcept
    {
        const juce::SpinLock::ScopedTryLockType sl(lock);
        if (sl.isLocked() && current != pending)
            current = pending;
    }

private:
    juce::SpinLock lock;
    std::shared_ptr<const T> pending;
    std::vector<std::shared_ptr<const T>> pool;
};

/** Read a whole file into a stereo buffer at `targetRate` (or the file's own rate if targetRate <= 0). */
std::shared_ptr<SourceAudio> decodeFile(juce::AudioFormatManager& formats, const juce::File& file, double targetRate,
                                        double& lengthSeconds)
{
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0
        || reader->lengthInSamples > std::numeric_limits<int>::max() / 4)
        return nullptr;

    const auto fileRate = reader->sampleRate;
    const auto len = static_cast<int>(reader->lengthInSamples);
    lengthSeconds = static_cast<double>(len) / fileRate;

    juce::AudioBuffer<float> decoded(2, len);
    decoded.clear();
    if (!reader->read(&decoded, 0, len, 0, true, true))
        return nullptr;
    if (reader->numChannels == 1)
        decoded.copyFrom(1, 0, decoded, 0, 0, len);

    auto result = std::make_shared<SourceAudio>();

    if (targetRate <= 0.0 || juce::approximatelyEqual(targetRate, fileRate))
    {
        result->buffer = std::move(decoded);
        result->sampleRate = fileRate;
        return result;
    }

    // Resample once, here, so the audio thread plays the buffer sample-for-sample.
    const auto ratio = fileRate / targetRate; // input samples per output sample
    const auto outLen = static_cast<int>(std::ceil(static_cast<double>(len) / ratio));
    // Compensate the interpolator's own delay so source times stay exact.
    const auto latency = static_cast<int>(std::lround(juce::LagrangeInterpolator::getBaseLatency() / ratio));

    result->buffer.setSize(2, outLen);
    result->sampleRate = targetRate;
    std::vector<float> temp(static_cast<size_t>(outLen + latency));

    for (int ch = 0; ch < 2; ++ch)
    {
        juce::LagrangeInterpolator interpolator;
        interpolator.process(ratio, decoded.getReadPointer(ch), temp.data(), outLen + latency, len, 0);
        result->buffer.copyFrom(ch, 0, temp.data() + latency, outLen);
    }

    return result;
}
} // namespace

// =============================================================================================
class AudioEngine::Impl : public juce::AudioIODeviceCallback, private juce::Timer, private juce::AsyncUpdater
{
public:
    explicit Impl(AudioEngine& o) : owner(o)
    {
        previewThread.startThread(juce::Thread::Priority::normal);
        publishSnapshot();
        startTimerHz(20);

        const auto error = owner.deviceManager.initialiseWithDefaultDevices(0, 2);
        if (error.isNotEmpty())
            DBG("AudioEngine: " << error);
        owner.deviceManager.addAudioCallback(this);
    }

    ~Impl() override { shutdown(); }

    void shutdown()
    {
        if (isShutDown)
            return;
        isShutDown = true;

        stopTimer();
        cancelPendingUpdate();
        owner.deviceManager.removeAudioCallback(this);
        owner.deviceManager.closeAudioDevice();
        transport.setSource(nullptr);
        readerSource.reset();
        previewThread.stopThread(2000);
    }

    // --- message thread ---------------------------------------------------------------------
    void publishSnapshot() { snapshots.publish(ArrangementSnapshot::fromEdit(owner.edit)); }

    bool loadSource(const juce::File& file)
    {
        double lengthSeconds = 0.0;
        auto audio = decodeFile(owner.formatManager, file, deviceRate.load(), lengthSeconds);
        if (audio == nullptr)
            return false;

        owner.stop();
        owner.setPositionBeats(0.0);
        sourceFile = file;
        sources.publish(std::move(audio));
        owner.edit.setSource(file, lengthSeconds); // -> editChanged -> new snapshot
        return true;
    }

    void previewFile(const juce::File& file)
    {
        stopPreview();

        std::unique_ptr<juce::AudioFormatReader> reader(owner.formatManager.createReaderFor(file));
        if (reader == nullptr || !deviceRunning.load())
            return; // no device: nothing would ever finish playing, so don't claim to be previewing

        const auto rate = reader->sampleRate;
        readerSource = std::make_unique<juce::AudioFormatReaderSource>(reader.release(), true);
        transport.setSource(readerSource.get(), 32768, &previewThread, rate, 2);
        transport.setPosition(0.0);
        transport.start();
        owner.previewing = true;
    }

    void stopPreview()
    {
        owner.previewing = false;
        if (readerSource == nullptr)
            return;
        if (deviceRunning.load())
            transport.stop(); // short fade-out; waits (briefly) for the audio thread to acknowledge
        transport.setSource(nullptr);
        readerSource.reset();
    }

    float getLevel(int channel) const noexcept
    {
        return juce::isPositiveAndBelow(channel, 2) ? levels[static_cast<size_t>(channel)].load() : 0.0f;
    }

    // --- audio device -----------------------------------------------------------------------
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override
    {
        const auto rate = device->getCurrentSampleRate();
        const auto blockSize = juce::jmax(512, device->getCurrentBufferSizeSamples());
        sampleRate = rate;
        mixBuffer.setSize(2, blockSize, false, true, false);
        previewBuffer.setSize(2, blockSize, false, true, false);
        transport.prepareToPlay(blockSize, rate);

        const auto previous = deviceRate.exchange(rate);
        if (!juce::approximatelyEqual(previous, rate))
            triggerAsyncUpdate(); // re-decode the source at the new rate, on the message thread

        deviceRunning = true;
    }

    void audioDeviceStopped() override
    {
        deviceRunning = false;
        transport.releaseResources();
        for (auto& l : levels)
            l = 0.0f;
    }

    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const* outputs, int numOutputs,
                                          int numSamples, const juce::AudioIODeviceCallbackContext&) override
    {
        const juce::ScopedNoDenormals noDenormals;

        snapshots.fetch(audioSnapshot);
        sources.fetch(audioSource);

        const ArrangementRenderer::Options options{sampleRate, owner.metronome.load()};

        for (int done = 0; done < numSamples;)
        {
            const int n = juce::jmin(numSamples - done, mixBuffer.getNumSamples());
            mixBuffer.clear(0, n);

            if (owner.playing.load() && audioSnapshot != nullptr)
            {
                auto start = owner.positionBeats.load();
                const auto end = ArrangementRenderer::render(*audioSnapshot, audioSource.get(), mixBuffer, 0, n,
                                                             start, options);
                // If the UI moved the playhead meanwhile, keep its value: the next block starts there.
                owner.positionBeats.compare_exchange_strong(start, end);
            }

            // Always pull from the transport (silent when idle) so its stop() can complete the fade.
            const juce::AudioSourceChannelInfo info(&previewBuffer, 0, n);
            transport.getNextAudioBlock(info);
            for (int ch = 0; ch < 2; ++ch)
                mixBuffer.addFrom(ch, 0, previewBuffer, ch, 0, n);

            writeOutputs(outputs, numOutputs, done, n);
            updateMeters(n);
            done += n;
        }
    }

private:
    void writeOutputs(float* const* outputs, int numOutputs, int offset, int n) noexcept
    {
        for (int ch = 0; ch < numOutputs; ++ch)
        {
            auto* dest = outputs[ch];
            if (dest == nullptr)
                continue;
            dest += offset;

            if (numOutputs == 1)
            {
                juce::FloatVectorOperations::copyWithMultiply(dest, mixBuffer.getReadPointer(0), 0.5f, n);
                juce::FloatVectorOperations::addWithMultiply(dest, mixBuffer.getReadPointer(1), 0.5f, n);
            }
            else if (ch < 2)
                juce::FloatVectorOperations::copy(dest, mixBuffer.getReadPointer(ch), n);
            else
                juce::FloatVectorOperations::clear(dest, n);
        }
    }

    void updateMeters(int n) noexcept
    {
        constexpr double releaseSeconds = 0.3; // time constant of the meter fall-off
        const auto decay = static_cast<float>(std::exp(-static_cast<double>(n) / (releaseSeconds * sampleRate)));
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto peak = mixBuffer.getMagnitude(ch, 0, n);
            auto& level = levels[static_cast<size_t>(ch)];
            level = juce::jmax(peak, level.load() * decay);
        }
    }

    // --- message thread callbacks ------------------------------------------------------------
    void timerCallback() override
    {
        if (owner.previewing.load() && readerSource != nullptr && transport.hasStreamFinished())
            stopPreview();

        snapshots.collect();
        sources.collect();
    }

    void handleAsyncUpdate() override
    {
        if (sourceFile == juce::File())
            return;

        // Same file, new device rate: swap the audio only, the arrangement is untouched.
        double lengthSeconds = 0.0;
        if (auto audio = decodeFile(owner.formatManager, sourceFile, deviceRate.load(), lengthSeconds))
            sources.publish(std::move(audio));
    }

    AudioEngine& owner;
    bool isShutDown = false;

    Publisher<ArrangementSnapshot> snapshots;
    Publisher<SourceAudio> sources;
    juce::File sourceFile;
    std::atomic<double> deviceRate{0.0};
    std::atomic<bool> deviceRunning{false};
    std::array<std::atomic<float>, 2> levels{};

    // Preview
    juce::TimeSliceThread previewThread{"GEdit preview read-ahead"};
    std::unique_ptr<juce::AudioFormatReaderSource> readerSource;
    juce::AudioTransportSource transport;

    // Audio-thread only (also touched in audioDeviceAboutToStart, which never overlaps callbacks)
    std::shared_ptr<const ArrangementSnapshot> audioSnapshot;
    std::shared_ptr<const SourceAudio> audioSource;
    juce::AudioBuffer<float> mixBuffer{2, 512}, previewBuffer{2, 512};
    double sampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE(Impl)
};

// =============================================================================================
AudioEngine::AudioEngine(Edit& e) : edit(e)
{
    formatManager.registerBasicFormats();
    impl = std::make_unique<Impl>(*this);
    edit.addListener(this);
}

AudioEngine::~AudioEngine()
{
    edit.removeListener(this);
    impl->shutdown();
}

bool AudioEngine::loadSource(const juce::File& file) { return impl->loadSource(file); }

void AudioEngine::play() { playing = true; }
void AudioEngine::stop() { playing = false; }
bool AudioEngine::isPlaying() const noexcept { return playing; }

double AudioEngine::getPositionBeats() const noexcept { return positionBeats; }
void AudioEngine::setPositionBeats(double b) { positionBeats = juce::jmax(0.0, b); }

void AudioEngine::setMetronomeEnabled(bool b) { metronome = b; }
bool AudioEngine::isMetronomeEnabled() const noexcept { return metronome; }

void AudioEngine::previewFile(const juce::File& file) { impl->previewFile(file); }
void AudioEngine::stopPreview() { impl->stopPreview(); }
bool AudioEngine::isPreviewing() const noexcept { return previewing; }

float AudioEngine::getOutputLevel(int channel) const noexcept { return impl->getLevel(channel); }
double AudioEngine::getCpuUsage() const { return deviceManager.getCpuUsage(); }

void AudioEngine::editChanged() { impl->publishSnapshot(); }

} // namespace gedit
