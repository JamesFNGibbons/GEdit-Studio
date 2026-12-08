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

#include "AudioEngine.h"

#include "Core/Concurrency/LockFreePublisher.h"

#include "ArrangementRenderer.h"
#include "DeviceChain.h"
#include "MasterBus.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <vector>

namespace gedit::engine
{

namespace
{
/** Decoded audio for one file, as the message thread caches it. */
using CachedSource = DecodedSource;

/** Decode a whole file to a stereo buffer at `targetRate` (the file's own rate if targetRate <= 0). */
juce::Result decodeSource(const io::AudioDecoder& decoder, const juce::File& file, double targetRate, CachedSource& out)
{
    io::DecodedAudio decoded;
    if (auto result = decoder.decode(file, targetRate, decoded); result.failed())
        return result;
    if (decoded.lengthSeconds <= 0.0 || decoded.buffer.getNumSamples() == 0)
        return juce::Result::fail("\"" + file.getFileName() + "\" contains no audio.");

    auto audio = std::make_shared<SourceAudio>();
    audio->buffer = std::move(decoded.buffer);
    audio->sampleRate = decoded.sampleRate;
    out.audio = std::move(audio);
    out.lengthSeconds = decoded.lengthSeconds;
    out.soundStartSeconds = decoded.soundStartSeconds;
    return juce::Result::ok();
}

/** What the audio thread plays: an arrangement snapshot with its source audio resolved, published as
    one immutable object so the two can never disagree. */
struct PlaybackState
{
    std::shared_ptr<const ArrangementSnapshot> snapshot;
    std::vector<std::shared_ptr<const SourceAudio>> audio; // owns what `sources` points to
    std::vector<const SourceAudio*> sources;               // parallel to snapshot->sources; null = not decoded
    std::vector<int> trackSlots;                           // parallel to snapshot->tracks; -1 = no slot
    // The running devices. Chains carry over from state to state while only their settings change, so
    // the shared pointers keep each alive until no published state uses it (freed by collect()).
    std::vector<std::shared_ptr<DeviceChain>> chainOwners;
    std::vector<DeviceChain*> trackChains; // parallel to snapshot->tracks; null = no devices
    std::shared_ptr<DeviceChain> masterChain;
};
} // namespace

// =============================================================================================
/** Decoded source audio, the audio callback and preview playback.

    Source audio is cached on the message thread by file (several sources of the same file share
    one decode). Audio for sources the edit no longer uses is kept while the edit has undo history,
    so undoing a track removal plays straight away; it is dropped when the history is cleared (a new
    file or project) or the device rate changes. A source with no cached audio is decoded when the
    edit next changes. */
class AudioEngine::Impl : public juce::AudioIODeviceCallback, private juce::Timer, private juce::AsyncUpdater
{
public:
    /** Tracks with a meter and a gain ramp. Further tracks still play, unmetered and unsmoothed. */
    static constexpr int maxTrackSlots = 256;

