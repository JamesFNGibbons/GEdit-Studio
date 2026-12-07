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

#include "IO/Detail/Mp3Encoder.h"

#include <lame.h>

#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace gedit::io::detail
{

namespace
{
/** Samples handed to LAME per call: small enough to check `cancel` often, big enough to be cheap. */
constexpr int chunkSize = 8192;
/** LAME's own advice for the worst-case output of encoding `n` samples. */
constexpr size_t outputCapacity(int n) noexcept { return static_cast<size_t>(n) * 5 / 4 + 7200; }
/** LAME's internal quality/speed trade-off: 2 is its "high quality" setting (-h). */
constexpr int lameQuality = 2;

struct LameCloser
{
    void operator()(lame_global_flags* flags) const noexcept { lame_close(flags); }
};
using LamePtr = std::unique_ptr<lame_global_flags, LameCloser>;

/** `text` as ISO-8859-1 bytes, or nothing if some character doesn't fit. */
std::optional<std::string> toLatin1(const juce::String& text)
{
    std::string bytes;
    for (auto p = text.getCharPointer(); !p.isEmpty(); ++p)
    {
        const auto c = *p;
        if (c > 0xff)
            return std::nullopt;
        bytes.push_back(static_cast<char>(static_cast<unsigned char>(c)));
    }
    return bytes;
}

/** `text` as zero-terminated UTF-16 in native byte order, starting with a byte-order mark (which
    LAME requires and uses to tell the byte order). */
std::vector<unsigned short> toUtf16WithBom(const juce::String& text)
{
    std::vector<unsigned short> units{0xfeff};
    const auto utf16 = text.toUTF16();
    for (auto* p = utf16.getAddress(); *p != 0; ++p)
        units.push_back(static_cast<unsigned short>(*p));
    units.push_back(0);
    return units;
}

/** Sets an ID3v2 text frame (e.g. "TIT2"); does nothing for empty text. */
bool setTextFrame(lame_global_flags* lame, const char* frameId, const juce::String& text)
{
    if (text.isEmpty())
        return true;
    if (const auto latin1 = toLatin1(text))
        return id3tag_set_textinfo_latin1(lame, frameId, latin1->c_str()) == 0;
    const auto utf16 = toUtf16WithBom(text);
    return id3tag_set_textinfo_utf16(lame, frameId, utf16.data()) == 0;
}

juce::Result writeFailed() { return juce::Result::fail("Couldn't write the MP3 file. The disk may be full."); }
} // namespace

juce::Result Mp3Encoder::encode(const juce::AudioBuffer<float>& samples, double sampleRate,
                                const AudioExportSettings& settings, juce::OutputStream& out,
                                const std::atomic<bool>* cancel, const Progress& progress)
{
    const auto numChannels = samples.getNumChannels();
    const auto numSamples = samples.getNumSamples();
    if (numChannels < 1 || numChannels > 2)
        return juce::Result::fail("MP3 can store mono or stereo audio, not " + juce::String(numChannels) +
                                  " channels.");
    if (!AudioExportSettings::isMp3SampleRate(sampleRate))
        return juce::Result::fail("MP3 files can be written at 32, 44.1 or 48 kHz, not " +
                                  juce::String(sampleRate / 1000.0, 1) + " kHz.");
    if (!AudioExportSettings::getSupportedBitrates().contains(settings.bitrateKbps))
        return juce::Result::fail("Unsupported MP3 bitrate: " + juce::String(settings.bitrateKbps) + " kbps.");

    const LamePtr lame(lame_init());
    if (lame == nullptr)
        return juce::Result::fail("The MP3 encoder couldn't start (out of memory).");
    auto* const gf = lame.get();

    const auto rate = static_cast<int>(std::lround(sampleRate));
    lame_set_num_channels(gf, numChannels);
    lame_set_in_samplerate(gf, rate);
    lame_set_out_samplerate(gf, rate);
    lame_set_mode(gf, numChannels == 1 ? MONO : JOINT_STEREO);
    lame_set_quality(gf, lameQuality);

    if (settings.bitrateMode == AudioExportSettings::BitrateMode::vbr)
    {
        lame_set_VBR(gf, vbr_default);
        lame_set_VBR_quality(gf, AudioExportSettings::getVbrQuality(settings.bitrateKbps));
    }
    else
    {
        lame_set_VBR(gf, vbr_off);
        lame_set_brate(gf, settings.bitrateKbps);
    }

    // The LAME info frame and ID3 tag are written by hand below, into our stream (LAME's automatic
    // versions need a FILE*).
    lame_set_bWriteVbrTag(gf, 1);
    lame_set_write_id3tag_automatic(gf, 0);
    id3tag_init(gf);
    id3tag_v2_only(gf);
    if (!setTextFrame(gf, "TIT2", settings.title) || !setTextFrame(gf, "TPE1", settings.artist))
        return juce::Result::fail("The title or artist can't be stored in the MP3's ID3 tag.");

    if (lame_init_params(gf) < 0)
        return juce::Result::fail("The MP3 encoder doesn't support these settings (" + settings.getQualityName() +
                                  ", " + juce::String(sampleRate / 1000.0, 1) + " kHz).");

    std::vector<unsigned char> buffer(outputCapacity(chunkSize));

    // 1. ID3v2 tag (if there is one).
    if (const auto tagSize = lame_get_id3v2_tag(gf, nullptr, 0); tagSize > 0)
    {
        if (tagSize > buffer.size())
            buffer.resize(tagSize);
        if (lame_get_id3v2_tag(gf, buffer.data(), buffer.size()) != tagSize || !out.write(buffer.data(), tagSize))
            return writeFailed();
    }

    // 2 and 3. The audio, whose first frame is LAME's placeholder for the info frame.
    const auto infoFramePosition = out.getPosition();
    const auto* left = samples.getReadPointer(0);
    const auto* right = samples.getReadPointer(numChannels > 1 ? 1 : 0);

    for (int start = 0; start < numSamples; start += chunkSize)
    {
        if (cancel != nullptr && cancel->load())
            return juce::Result::fail("The export was cancelled.");

        const auto n = juce::jmin(chunkSize, numSamples - start);
        const auto bytes = lame_encode_buffer_ieee_float(gf, left + start, right + start, n, buffer.data(),
                                                         static_cast<int>(buffer.size()));
        if (bytes < 0)
            return juce::Result::fail("The MP3 encoder failed (LAME error " + juce::String(bytes) + ").");
        if (bytes > 0 && !out.write(buffer.data(), static_cast<size_t>(bytes)))
            return writeFailed();

        if (progress)
            progress(static_cast<double>(start + n) / static_cast<double>(numSamples));
    }

    const auto flushed = lame_encode_flush(gf, buffer.data(), static_cast<int>(buffer.size()));
    if (flushed < 0)
        return juce::Result::fail("The MP3 encoder failed (LAME error " + juce::String(flushed) + ").");
    if (flushed > 0 && !out.write(buffer.data(), static_cast<size_t>(flushed)))
        return writeFailed();

    // The real info frame replaces the placeholder, now that LAME knows the frame count.
    if (const auto infoSize = lame_get_lametag_frame(gf, buffer.data(), buffer.size());
        infoSize > 0 && infoSize <= buffer.size())
    {
        const auto end = out.getPosition();
        if (out.setPosition(infoFramePosition))
        {
            if (!out.write(buffer.data(), infoSize) || !out.setPosition(end))
                return writeFailed();
        }
    }

    out.flush();
    return juce::Result::ok();
}

juce::String Mp3Encoder::getLameVersion() { return juce::String(get_lame_version()); }

} // namespace gedit::io::detail
