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

#include "DSP/Framework/EffectRegistry.h"

#include <algorithm>

namespace gedit::dsp
{

EffectRegistry& EffectRegistry::instance()
{
    static EffectRegistry registry;
    return registry;
}

bool EffectRegistry::registerEffect(const EffectDescriptor& descriptor, Factory factory)
{
    if (descriptor.id.isEmpty() || factory == nullptr || contains(descriptor.id))
    {
        jassertfalse; // empty or duplicate id, or no factory
        return false;
    }

    entries.push_back({descriptor, std::move(factory)});
    return true;
}

std::unique_ptr<Effect> EffectRegistry::create(const juce::String& id) const
{
    for (const auto& entry : entries)
        if (entry.descriptor.id == id)
            return entry.factory();
    return nullptr;
}

const EffectDescriptor* EffectRegistry::find(const juce::String& id) const noexcept
{
    for (const auto& entry : entries)
        if (entry.descriptor.id == id)
            return &entry.descriptor;
    return nullptr;
}

std::vector<EffectDescriptor> EffectRegistry::getDescriptors() const
{
    std::vector<EffectDescriptor> descriptors;
    descriptors.reserve(entries.size());
    for (const auto& entry : entries)
        descriptors.push_back(entry.descriptor);

    std::sort(descriptors.begin(), descriptors.end(),
              [](const EffectDescriptor& a, const EffectDescriptor& b)
              {
                  if (const auto byCategory = a.category.compareIgnoreCase(b.category); byCategory != 0)
                      return byCategory < 0;
                  return a.name.compareIgnoreCase(b.name) < 0;
              });
    return descriptors;
}

} // namespace gedit::dsp