    explicit Impl(AudioEngine& o) : owner(o)
    {
        scratch.prepare(mixBuffer.getNumSamples(), maxTrackSlots);
        masterBus.prepare(44100.0, mixBuffer.getNumSamples());
        slotOwners.assign(static_cast<size_t>(maxTrackSlots), juce::Uuid::null());
        slotAudible.assign(static_cast<size_t>(maxTrackSlots), false);

        previewThread.startThread(juce::Thread::Priority::normal);
        publishState();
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

    // --- message thread: edit and sources ----------------------------------------------------
    void editChanged()
    {
        // Without undo history no removed source can come back, so their audio can go.
        auto& undo = owner.edit.getUndoManager();
        if (!undo.canUndo() && !undo.canRedo())
            pruneCache();
        publishState();
    }

    juce::Result loadSource(const juce::File& file)
    {
        CachedSource decoded;
        if (auto result = getOrDecode(file, decoded); result.failed())
            return result;
        loadDecodedSource(file, decoded);
        return juce::Result::ok();
    }

    void loadDecodedSource(const juce::File& file, const DecodedSource& decoded)
    {
        storeDecoded(file, decoded);
        owner.stop();
        owner.setPositionBeats(0.0);
        owner.edit.setSource(file, decoded.lengthSeconds, decoded.soundStartSeconds); // -> editChanged -> new state
    }

    juce::Result addTrackFromFile(const juce::File& file, std::optional<double> downbeatAtBeats,
                                  std::optional<int> insertIndex, juce::Uuid* newTrackId)
    {
        CachedSource decoded;
        if (auto result = getOrDecode(file, decoded); result.failed())
            return result;
        const auto id = addDecodedTrack(file, decoded, downbeatAtBeats, insertIndex);
        if (newTrackId != nullptr)
            *newTrackId = id;
        return juce::Result::ok();
    }

    std::unique_ptr<DecodeJob> createDecodeJob(const juce::File& file) const
    {
        const auto rate = deviceRate.load();
        DecodedSource cached;
        if (const auto it = cache.find(file.getFullPathName()); it != cache.end() && isAtRate(it->second, rate))
            cached = it->second;
        return std::make_unique<DecodeJob>(owner.formats, file, rate, cached);
    }

    /** Keep a decode made elsewhere (a DecodeJob). An entry already at the device rate wins over
        one that isn't (the device may have changed while the job ran). */
    void storeDecoded(const juce::File& file, const DecodedSource& decoded)
    {
        if (decoded.audio == nullptr)
            return;
        const auto key = file.getFullPathName();
        const auto rate = deviceRate.load();
        if (const auto it = cache.find(key);
            it != cache.end() && isAtRate(it->second, rate) && !isAtRate(decoded, rate))
            return;
        cache[key] = decoded;
        failedFiles.erase(key);
    }

    juce::Uuid addDecodedTrack(const juce::File& file, const DecodedSource& decoded,
                               std::optional<double> downbeatAtBeats, std::optional<int> insertIndex)
    {
        storeDecoded(file, decoded);

        if (!owner.edit.hasSource())
        {
            // Starting from an empty edit, like loadSource (but undoable).
            owner.stop();
            owner.setPositionBeats(0.0);
        }

        // -> editChanged -> new state (playback carries on: the audio thread picks it up seamlessly)
        return owner.edit.addTrackWithFile(file, decoded.lengthSeconds, std::nullopt, downbeatAtBeats, insertIndex,
                                           decoded.soundStartSeconds);
    }

    juce::Result prepareProject(model::Edit::ProjectState& project)
    {
        // Decode everything first, so a failure changes nothing.
        std::map<juce::String, CachedSource> decoded;
        for (const auto& source : project.sources)
        {
            const auto key = source.file.getFullPathName();
            if (decoded.count(key) != 0)
                continue;
            CachedSource entry;
            if (auto result = getOrDecode(source.file, entry, false); result.failed())
                return result;
            decoded[key] = std::move(entry);
        }

        owner.stop();
        owner.setPositionBeats(0.0);
        for (auto& source : project.sources)
        {
            const auto& entry = decoded[source.file.getFullPathName()];
            source.lengthSeconds = entry.lengthSeconds;
            source.soundStartSeconds = entry.soundStartSeconds;
        }
        for (auto& [key, entry] : decoded)
            cache[key] = std::move(entry);
        failedFiles.clear();
        return juce::Result::ok();
    }

    PlaybackAudio getPlaybackAudio() const
    {
        if (latestState == nullptr)
            return {};
        return {latestState->snapshot, latestState->audio};
    }

    // --- message thread: preview ----------------------------------------------------------------
    void previewFile(const juce::File& file)
    {
        stopPreview();

        std::unique_ptr<juce::AudioFormatReader> reader(owner.formats.createReaderFor(file));
        if (reader == nullptr || !deviceRunning.load())
            return; // no device: nothing would ever finish playing, so don't claim to be previewing

        const auto rate = reader->sampleRate;
        previewSource(std::make_unique<juce::AudioFormatReaderSource>(reader.release(), true), rate, 0.0);
    }

    bool previewSource(std::unique_ptr<juce::PositionableAudioSource> source, double rate, double startSeconds)
    {
        stopPreview();
        if (source == nullptr || rate <= 0.0 || !deviceRunning.load())
            return false; // no device: nothing would ever finish playing, so don't claim to be previewing

        // Read ahead on previewThread: the audio thread only ever takes what is already buffered.
        readerSource = std::move(source);
        transport.setSource(readerSource.get(), 32768, &previewThread, rate, 2);
        transport.setPosition(juce::jmax(0.0, startSeconds));
        transport.start();
        ++previewSerial;
        owner.previewing = true;
        return true;
    }

    double getPreviewPosition() const
    {
        return owner.previewing.load() && readerSource != nullptr ? transport.getCurrentPosition() : 0.0;
    }

    juce::uint32 getPreviewSerial() const noexcept { return previewSerial; }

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

    // --- any thread: meters ---------------------------------------------------------------------
    float getLevel(int channel) const noexcept
    {
        return juce::isPositiveAndBelow(channel, 2) ? levels[static_cast<size_t>(channel)].load() : 0.0f;
    }

    float getTrackLevel(const juce::Uuid& trackId, int channel) const noexcept
    {
        if (!juce::isPositiveAndBelow(channel, 2) || trackId.isNull())
            return 0.0f;

        const juce::SpinLock::ScopedLockType sl(slotLock); // never taken by the audio thread
        for (size_t s = 0; s < slotOwners.size(); ++s)
            if (slotOwners[s] == trackId)
                return slotAudible[s] ? trackLevels[s * 2 + static_cast<size_t>(channel)].load() : 0.0f;
        return 0.0f;
    }

    // --- audio device -----------------------------------------------------------------------
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override
    {
        const auto rate = device->getCurrentSampleRate();
        const auto blockSize = juce::jmax(512, device->getCurrentBufferSizeSamples());
        sampleRate = rate;
        mixBuffer.setSize(2, blockSize, false, true, false);
        previewBuffer.setSize(2, blockSize, false, true, false);
        // The stretch voices for warped and transposed clips are made here, off the audio thread (the
        // constructor makes none, so an engine that never starts a device doesn't pay for them).
        StretchSettings stretch;
        stretch.voices = playbackStretchVoices;
        stretch.engine = owner.getPlaybackStretchEngine();
        stretch.sampleRate = rate;
        scratch.prepare(blockSize, maxTrackSlots, stretch);
        masterBus.prepare(rate, blockSize);
        transport.prepareToPlay(blockSize, rate);

        const auto previous = deviceRate.exchange(rate);
        const auto previousBlock = deviceBlockSize.exchange(blockSize);
        // The devices are rebuilt for the new rate or block size (publishState) on the message thread.
        if (!juce::approximatelyEqual(previous, rate) || previousBlock != blockSize)
            triggerAsyncUpdate(); // re-decode the sources at the new rate, on the message thread

        deviceRunning = true;
    }

    void audioDeviceStopped() override
    {
        deviceRunning = false;
        transport.releaseResources();
        for (auto& l : levels)
            l = 0.0f;
        for (auto& l : trackLevels)
            l = 0.0f;
    }

    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const* outputs, int numOutputs,
                                          int numSamples, const juce::AudioIODeviceCallbackContext&) override
    {
        const juce::ScopedNoDenormals noDenormals;

        states.fetch(audioState);
        masterBus.setChain(audioState != nullptr ? audioState->masterChain.get() : nullptr,
                           audioState != nullptr && audioState->snapshot != nullptr &&
                               audioState->snapshot->masterChainBypassed);

        for (int done = 0; done < numSamples;)
        {
            const int n = juce::jmin(numSamples - done, mixBuffer.getNumSamples());
            mixBuffer.clear(0, n);

            bool rendered = false;
            if (owner.playing.load() && audioState != nullptr && audioState->snapshot != nullptr)
            {
                const ArrangementRenderer::Options options{sampleRate, owner.metronome.load(), audioState->trackSlots,
                                                           audioState->trackChains, &masterBus};
                auto start = owner.positionBeats.load();
                const auto end = ArrangementRenderer::render(*audioState->snapshot, audioState->sources, scratch,
                                                             mixBuffer, 0, n, start, options);
                // If the UI moved the playhead meanwhile, keep its value: the next block starts there.
                owner.positionBeats.compare_exchange_strong(start, end);
                rendered = true;
            }

            // Always pull from the transport (silent when idle) so its stop() can complete the fade.
            const juce::AudioSourceChannelInfo info(&previewBuffer, 0, n);
            transport.getNextAudioBlock(info);
            for (int ch = 0; ch < 2; ++ch)
                mixBuffer.addFrom(ch, 0, previewBuffer, ch, 0, n);

            writeOutputs(outputs, numOutputs, done, n);
            updateMeters(n, rendered);
            done += n;
        }
    }

private:
    // --- message thread helpers ---------------------------------------------------------------
    /** Cached audio for `file` at the device rate, or a fresh decode (cached if `store`). */
    juce::Result getOrDecode(const juce::File& file, CachedSource& out, bool store = true)
    {
        const auto key = file.getFullPathName();
        const auto rate = deviceRate.load();
        if (const auto it = cache.find(key); it != cache.end() && isAtRate(it->second, rate))
        {
            out = it->second;
            return juce::Result::ok();
        }

        if (auto result = decodeSource(owner.decoder, file, rate, out); result.failed())
            return result;
        if (store)
        {
            cache[key] = out;
            failedFiles.erase(key);
        }
        return juce::Result::ok();
    }

