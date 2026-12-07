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

#include "IO/AtomicFileWriter.h"

#include "Detail/TestHelpers.h"

namespace gedit::io
{

class AtomicFileWriterTests : public juce::UnitTest
{
public:
    AtomicFileWriterTests() : juce::UnitTest("AtomicFileWriter", "GEdit") {}

    void runTest() override
    {
        beginTest("Writes and overwrites text");
        {
            TestDirectory dir;
            const auto target = dir.getChild("notes.txt");

            expect(AtomicFileWriter::writeText(target, "first").wasOk());
            expectEquals(target.loadFileAsString(), juce::String("first"));

            expect(AtomicFileWriter::writeText(target, "second, longer text").wasOk());
            expectEquals(target.loadFileAsString(), juce::String("second, longer text"));

            expect(AtomicFileWriter::writeText(target, "3").wasOk()); // shorter: no stale tail
            expectEquals(target.loadFileAsString(), juce::String("3"));
            expectEquals(dir.getNumEntries(), 1);
        }

        beginTest("Writes binary data, including an empty block");
        {
            TestDirectory dir;
            const auto target = dir.getChild("data.bin");

            const juce::uint8 bytes[] = {0, 1, 2, 255, 128, 0};
            const juce::MemoryBlock block(bytes, sizeof(bytes));
            expect(AtomicFileWriter::writeBinary(target, block).wasOk());

            juce::MemoryBlock readBack;
            expect(target.loadFileAsData(readBack));
            expect(readBack == block);

            expect(AtomicFileWriter::writeBinary(target, {}).wasOk());
            expect(target.existsAsFile());
            expectEquals(static_cast<int>(target.getSize()), 0);
        }

        beginTest("A failing writer leaves the target untouched and no temp file");
        {
            TestDirectory dir;
            const auto target = dir.getChild("keep.txt");
            expect(AtomicFileWriter::writeText(target, "original").wasOk());

            const auto result = AtomicFileWriter::write(target,
                                                        [](juce::OutputStream& out)
                                                        {
                                                            out.writeText("partial new content", false, false, nullptr);
                                                            return juce::Result::fail("Writer gave up");
                                                        });

            expect(result.failed());
            expectEquals(result.getErrorMessage(), juce::String("Writer gave up"));
            expectEquals(target.loadFileAsString(), juce::String("original"));
            expectEquals(dir.getNumEntries(), 1); // no temp file left behind
        }

        beginTest("A failing writer creates nothing when there was no target");
        {
            TestDirectory dir;
            const auto result = AtomicFileWriter::write(dir.getChild("new.txt"),
                                                        [](juce::OutputStream&) { return juce::Result::fail("nope"); });
            expect(result.failed());
            expectEquals(dir.getNumEntries(), 0);
        }

        beginTest("Missing parent folders are created");
        {
            TestDirectory dir;
            const auto target = dir.getChild("a/b/c/file.txt");
            expect(AtomicFileWriter::writeText(target, "deep").wasOk());
            expectEquals(target.loadFileAsString(), juce::String("deep"));
        }

        beginTest("A read-only folder fails cleanly");
        {
            TestDirectory dir;
            const auto folder = dir.getChild("locked");
            expect(folder.createDirectory().wasOk());
            const auto target = folder.getChildFile("file.txt");
            expect(AtomicFileWriter::writeText(target, "original").wasOk());

            // Windows ignores the read-only attribute on folders, so lock the file itself there; on
            // POSIX a read-only file can still be replaced, so lock the folder.
#if JUCE_WINDOWS
            const auto locked = target;
#else
            const auto locked = folder;
#endif
            expect(locked.setReadOnly(true));
            const auto result = AtomicFileWriter::writeText(target, "replacement");
            expect(locked.setReadOnly(false));

            expect(result.failed());
            expect(result.getErrorMessage().isNotEmpty());
            expectEquals(target.loadFileAsString(), juce::String("original"));
            expectEquals(folder.getNumberOfChildFiles(juce::File::findFilesAndDirectories), 1);
        }

        beginTest("An invalid target fails");
        {
            TestDirectory dir;
            expect(AtomicFileWriter::writeText(dir.get(), "x").failed()); // a folder
            expect(AtomicFileWriter::writeText(juce::File(), "x").failed());
        }
    }
};

static AtomicFileWriterTests atomicFileWriterTests;

} // namespace gedit::io
