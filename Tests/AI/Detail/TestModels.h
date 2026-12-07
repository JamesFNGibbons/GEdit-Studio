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

// Tiny ONNX models for the ai tests, built in memory so the tests need no Python, no fixtures on
// disk and no downloads.
//
// An .onnx file is a protobuf-encoded onnx.ModelProto (https://github.com/onnx/onnx/blob/main/onnx/onnx.proto).
// Protobuf's wire format is a sequence of fields, each a key varint ((field number << 3) | wire type)
// followed by the value: wire type 0 is a varint (integers), wire type 2 is a length-delimited
// byte string (strings, packed arrays and nested messages). ProtoWriter emits exactly that, and the
// make...Model() functions below spell out the few ONNX fields a model needs, with their numbers.

#include <juce_core/juce_core.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace gedit::ai
{

/** Writes protobuf wire-format bytes. Test thread. */
class ProtoWriter
{
public:
    /** Wire type 0: an integer field. */
    ProtoWriter& integer(int field, std::int64_t value)
    {
        key(field, 0);
        varint(static_cast<std::uint64_t>(value));
        return *this;
    }

    /** Wire type 2: a string or bytes field. */
    ProtoWriter& bytes(int field, const std::string& value)
    {
        key(field, 2);
        varint(value.size());
        data += value;
        return *this;
    }

    /** Wire type 2: a nested message. */
    ProtoWriter& message(int field, const ProtoWriter& value) { return bytes(field, value.data); }

    /** Wire type 2: a packed array of little-endian float32s. */
    ProtoWriter& floats(int field, const std::vector<float>& values)
    {
        std::string packed;
        for (auto value : values)
        {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            for (int byte = 0; byte < 4; ++byte)
                packed += static_cast<char>((bits >> (8 * byte)) & 0xff);
        }
        return bytes(field, packed);
    }

    const std::string& get() const noexcept { return data; }

private:
    void key(int field, int wireType) { varint(static_cast<std::uint64_t>((field << 3) | wireType)); }

    void varint(std::uint64_t value)
    {
        // Seven bits per byte, least significant first; the top bit says another byte follows.
        do
        {
            auto byte = static_cast<std::uint8_t>(value & 0x7f);
            value >>= 7;
            if (value != 0)
                byte |= 0x80;
            data += static_cast<char>(byte);
        } while (value != 0);
    }

    std::string data;
};

/** Field numbers from onnx.proto. */
namespace onnx
{
constexpr int floatType = 1; // TensorProto.DataType.FLOAT

// ModelProto
constexpr int modelIrVersion = 1, modelProducerName = 2, modelGraph = 7, modelOpsetImport = 8;
// OperatorSetIdProto
constexpr int opsetVersion = 2;
// GraphProto
constexpr int graphNode = 1, graphName = 2, graphInitializer = 5, graphInput = 11, graphOutput = 12;
// NodeProto
constexpr int nodeInput = 1, nodeOutput = 2, nodeName = 3, nodeOpType = 4;
// TensorProto
constexpr int tensorDims = 1, tensorDataType = 2, tensorFloatData = 4, tensorName = 8;
// ValueInfoProto, TypeProto, TypeProto.Tensor, TensorShapeProto, TensorShapeProto.Dimension
constexpr int valueInfoName = 1, valueInfoType = 2, typeTensorType = 1, tensorTypeElemType = 1, tensorTypeShape = 2,
              shapeDim = 1, dimValue = 1;
} // namespace onnx

/** NodeProto: `output = opType(a, b)`. */
inline ProtoWriter makeNode(const std::string& opType, const std::string& a, const std::string& b,
                            const std::string& output)
{
    return ProtoWriter()
        .bytes(onnx::nodeInput, a)
        .bytes(onnx::nodeInput, b)
        .bytes(onnx::nodeOutput, output)
        .bytes(onnx::nodeName, output)
        .bytes(onnx::nodeOpType, opType);
}

/** TensorProto: a float constant of shape [1, length] with every value `value`. */
inline ProtoWriter makeConstant(const std::string& name, int length, float value)
{
    return ProtoWriter()
        .integer(onnx::tensorDims, 1)
        .integer(onnx::tensorDims, length)
        .integer(onnx::tensorDataType, onnx::floatType)
        .floats(onnx::tensorFloatData, std::vector<float>(static_cast<size_t>(length), value))
        .bytes(onnx::tensorName, name);
}

/** ValueInfoProto: a float tensor of shape [1, length]. */
inline ProtoWriter makeValueInfo(const std::string& name, int length)
{
    ProtoWriter shape;
    shape.message(onnx::shapeDim, ProtoWriter().integer(onnx::dimValue, 1));
    shape.message(onnx::shapeDim, ProtoWriter().integer(onnx::dimValue, length));

    const auto tensorType =
        ProtoWriter().integer(onnx::tensorTypeElemType, onnx::floatType).message(onnx::tensorTypeShape, shape);
    return ProtoWriter()
        .bytes(onnx::valueInfoName, name)
        .message(onnx::valueInfoType, ProtoWriter().message(onnx::typeTensorType, tensorType));
}

/** TensorProto: a float constant of shape `dims` with every value `value`. */
inline ProtoWriter makeShapedConstant(const std::string& name, const std::vector<int>& dims, float value)
{
    ProtoWriter tensor;
    size_t count = 1;
    for (auto dim : dims)
    {
        tensor.integer(onnx::tensorDims, dim);
        count *= static_cast<size_t>(dim);
    }
    return tensor.integer(onnx::tensorDataType, onnx::floatType)
        .floats(onnx::tensorFloatData, std::vector<float>(count, value))
        .bytes(onnx::tensorName, name);
}

/** ValueInfoProto: a float tensor of shape `dims`. */
inline ProtoWriter makeShapedValueInfo(const std::string& name, const std::vector<int>& dims)
{
    ProtoWriter shape;
    for (auto dim : dims)
        shape.message(onnx::shapeDim, ProtoWriter().integer(onnx::dimValue, dim));

    const auto tensorType =
        ProtoWriter().integer(onnx::tensorTypeElemType, onnx::floatType).message(onnx::tensorTypeShape, shape);
    return ProtoWriter()
        .bytes(onnx::valueInfoName, name)
        .message(onnx::valueInfoType, ProtoWriter().message(onnx::typeTensorType, tensorType));
}

/** Custom metadata for a model (ModelProto.metadata_props), as key / value pairs. */
using ModelMetadata = std::vector<std::pair<std::string, std::string>>;

/** ModelProto around `graph`: IR version 8, default-domain opset 13, with `metadata` as its
    metadata_props (field 14: repeated StringStringEntryProto { key = 1; value = 2; }). */
inline juce::MemoryBlock makeModel(const ProtoWriter& graph, const ModelMetadata& metadata = {})
{
    constexpr int modelMetadataProps = 14, entryKey = 1, entryValue = 2;

    auto model = ProtoWriter()
                     .integer(onnx::modelIrVersion, 8)
                     .bytes(onnx::modelProducerName, "GEdit Studio tests")
                     .message(onnx::modelGraph, graph)
                     .message(onnx::modelOpsetImport, ProtoWriter().integer(onnx::opsetVersion, 13));
    for (const auto& [key, value] : metadata)
        model.message(modelMetadataProps, ProtoWriter().bytes(entryKey, key).bytes(entryValue, value));
    return juce::MemoryBlock(model.get().data(), model.get().size());
}

/** An identity "RoFormer" with Unblend's tensor names: spec_real / spec_imag [1, channels, bins, frames]
    in, out_spec_real / out_spec_imag [1, 1, channels, bins, frames] out, equal to the inputs (each is
    a Mul by a [1, 1, 1, 1, 1] tensor of ones, which broadcasting gives the extra stem axis). */
inline juce::MemoryBlock makeIdentityRoFormerModel(int channels, int bins, int frames, const ModelMetadata& metadata)
{
    const std::vector<int> in{1, channels, bins, frames}, out{1, 1, channels, bins, frames};
    ProtoWriter graph;
    graph.message(onnx::graphNode, makeNode("Mul", "spec_real", "ones", "out_spec_real"))
        .message(onnx::graphNode, makeNode("Mul", "spec_imag", "ones", "out_spec_imag"))
        .bytes(onnx::graphName, "identity_roformer")
        .message(onnx::graphInitializer, makeShapedConstant("ones", {1, 1, 1, 1, 1}, 1.0f))
        .message(onnx::graphInput, makeShapedValueInfo("spec_real", in))
        .message(onnx::graphInput, makeShapedValueInfo("spec_imag", in))
        .message(onnx::graphOutput, makeShapedValueInfo("out_spec_real", out))
        .message(onnx::graphOutput, makeShapedValueInfo("out_spec_imag", out));
    return makeModel(graph, metadata);
}

/** Y = X * 2 + 1, for X and Y of shape [1, length] (input "X", output "Y"): a Mul node and an Add
    node with two constant initialisers. Every operator is one Core ML supports. */
inline juce::MemoryBlock makeAffineModel(int length = 4)
{
    ProtoWriter graph;
    graph.message(onnx::graphNode, makeNode("Mul", "X", "two", "scaled"))
        .message(onnx::graphNode, makeNode("Add", "scaled", "one", "Y"))
        .bytes(onnx::graphName, "affine")
        .message(onnx::graphInitializer, makeConstant("two", length, 2.0f))
        .message(onnx::graphInitializer, makeConstant("one", length, 1.0f))
        .message(onnx::graphInput, makeValueInfo("X", length))
        .message(onnx::graphOutput, makeValueInfo("Y", length));
    return makeModel(graph);
}

/** Y = X + numNodes, as a chain of `numNodes` Add nodes over [1, length] tensors: slow enough to
    cancel part-way through. */
inline juce::MemoryBlock makeSlowModel(int numNodes, int length)
{
    ProtoWriter graph;
    for (int i = 0; i < numNodes; ++i)
    {
        const std::string in = i == 0 ? "X" : "t" + std::to_string(i - 1);
        const std::string out = i == numNodes - 1 ? "Y" : "t" + std::to_string(i);
        graph.message(onnx::graphNode, makeNode("Add", in, "one", out));
    }
    graph.bytes(onnx::graphName, "slow")
        .message(onnx::graphInitializer, makeConstant("one", length, 1.0f))
        .message(onnx::graphInput, makeValueInfo("X", length))
        .message(onnx::graphOutput, makeValueInfo("Y", length));
    return makeModel(graph);
}

} // namespace gedit::ai