    static bool isAtRate(const CachedSource& entry, double rate) noexcept
    {
        return rate <= 0.0 || (entry.audio != nullptr && juce::approximatelyEqual(entry.audio->sampleRate, rate));
    }

    /** Audio for a source in the edit: cached, or decoded now (e.g. a project loaded without
        prepareProject). A file that failed is not retried until the cache is pruned. */
    std::shared_ptr<const SourceAudio> audioFor(const juce::File& file)
    {
        const auto key = file.getFullPathName();
        if (const auto it = cache.find(key); it != cache.end())
            return it->second.audio;
        if (failedFiles.count(key) != 0)
            return nullptr;

        CachedSource entry;
        if (auto result = decodeSource(owner.decoder, file, deviceRate.load(), entry); result.failed())
        {
            DBG("AudioEngine: " << result.getErrorMessage());
            failedFiles.insert(key);
            return nullptr;
        }
        cache[key] = entry;
        return entry.audio;
    }

    /** Drop cached audio for files the edit doesn't use. */
    void pruneCache()
    {
        std::set<juce::String> used;
        for (const auto& source : owner.edit.getSources())
            used.insert(source.file.getFullPathName());
        std::erase_if(cache, [&](const auto& entry) { return used.count(entry.first) == 0; });
        failedFiles.clear();
    }

