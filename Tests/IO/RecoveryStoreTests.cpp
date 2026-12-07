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

#include "IO/Project/RecoveryStore.h"

#include "Detail/TestHelpers.h"

namespace gedit::io
{

class RecoveryStoreTests : public juce::UnitTest
{
public:
    RecoveryStoreTests() : juce::UnitTest("RecoveryStore", "GEdit") {}

    static model::Edit::ProjectState makeProject(const juce::File& source)
    {
        model::Edit edit;
        edit.setSource(source, 30.0);
        edit.splitAt(8.0);
        return edit.getProjectState();
    }

    void runTest() override
    {
        beginTest("A live session's file is not an orphan, and a normal exit removes it");
        {
            TestDirectory dir;
            juce::File sessionFile;
            {
                RecoveryStore store(dir.get());
                expect(store.save(makeProject(dir.getChild("a.wav")), dir.getChild("Edit.gedit")).wasOk());
                sessionFile = store.getSessionFile();
                expect(sessionFile.existsAsFile());
                expect(store.findOrphans().isEmpty());
            }
            expect(!sessionFile.existsAsFile());
        }

        beginTest("A file left by a crashed session is found, loaded and discarded");
        {
            TestDirectory dir;
            const auto project = makeProject(dir.getChild("a.wav"));
            juce::File leftBehind;
            {
                RecoveryStore crashed(dir.get());
                expect(crashed.save(project, dir.getChild("My Edit.gedit")).wasOk());
                // Simulate a crash: keep a copy of the file under another session's name, with nobody
                // holding that session's lock.
                leftBehind = dir.getChild(juce::Uuid().toString() + ".gedit");
                expect(crashed.getSessionFile().copyFileTo(leftBehind));
            }

            RecoveryStore next(dir.get());
            const auto orphans = next.findOrphans();
            expectEquals(orphans.size(), 1);
            expect(orphans[0].recoveryFile == leftBehind);
            expect(orphans[0].projectFile == dir.getChild("My Edit.gedit"));
            expectEquals(orphans[0].getDisplayName(), juce::String("My Edit"));
            expect(orphans[0].savedAt > juce::Time::getCurrentTime() - juce::RelativeTime::minutes(1));

            model::Edit::ProjectState loaded;
            ProjectLoadReport report;
            expect(RecoveryStore::load(orphans[0], loaded, report).wasOk());
            expect(loaded.tracks == project.tracks);
            expect(loaded.sources.front().file == project.sources.front().file);

            RecoveryStore::discard(orphans[0]);
            expect(next.findOrphans().isEmpty());
        }

        beginTest("Clearing removes this session's file");
        {
            TestDirectory dir;
            RecoveryStore store(dir.get());
            expect(store.save(makeProject(dir.getChild("a.wav")), {}).wasOk());
            store.clear();
            expect(!store.getSessionFile().existsAsFile());
        }
    }
};

static RecoveryStoreTests recoveryStoreTests;

} // namespace gedit::io
