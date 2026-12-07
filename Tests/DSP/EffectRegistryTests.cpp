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

#include "DSP/Effects/Utility/GainEffect.h"

namespace gedit::dsp
{

namespace
{
class NamedEffect final : public Effect
{
public:
    explicit NamedEffect(const EffectDescriptor& d) : descriptorToUse(d) {}
    const EffectDescriptor& getDescriptor() const override { return descriptorToUse; }
    void process(const juce::dsp::ProcessContextReplacing<float>&) noexcept override {}

private:
    const EffectDescriptor& descriptorToUse;
};
} // namespace

class EffectRegistryTests : public juce::UnitTest
{
public:
    EffectRegistryTests() : juce::UnitTest("EffectRegistry", "GEdit") {}

    void runTest() override
    {
        beginTest("GainEffect registers itself with the app-wide registry");
        {
            auto& registry = EffectRegistry::instance();
            expect(&registry == &EffectRegistry::instance());
            expect(registry.contains("gedit.gain"));

            const auto* descriptor = registry.find("gedit.gain");
            expect(descriptor != nullptr && descriptor->category == "Utility" && descriptor->version == 1);

            auto effect = registry.create("gedit.gain");
            expect(effect != nullptr);
            expect(dynamic_cast<effects::GainEffect*>(effect.get()) != nullptr);
            expectEquals(effect->getDescriptor().id, juce::String("gedit.gain"));
        }

        beginTest("Unknown ids create nothing");
        {
            expect(EffectRegistry::instance().create("gedit.doesNotExist") == nullptr);
            expect(EffectRegistry::instance().find("") == nullptr);
        }

        beginTest("Descriptors are listed by category, then name");
        {
            static const EffectDescriptor delay{"test.delay", "Delay", "Time", 1};
            static const EffectDescriptor utility{"test.utility", "utility", "Utility", 1};
            static const EffectDescriptor echo{"test.echo", "Echo", "time", 1};
            static const EffectDescriptor compressor{"test.compressor", "Compressor", "Dynamics", 1};

            EffectRegistry registry;
            for (const auto* descriptor : {&delay, &utility, &echo, &compressor})
                expect(registry.registerEffect(*descriptor,
                                               [descriptor] { return std::make_unique<NamedEffect>(*descriptor); }));

            juce::StringArray order;
            for (const auto& descriptor : registry.getDescriptors())
                order.add(descriptor.id);
            expectEquals(order.joinIntoString(","), juce::String("test.compressor,test.delay,test.echo,test.utility"));

            auto echoEffect = registry.create("test.echo");
            expect(echoEffect != nullptr && echoEffect->getDescriptor().name == "Echo");
            expect(registry.create("gedit.gain") == nullptr, "a local registry is independent of instance()");
        }
    }
};

static EffectRegistryTests effectRegistryTests;

} // namespace gedit::dsp