    /** Build the arrangement snapshot, resolve its audio and track slots, and hand it to the audio
        thread. */
    void publishState()
    {
        auto state = std::make_shared<PlaybackState>();
        state->snapshot = ArrangementSnapshot::fromEdit(owner.edit);

        for (const auto& ref : state->snapshot->sources)
        {
            auto audio = audioFor(ref.file);
            state->sources.push_back(audio.get());
            state->audio.push_back(std::move(audio));
        }

        state->trackSlots = assignSlots(*state->snapshot);
        buildChains(*state);

        // A different master chain (devices or settings; not the A/B switch, which only changes what is
        // heard) makes the loudness readings stale: restart them once the changes settle (timerCallback).
        if (latestState != nullptr && !(latestState->snapshot->masterDevices == state->snapshot->masterDevices))
        {
            masterChangedAtMs = juce::Time::getMillisecondCounter();
            masterResetPending = true;
        }
        latestState = state;
        states.publish(std::move(state));
    }

    /** The running devices for a chain: the existing ones with the new settings if only settings changed
        (and they were prepared for this rate and block size), otherwise new ones; none for an empty chain. */
    std::shared_ptr<DeviceChain> chainFor(const model::EffectChainState& devices,
                                          const std::shared_ptr<DeviceChain>& existing) const
    {
        if (devices.isEmpty())
            return nullptr;
        const auto rate = deviceRate.load() > 0.0 ? deviceRate.load() : 44100.0;
        const auto block = deviceBlockSize.load();
        if (existing != nullptr && existing->canUpdateTo(devices) &&
            juce::approximatelyEqual(existing->getSampleRate(), rate) && existing->getMaxBlockSize() >= block)
        {
            existing->update(devices); // lock-free for the audio thread
            return existing;
        }
        // Built and prepared here, on the message thread; the audio thread only ever processes it.
        return std::make_shared<DeviceChain>(devices, rate, block);
    }

