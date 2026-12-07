/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
 * Modified: 2026-12-07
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

#include "AudioEngine.h"

#include "Core/Concurrency/LockFreePublisher.h"

#include "ArrangementRenderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace gedit::engine
{

namespace
{
/** Decode a whole file to a stereo buffer at `targetRate` (the file's own rate if targetRate <= 0). */
std::shared_ptr<SourceAudio> decodeSource(const io::AudioDecoder& decoder, const juce::File& file, double targetRate,
                                          double& lengthSeconds, juce::Result& result)
{
    io::DecodedAudio decoded;
    result = decoder.decode(file, targetRate, decoded);
    if (result.failed())
        return nullptr;

    auto audio = std::make_shared<SourceAudio>();
    audio->buffer = std::move(decoded.buffer);
    audio->sampleRate = decoded.sampleRate;
    lengthSeconds = decoded.lengthSeconds;
    return audio;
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

    juce::Result loadSource(const juce::File& file)
    {
        double lengthSeconds = 0.0;
        auto result = juce::Result::ok();
        auto audio = decodeSource(owner.decoder, file, deviceRate.load(), lengthSeconds, result);
        if (audio == nullptr)
            return result;

        owner.stop();
        owner.setPositionBeats(0.0);
        sourceFile = file;
        sources.publish(std::move(audio));
        owner.edit.setSource(file, lengthSeconds); // -> editChanged -> new snapshot
        return juce::Result::ok();
    }

    void previewFile(const juce::File& file)
    {
        stopPreview();

        std::unique_ptr<juce::AudioFormatReader> reader(owner.formats.createReaderFor(file));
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
                const auto end =
                    ArrangementRenderer::render(*audioSnapshot, audioSource.get(), mixBuffer, 0, n, start, options);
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
        auto result = juce::Result::ok();
        if (auto audio = decodeSource(owner.decoder, sourceFile, deviceRate.load(), lengthSeconds, result))
            sources.publish(std::move(audio));
    }

    AudioEngine& owner;
    bool isShutDown = false;

    core::LockFreePublisher<ArrangementSnapshot> snapshots;
    core::LockFreePublisher<SourceAudio> sources;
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
AudioEngine::AudioEngine(model::Edit& e, io::AudioFormats& f) : edit(e), formats(f), decoder(f)
{
    impl = std::make_unique<Impl>(*this);
    edit.addListener(this);
}

AudioEngine::~AudioEngine()
{
    edit.removeListener(this);
    impl->shutdown();
}

juce::Result AudioEngine::loadSource(const juce::File& file) { return impl->loadSource(file); }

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

// TODO(#13): placeholder until the engine mixes several tracks; only the primary source plays.
juce::Result AudioEngine::addTrackFromFile(const juce::File& file, std::optional<double> downbeatAtBeats,
                                           std::optional<int> insertIndex, juce::Uuid* newTrackId)
{
    if (!edit.hasSource())
    {
        auto result = loadSource(file);
        if (result.wasOk() && newTrackId != nullptr && !edit.getTracks().empty())
            *newTrackId = edit.getTracks().front().id;
        return result;
    }

    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->sampleRate <= 0.0)
        return juce::Result::fail("Couldn't open " + file.getFileName());
    const auto length = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
    const auto id = edit.addTrackWithFile(file, length, std::nullopt, downbeatAtBeats, insertIndex);
    if (newTrackId != nullptr)
        *newTrackId = id;
    return juce::Result::ok();
}

juce::Result AudioEngine::prepareProject(model::Edit::ProjectState& project)
{
    if (project.sources.empty())
        return juce::Result::ok();
    auto& primary = project.sources.front();
    if (auto result = loadSource(primary.file); result.failed())
        return result;
    primary.lengthSeconds = edit.getSourceLengthSeconds();
    return juce::Result::ok();
}

float AudioEngine::getTrackLevel(const juce::Uuid&, int) const noexcept { return 0.0f; }
double AudioEngine::getCpuUsage() const { return deviceManager.getCpuUsage(); }

void AudioEngine::editChanged() { impl->publishSnapshot(); }

} // namespace gedit::engine
