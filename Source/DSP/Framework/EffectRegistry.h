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

#include "DSP/Framework/Effect.h"
#include "DSP/Framework/EffectDescriptor.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <memory>
#include <vector>

namespace gedit::dsp
{

/** Maps stable effect ids to factories, so effects can be listed in a browser and recreated from saved state.

    An ordinary class: tests and tools can build their own registries. The app-wide one is instance(), which
    GEDIT_REGISTER_EFFECT fills during static initialisation. Not thread-safe: registration happens during static
    initialisation (single-threaded) or on the message thread, and lookups happen on the message thread. */
class EffectRegistry
{
public:
    /** Creates a new effect instance. */
    using Factory = std::function<std::unique_ptr<Effect>()>;

    EffectRegistry() = default;

    /** The app-wide registry that GEDIT_REGISTER_EFFECT adds to.

        A function-local static rather than a namespace-scope object on purpose: registrations run from other files'
        static initialisers, in an unspecified order, so the registry has to be constructed on first use. This is the
        one shared instance the effect plug-in model needs; everything else should receive a registry by reference.
        Message thread (or static initialisation). */
    static EffectRegistry& instance();

    /** Adds an effect type. Returns false (and asserts) if the id is already registered or the factory is empty.
        Message thread (or static initialisation). */
    bool registerEffect(const EffectDescriptor& descriptor, Factory factory);

    /** Creates a new, unprepared effect of the given type, or nullptr if the id is unknown. Message thread. */
    std::unique_ptr<Effect> create(const juce::String& id) const;

    /** The descriptor registered under `id`, or nullptr. Message thread. */
    const EffectDescriptor* find(const juce::String& id) const noexcept;

    /** True if `id` is registered. Message thread. */
    bool contains(const juce::String& id) const noexcept { return find(id) != nullptr; }

    /** Every registered descriptor, sorted by category and then name (case-insensitive). Message thread. */
    std::vector<EffectDescriptor> getDescriptors() const;

private:
    struct Entry
    {
        EffectDescriptor descriptor;
        Factory factory;
    };

    std::vector<Entry> entries;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectRegistry)
};

/** Registers `EffectType` with EffectRegistry::instance() when constructed. Used by GEDIT_REGISTER_EFFECT; `EffectType`
    must be default-constructible and expose `static const EffectDescriptor& descriptor()`. */
template <typename EffectType>
struct EffectRegistrar
{
    EffectRegistrar()
    {
        EffectRegistry::instance().registerEffect(EffectType::descriptor(), []
                                                  { return std::unique_ptr<Effect>(std::make_unique<EffectType>()); });
    }
};

} // namespace gedit::dsp

/** Registers an effect type with gedit::dsp::EffectRegistry::instance() during static initialisation. Put it once at
    namespace scope in the effect's .cpp file, followed by a semicolon: `GEDIT_REGISTER_EFFECT(GainEffect);`.

    The registrar is a namespace-scope static object, so it is constructed before main(). That is safe because the
    registry and descriptor() are function-local statics, constructed on first use whatever the initialisation order.
    Linkers drop unreferenced object files from static libraries, which would silently skip such registrations; GEdit's
    layers are INTERFACE libraries whose sources are compiled straight into each binary (see cmake/GEditLayers.cmake),
    so every effect's object file is always linked and its registrar always runs. */
#define GEDIT_REGISTER_EFFECT(EffectType)                                                                              \
    namespace                                                                                                          \
    {                                                                                                                  \
    const ::gedit::dsp::EffectRegistrar<EffectType> JUCE_JOIN_MACRO(geditEffectRegistrar, __LINE__);                   \
    }                                                                                                                  \
    static_assert(true, "GEDIT_REGISTER_EFFECT needs a trailing semicolon")
