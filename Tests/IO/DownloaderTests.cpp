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

#include "IO/Downloader.h"

#include "Core/Jobs/Job.h"
#include "IO/Sha256Hasher.h"

#include "Detail/TestHelpers.h"

#include <juce_cryptography/juce_cryptography.h>

#include <atomic>

namespace gedit::io
{

class DownloaderTests : public juce::UnitTest
{
public:
    DownloaderTests() : juce::UnitTest("Downloader", "GEdit") {}

    static juce::MemoryBlock makeBytes(size_t size)
    {
        juce::MemoryBlock block(size);
        for (size_t i = 0; i < size; ++i)
            block[i] = static_cast<char>((i * 131 + i / 251) & 0xff);
        return block;
    }

    static juce::String sha256Of(const juce::MemoryBlock& block) { return juce::SHA256(block).toHexString(); }

    static juce::MemoryBlock readAll(const juce::File& file)
    {
        juce::MemoryBlock block;
        file.loadFileAsData(block);
        return block;
    }

    /** A source that serves `data`, resuming when asked, and runs `onRead` after every read. */
    struct MemorySource
    {
        explicit MemorySource(const juce::MemoryBlock& block) : data(block) {}
        const juce::MemoryBlock& data;
        bool canResume = true;
        std::function<void(juce::int64 position)> onRead;
        juce::int64 resumedFrom = -1;

        Downloader::StreamOpener opener()
        {
            return [this](juce::int64 from, bool& resumed, juce::int64& total, juce::String&)
            {
                total = static_cast<juce::int64>(data.getSize());
                resumed = canResume && from > 0;
                resumedFrom = resumed ? from : 0;
                auto stream = std::make_unique<Stream>(data, onRead);
                stream->setPosition(resumedFrom);
                return std::unique_ptr<juce::InputStream>(std::move(stream));
            };
        }

        class Stream : public juce::MemoryInputStream
        {
        public:
            Stream(const juce::MemoryBlock& block, std::function<void(juce::int64)> callback)
                : juce::MemoryInputStream(block, false),
                  onRead(std::move(callback))
            {
            }

            int read(void* dest, int maxBytes) override
            {
                const auto n = juce::MemoryInputStream::read(dest, juce::jmin(maxBytes, 10'000));
                if (onRead)
                    onRead(getPosition());
                return n;
            }

        private:
            std::function<void(juce::int64)> onRead;
        };
    };

