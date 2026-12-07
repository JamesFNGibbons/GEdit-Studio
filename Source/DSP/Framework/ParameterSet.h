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

#include "DSP/Framework/Parameter.h"

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include <memory>
#include <utility>
#include <vector>

namespace gedit::dsp
{

/** The ordered list of an effect's parameters. Owns its Parameters; references returned by add() and find() stay
    valid for the set's lifetime.

    The structure (add) is built once on the message thread, normally in the effect's constructor, and never changes
    while the effect is in use. The parameters inside may then be read and set from any thread as Parameter documents.
    UIs poll values; there is no listener. */
class ParameterSet
{
public:
    /** Iterates the parameters in the order they were added, yielding `Parameter&`. */
    class Iterator
    {
    public:
        using Base = std::vector<std::unique_ptr<Parameter>>::const_iterator;

        explicit Iterator(Base position) noexcept : it(position) {}
        Parameter& operator*() const noexcept { return **it; }
        Iterator& operator++() noexcept
        {
            ++it;
            return *this;
        }
        bool operator==(const Iterator& other) const noexcept { return it == other.it; }

    private:
        Base it;
    };

    ParameterSet() = default;

    /** Creates a parameter (forwarding the arguments to Parameter's constructor), appends it and returns it. Ids must
        be unique within the set. Message thread, before the owning effect is prepared. */
    template <typename... Args>
    Parameter& add(Args&&... args)
    {
        auto parameter = std::make_unique<Parameter>(std::forward<Args>(args)...);
        jassert(find(parameter->getId()) == nullptr); // duplicate parameter id
        return *parameters.emplace_back(std::move(parameter));
    }

    /** The parameter with the given id, or nullptr. Any thread (does not allocate, but compares strings, so prefer
        keeping the reference from add() on the audio thread). */
    Parameter* find(const juce::String& id) const noexcept;

    /** Number of parameters. Any thread. */
    int size() const noexcept { return static_cast<int>(parameters.size()); }

    /** The parameter at `index` (0 ≤ index < size()). Any thread. */
    Parameter& operator[](int index) const noexcept { return *parameters[static_cast<size_t>(index)]; }

    /** Range-for support. Any thread. */
    Iterator begin() const noexcept { return Iterator(parameters.begin()); }
    /** Range-for support. Any thread. */
    Iterator end() const noexcept { return Iterator(parameters.end()); }

    //==================================================================================================================
    /** Prepares every parameter's smoother for `sampleRate`. Called by Effect::prepare while not processing. */
    void prepare(double sampleRate) noexcept;

    /** Snaps every parameter's smoother to its target. Called by Effect::reset while not processing. */
    void reset() noexcept;

    /** Sets every parameter back to its default value. Any thread. */
    void resetToDefaults() noexcept;

    //==================================================================================================================
    /** Type of the tree written by toValueTree(): `Parameters` with one `Parameter` child {id, value} per parameter. */
    static const juce::Identifier treeType;

    /** Saves every parameter's target value. Message thread. */
    juce::ValueTree toValueTree() const;

    /** Loads values from a tree written by toValueTree(). Values for unknown ids are ignored and parameters missing
        from the tree keep their default value. Fails (changing nothing) if the tree is not a `Parameters` tree.
        Message thread. */
    juce::Result fromValueTree(const juce::ValueTree& tree);

private:
    std::vector<std::unique_ptr<Parameter>> parameters;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ParameterSet)
};

} // namespace gedit::dsp
