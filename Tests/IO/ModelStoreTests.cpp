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

#include "IO/ModelStore.h"

#include "IO/AppSettings.h"

#include "Detail/TestHelpers.h"

namespace gedit::io
{

class ModelStoreTests : public juce::UnitTest
{
public:
    ModelStoreTests() : juce::UnitTest("ModelStore", "GEdit") {}

    static juce::MemoryBlock makeBytes(size_t size)
    {
        juce::MemoryBlock block(size);
        for (size_t i = 0; i < size; ++i)
            block[i] = static_cast<char>((i * 31 + 7) & 0xff);
        return block;
    }

    void runTest() override
    {
        beginTest("The default folder is GEdit Studio Models next to the settings");
        {
            const auto folder = ModelStore::getDefaultFolder();
            expectEquals(folder.getFileName(), juce::String("GEdit Studio Models"));
            expect(folder.getParentDirectory() ==
                   AppSettings::getDefaultOptions().getDefaultFile().getParentDirectory());
        }

        beginTest("A model written is read back byte for byte");
        {
            TestDirectory dir;
            const ModelStore store(dir.getChild("Models"));
            const auto bytes = makeBytes(100'000);

            expect(!store.contains("model.onnx"));
            expect(store.write("model.onnx", bytes).wasOk());
            expect(store.contains("model.onnx"));
            expect(store.getFile("model.onnx") == dir.getChild("Models").getChildFile("model.onnx"));

            juce::MemoryBlock read;
            expect(store.read("model.onnx", read).wasOk());
            expect(read == bytes);

            // Replacing it is atomic and leaves only the model behind.
            const auto other = makeBytes(10);
            expect(store.write("model.onnx", other).wasOk());
            expect(store.read("model.onnx", read).wasOk());
            expect(read == other);
            expectEquals(dir.getChild("Models").getNumberOfChildFiles(juce::File::findFiles), 1);
        }

        beginTest("Missing, empty and unnamed models fail");
        {
            TestDirectory dir;
            const ModelStore store(dir.get());
            juce::MemoryBlock read = makeBytes(4);

            expect(store.read("missing.onnx", read).failed());
            expect(read.isEmpty());

            expect(dir.getChild("empty.onnx").create().wasOk());
            expect(store.read("empty.onnx", read).failed());

            expect(ModelStore::readFile(dir.getChild("missing.onnx"), read).failed());
        }

        beginTest("Only plain file names are accepted");
        {
            TestDirectory dir;
            const ModelStore store(dir.getChild("Models"));
            for (const auto* name : {"", ".", "..", "../escape.onnx", "a/b.onnx", "a\\b.onnx", " padded.onnx"})
            {
                expect(!ModelStore::isValidFileName(name), name);
                expect(store.getFile(name) == juce::File());
                expect(store.write(name, makeBytes(4)).failed(), name);
                juce::MemoryBlock read;
                expect(store.read(name, read).failed(), name);
            }
            expect(!dir.getChild("escape.onnx").exists());
            expect(ModelStore::isValidFileName("scnet-xl-ihf.onnx"));
        }

        beginTest("Sizes count a model and its siblings, and the whole folder");
        {
            TestDirectory dir;
            const ModelStore store(dir.get());
            expect(store.write("a.onnx", makeBytes(1000)).wasOk());
            expect(store.write("a.onnx.data", makeBytes(500)).wasOk());
            expect(store.write("a.json", makeBytes(20)).wasOk());
            expect(store.write("b.onnx", makeBytes(300)).wasOk());
            expect(store.write("c.onnx.part", makeBytes(40)).wasOk());

            expectEquals(store.getSizeOnDisk("a.onnx"), juce::int64{1520});
            expectEquals(store.getSizeOnDisk("b.onnx"), juce::int64{300});
            expectEquals(store.getSizeOnDisk("c.onnx"), juce::int64{40});
            expectEquals(store.getSizeOnDisk("missing.onnx"), juce::int64{0});
            expectEquals(store.getSizeOnDisk("../a.onnx"), juce::int64{0});
            expectEquals(store.getTotalSize(), juce::int64{1860});
            expectEquals(ModelStore(dir.getChild("Nowhere")).getTotalSize(), juce::int64{0});

            expect(store.hasPartialDownload("c.onnx"));
            expect(!store.hasPartialDownload("a.onnx"));
            expectEquals(store.getModelFileNames().joinIntoString(","), juce::String("a.onnx,b.onnx,c.onnx"));
        }

        beginTest("Removing a model deletes it and its siblings only");
        {
            TestDirectory dir;
            const ModelStore store(dir.get());
            for (const auto* name : {"a.onnx", "a.onnx.data", "a.onnx.part", "a.json", "b.onnx", "ab.onnx"})
                expect(store.write(name, makeBytes(10)).wasOk());

            expect(store.remove("a.onnx").wasOk());
            for (const auto* name : {"a.onnx", "a.onnx.data", "a.onnx.part", "a.json"})
                expect(!dir.getChild(name).exists(), name);
            expect(store.contains("b.onnx"));
            expect(store.contains("ab.onnx"));
            expectEquals(store.getTotalSize(), juce::int64{20});

            // Removing what isn't there is fine; a bad name isn't.
            expect(store.remove("a.onnx").wasOk());
            expect(store.remove("../b.onnx").failed());
            expect(store.contains("b.onnx"));

            // A partial download alone is removed too.
            expect(store.write("c.onnx.part", makeBytes(10)).wasOk());
            expect(store.remove("c.onnx").wasOk());
            expect(!store.hasPartialDownload("c.onnx"));
        }
    }
};

static ModelStoreTests modelStoreTests;

} // namespace gedit::io