    void runTest() override
    {
        beginTest("The incremental SHA-256 matches known digests and juce::SHA256");
        {
            expectEquals(Sha256Hasher::hash("", 0),
                         juce::String("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
            expectEquals(Sha256Hasher::hash("abc", 3),
                         juce::String("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));

            const auto bytes = makeBytes(200'003);
            Sha256Hasher pieces;
            for (size_t offset = 0, step = 1; offset < bytes.getSize(); offset += step, step = step * 3 % 977 + 1)
                pieces.update(static_cast<const char*>(bytes.getData()) + offset,
                              juce::jmin(step, bytes.getSize() - offset));
            expectEquals(pieces.getHexDigest(), sha256Of(bytes));
        }

        beginTest("A file:// download with the right hash lands in place, with no .part left");
        {
            TestDirectory dir;
            const auto bytes = makeBytes(300'000);
            const auto source = dir.getChild("source.bin");
            expect(source.replaceWithData(bytes.getData(), bytes.getSize()));
            const auto target = dir.getChild("Models").getChildFile("model.onnx");

            juce::int64 lastDone = -1, lastTotal = -1;
            Downloader::Options options;
            options.expectedSha256 = sha256Of(bytes).toUpperCase(); // case doesn't matter
            options.expectedSize = static_cast<juce::int64>(bytes.getSize());
            options.onProgress = [&](juce::int64 done, juce::int64 total)
            {
                expect(done >= lastDone);
                lastDone = done;
                lastTotal = total;
            };

            const auto result = Downloader::download(juce::URL(source), target, options);
            expect(result.wasOk(), result.getErrorMessage());
            expect(readAll(target) == bytes);
            expect(!Downloader::getPartFile(target).exists());
            expectEquals(lastDone, static_cast<juce::int64>(bytes.getSize()));
            expectEquals(lastTotal, static_cast<juce::int64>(bytes.getSize()));
        }

        beginTest("A hash mismatch fails, deletes the .part and leaves the old file alone");
        {
            TestDirectory dir;
            const auto bytes = makeBytes(50'000);
            const auto source = dir.getChild("source.bin");
            expect(source.replaceWithData(bytes.getData(), bytes.getSize()));
            const auto target = dir.getChild("model.onnx");
            expect(target.replaceWithText("old"));

            Downloader::Options options;
            options.expectedSha256 = sha256Of(makeBytes(10));
            const auto result = Downloader::download(juce::URL(source), target, options);
            expect(result.failed());
            expect(result.getErrorMessage().contains("checksum"));
            expect(!Downloader::getPartFile(target).exists());
            expectEquals(target.loadFileAsString(), juce::String("old"));
        }

        beginTest("A missing source fails without creating the target");
        {
            TestDirectory dir;
            const auto target = dir.getChild("model.onnx");
            expect(Downloader::download(juce::URL(dir.getChild("missing.bin")), target, {}).failed());
            expect(!target.exists());
        }

        beginTest("Cancelling keeps the .part and returns the cancelled result");
        {
            TestDirectory dir;
            const auto bytes = makeBytes(100'000);
            const auto target = dir.getChild("model.onnx");
            std::atomic<bool> cancel{false};
            MemorySource source(bytes);
            source.onRead = [&cancel](juce::int64 position)
            {
                if (position >= 40'000)
                    cancel = true;
            };

            Downloader::Options options;
            options.expectedSha256 = sha256Of(bytes);
            options.cancelFlag = &cancel;
            const auto result = Downloader::download(source.opener(), target, options);
            expect(core::Job::isCancelledResult(result), result.getErrorMessage());
            expect(!target.exists());
            const auto part = Downloader::getPartFile(target);
            expect(part.existsAsFile());
            expectEquals(part.getSize(), juce::int64{40'000});
        }

        beginTest("A second download resumes from the .part and verifies the whole file");
        {
            TestDirectory dir;
            const auto bytes = makeBytes(100'000);
            const auto target = dir.getChild("model.onnx");
            std::atomic<bool> cancel{false};
            MemorySource source(bytes);
            source.onRead = [&cancel](juce::int64 position)
            {
                if (position >= 30'000)
                    cancel = true;
            };

            Downloader::Options options;
            options.expectedSha256 = sha256Of(bytes);
            options.cancelFlag = &cancel;
            expect(core::Job::isCancelledResult(Downloader::download(source.opener(), target, options)));

            cancel = false;
            source.onRead = nullptr;
            juce::int64 firstReported = -1;
            options.onProgress = [&firstReported](juce::int64 done, juce::int64)
            {
                if (firstReported < 0)
                    firstReported = done;
            };
            const auto result = Downloader::download(source.opener(), target, options);
            expect(result.wasOk(), result.getErrorMessage());
            expectEquals(source.resumedFrom, juce::int64{30'000});
            expectEquals(firstReported, juce::int64{30'000});
            expect(readAll(target) == bytes);
            expect(!Downloader::getPartFile(target).exists());
        }

        beginTest("A file:// download resumes from a .part too");
        {
            TestDirectory dir;
            const auto bytes = makeBytes(80'000);
            const auto source = dir.getChild("source.bin");
            expect(source.replaceWithData(bytes.getData(), bytes.getSize()));
            const auto target = dir.getChild("model.onnx");
            expect(Downloader::getPartFile(target).replaceWithData(bytes.getData(), 12'345));

            Downloader::Options options;
            options.expectedSha256 = sha256Of(bytes);
            juce::int64 firstReported = -1;
            options.onProgress = [&firstReported](juce::int64 done, juce::int64)
            {
                if (firstReported < 0)
                    firstReported = done;
            };
            expect(Downloader::download(juce::URL(source), target, options).wasOk());
            expectEquals(firstReported, juce::int64{12'345});
            expect(readAll(target) == bytes);
        }

        beginTest("A source that can't resume starts again from the beginning");
        {
            TestDirectory dir;
            const auto bytes = makeBytes(60'000);
            const auto target = dir.getChild("model.onnx");
            const auto stale = makeBytes(70'000); // longer than the file, and different
            expect(Downloader::getPartFile(target).replaceWithData(stale.getData(), 20'000));

            MemorySource source(bytes);
            source.canResume = false;
            Downloader::Options options;
            options.expectedSha256 = sha256Of(bytes);
            const auto result = Downloader::download(source.opener(), target, options);
            expect(result.wasOk(), result.getErrorMessage());
            expect(readAll(target) == bytes);
        }

        beginTest("A corrupt .part fails the hash on resume and is discarded, so a retry succeeds");
        {
            TestDirectory dir;
            const auto bytes = makeBytes(50'000);
            const auto target = dir.getChild("model.onnx");
            auto corrupt = makeBytes(10'000);
            corrupt[5] = static_cast<char>(corrupt[5] ^ 0xff);
            expect(Downloader::getPartFile(target).replaceWithData(corrupt.getData(), corrupt.getSize()));

            MemorySource source(bytes);
            Downloader::Options options;
            options.expectedSha256 = sha256Of(bytes);
            expect(Downloader::download(source.opener(), target, options).failed());
            expect(!Downloader::getPartFile(target).exists());
            expect(Downloader::download(source.opener(), target, options).wasOk());
            expect(readAll(target) == bytes);
        }
    }
};

static DownloaderTests downloaderTests;

} // namespace gedit::io
