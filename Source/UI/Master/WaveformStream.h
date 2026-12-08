/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-08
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

#pragma once

#include "Engine/Mastering/MasterPreviewJob.h"

#include <juce_core/juce_core.h>

#include <memory>

namespace gedit::ui
{

/** Which master preview render is current, and its newest partial preview, so the Master waveform can
    draw a render streaming in and a stale render (one superseded by a newer one) never paints.

    begin() starts a render and returns its generation; partials and the completion are offered with
    the generation they belong to and ignored unless it is still the current one. A partial is only
    taken if it has got at least as far as the one held, so the waveform never runs backwards.

    Pure logic, kept free of components so it can be unit tested. Message thread. */
class PreviewStream
{
public:
    /** Starts a new render: drops the partial of any earlier one. Returns the new generation. */
    juce::uint32 begin() noexcept
    {
        partial = nullptr;
        return ++generation;
    }

    /** True while `render` is the latest begun. */
    bool isCurrent(juce::uint32 render) const noexcept { return render == generation; }

    /** Offers a partial preview of render `render`; true if it was taken. */
    bool offerPartial(juce::uint32 render, std::shared_ptr<const engine::MasterPreview> next)
    {
        if (!isCurrent(render) || next == nullptr || next->complete)
            return false;
        if (partial != nullptr && next->renderedSamples < partial->renderedSamples)
            return false;
        partial = std::move(next);
        return true;
    }

    /** Render `render` has finished (or failed). True if it is the current one, whose partial is then
        dropped; false (and nothing changes) for a stale one. */
    bool finish(juce::uint32 render) noexcept
    {
        if (!isCurrent(render))
            return false;
        partial = nullptr;
        return true;
    }

    /** The current render's newest partial preview (null when none is streaming). */
    const std::shared_ptr<const engine::MasterPreview>& getPartial() const noexcept { return partial; }
    bool isStreaming() const noexcept { return partial != nullptr; }
    juce::uint32 getGeneration() const noexcept { return generation; }

    /** The opacity, 0..1, of columns that arrived `ageMs` ago, fading in over `fadeMs`. */
    static float fadeInAlpha(double ageMs, double fadeMs) noexcept
    {
        if (fadeMs <= 0.0)
            return 1.0f;
        return static_cast<float>(juce::jlimit(0.0, 1.0, ageMs / fadeMs));
    }

private:
    juce::uint32 generation = 0;
    std::shared_ptr<const engine::MasterPreview> partial;
};

} // namespace gedit::ui
