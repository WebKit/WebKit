//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// BufferWgpu.cpp:
//    Implements the class methods for BufferWgpu.
//

#include "libANGLE/renderer/wgpu/BufferWgpu.h"
#include "common/unsafe_buffers.h"

#include <algorithm>

#include "common/debug.h"
#include "common/mathutil.h"
#include "common/utilities.h"
#include "libANGLE/Context.h"
#include "libANGLE/angletypes.h"
#include "libANGLE/renderer/wgpu/ContextWgpu.h"
#include "libANGLE/renderer/wgpu/wgpu_utils.h"

namespace rx
{
namespace
{
// Based on a buffer binding target, compute the default wgpu usage flags. More can be added if the
// buffer is used in new ways.
WGPUBufferUsage GetDefaultWGPUBufferUsageForBinding(gl::BufferBinding binding)
{
    switch (binding)
    {
        // A buffer can be bound to any of these targets after its data is specified on one of
        // them (the OpenGL ES 3.0 specification, section 2.10).
        case gl::BufferBinding::Array:
        case gl::BufferBinding::ElementArray:
        case gl::BufferBinding::Uniform:
            return WGPUBufferUsage_Vertex | WGPUBufferUsage_Index | WGPUBufferUsage_Uniform |
                   WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst;

        case gl::BufferBinding::PixelPack:
            return WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;

        case gl::BufferBinding::PixelUnpack:
            return WGPUBufferUsage_MapWrite | WGPUBufferUsage_CopySrc;

        case gl::BufferBinding::CopyRead:
        case gl::BufferBinding::CopyWrite:
        case gl::BufferBinding::ShaderStorage:
        case gl::BufferBinding::Texture:
        case gl::BufferBinding::TransformFeedback:
        case gl::BufferBinding::DispatchIndirect:
        case gl::BufferBinding::DrawIndirect:
        case gl::BufferBinding::AtomicCounter:
            UNIMPLEMENTED();
            return WGPUBufferUsage_None;

        default:
            UNREACHABLE();
            return WGPUBufferUsage_None;
    }
}

// A buffer that commands that are not submitted yet use is updated with a copy recorded after them,
// which ends the render pass. A buffer of at most this size, or a write of at least half of the
// buffer, replaces the buffer with a new one made from the copy of its contents instead. The
// commands keep using the previous buffer.
constexpr size_t kMaxBufferSizeToReplaceOnWrite = 64 * 1024;

}  // namespace

BufferWgpu::BufferWgpu(const gl::BufferState &state) : BufferImpl(state) {}

BufferWgpu::~BufferWgpu() {}

angle::Result BufferWgpu::setData(const gl::Context *context,
                                  gl::BufferBinding target,
                                  const void *data,
                                  size_t size,
                                  gl::BufferUsage usage,
                                  BufferFeedback *feedback,
                                  gl::ZeroFillRequired zeroFillRequired)
{
    ContextWgpu *contextWgpu    = webgpu::GetImpl(context);
    const DawnProcTable *wgpu   = webgpu::GetProcs(contextWgpu);
    webgpu::DeviceHandle device = webgpu::GetDevice(context);

    const bool zeroFill = zeroFillRequired == gl::ZeroFillRequired::Yes;
    const bool hasData  = data || zeroFill;
    // SAFETY: glBufferData passes size bytes at data.
    angle::Span<const uint8_t> source = data ? ANGLE_UNSAFE_BUFFERS(angle::Span<const uint8_t>(
                                                   static_cast<const uint8_t *>(data), size))
                                             : angle::Span<const uint8_t>();

    bool newBuffer = false;
    if (!mBuffer.valid() || mBuffer.requestedSize() != size ||
        (hasData && !mBuffer.canMapForWrite()))
    {
        // WebGPU fails the creation of a buffer larger than the maxBufferSize limit of the device,
        // so the GL can't create a data store of that size.
        ANGLE_CHECK(contextWgpu,
                    rx::roundUpPow2(size, webgpu::kBufferSizeAlignment) <=
                        contextWgpu->getDisplay()->getLimitsWgpu().maxBufferSize,
                    "The buffer is larger than the maxBufferSize of the WebGPU device.",
                    GL_OUT_OF_MEMORY);

        newBuffer           = true;
        bool replacesBuffer = mBuffer.valid();

        ANGLE_TRY(mBuffer.initBuffer(wgpu, device, size,
                                     GetDefaultWGPUBufferUsageForBinding(target),
                                     webgpu::MapAtCreation::Yes));

        if (replacesBuffer)
        {
            feedback->internalMemoryAllocationChanged = true;
        }
    }

    mShadowData.destroy();
    if (data)
    {
        mContentsAreZero = false;
    }
    else if (newBuffer || zeroFill)
    {
        mContentsAreZero = true;
    }

    if (!data && newBuffer)
    {
        return angle::Result::Continue;
    }

    if (!hasData || size == 0)
    {
        return angle::Result::Continue;
    }

    ASSERT(mBuffer.canMapForWrite());

    if (!mBuffer.getMappedState().has_value())
    {
        ANGLE_TRY(mBuffer.mapImmediate(contextWgpu, WGPUMapMode_Write, 0, size));
    }

    angle::Span<uint8_t> mappedData = mBuffer.getMapWritePointer(0, size);
    if (data)
    {
        mappedData.copy_from(source);
    }
    else
    {
        std::ranges::fill(mappedData, 0);
    }

    return angle::Result::Continue;
}

angle::Result BufferWgpu::setSubData(const gl::Context *context,
                                     gl::BufferBinding target,
                                     const void *data,
                                     size_t size,
                                     size_t offset,
                                     BufferFeedback *feedback)
{
    ContextWgpu *contextWgpu = webgpu::GetImpl(context);

    // SAFETY: glBufferSubData passes size bytes at data.
    angle::Span<const uint8_t> source =
        ANGLE_UNSAFE_BUFFERS(angle::Span<const uint8_t>(static_cast<const uint8_t *>(data), size));

    ASSERT(mBuffer.valid());
    const bool aligned = offset % webgpu::kBufferCopyToBufferAlignment == 0 &&
                         size % webgpu::kBufferCopyToBufferAlignment == 0;
    if (!aligned && !mBuffer.canMapForWrite() && mShadowData.empty())
    {
        ANGLE_TRY(initShadowData(contextWgpu));
    }
    mContentsAreZero = false;
    if (!mShadowData.empty())
    {
        mShadowData.subspan(offset, size).copy_from(source);
    }

    if (mBuffer.canMapForWrite())
    {
        if (!mBuffer.getMappedState().has_value())
        {
            ANGLE_TRY(mBuffer.mapImmediate(contextWgpu, WGPUMapMode_Write, offset, size));
        }

        mBuffer.getMapWritePointer(offset, size).copy_from(source);
        return angle::Result::Continue;
    }

    const bool usedByUnsubmittedCommands = mBuffer.isUsedByUnsubmittedCommands(contextWgpu);
    if (usedByUnsubmittedCommands && !mShadowData.empty() &&
        (mShadowData.size() <= kMaxBufferSizeToReplaceOnWrite || size >= mShadowData.size() / 2))
    {
        return replaceWithShadowData(contextWgpu, feedback);
    }

    // Widen a write that is not aligned to the aligned range around it, which fits in the buffer as
    // its size is rounded up to kBufferSizeAlignment.
    size_t writeOffset                   = offset;
    angle::Span<const uint8_t> writeData = source;
    if (!aligned && !mShadowData.empty())
    {
        writeOffset     = rx::roundDownPow2(offset, webgpu::kBufferCopyToBufferAlignment);
        size_t writeEnd = rx::roundUpPow2(offset + size, webgpu::kBufferCopyToBufferAlignment);
        writeData       = mShadowData.subspan(writeOffset, writeEnd - writeOffset);
    }

    if (usedByUnsubmittedCommands && writeOffset % webgpu::kBufferCopyToBufferAlignment == 0 &&
        writeData.size() % webgpu::kBufferCopyToBufferAlignment == 0)
    {
        // A queue write would happen before the commands that are not submitted yet, and these
        // commands use the buffer. Record the write after them.
        ANGLE_TRY(mBuffer.recordWriteData(contextWgpu, writeOffset, writeData));
    }
    else
    {
        // No unsubmitted command uses the buffer, so a queue write is in order.
        // TODO: WebGPU drops writes with an offset or a size that is not a multiple of 4. These
        // still take this path for buffers that cannot be copied from, which have no copy of their
        // contents.
        const DawnProcTable *wgpu = webgpu::GetProcs(context);
        webgpu::QueueHandle queue = contextWgpu->getQueue();
        webgpu::GetPerfCounters().bufferWrites++;
        wgpu->queueWriteBuffer(queue.get(), mBuffer.getBuffer().get(), writeOffset,
                               writeData.data(), writeData.size());
    }

    return angle::Result::Continue;
}

angle::Result BufferWgpu::initShadowData(ContextWgpu *contextWgpu)
{
    size_t size = static_cast<size_t>(mBuffer.actualSize());
    if (mContentsAreZero)
    {
        ANGLE_TRY(contextWgpu->resizeMemoryBuffer(&mShadowData, size));
        mShadowData.fill(0);
        return angle::Result::Continue;
    }

    const DawnProcTable *wgpu = webgpu::GetProcs(contextWgpu);
    if (!(wgpu->bufferGetUsage(mBuffer.getBuffer().get()) & WGPUBufferUsage_CopySrc))
    {
        return angle::Result::Continue;
    }

    webgpu::BufferReadback readback;
    ANGLE_TRY(mBuffer.readDataImmediate(contextWgpu, 0, size,
                                        webgpu::RenderPassClosureReason::BufferUpdate, &readback));
    // SAFETY: readDataImmediate() reads size bytes to readback.data.
    angle::Span<const uint8_t> contents =
        ANGLE_UNSAFE_BUFFERS(angle::Span<const uint8_t>(readback.data, size));
    // The contents replace all of the copy, so it is not filled.
    ANGLE_TRY(contextWgpu->resizeMemoryBuffer(&mShadowData, size));
    mShadowData.span().copy_from(contents);

    return angle::Result::Continue;
}

angle::Result BufferWgpu::replaceWithShadowData(ContextWgpu *contextWgpu, BufferFeedback *feedback)
{
    const DawnProcTable *wgpu = webgpu::GetProcs(contextWgpu);
    WGPUBufferUsage usage     = wgpu->bufferGetUsage(mBuffer.getBuffer().get());
    ANGLE_TRY(mBuffer.initBuffer(wgpu, contextWgpu->getDevice(),
                                 static_cast<size_t>(mBuffer.requestedSize()), usage,
                                 webgpu::MapAtCreation::Yes));
    mBuffer.getMapWritePointer(0, mShadowData.size()).copy_from(mShadowData.span());

    // The vertex arrays bind the new WGPUBuffer.
    feedback->internalMemoryAllocationChanged = true;
    return angle::Result::Continue;
}

angle::Result BufferWgpu::copySubData(const gl::Context *context,
                                      BufferImpl *source,
                                      GLintptr sourceOffset,
                                      GLintptr destOffset,
                                      GLsizeiptr size,
                                      BufferFeedback *feedback)
{
    return angle::Result::Continue;
}

angle::Result BufferWgpu::map(const gl::Context *context,
                              GLenum access,
                              void **mapPtr,
                              BufferFeedback *feedback)
{
    return angle::Result::Continue;
}

angle::Result BufferWgpu::mapRange(const gl::Context *context,
                                   size_t offset,
                                   size_t length,
                                   GLbitfield access,
                                   void **mapPtr,
                                   BufferFeedback *feedback)
{
    return angle::Result::Continue;
}

angle::Result BufferWgpu::unmap(const gl::Context *context,
                                GLboolean *result,
                                BufferFeedback *feedback)
{
    *result = GL_TRUE;
    return angle::Result::Continue;
}

angle::Result BufferWgpu::getIndexRange(const gl::Context *context,
                                        gl::DrawElementsType type,
                                        size_t offset,
                                        size_t count,
                                        bool primitiveRestartEnabled,
                                        gl::IndexRange *outRange)
{
    ContextWgpu *contextWgpu = webgpu::GetImpl(context);

    const GLuint typeBytes = gl::GetDrawElementsTypeSize(type);

    webgpu::BufferReadback readback;
    ANGLE_TRY(mBuffer.readDataImmediate(contextWgpu, offset, count * typeBytes,
                                        webgpu::RenderPassClosureReason::IndexRangeReadback,
                                        &readback));
    *outRange = gl::ComputeIndexRange(type, readback.data, count, primitiveRestartEnabled);

    return angle::Result::Continue;
}

}  // namespace rx
