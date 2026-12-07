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

#include "IO/AppSettings.h"
#include "IO/AtomicFileWriter.h"

namespace gedit::io
{

juce::String RecoveryStore::Orphan::getDisplayName() const
{
    return projectFile != juce::File() ? projectFile.getFileNameWithoutExtension() : juce::String("an unsaved edit");
}

RecoveryStore::RecoveryStore(const juce::File& f)
    : folder(f),
      sessionId(juce::Uuid().toString()),
      sessionFile(folder.getChildFile(sessionId + ProjectSerialiser::fileExtension)),
      sessionLock(std::make_unique<juce::InterProcessLock>(lockNameFor(sessionId)))
{
    // Held for the whole session: another instance that can take this lock knows we've gone.
    sessionLock->enter(0);
}

RecoveryStore::~RecoveryStore() { clear(); }

juce::File RecoveryStore::getDefaultFolder()
{
    return AppSettings::getDefaultOptions().getDefaultFile().getParentDirectory().getChildFile("GEdit Studio Recovery");
}

juce::String RecoveryStore::lockNameFor(const juce::String& id) { return "GEditStudioRecovery_" + id; }

juce::Result RecoveryStore::save(const model::Edit::ProjectState& project, const juce::File& projectFile)
{
    auto json = ProjectSerialiser::toJson(project, sessionFile);
    auto info = juce::var(new juce::DynamicObject());
    info.getDynamicObject()->setProperty("projectFile", projectFile.getFullPathName());
    info.getDynamicObject()->setProperty("savedAt", juce::Time::getCurrentTime().toISO8601(true));
    json.getDynamicObject()->setProperty("recovery", info);
    return AtomicFileWriter::writeText(sessionFile, juce::JSON::toString(json));
}

void RecoveryStore::clear() { sessionFile.deleteFile(); }

juce::Array<RecoveryStore::Orphan> RecoveryStore::findOrphans() const
{
    juce::Array<Orphan> orphans;
    for (const auto& file :
         folder.findChildFiles(juce::File::findFiles, false, juce::String("*") + ProjectSerialiser::fileExtension))
    {
        const auto id = file.getFileNameWithoutExtension();
        if (id == sessionId)
            continue;

        // If we can take its lock, the session that wrote it isn't running any more.
        juce::InterProcessLock lock(lockNameFor(id));
        if (!lock.enter(0))
            continue;
        lock.exit();

        Orphan orphan;
        orphan.recoveryFile = file;
        const auto info = juce::JSON::parse(file.loadFileAsString())["recovery"];
        const auto path = info["projectFile"].toString();
        if (juce::File::isAbsolutePath(path))
            orphan.projectFile = juce::File(path);
        orphan.savedAt = juce::Time::fromISO8601(info["savedAt"].toString());
        if (orphan.savedAt == juce::Time())
            orphan.savedAt = file.getLastModificationTime();
        orphans.add(orphan);
    }

    std::sort(orphans.begin(), orphans.end(), [](const Orphan& a, const Orphan& b) { return a.savedAt > b.savedAt; });
    return orphans;
}

juce::Result RecoveryStore::load(const Orphan& orphan, model::Edit::ProjectState& out, ProjectLoadReport& report)
{
    return ProjectSerialiser::load(orphan.recoveryFile, out, report);
}

void RecoveryStore::discard(const Orphan& orphan) { orphan.recoveryFile.deleteFile(); }

} // namespace gedit::io
