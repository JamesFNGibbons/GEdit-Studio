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

#include "IO/Sha256Hasher.h"

namespace gedit::io
{

namespace
{
constexpr std::array<uint32_t, 64> roundConstants{
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

constexpr uint32_t rotr(uint32_t x, int n) noexcept { return (x >> n) | (x << (32 - n)); }
} // namespace

Sha256Hasher::Sha256Hasher()
    : state{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}
{
}

void Sha256Hasher::update(const void* data, size_t numBytes) noexcept
{
    jassert(!finished);
    auto* bytes = static_cast<const uint8_t*>(data);
    totalBytes += numBytes;

    if (bufferedBytes > 0)
    {
        const auto toCopy = juce::jmin(numBytes, buffer.size() - bufferedBytes);
        std::memcpy(buffer.data() + bufferedBytes, bytes, toCopy);
        bufferedBytes += toCopy;
        bytes += toCopy;
        numBytes -= toCopy;
        if (bufferedBytes < buffer.size())
            return;
        processBlock(buffer.data());
        bufferedBytes = 0;
    }

    for (; numBytes >= buffer.size(); bytes += buffer.size(), numBytes -= buffer.size())
        processBlock(bytes);

    if (numBytes > 0)
    {
        std::memcpy(buffer.data(), bytes, numBytes);
        bufferedBytes = numBytes;
    }
}

juce::String Sha256Hasher::getHexDigest()
{
    jassert(!finished);
    const auto bitLength = totalBytes * 8;

    // Padding: a 1 bit, zeros up to 56 bytes into a block, then the length as a big-endian 64-bit number.
    const uint8_t one = 0x80;
    update(&one, 1);
    const uint8_t zero = 0;
    while (bufferedBytes != 56)
        update(&zero, 1);

    std::array<uint8_t, 8> length{};
    for (size_t i = 0; i < 8; ++i)
        length[i] = static_cast<uint8_t>(bitLength >> (56 - 8 * i));
    update(length.data(), length.size());
    jassert(bufferedBytes == 0);
    finished = true;

    juce::String hex;
    hex.preallocateBytes(65);
    for (auto word : state)
        hex << juce::String::toHexString(static_cast<int>(word)).paddedLeft('0', 8);
    return hex;
}

juce::String Sha256Hasher::hash(const void* data, size_t numBytes)
{
    Sha256Hasher hasher;
    hasher.update(data, numBytes);
    return hasher.getHexDigest();
}

void Sha256Hasher::processBlock(const uint8_t* block) noexcept
{
    std::array<uint32_t, 64> w{};
    for (size_t i = 0; i < 16; ++i)
        w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) | (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
               (static_cast<uint32_t>(block[i * 4 + 2]) << 8) | static_cast<uint32_t>(block[i * 4 + 3]);
    for (size_t i = 16; i < 64; ++i)
    {
        const auto s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const auto s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    auto a = state[0], b = state[1], c = state[2], d = state[3];
    auto e = state[4], f = state[5], g = state[6], h = state[7];
    for (size_t i = 0; i < 64; ++i)
    {
        const auto s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const auto choose = (e & f) ^ (~e & g);
        const auto t1 = h + s1 + choose + roundConstants[i] + w[i];
        const auto s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const auto majority = (a & b) ^ (a & c) ^ (b & c);
        const auto t2 = s0 + majority;
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

} // namespace gedit::io
