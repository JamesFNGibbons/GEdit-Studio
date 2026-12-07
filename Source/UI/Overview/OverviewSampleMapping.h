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

#pragma once

#include "DSP/Analysis/BandWaveform.h"
#include "UI/Overview/OverviewLayout.h"

#include <juce_core/juce_core.h>

#include <cmath>
#include <optional>

namespace gedit::ui
{

/** Where the overview's samples go across the image, in physical (device) pixels: column x shows the
    timeline from startSeconds + x * secondsPerPixel up to the next column, and timeline sample s
    (at sampleRate) sits at sampleToX(s). Also decides how a zoom is drawn and measures one column
    of rendered audio. Nothing here smooths or shifts the audio, so a transient is drawn in the
    column its sample falls in.

    Pure maths, header-only so it is unit-tested without a window. A plain value; any thread. */
struct OverviewSampleMapping
{
    /** How the overview draws at a zoom. */
    enum class Style
    {
        bins,   ///< the whole-mix bins, one or more per pixel (normal zoom)
        minMax, ///< several samples per pixel: each column spans the samples' min to max
        line    ///< fewer than one sample per pixel: a line through the samples
    };

    double startSeconds = 0.0;    ///< timeline time at the left edge of column 0
    double secondsPerPixel = 0.0; ///< per physical pixel
    double sampleRate = 0.0;

    /** Bins are drawn while each is at most this many physical pixels wide; wider than that they
        would be stretched into flat blocks, so the rendered samples are drawn instead. */
    static constexpr double maxPixelsPerBin = 1.0;
    /** At this many physical pixels per sample and more, each sample also gets a dot. */
    static constexpr double dotPixelsPerSample = 8.0;

    /** The mapping for an overview `layout` drawn `physicalWidth` pixels wide. */
    static OverviewSampleMapping fromLayout(const OverviewLayout& layout, double secondsPerBeat, int physicalWidth,
                                            double sampleRate) noexcept
    {
        OverviewSampleMapping m;
        m.sampleRate = sampleRate;
        if (physicalWidth > 0 && !layout.isEmpty())
        {
            m.startSeconds = layout.getShownStart() * secondsPerBeat;
            m.secondsPerPixel = layout.getShownBeats() * secondsPerBeat / physicalWidth;
        }
        return m;
    }

    bool isValid() const noexcept { return secondsPerPixel > 0.0 && sampleRate > 0.0; }
    double getSamplesPerPixel() const noexcept { return secondsPerPixel * sampleRate; }

    /** The drawing style for bins of `binSeconds`. */
    Style styleFor(double binSeconds) const noexcept
    {
        if (!isValid() || binSeconds <= 0.0 || binSeconds / secondsPerPixel <= maxPixelsPerBin)
            return Style::bins;
        return getSamplesPerPixel() >= 1.0 ? Style::minMax : Style::line;
    }

    /** True when the samples are spaced widely enough to dot. */
    bool showsSampleDots() const noexcept { return isValid() && 1.0 / getSamplesPerPixel() >= dotPixelsPerSample; }

    double timeToX(double seconds) const noexcept { return (seconds - startSeconds) / secondsPerPixel; }
    /** The exact x of timeline sample `s`; it is drawn in column floor(sampleToX(s)). */
    double sampleToX(juce::int64 s) const noexcept { return timeToX(static_cast<double>(s) / sampleRate); }
    juce::int64 columnOf(juce::int64 s) const noexcept { return static_cast<juce::int64>(std::floor(sampleToX(s))); }

    /** The first timeline sample at or right of `x` (so column x holds the samples from
        firstSampleAt(x) up to, not including, firstSampleAt(x + 1)). Exactly consistent with
        sampleToX, whatever the rounding. */
    juce::int64 firstSampleAt(double x) const noexcept
    {
        auto s = static_cast<juce::int64>(std::ceil((startSeconds + x * secondsPerPixel) * sampleRate));
        while (sampleToX(s - 1) >= x)
            --s;
        while (sampleToX(s) < x)
            ++s;
        return s;
    }

    /** A column's vertical extent, as signed sample values. */
    struct Span
    {
        float low = 0.0f, high = 0.0f;
    };

    /** The lowest and highest point, over both channels, of the line through the samples across
        column x: every sample in the column, plus the line's value where it crosses the column's
        edges (so neighbouring columns join up as a drawn line would, without widening a transient
        beyond the line). `left`/`right` hold timeline samples bufferStart .. bufferStart + numSamples;
        nullopt if they don't cover the column and its neighbouring samples. */
    std::optional<Span> columnSpan(const float* left, const float* right, juce::int64 bufferStart, int numSamples,
                                   int x) const noexcept
    {
        if (!isValid())
            return std::nullopt;
        const auto first = firstSampleAt(x);
        const auto end = firstSampleAt(x + 1); // exclusive
        if (first - 1 < bufferStart || end >= bufferStart + numSamples)
            return std::nullopt;

        Span span{1.0e9f, -1.0e9f};
        const auto take = [&](float v)
        {
            span.low = juce::jmin(span.low, v);
            span.high = juce::jmax(span.high, v);
        };
        const auto at = [&](const float* channel, juce::int64 s) { return channel[s - bufferStart]; };
        // The line between samples a and a + 1 at column edge `edge`.
        const auto edgeValue = [&](const float* channel, juce::int64 a, double edge)
        {
            const auto xa = sampleToX(a), xb = sampleToX(a + 1);
            const auto t = static_cast<float>(juce::jlimit(0.0, 1.0, (edge - xa) / (xb - xa)));
            return at(channel, a) + (at(channel, a + 1) - at(channel, a)) * t;
        };

        for (const auto* channel : {left, right})
        {
            if (channel == nullptr)
                continue;
            take(edgeValue(channel, first - 1, static_cast<double>(x)));
            take(edgeValue(channel, end - 1, static_cast<double>(x + 1)));
            for (auto s = first; s < end; ++s)
                take(at(channel, s));
        }
        return span;
    }

    /** The band analysis at `seconds` (from bin 0's start), linearly interpolated between bin centres
        so colours change smoothly across a zoomed-in bin instead of in blocks. Only the colour and
        RMS come from it; the waveform's shape comes from the samples. Outside the bins: silence. */
    static dsp::analysis::BandWaveform::Bin bandsAt(const dsp::analysis::BandWaveform& bands, double seconds) noexcept
    {
        if (bands.bins.empty() || bands.binSeconds <= 0.0 || seconds < 0.0 || seconds >= bands.getLengthSeconds())
            return {};
        const auto position = seconds / bands.binSeconds - 0.5;
        const auto last = static_cast<juce::int64>(bands.bins.size()) - 1;
        const auto i0 = juce::jlimit<juce::int64>(0, last, static_cast<juce::int64>(std::floor(position)));
        const auto i1 = juce::jmin(last, i0 + 1);
        const auto t = static_cast<float>(juce::jlimit(0.0, 1.0, position - static_cast<double>(i0)));
        const auto& a = bands.bins[static_cast<size_t>(i0)];
        const auto& b = bands.bins[static_cast<size_t>(i1)];
        dsp::analysis::BandWaveform::Bin bin;
        bin.peak = a.peak + (b.peak - a.peak) * t;
        bin.low = a.low + (b.low - a.low) * t;
        bin.mid = a.mid + (b.mid - a.mid) * t;
        bin.high = a.high + (b.high - a.high) * t;
        return bin;
    }
};

} // namespace gedit::ui