    /** Give every track and the master its running devices, reusing the ones already playing. */
    void buildChains(PlaybackState& state)
    {
        std::map<juce::Uuid, std::shared_ptr<DeviceChain>> next;
        state.trackChains.reserve(state.snapshot->tracks.size());
        for (const auto& track : state.snapshot->tracks)
        {
            const auto it = liveTrackChains.find(track.id);
            auto chain = chainFor(track.devices, it != liveTrackChains.end() ? it->second : nullptr);
            state.trackChains.push_back(chain.get());
            if (chain != nullptr)
            {
                next[track.id] = chain;
                state.chainOwners.push_back(std::move(chain));
            }
        }
        liveTrackChains = std::move(next);
        liveMasterChain = chainFor(state.snapshot->masterDevices, liveMasterChain);
        state.masterChain = liveMasterChain;
    }

    /** Keep each track in the meter/ramp slot it had; give new tracks free slots and free the slots
        of tracks that are gone. Returns the slot of each snapshot track. */
    std::vector<int> assignSlots(const ArrangementSnapshot& snapshot)
    {
        std::vector<int> slots(snapshot.tracks.size(), -1);
        const juce::SpinLock::ScopedLockType sl(slotLock);

        for (size_t s = 0; s < slotOwners.size(); ++s)
        {
            if (!slotOwners[s].isNull() && snapshot.indexOfTrack(slotOwners[s]) < 0)
            {
                slotOwners[s] = juce::Uuid::null();
                slotAudible[s] = false;
            }
        }

        for (size_t i = 0; i < snapshot.tracks.size(); ++i)
        {
            const auto& track = snapshot.tracks[i];
            auto it = std::find(slotOwners.begin(), slotOwners.end(), track.id);
            if (it == slotOwners.end())
            {
                it = std::find(slotOwners.begin(), slotOwners.end(), juce::Uuid::null());
                if (it == slotOwners.end())
                    continue; // out of slots: the track plays without a meter
                *it = track.id;
                const auto s = static_cast<size_t>(it - slotOwners.begin());
                trackLevels[s * 2] = 0.0f;
                trackLevels[s * 2 + 1] = 0.0f;
            }
            const auto s = static_cast<size_t>(it - slotOwners.begin());
            slotAudible[s] = track.audible;
            slots[i] = static_cast<int>(s);
        }
        return slots;
    }

    // --- audio thread helpers -----------------------------------------------------------------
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

    void updateMeters(int n, bool rendered) noexcept
    {
        constexpr double releaseSeconds = 0.3; // time constant of the meter fall-off
        const auto decay = static_cast<float>(std::exp(-static_cast<double>(n) / (releaseSeconds * sampleRate)));
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto peak = mixBuffer.getMagnitude(ch, 0, n);
            auto& level = levels[static_cast<size_t>(ch)];
            level = juce::jmax(peak, level.load() * decay);
        }

        for (auto& level : trackLevels)
            if (const auto l = level.load(std::memory_order_relaxed); l > 0.0f)
                level.store(l * decay, std::memory_order_relaxed);

