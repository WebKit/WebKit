//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// VertexArrayWgpu.cpp:
//    Implements the class methods for VertexArrayWgpu.
//

#include "libANGLE/renderer/wgpu/VertexArrayWgpu.h"

#include <array>

#include "common/unsafe_buffers.h"

#include "common/PackedEnums.h"
#include "common/debug.h"
#include "common/utilities.h"
#include "libANGLE/Error.h"
#include "libANGLE/renderer/wgpu/ContextWgpu.h"
#include "libANGLE/renderer/wgpu/wgpu_utils.h"

namespace rx
{

namespace
{
// The stride of the vertices that are streamed in |format|. WebGPU requires vertex buffer strides
// that are multiples of 4 bytes, so the vertices of the 8-bit and 16-bit formats of fewer than 4
// bytes are padded.
size_t GetStreamedVertexStride(const webgpu::Format &format)
{
    return rx::roundUpPow2<size_t>(format.getActualBufferFormat().pixelBytes, 4);
}

bool AttributeNeedsStreaming(ContextWgpu *context,
                             const gl::VertexAttribute &attrib,
                             const gl::VertexBinding &binding,
                             const gl::Buffer *bufferGl)
{
    // WebGPU requires the vertex buffer strides and offsets to be multiples of 4 bytes, and a
    // validation error loses the commands of the command encoder. The attributes of the other
    // strides and offsets, which OpenGL ES allows, are streamed.
    const size_t stride = ComputeVertexAttributeStride(attrib, binding);
    if (stride % 4 != 0)
    {
        return true;
    }

    if (reinterpret_cast<uintptr_t>(attrib.pointer) % 4 != 0)
    {
        return true;
    }

    const size_t typeSize = gl::ComputeVertexAttributeTypeSize(attrib);
    if (stride % typeSize != 0)
    {
        return true;
    }

    const webgpu::Format &vertexFormat = context->getFormat(attrib.format->glInternalFormat);
    if (vertexFormat.vertexLoadRequiresConversion())
    {
        return true;
    }

    if (!bufferGl || bufferGl->getSize() == 0)
    {
        return true;
    }

    return false;
}

// With primitive restart, the restart index of the source type is converted to the restart index of
// the destination type, as it is 2^N - 1 for N-bit indices.
template <typename SourceType, typename DestType, bool kPrimitiveRestart>
void CopyIndexData(const uint8_t *sourceData, size_t count, uint8_t *destData)
{
    if constexpr (std::is_same<SourceType, DestType>::value)
    {
        ANGLE_UNSAFE_TODO(memcpy(destData, sourceData, sizeof(SourceType) * count));
    }
    else
    {
        for (size_t i = 0; i < count; i++)
        {
            DestType *dst = ANGLE_UNSAFE_TODO(reinterpret_cast<DestType *>(destData) + i);
            const SourceType *src =
                ANGLE_UNSAFE_TODO(reinterpret_cast<const SourceType *>(sourceData) + i);
            if constexpr (kPrimitiveRestart)
            {
                if (*src == gl::GetPrimitiveRestartIndexFromType<SourceType>())
                {
                    *dst = gl::GetPrimitiveRestartIndexFromType<DestType>();
                    continue;
                }
            }
            *dst = static_cast<DestType>(*src);
        }
    }
}
using CopyIndexFunction = void (*)(const uint8_t *sourceData, size_t count, uint8_t *destData);

// Returns true if line loop indices can be copied from the element array buffer to the streaming
// index buffer on the GPU, without CPU conversion.
bool CanCopyLineLoopIndicesFromElementArrayBuffer(gl::DrawElementsType sourceDrawElementsType,
                                                  gl::DrawElementsType destDrawElementsType,
                                                  bool primitiveRestartEnabled,
                                                  const gl::Buffer *elementArrayBuffer,
                                                  const void *indices,
                                                  GLsizei count)
{
    if (primitiveRestartEnabled || !elementArrayBuffer ||
        sourceDrawElementsType != destDrawElementsType)
    {
        return false;
    }
    // Buffer to buffer copies need aligned offsets and sizes. The first index is copied after the
    // last index, so the size of the indices needs to be aligned too.
    const size_t indexDataSize =
        static_cast<size_t>(gl::GetDrawElementsTypeSize(destDrawElementsType)) *
        static_cast<size_t>(count);
    return reinterpret_cast<uintptr_t>(indices) % webgpu::kBufferCopyToBufferAlignment == 0 &&
           indexDataSize % webgpu::kBufferCopyToBufferAlignment == 0;
}

CopyIndexFunction GetCopyIndexFunction(gl::DrawElementsType sourceType,
                                       gl::DrawElementsType destType,
                                       bool primitiveRestartEnabled)
{
    static_assert(static_cast<size_t>(gl::DrawElementsType::UnsignedByte) == 0);
    static_assert(static_cast<size_t>(gl::DrawElementsType::UnsignedShort) == 1);
    static_assert(static_cast<size_t>(gl::DrawElementsType::UnsignedInt) == 2);
    ASSERT(static_cast<size_t>(sourceType) <= 2);
    ASSERT(static_cast<size_t>(destType) <= 2);
    ASSERT(static_cast<size_t>(destType) >=
           static_cast<size_t>(sourceType));  // Can't copy to a smaller type

    static constexpr std::array<std::array<CopyIndexFunction, 3>, 3> copyFunctions = {{
        {
            CopyIndexData<GLubyte, GLubyte, false>,
            CopyIndexData<GLubyte, GLushort, false>,
            CopyIndexData<GLubyte, GLuint, false>,
        },
        {
            nullptr,
            CopyIndexData<GLushort, GLushort, false>,
            CopyIndexData<GLushort, GLuint, false>,
        },
        {
            nullptr,
            nullptr,
            CopyIndexData<GLuint, GLuint, false>,
        },
    }};

    static constexpr std::array<std::array<CopyIndexFunction, 3>, 3> copyFunctionsWithRestart = {{
        {
            CopyIndexData<GLubyte, GLubyte, true>,
            CopyIndexData<GLubyte, GLushort, true>,
            CopyIndexData<GLubyte, GLuint, true>,
        },
        {
            nullptr,
            CopyIndexData<GLushort, GLushort, true>,
            CopyIndexData<GLushort, GLuint, true>,
        },
        {
            nullptr,
            nullptr,
            CopyIndexData<GLuint, GLuint, true>,
        },
    }};

    const auto &functions = primitiveRestartEnabled ? copyFunctionsWithRestart : copyFunctions;
    CopyIndexFunction copyFunction =
        functions[static_cast<size_t>(sourceType)][static_cast<size_t>(destType)];
    ASSERT(copyFunction != nullptr);
    return copyFunction;
}

// Writes the low bytes of |index| as an index of |destIndexUnitSize| bytes.
void WriteStreamedIndex(angle::Span<uint8_t> indexData,
                        size_t destIndexUnitSize,
                        size_t position,
                        uint32_t index)
{
    indexData.subspan(position * destIndexUnitSize, destIndexUnitSize)
        .copy_from(angle::byte_span_from_ref(index).first(destIndexUnitSize));
}

template <typename In>
uint64_t TriangleFanRestartIndexCountHelper(GLsizei indexCount, const uint8_t *srcPtr)
{
    constexpr In restartIndex = gl::GetPrimitiveRestartIndexFromType<In>();
    const In *inIndices       = reinterpret_cast<const In *>(srcPtr);
    uint64_t numIndices       = 0;
    GLsizei fanVertices       = 0;
    for (GLsizei curIndex = 0; curIndex < indexCount; curIndex++)
    {
        if (ANGLE_UNSAFE_TODO(inIndices[curIndex]) == restartIndex)
        {
            fanVertices = 0;
            continue;
        }
        fanVertices++;
        if (fanVertices >= 3)
        {
            numIndices += 3;
        }
    }
    return numIndices;
}

uint64_t GetTriangleFanWithRestartIndexCount(gl::DrawElementsType glIndexType,
                                             GLsizei indexCount,
                                             const uint8_t *srcPtr)
{
    switch (glIndexType)
    {
        case gl::DrawElementsType::UnsignedByte:
            return TriangleFanRestartIndexCountHelper<uint8_t>(indexCount, srcPtr);
        case gl::DrawElementsType::UnsignedShort:
            return TriangleFanRestartIndexCountHelper<uint16_t>(indexCount, srcPtr);
        case gl::DrawElementsType::UnsignedInt:
            return TriangleFanRestartIndexCountHelper<uint32_t>(indexCount, srcPtr);
        default:
            UNREACHABLE();
            return 0;
    }
}

template <typename In, typename Out, bool kPrimitiveRestart>
void CopyTriangleFanIndices(GLsizei indexCount, const uint8_t *srcPtr, angle::Span<uint8_t> outData)
{
    constexpr In restartIndex = gl::GetPrimitiveRestartIndexFromType<In>();
    const In *inIndices       = reinterpret_cast<const In *>(srcPtr);
    size_t outPosition        = 0;
    auto writeOut             = [&](Out value) {
        outData.subspan(outPosition * sizeof(Out), sizeof(Out))
            .copy_from(angle::byte_span_from_ref(value));
        outPosition++;
    };
    GLsizei fanVertices = 0;
    Out firstVertex     = 0;
    Out prevVertex      = 0;
    for (GLsizei curIndex = 0; curIndex < indexCount; curIndex++)
    {
        In vertex = ANGLE_UNSAFE_TODO(inIndices[curIndex]);
        if constexpr (kPrimitiveRestart)
        {
            if (vertex == restartIndex)
            {
                fanVertices = 0;
                continue;
            }
        }
        Out outVertex = static_cast<Out>(vertex);
        if (fanVertices == 0)
        {
            firstVertex = outVertex;
        }
        else if (fanVertices >= 2)
        {
            writeOut(firstVertex);
            writeOut(prevVertex);
            writeOut(outVertex);
        }
        prevVertex = outVertex;
        fanVertices++;
    }
}

void StreamEmulatedTriangleFanIndices(gl::DrawElementsType sourceType,
                                      gl::DrawElementsType destType,
                                      GLsizei indexCount,
                                      const uint8_t *srcPtr,
                                      bool primitiveRestartEnabled,
                                      angle::Span<uint8_t> outData)
{
    switch (sourceType)
    {
        case gl::DrawElementsType::UnsignedByte:
            ASSERT(destType == gl::DrawElementsType::UnsignedShort);
            if (primitiveRestartEnabled)
            {
                CopyTriangleFanIndices<uint8_t, uint16_t, true>(indexCount, srcPtr, outData);
            }
            else
            {
                CopyTriangleFanIndices<uint8_t, uint16_t, false>(indexCount, srcPtr, outData);
            }
            break;
        case gl::DrawElementsType::UnsignedShort:
            ASSERT(destType == gl::DrawElementsType::UnsignedShort);
            if (primitiveRestartEnabled)
            {
                CopyTriangleFanIndices<uint16_t, uint16_t, true>(indexCount, srcPtr, outData);
            }
            else
            {
                CopyTriangleFanIndices<uint16_t, uint16_t, false>(indexCount, srcPtr, outData);
            }
            break;
        case gl::DrawElementsType::UnsignedInt:
            ASSERT(destType == gl::DrawElementsType::UnsignedInt);
            if (primitiveRestartEnabled)
            {
                CopyTriangleFanIndices<uint32_t, uint32_t, true>(indexCount, srcPtr, outData);
            }
            else
            {
                CopyTriangleFanIndices<uint32_t, uint32_t, false>(indexCount, srcPtr, outData);
            }
            break;
        default:
            UNREACHABLE();
    }
}

}  // namespace

VertexArrayWgpu::VertexArrayWgpu(const gl::VertexArrayState &data,
                                 const gl::VertexArrayBuffers &vertexArrayBuffers)
    : VertexArrayImpl(data, vertexArrayBuffers)
{
    // Pre-initialize mCurrentIndexBuffer to a streaming buffer because no index buffer dirty bit is
    // triggered if our first draw call has no buffer bound.
    mCurrentIndexBuffer = &mStreamingIndexBuffer;
}

angle::Result VertexArrayWgpu::syncState(const gl::Context *context,
                                         const gl::VertexArray::DirtyBits &dirtyBits,
                                         gl::VertexArray::DirtyAttribBitsArray *attribBits,
                                         gl::VertexArray::DirtyBindingBitsArray *bindingBits)
{
    ASSERT(dirtyBits.any());

    ContextWgpu *contextWgpu = GetImplAs<ContextWgpu>(context);

    const std::vector<gl::VertexAttribute> &attribs = mState.getVertexAttributes();
    const std::vector<gl::VertexBinding> &bindings  = mState.getVertexBindings();

    gl::AttributesMask syncedAttributes;

    for (size_t dirtyBit : dirtyBits)
    {
        switch (dirtyBit)
        {
            case gl::VertexArray::DIRTY_BIT_ELEMENT_ARRAY_BUFFER:
            case gl::VertexArray::DIRTY_BIT_ELEMENT_ARRAY_BUFFER_DATA:
                ANGLE_TRY(syncDirtyElementArrayBuffer(contextWgpu));
                contextWgpu->invalidateIndexBuffer();
                break;

#define ANGLE_VERTEX_DIRTY_ATTRIB_FUNC(INDEX)                                     \
    case gl::VertexArray::DIRTY_BIT_ATTRIB_0 + INDEX:                             \
        ANGLE_TRY(syncDirtyAttrib(contextWgpu, attribs[INDEX],                    \
                                  bindings[attribs[INDEX].bindingIndex], INDEX)); \
        (*attribBits)[INDEX].reset();                                             \
        syncedAttributes.set(INDEX);                                              \
        break;

                ANGLE_VERTEX_INDEX_CASES(ANGLE_VERTEX_DIRTY_ATTRIB_FUNC)

#define ANGLE_VERTEX_DIRTY_BINDING_FUNC(INDEX)                                    \
    case gl::VertexArray::DIRTY_BIT_BINDING_0 + INDEX:                            \
        ANGLE_TRY(syncDirtyAttrib(contextWgpu, attribs[INDEX],                    \
                                  bindings[attribs[INDEX].bindingIndex], INDEX)); \
        (*bindingBits)[INDEX].reset();                                            \
        syncedAttributes.set(INDEX);                                              \
        break;

                ANGLE_VERTEX_INDEX_CASES(ANGLE_VERTEX_DIRTY_BINDING_FUNC)

#define ANGLE_VERTEX_DIRTY_BUFFER_DATA_FUNC(INDEX)                                \
    case gl::VertexArray::DIRTY_BIT_BUFFER_DATA_0 + INDEX:                        \
        ANGLE_TRY(syncDirtyAttrib(contextWgpu, attribs[INDEX],                    \
                                  bindings[attribs[INDEX].bindingIndex], INDEX)); \
        syncedAttributes.set(INDEX);                                              \
        break;

                ANGLE_VERTEX_INDEX_CASES(ANGLE_VERTEX_DIRTY_BUFFER_DATA_FUNC)
            default:
                break;
        }
    }

    if (syncedAttributes.any())
    {
        // The context combines the attributes with the active attributes of the program and the
        // current values of the disabled ones.
        contextWgpu->invalidateVertexInputs();
    }
    for (size_t syncedAttribIndex : syncedAttributes)
    {
        contextWgpu->invalidateVertexBuffer(syncedAttribIndex);
    }
    return angle::Result::Continue;
}

angle::Result VertexArrayWgpu::syncClientArrays(
    const gl::Context *context,
    const gl::AttributesMask &activeAttributesMask,
    gl::PrimitiveMode mode,
    GLint first,
    GLsizei count,
    GLsizei instanceCount,
    gl::DrawElementsType sourceDrawElementsTypeOrInvalid,
    const void *indices,
    GLint baseVertex,
    bool primitiveRestartEnabled,
    const void **adjustedIndicesPtr,
    uint32_t *indexCountOut)
{
    const DawnProcTable *wgpu = webgpu::GetProcs(context);

    ASSERT(indexCountOut);
    *adjustedIndicesPtr = indices;
    *indexCountOut      = static_cast<uint32_t>(count);

    gl::AttributesMask clientAttributesToSync =
        (mState.getClientMemoryAttribsMask() | mForcedStreamingAttributes) &
        mState.getEnabledAttributesMask() & activeAttributesMask;

    const gl::DrawElementsType destDrawElementsTypeOrInvalid =
        CalculateDrawElementsType(mode, sourceDrawElementsTypeOrInvalid, first, count);

    IndexDataNeedsStreaming indexDataNeedsStreaming =
        determineIndexDataNeedsStreaming(sourceDrawElementsTypeOrInvalid, mode);

    // An earlier draw may have streamed the indices of the element array buffer. Draw from the
    // element array buffer again when this draw does not stream them.
    if (indexDataNeedsStreaming == IndexDataNeedsStreaming::None && getElementArrayBuffer())
    {
        webgpu::BufferHelper *elementArrayBuffer =
            &GetImplAs<BufferWgpu>(getElementArrayBuffer())->getBuffer();
        if (mCurrentIndexBuffer != elementArrayBuffer)
        {
            mCurrentIndexBuffer = elementArrayBuffer;
            webgpu::GetImpl(context)->invalidateIndexBuffer();
        }
    }

    if (!clientAttributesToSync.any() && indexDataNeedsStreaming == IndexDataNeedsStreaming::None)
    {
        return angle::Result::Continue;
    }

    gl::Buffer *elementArrayBuffer = getElementArrayBuffer();
    ContextWgpu *contextWgpu       = webgpu::GetImpl(context);
    webgpu::DeviceHandle device    = webgpu::GetDevice(context);
    const uint8_t *srcIndexData    = static_cast<const uint8_t *>(indices);
    // Line loops with primitive restart and indexed triangle fans read the indices on the CPU
    // here. The element array buffer has no MapRead usage, so read the indices back through a
    // staging buffer.
    webgpu::BufferReadback indexReadback;
    const bool needsIndexReadback =
        elementArrayBuffer &&
        ((mode == gl::PrimitiveMode::LineLoop && primitiveRestartEnabled) ||
         (mode == gl::PrimitiveMode::TriangleFan &&
          sourceDrawElementsTypeOrInvalid != gl::DrawElementsType::InvalidEnum));
    if (needsIndexReadback)
    {
        webgpu::BufferHelper &srcBuffer = GetImplAs<BufferWgpu>(elementArrayBuffer)->getBuffer();
        ANGLE_TRY(srcBuffer.readDataImmediate(
            contextWgpu, reinterpret_cast<uintptr_t>(indices),
            static_cast<size_t>(count) *
                gl::GetDrawElementsTypeSize(sourceDrawElementsTypeOrInvalid),
            webgpu::RenderPassClosureReason::IndexRangeReadback, &indexReadback));
        srcIndexData = indexReadback.data.data();
    }
    uint64_t adjustedCount64 = calculateAdjustedIndexCount(
        mode, primitiveRestartEnabled, sourceDrawElementsTypeOrInvalid, count, srcIndexData);
    ANGLE_CHECK_GL_ALLOC(contextWgpu, adjustedCount64 <= std::numeric_limits<uint32_t>::max());
    uint32_t adjustedCount = static_cast<uint32_t>(adjustedCount64);

    *indexCountOut = adjustedCount;
    if (adjustedCount == 0)
    {
        return angle::Result::Continue;
    }

    // If any attributes need to be streamed, we need to know the index range. We also need to know
    // the index range if there is a draw arrays call and we have to stream the index data for it.
    std::optional<gl::IndexRange> indexRange;
    if (clientAttributesToSync.any())
    {
        GLint startVertex  = 0;
        size_t vertexCount = 0;
        ANGLE_TRY(GetVertexRangeInfo(context, first, count, sourceDrawElementsTypeOrInvalid,
                                     indices, baseVertex, &startVertex, &vertexCount));
        indexRange =
            gl::IndexRange(startVertex, static_cast<GLuint>(startVertex + vertexCount - 1));
    }
    else if (indexDataNeedsStreaming != IndexDataNeedsStreaming::None &&
             sourceDrawElementsTypeOrInvalid == gl::DrawElementsType::InvalidEnum)
    {
        indexRange = gl::IndexRange(first, first + count - 1);
    }

    // Pre-compute the total size of all streamed vertex and index data so a single staging buffer
    // can be used
    size_t stagingBufferSize = 0;

    // Allocating staging buffer space for indices is not needed when the indices are copied from
    // the source index buffer.
    const bool indicesNeedStaging =
        mode != gl::PrimitiveMode::LineLoop ||
        !CanCopyLineLoopIndicesFromElementArrayBuffer(
            sourceDrawElementsTypeOrInvalid, destDrawElementsTypeOrInvalid, primitiveRestartEnabled,
            elementArrayBuffer, indices, count);
    ANGLE_TRY(calculateStagingBufferSize(
        contextWgpu, indicesNeedStaging, indexDataNeedsStreaming, destDrawElementsTypeOrInvalid,
        adjustedCount, clientAttributesToSync, instanceCount, indexRange, &stagingBufferSize));

    ASSERT(stagingBufferSize % webgpu::kBufferSizeAlignment == 0);
    webgpu::BufferHelper stagingBuffer;
    angle::Span<uint8_t> stagingData;
    size_t currentStagingDataPosition = 0;
    if (stagingBufferSize > 0)
    {
        ASSERT(stagingBufferSize % webgpu::kBufferSizeAlignment == 0);
        ANGLE_TRY(stagingBuffer.initBuffer(wgpu, device, stagingBufferSize,
                                           WGPUBufferUsage_CopySrc | WGPUBufferUsage_MapWrite,
                                           webgpu::MapAtCreation::Yes));
        stagingData = stagingBuffer.getMapWritePointer(0, stagingBufferSize);
    }

    std::vector<BufferCopy> stagingUploads;

    if (indexDataNeedsStreaming != IndexDataNeedsStreaming::None)
    {
        // Indices are streamed to the start of the buffer. Tell the draw call command to use 0 for
        // firstIndex.
        *adjustedIndicesPtr = 0;
        size_t destIndexDataSize =
            static_cast<size_t>(gl::GetDrawElementsTypeSize(destDrawElementsTypeOrInvalid)) *
            adjustedCount;
        size_t destIndexBufferSize =
            rx::roundUpPow2(destIndexDataSize, webgpu::kBufferCopyToBufferAlignment);
        ANGLE_TRY(ensureBufferCreated(context, mStreamingIndexBuffer, destIndexBufferSize, 0,
                                      WGPUBufferUsage_CopyDst | WGPUBufferUsage_Index,
                                      BufferType::IndexBuffer));
        switch (indexDataNeedsStreaming)
        {
            case IndexDataNeedsStreaming::LineLoopStreaming:
                ANGLE_TRY(streamIndicesLineLoop(
                    contextWgpu, sourceDrawElementsTypeOrInvalid, destDrawElementsTypeOrInvalid,
                    count, adjustedCount, indices, primitiveRestartEnabled, stagingData,
                    destIndexBufferSize, indexRange, srcIndexData, stagingBuffer.slice(),
                    &stagingUploads, &currentStagingDataPosition));
                break;
            case IndexDataNeedsStreaming::TriangleFanStreaming:
                ANGLE_TRY(streamIndicesTriangleFan(
                    contextWgpu, sourceDrawElementsTypeOrInvalid, destDrawElementsTypeOrInvalid,
                    count, adjustedCount, primitiveRestartEnabled, stagingData, destIndexBufferSize,
                    indexRange, srcIndexData, stagingBuffer.slice(), &stagingUploads,
                    &currentStagingDataPosition));
                break;
            case IndexDataNeedsStreaming::NonEmulatedStreaming:
                ANGLE_TRY(streamIndicesDefault(
                    contextWgpu, sourceDrawElementsTypeOrInvalid, destDrawElementsTypeOrInvalid,
                    mode, count, indices, primitiveRestartEnabled, stagingData, destIndexBufferSize,
                    stagingBuffer.slice(), &stagingUploads, &currentStagingDataPosition));
                break;
            default:
                NOTREACHED();
                break;
        }
    }

    const std::vector<gl::VertexAttribute> &attribs = mState.getVertexAttributes();
    const std::vector<gl::VertexBinding> &bindings  = mState.getVertexBindings();
    for (size_t attribIndex : clientAttributesToSync)
    {
        const gl::VertexAttribute &attrib = attribs[attribIndex];
        const gl::VertexBinding &binding  = bindings[attrib.bindingIndex];
        const gl::Buffer *buffer          = getVertexArrayBuffer(attrib.bindingIndex);

        size_t streamedVertexCount = gl::ComputeVertexBindingElementCount(
            binding.getDivisor(), indexRange->vertexCount(), std::max(instanceCount, 1), 0);

        const size_t sourceStride   = ComputeVertexAttributeStride(attrib, binding);
        const size_t sourceTypeSize = gl::ComputeVertexAttributeTypeSize(attrib);

        // Vertices do not apply the 'start' offset when the divisor is non-zero even when doing
        // a non-instanced draw call
        const size_t firstIndex = (binding.getDivisor() == 0) ? indexRange->start() : 0;

        // Attributes using client memory ignore the VERTEX_ATTRIB_BINDING state.
        // https://www.opengl.org/registry/specs/ARB/vertex_attrib_binding.txt
        const uint8_t *inputPointer = static_cast<const uint8_t *>(attrib.pointer);

        webgpu::BufferReadback readbackBuffer;
        if (buffer)
        {
            webgpu::BufferHelper &srcBuffer = webgpu::GetImpl(buffer)->getBuffer();
            size_t sourceVertexDataSize =
                sourceStride * (firstIndex + streamedVertexCount - 1) + sourceTypeSize;

            ANGLE_TRY(srcBuffer.readDataImmediate(
                contextWgpu, 0, reinterpret_cast<uintptr_t>(attrib.pointer) + sourceVertexDataSize,
                webgpu::RenderPassClosureReason::IndexRangeReadback, &readbackBuffer));
            inputPointer =
                readbackBuffer.data.subspan(reinterpret_cast<uintptr_t>(attrib.pointer)).data();
        }

        const webgpu::Format &vertexFormat =
            contextWgpu->getFormat(attrib.format->glInternalFormat);
        const size_t destTypeSize = vertexFormat.getActualBufferFormat().pixelBytes;
        const size_t destStride   = GetStreamedVertexStride(vertexFormat);

        VertexCopyFunction copyFunction = vertexFormat.getVertexLoadFunction();
        ASSERT(copyFunction != nullptr);
        ASSERT(!stagingData.empty());
        angle::Span<uint8_t> destData =
            stagingData.subspan(currentStagingDataPosition, streamedVertexCount * destStride);
        const uint8_t *sourceData = ANGLE_UNSAFE_TODO(inputPointer + (sourceStride * firstIndex));
        if (destStride == destTypeSize)
        {
            copyFunction(sourceData, sourceStride, streamedVertexCount, destData.data());
        }
        else
        {
            // The padding of each vertex is not read.
            for (size_t vertex = 0; vertex < streamedVertexCount; ++vertex)
            {
                copyFunction(ANGLE_UNSAFE_TODO(sourceData + sourceStride * vertex), sourceStride, 1,
                             destData.subspan(vertex * destStride, destTypeSize).data());
            }
        }

        size_t copySize =
            rx::roundUpPow2(streamedVertexCount * destStride, webgpu::kBufferCopyToBufferAlignment);
        // Pad the streaming buffer with empty data at the beginning to put the vertex data at the
        // same index location.
        size_t destCopyOffset = firstIndex * destStride;

        ANGLE_TRY(ensureBufferCreated(
            context, mStreamingArrayBuffers[attribIndex], destCopyOffset + copySize, attribIndex,
            WGPUBufferUsage_CopyDst | WGPUBufferUsage_Vertex, BufferType::ArrayBuffer));

        stagingUploads.push_back(
            {stagingBuffer.slice().subslice(currentStagingDataPosition, copySize),
             mStreamingArrayBuffers[attribIndex].slice().subslice(destCopyOffset, copySize)});
        mStreamingArrayBuffers[attribIndex].markUsedByUnsubmittedCommands(contextWgpu);

        currentStagingDataPosition += copySize;
    }

    if (stagingBuffer.valid())
    {
        ANGLE_TRY(stagingBuffer.unmap());
    }
    webgpu::CommandEncoderHandle commandEncoder;
    ANGLE_TRY(contextWgpu->getCurrentCommandEncoder(
        webgpu::RenderPassClosureReason::VertexArrayStreaming, &commandEncoder));

    for (const BufferCopy &copy : stagingUploads)
    {
        webgpu::CopyBufferToBuffer(wgpu, commandEncoder, copy.src, copy.dest);
    }
    // The copies use the staging buffer. Their other buffers are marked where the copies are made.
    if (stagingBuffer.valid())
    {
        stagingBuffer.markUsedByUnsubmittedCommands(contextWgpu);
    }

    return angle::Result::Continue;
}

angle::Result VertexArrayWgpu::syncDirtyAttrib(ContextWgpu *contextWgpu,
                                               const gl::VertexAttribute &attrib,
                                               const gl::VertexBinding &binding,
                                               size_t attribIndex)
{
    gl::Buffer *bufferGl = getVertexArrayBuffer(attrib.bindingIndex);
    mForcedStreamingAttributes[attribIndex] =
        AttributeNeedsStreaming(contextWgpu, attrib, binding, bufferGl);

    if (attrib.enabled)
    {
        SetBitField(mCurrentAttribs[attribIndex].enabled, true);
        const webgpu::Format &webgpuFormat =
            contextWgpu->getFormat(attrib.format->glInternalFormat);
        SetBitField(mCurrentAttribs[attribIndex].format, webgpuFormat.getActualWgpuVertexFormat());
        SetBitField(mCurrentAttribs[attribIndex].shaderLocation, attribIndex);

        if (!mForcedStreamingAttributes[attribIndex])
        {
            // Data is sourced directly from the array buffer.
            SetBitField(mCurrentAttribs[attribIndex].offset, 0);

            ASSERT(bufferGl);
            BufferWgpu *bufferWgpu                   = webgpu::GetImpl(bufferGl);
            mCurrentArrayBuffers[attribIndex].buffer = &(bufferWgpu->getBuffer());

            const uintptr_t bindingOffset = reinterpret_cast<uintptr_t>(attrib.pointer);
            const uint64_t bufferSize     = static_cast<uint64_t>(bufferGl->getSize());
            const size_t typeSize         = gl::ComputeVertexAttributeTypeSize(attrib);
            if (ANGLE_LIKELY(bindingOffset < bufferSize && bufferSize - bindingOffset >= typeSize))
            {
                SetBitField(mCurrentAttribs[attribIndex].stride, binding.getStride());
                mCurrentArrayBuffers[attribIndex].offset = bindingOffset;
            }
            else
            {
                // Not even one vertex fits after the offset. The fetched values are undefined in
                // ES (KHR_robust_buffer_access_behavior allows any value from the buffer), but
                // WebGPU's setVertexBuffer() rejects an offset past the end of the buffer and
                // draw() rejects vertex ranges that do not fit the bound size. Either error
                // invalidates the render pass and its command encoder, losing all work recorded
                // in it. Bind offset 0 with stride 0 so every vertex reads the first element of
                // the buffer, like the Vulkan backend's empty-buffer path.
                SetBitField(mCurrentAttribs[attribIndex].stride, 0);
                mCurrentArrayBuffers[attribIndex].offset = 0;
            }
        }
        else
        {
            SetBitField(mCurrentAttribs[attribIndex].offset, 0);
            SetBitField(mCurrentAttribs[attribIndex].stride, GetStreamedVertexStride(webgpuFormat));
            mCurrentArrayBuffers[attribIndex].buffer = &mStreamingArrayBuffers[attribIndex];
            mCurrentArrayBuffers[attribIndex].offset = 0;
        }
    }
    else
    {
        ANGLE_UNSAFE_TODO(
            memset(&mCurrentAttribs[attribIndex], 0, sizeof(webgpu::PackedVertexAttribute)));
        mCurrentArrayBuffers[attribIndex].buffer = nullptr;
        mCurrentArrayBuffers[attribIndex].offset = 0;
    }

    return angle::Result::Continue;
}

angle::Result VertexArrayWgpu::syncDirtyElementArrayBuffer(ContextWgpu *contextWgpu)
{
    gl::Buffer *bufferGl = getElementArrayBuffer();
    if (bufferGl)
    {
        BufferWgpu *buffer  = webgpu::GetImpl(bufferGl);
        mCurrentIndexBuffer = &buffer->getBuffer();
    }
    else
    {
        mCurrentIndexBuffer = &mStreamingIndexBuffer;
    }

    return angle::Result::Continue;
}

angle::Result VertexArrayWgpu::ensureBufferCreated(const gl::Context *context,
                                                   webgpu::BufferHelper &buffer,
                                                   size_t size,
                                                   size_t attribIndex,
                                                   WGPUBufferUsage usage,
                                                   BufferType bufferType)
{
    ContextWgpu *contextWgpu = webgpu::GetImpl(context);
    const DawnProcTable *wgpu = webgpu::GetProcs(contextWgpu);
    if (!buffer.valid() || buffer.requestedSize() < size ||
        wgpu->bufferGetUsage(buffer.getBuffer().get()) != usage)
    {
        webgpu::DeviceHandle device = webgpu::GetDevice(context);
        ANGLE_TRY(buffer.initBuffer(wgpu, device, size, usage, webgpu::MapAtCreation::No));

        if (bufferType == BufferType::IndexBuffer)
        {
            contextWgpu->invalidateIndexBuffer();
        }
        else
        {
            ASSERT(bufferType == BufferType::ArrayBuffer);
            contextWgpu->invalidateVertexBuffer(attribIndex);
        }
    }

    if (bufferType == BufferType::IndexBuffer && mCurrentIndexBuffer != &buffer)
    {
        mCurrentIndexBuffer = &buffer;
        contextWgpu->invalidateIndexBuffer();
    }
    return angle::Result::Continue;
}

IndexDataNeedsStreaming VertexArrayWgpu::determineIndexDataNeedsStreaming(
    gl::DrawElementsType sourceDrawElementsTypeOrInvalid,
    gl::PrimitiveMode mode)
{
    if (mode == gl::PrimitiveMode::LineLoop)
    {
        return IndexDataNeedsStreaming::LineLoopStreaming;
    }
    else if (mode == gl::PrimitiveMode::TriangleFan)
    {
        return IndexDataNeedsStreaming::TriangleFanStreaming;
    }
    else if (sourceDrawElementsTypeOrInvalid != gl::DrawElementsType::InvalidEnum &&
             (!getElementArrayBuffer() ||
              sourceDrawElementsTypeOrInvalid == gl::DrawElementsType::UnsignedByte))
    {
        // Index data needs to be uploaded to the GPU, or converted, as WebGPU has no 8-bit indices
        return IndexDataNeedsStreaming::NonEmulatedStreaming;
    }
    return IndexDataNeedsStreaming::None;
}

uint64_t VertexArrayWgpu::calculateAdjustedIndexCount(
    gl::PrimitiveMode mode,
    bool primitiveRestartEnabled,
    gl::DrawElementsType sourceDrawElementsTypeOrInvalid,
    GLsizei count,
    const uint8_t *srcIndexData)
{
    if (mode == gl::PrimitiveMode::LineLoop)
    {
        if (primitiveRestartEnabled)
        {
            return GetLineLoopWithRestartIndexCount(sourceDrawElementsTypeOrInvalid, count,
                                                    srcIndexData);
        }
        return static_cast<uint64_t>(count) + 1;
    }
    else if (mode == gl::PrimitiveMode::TriangleFan)
    {
        // TODO(crbug.com/401499251): implement helper to calculate the primitive restart count for
        // triangle fans emulation.
        if (primitiveRestartEnabled)
        {
            return GetTriangleFanWithRestartIndexCount(sourceDrawElementsTypeOrInvalid, count,
                                                       srcIndexData);
        }
        ASSERT(count >= 3);
        return 3 * (static_cast<uint64_t>(count) - 2);
    }
    return static_cast<uint64_t>(count);
}

angle::Result VertexArrayWgpu::calculateStagingBufferSize(
    ContextWgpu *contextWgpu,
    bool indicesNeedStaging,
    IndexDataNeedsStreaming indexDataNeedsStreaming,
    gl::DrawElementsType destDrawElementsTypeOrInvalid,
    size_t adjustedCountForStreamedIndices,
    gl::AttributesMask clientAttributesToSync,
    GLsizei instanceCount,
    std::optional<gl::IndexRange> indexRange,
    size_t *stagingBufferSizeOut)
{
    if (indexDataNeedsStreaming != IndexDataNeedsStreaming::None)
    {
        size_t destIndexUnitSize =
            static_cast<size_t>(gl::GetDrawElementsTypeSize(destDrawElementsTypeOrInvalid));
        size_t destIndexDataSize = destIndexUnitSize * adjustedCountForStreamedIndices;
        if (indicesNeedStaging)
        {
            *stagingBufferSizeOut +=
                rx::roundUpPow2(destIndexDataSize, webgpu::kBufferCopyToBufferAlignment);
        }
    }

    const std::vector<gl::VertexAttribute> &attribs = mState.getVertexAttributes();
    const std::vector<gl::VertexBinding> &bindings  = mState.getVertexBindings();

    if (clientAttributesToSync.any())
    {
        for (size_t attribIndex : clientAttributesToSync)
        {
            const gl::VertexAttribute &attrib = attribs[attribIndex];
            const gl::VertexBinding &binding  = bindings[attrib.bindingIndex];

            size_t elementCount = gl::ComputeVertexBindingElementCount(
                binding.getDivisor(), indexRange->vertexCount(), std::max(instanceCount, 1), 0);

            const webgpu::Format &vertexFormat =
                contextWgpu->getFormat(attrib.format->glInternalFormat);
            size_t destStride = GetStreamedVertexStride(vertexFormat);
            ASSERT(destStride > 0);

            size_t attribSize = destStride * elementCount;
            *stagingBufferSizeOut +=
                rx::roundUpPow2(attribSize, webgpu::kBufferCopyToBufferAlignment);
        }
    }

    ANGLE_CHECK_GL_ALLOC(contextWgpu, *stagingBufferSizeOut <=
                                          contextWgpu->getDisplay()->getLimitsWgpu().maxBufferSize);
    return angle::Result::Continue;
}

gl::DrawElementsType VertexArrayWgpu::CalculateDrawElementsType(
    gl::PrimitiveMode mode,
    gl::DrawElementsType sourceDrawElementsTypeOrInvalid,
    GLint first,
    GLsizei count)
{
    if (sourceDrawElementsTypeOrInvalid == gl::DrawElementsType::UnsignedByte)
    {
        return gl::DrawElementsType::UnsignedShort;
    }
    if (sourceDrawElementsTypeOrInvalid == gl::DrawElementsType::InvalidEnum &&
        (mode == gl::PrimitiveMode::LineLoop || mode == gl::PrimitiveMode::TriangleFan))
    {
        if (static_cast<int64_t>(first) + count >= std::numeric_limits<unsigned short>::max())
        {
            return gl::DrawElementsType::UnsignedInt;
        }
        return gl::DrawElementsType::UnsignedShort;
    }
    return sourceDrawElementsTypeOrInvalid;
}

angle::Result VertexArrayWgpu::streamIndicesLineLoop(
    ContextWgpu *contextWgpu,
    gl::DrawElementsType sourceDrawElementsTypeOrInvalid,
    gl::DrawElementsType destDrawElementsTypeOrInvalid,
    GLsizei count,
    GLsizei adjustedCount,
    const void *indices,
    bool primitiveRestartEnabled,
    angle::Span<uint8_t> stagingData,
    size_t destIndexBufferSize,
    std::optional<gl::IndexRange> indexRange,
    const uint8_t *srcIndexData,
    const webgpu::BufferSlice &stagingBuffer,
    std::vector<BufferCopy> *stagingUploadsOut,
    size_t *currentStagingDataPositionOut)
{
    size_t destIndexUnitSize =
        static_cast<size_t>(gl::GetDrawElementsTypeSize(destDrawElementsTypeOrInvalid));
    gl::Buffer *elementArrayBuffer = getElementArrayBuffer();
    // TODO(anglebug.com/401226623): Don't use the staging buffer when the adjustedCount for
    // primitive restarts is count + 1.
    if (primitiveRestartEnabled)
    {
        rx::StreamEmulatedLineLoopIndices(
            sourceDrawElementsTypeOrInvalid, count, srcIndexData,
            stagingData.subspan(*currentStagingDataPositionOut, destIndexBufferSize).data(),
            /* shouldConvertUint8= */ true);
        stagingUploadsOut->push_back(
            {stagingBuffer.subslice(*currentStagingDataPositionOut, destIndexBufferSize),
             mStreamingIndexBuffer.slice().subslice(0, destIndexBufferSize)});
        mStreamingIndexBuffer.markUsedByUnsubmittedCommands(contextWgpu);
        *currentStagingDataPositionOut += destIndexBufferSize;
    }
    else if (CanCopyLineLoopIndicesFromElementArrayBuffer(
                 sourceDrawElementsTypeOrInvalid, destDrawElementsTypeOrInvalid,
                 primitiveRestartEnabled, elementArrayBuffer, indices, count))
    {
        // Use the element array buffer as the source for the new streaming index buffer. This
        // condition is only hit when an indexed draw call has an element array buffer and is
        // trying to draw line loops.

        // When using an element array buffer, 'indices' is an offset to the first element.
        size_t sourceOffset                = reinterpret_cast<size_t>(indices);
        BufferWgpu *elementArrayBufferWgpu = GetImplAs<BufferWgpu>(elementArrayBuffer);
        // A buffer can stay mapped after its data was written. A command buffer that uses a
        // buffer that is still mapped fails to submit, which loses all the work recorded in it.
        if (elementArrayBufferWgpu->getBuffer().getMappedState())
        {
            ANGLE_TRY(elementArrayBufferWgpu->getBuffer().unmap());
        }
        webgpu::BufferSlice sourceBuffer = elementArrayBufferWgpu->getBuffer().slice();
        webgpu::BufferSlice destBuffer   = mStreamingIndexBuffer.slice();

        size_t copySize = destIndexUnitSize * count;
        ASSERT(copySize % webgpu::kBufferCopyToBufferAlignment == 0);
        // The frontend does not pass draws whose indices do not fit in the element array buffer,
        // so the source ranges below are in the buffer and need no clamping. The copy of the
        // first index is not larger than copySize, which is a nonzero multiple of the alignment.
        stagingUploadsOut->push_back(
            {sourceBuffer.subslice(sourceOffset, copySize), destBuffer.subslice(0, copySize)});

        // Emulate line loops with an additional copy of the first index at the end of the
        // buffer
        size_t lastOffset = copySize;
        size_t lastCopySize =
            rx::roundUpPow2(destIndexUnitSize, webgpu::kBufferCopyToBufferAlignment);
        stagingUploadsOut->push_back({sourceBuffer.subslice(sourceOffset, lastCopySize),
                                      destBuffer.subslice(lastOffset, lastCopySize)});
        elementArrayBufferWgpu->getBuffer().markUsedByUnsubmittedCommands(contextWgpu);
        mStreamingIndexBuffer.markUsedByUnsubmittedCommands(contextWgpu);
    }
    // Handle emulating line loop for draw arrays calls.
    else if (sourceDrawElementsTypeOrInvalid == gl::DrawElementsType::InvalidEnum)
    {
        ASSERT(destDrawElementsTypeOrInvalid != gl::DrawElementsType::InvalidEnum);
        uint32_t clampedVertexCount = gl::clampCast<uint32_t>(indexRange->vertexCount());
        uint32_t startVertex        = static_cast<uint32_t>(indexRange->start());
        angle::Span<uint8_t> indexData =
            stagingData.subspan(*currentStagingDataPositionOut, destIndexBufferSize);
        for (uint32_t i = 0; i < clampedVertexCount; i++)
        {
            WriteStreamedIndex(indexData, destIndexUnitSize, i, startVertex + i);
        }
        WriteStreamedIndex(indexData, destIndexUnitSize, count, startVertex);

        size_t copySize = destIndexBufferSize;
        stagingUploadsOut->push_back(
            {stagingBuffer.subslice(*currentStagingDataPositionOut, copySize),
             mStreamingIndexBuffer.slice().subslice(0, copySize)});
        mStreamingIndexBuffer.markUsedByUnsubmittedCommands(contextWgpu);
        *currentStagingDataPositionOut += copySize;
    }
    else
    {
        ANGLE_TRY(streamIndicesDefault(
            contextWgpu, sourceDrawElementsTypeOrInvalid, destDrawElementsTypeOrInvalid,
            gl::PrimitiveMode::LineLoop, count, indices, primitiveRestartEnabled, stagingData,
            destIndexBufferSize, stagingBuffer, stagingUploadsOut, currentStagingDataPositionOut));
    }
    return angle::Result::Continue;
}

angle::Result VertexArrayWgpu::streamIndicesTriangleFan(
    ContextWgpu *contextWgpu,
    gl::DrawElementsType sourceDrawElementsTypeOrInvalid,
    gl::DrawElementsType destDrawElementsTypeOrInvalid,
    GLsizei count,
    uint32_t adjustedCount,
    bool primitiveRestartEnabled,
    angle::Span<uint8_t> stagingData,
    size_t destIndexBufferSize,
    std::optional<gl::IndexRange> indexRange,
    const uint8_t *srcIndexData,
    const webgpu::BufferSlice &stagingBuffer,
    std::vector<BufferCopy> *stagingUploadsOut,
    size_t *currentStagingDataPositionOut)
{
    size_t destIndexUnitSize =
        static_cast<size_t>(gl::GetDrawElementsTypeSize(destDrawElementsTypeOrInvalid));
    angle::Span<uint8_t> indexData =
        stagingData.subspan(*currentStagingDataPositionOut, destIndexBufferSize);

    if (sourceDrawElementsTypeOrInvalid == gl::DrawElementsType::InvalidEnum)
    {
        ASSERT(destDrawElementsTypeOrInvalid != gl::DrawElementsType::InvalidEnum);
        ASSERT(indexRange.has_value());
        ASSERT(adjustedCount % 3 == 0);
        const uint32_t triangleCount = adjustedCount / 3;
        const uint32_t startVertex   = static_cast<uint32_t>(indexRange->start());
        for (uint32_t tri = 0; tri < triangleCount; tri++)
        {
            const size_t base = static_cast<size_t>(tri) * 3;
            WriteStreamedIndex(indexData, destIndexUnitSize, base, startVertex);
            WriteStreamedIndex(indexData, destIndexUnitSize, base + 1, startVertex + tri + 1);
            WriteStreamedIndex(indexData, destIndexUnitSize, base + 2, startVertex + tri + 2);
        }
    }
    else
    {
        StreamEmulatedTriangleFanIndices(sourceDrawElementsTypeOrInvalid,
                                         destDrawElementsTypeOrInvalid, count, srcIndexData,
                                         primitiveRestartEnabled, indexData);
    }

    size_t copySize = destIndexBufferSize;
    stagingUploadsOut->push_back({stagingBuffer.subslice(*currentStagingDataPositionOut, copySize),
                                  mStreamingIndexBuffer.slice().subslice(0, copySize)});
    mStreamingIndexBuffer.markUsedByUnsubmittedCommands(contextWgpu);
    *currentStagingDataPositionOut += copySize;
    return angle::Result::Continue;
}

angle::Result VertexArrayWgpu::streamIndicesDefault(
    ContextWgpu *contextWgpu,
    gl::DrawElementsType sourceDrawElementsTypeOrInvalid,
    gl::DrawElementsType destDrawElementsTypeOrInvalid,
    gl::PrimitiveMode mode,
    GLsizei count,
    const void *indices,
    bool primitiveRestartEnabled,
    angle::Span<uint8_t> stagingData,
    size_t destIndexBufferSize,
    const webgpu::BufferSlice &stagingBuffer,
    std::vector<BufferCopy> *stagingUploadsOut,
    size_t *currentStagingDataPositionOut)
{
    size_t destIndexUnitSize =
        static_cast<size_t>(gl::GetDrawElementsTypeSize(destDrawElementsTypeOrInvalid));

    webgpu::BufferReadback readbackBuffer;
    const uint8_t *srcIndexData = static_cast<const uint8_t *>(indices);
    if (getElementArrayBuffer())
    {
        webgpu::BufferHelper &srcBuffer = webgpu::GetImpl(getElementArrayBuffer())->getBuffer();

        const GLuint srcIndexTypeSize =
            gl::GetDrawElementsTypeSize(sourceDrawElementsTypeOrInvalid);
        const size_t srcIndexOffset = reinterpret_cast<uintptr_t>(indices);

        ANGLE_TRY(srcBuffer.readDataImmediate(contextWgpu, srcIndexOffset, count * srcIndexTypeSize,
                                              webgpu::RenderPassClosureReason::IndexRangeReadback,
                                              &readbackBuffer));
        srcIndexData = readbackBuffer.data.data();
    }

    CopyIndexFunction indexCopyFunction = GetCopyIndexFunction(
        sourceDrawElementsTypeOrInvalid, destDrawElementsTypeOrInvalid, primitiveRestartEnabled);
    ASSERT(!stagingData.empty());
    angle::Span<uint8_t> indexData =
        stagingData.subspan(*currentStagingDataPositionOut, destIndexBufferSize);
    indexCopyFunction(srcIndexData, count, indexData.first(destIndexUnitSize * count).data());

    if (mode == gl::PrimitiveMode::LineLoop)
    {
        // Close the loop with the first index.
        indexCopyFunction(srcIndexData, 1,
                          indexData.subspan(destIndexUnitSize * count, destIndexUnitSize).data());
    }

    size_t copySize = destIndexBufferSize;
    stagingUploadsOut->push_back({stagingBuffer.subslice(*currentStagingDataPositionOut, copySize),
                                  mStreamingIndexBuffer.slice().subslice(0, copySize)});
    mStreamingIndexBuffer.markUsedByUnsubmittedCommands(contextWgpu);
    *currentStagingDataPositionOut += copySize;
    return angle::Result::Continue;
}

}  // namespace rx
