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

#include "Core/Concurrency/LockFreePublisher.h"

namespace gedit::core
{

class LockFreePublisherTests : public juce::UnitTest
{
public:
    LockFreePublisherTests() : juce::UnitTest("LockFreePublisher", "GEdit") {}

    void runTest() override
    {
        beginTest("Fetch picks up the latest published object");
        {
            LockFreePublisher<int> publisher;
            std::shared_ptr<const int> current;
            publisher.fetch(current);
            expect(current == nullptr);

            publisher.publish(std::make_shared<const int>(1));
            publisher.publish(std::make_shared<const int>(2));
            publisher.fetch(current);
            expect(current != nullptr && *current == 2);
        }

        beginTest("Collect frees only objects nobody holds");
        {
            LockFreePublisher<int> publisher;
            std::shared_ptr<const int> current;
            publisher.publish(std::make_shared<const int>(1));
            publisher.fetch(current); // reader holds #1
            publisher.publish(std::make_shared<const int>(2));
            publisher.collect();
            expectEquals(static_cast<int>(publisher.getPoolSize()), 2); // #1 held by reader, #2 pending

            publisher.fetch(current); // reader moves to #2, releasing #1
            publisher.collect();
            expectEquals(static_cast<int>(publisher.getPoolSize()), 1);
        }
    }
};

static LockFreePublisherTests lockFreePublisherTests;

} // namespace gedit::core