        if (!rendered)
            return;
        for (const auto slot : audioState->trackSlots)
        {
            if (slot < 0)
                continue;
            const auto& peak = scratch.tracks[static_cast<size_t>(slot)].peak;
            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto& level = trackLevels[static_cast<size_t>(slot) * 2 + ch];
                level.store(juce::jmax(peak[ch], level.load(std::memory_order_relaxed)), std::memory_order_relaxed);
            }
        }
    }

    // --- message thread callbacks ------------------------------------------------------------
    void timerCallback() override
    {
        if (owner.previewing.load() && readerSource != nullptr && transport.hasStreamFinished())
            stopPreview();

        // Debounced: dragging a device's knob restarts the measurements once, after it stops moving.
        if (masterResetPending && juce::Time::getMillisecondCounter() - masterChangedAtMs >= masterResetDebounceMs)
        {
            masterResetPending = false;
            masterBus.requestAutoReset();
        }

        states.collect();
    }

    void handleAsyncUpdate() override
    {
        // New device rate: decode the edit's sources again so they play sample for sample (until
        // then they play resampled). Audio for unused sources is dropped rather than re-decoded.
        pruneCache();
        const auto rate = deviceRate.load();
        for (auto& [key, entry] : cache)
        {
            if (isAtRate(entry, rate))
                continue;
            CachedSource fresh;
            if (decodeSource(owner.decoder, juce::File(key), rate, fresh).wasOk())
                entry = std::move(fresh);
        }
        publishState();
    }

    AudioEngine& owner;
    bool isShutDown = false;

    // Message thread
    std::map<juce::String, CachedSource> cache; // by full path
    std::set<juce::String> failedFiles;
    core::LockFreePublisher<PlaybackState> states;
    std::shared_ptr<const PlaybackState> latestState; // the last one published, for getPlaybackAudio
    // The devices playing now, by track; reused while only their settings change.
    std::map<juce::Uuid, std::shared_ptr<DeviceChain>> liveTrackChains;
    std::shared_ptr<DeviceChain> liveMasterChain;
    // The master chain changed at this time and the loudness readings are to restart (see publishState).
    static constexpr juce::uint32 masterResetDebounceMs = 400;
    juce::uint32 masterChangedAtMs = 0;
    bool masterResetPending = false;

    // Meter slots: written on the message thread, read by getTrackLevel (any thread but audio).
    mutable juce::SpinLock slotLock;
    std::vector<juce::Uuid> slotOwners; // null = free
    std::vector<bool> slotAudible;

    std::atomic<double> deviceRate{0.0};
    std::atomic<int> deviceBlockSize{512};
    std::atomic<bool> deviceRunning{false};
    std::array<std::atomic<float>, 2> levels{};
    std::array<std::atomic<float>, maxTrackSlots * 2> trackLevels{}; // [slot * 2 + channel]

    // Preview
    juce::TimeSliceThread previewThread{"GEdit preview read-ahead"};
    std::unique_ptr<juce::PositionableAudioSource> readerSource;
    juce::AudioTransportSource transport;
    juce::uint32 previewSerial = 0; // message thread

    // Audio-thread only (also touched in audioDeviceAboutToStart, which never overlaps callbacks)
    std::shared_ptr<const PlaybackState> audioState;
    juce::AudioBuffer<float> mixBuffer{2, 512}, previewBuffer{2, 512};
    RenderScratch scratch;
    double sampleRate = 44100.0;

public:
    /** The master bus: meters, master chain and A/B. Processed on the audio thread; its readings and
        settings are atomics (see MasterBus). */
    MasterBus masterBus;

private:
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

juce::Result AudioEngine::addTrackFromFile(const juce::File& file, std::optional<double> downbeatAtBeats,
                                           std::optional<int> insertIndex, juce::Uuid* newTrackId)
{
    return impl->addTrackFromFile(file, downbeatAtBeats, insertIndex, newTrackId);
}

std::unique_ptr<DecodeJob> AudioEngine::createDecodeJob(const juce::File& file) const
{
    return impl->createDecodeJob(file);
}

void AudioEngine::loadDecodedSource(const juce::File& file, const DecodedSource& decoded)
{
    impl->loadDecodedSource(file, decoded);
}

juce::Uuid AudioEngine::addDecodedTrack(const juce::File& file, const DecodedSource& decoded,
                                        std::optional<double> downbeatAtBeats, std::optional<int> insertIndex)
{
    return impl->addDecodedTrack(file, decoded, downbeatAtBeats, insertIndex);
}

void AudioEngine::keepDecodedAudio(const juce::File& file, const DecodedSource& decoded)
{
    impl->storeDecoded(file, decoded);
}

juce::Result AudioEngine::prepareProject(model::Edit::ProjectState& project) { return impl->prepareProject(project); }

void AudioEngine::play()
{
    // Playing from stop starts the master loudness measurements again, so Integrated measures this
    // playback, not whatever played before (MasterBus rate-limits it).
    if (!playing.exchange(true))
        impl->masterBus.requestAutoReset();
}

void AudioEngine::stop() { playing = false; }
bool AudioEngine::isPlaying() const noexcept { return playing; }

double AudioEngine::getPositionBeats() const noexcept { return positionBeats; }
void AudioEngine::setPositionBeats(double b) { positionBeats = juce::jmax(0.0, b); }

void AudioEngine::setMetronomeEnabled(bool b) { metronome = b; }

void AudioEngine::setPlaybackStretchEngine(dsp::Stretcher::Engine engine)
{
    const bool faster = engine == dsp::Stretcher::Engine::faster;
    if (fasterStretch.exchange(faster) == faster)
        return;
    // The stretch voices are made when the device starts (never on the audio thread): restart it.
    if (deviceManager.getCurrentAudioDevice() != nullptr)
    {
        deviceManager.closeAudioDevice();
        deviceManager.restartLastAudioDevice();
    }
}

dsp::Stretcher::Engine AudioEngine::getPlaybackStretchEngine() const noexcept
{
    return fasterStretch ? dsp::Stretcher::Engine::faster : dsp::Stretcher::Engine::finer;
}
bool AudioEngine::isMetronomeEnabled() const noexcept { return metronome; }

void AudioEngine::previewFile(const juce::File& file) { impl->previewFile(file); }
bool AudioEngine::previewSource(std::unique_ptr<juce::PositionableAudioSource> source, double sourceSampleRate,
                                double startSeconds)
{
    return impl->previewSource(std::move(source), sourceSampleRate, startSeconds);
}
void AudioEngine::stopPreview() { impl->stopPreview(); }
bool AudioEngine::isPreviewing() const noexcept { return previewing; }
double AudioEngine::getPreviewPosition() const { return impl->getPreviewPosition(); }
juce::uint32 AudioEngine::getPreviewSerial() const noexcept { return impl->getPreviewSerial(); }

float AudioEngine::getOutputLevel(int channel) const noexcept { return impl->getLevel(channel); }
float AudioEngine::getTrackLevel(const juce::Uuid& trackId, int channel) const noexcept
{
    return impl->getTrackLevel(trackId, channel);
}
MasterMeters AudioEngine::getMasterMeters() const noexcept { return impl->masterBus.getMeters(); }
void AudioEngine::resetMasterMeters() noexcept { impl->masterBus.resetMeters(); }
void AudioEngine::setLevelMatchEnabled(bool enabled) noexcept { impl->masterBus.setLevelMatchEnabled(enabled); }
bool AudioEngine::isLevelMatchEnabled() const noexcept { return impl->masterBus.isLevelMatchEnabled(); }
void AudioEngine::setMasterSpectrumTapEnabled(bool enabled) noexcept { impl->masterBus.setSpectrumTapEnabled(enabled); }
bool AudioEngine::readMasterSpectrum(MasterBus::TapPoint point, float* destination, int numSamples) const noexcept
{
    return impl->masterBus.readSpectrumTap(point, destination, numSamples);
}
double AudioEngine::getMasterSampleRate() const noexcept { return impl->masterBus.getSampleRate(); }
float AudioEngine::getMasterDeviceGainReductionDb(int slotIndex) const noexcept
{
    return impl->masterBus.getDeviceGainReductionDb(slotIndex);
}
double AudioEngine::getCpuUsage() const { return deviceManager.getCpuUsage(); }

AudioEngine::PlaybackAudio AudioEngine::getPlaybackAudio() const { return impl->getPlaybackAudio(); }

void AudioEngine::editChanged() { impl->editChanged(); }

} // namespace gedit::engine
