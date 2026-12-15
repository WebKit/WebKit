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
            // The data of a buffer specified on a copy target is usually read or written by the
            // copies, and the buffer can be bound to the vertex, index and uniform targets after.
            return WGPUBufferUsage_Vertex | WGPUBufferUsage_Index | WGPUBufferUsage_Uniform |
                   WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst;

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

    // A buffer that the commands that are not submitted yet use, such as a copy from a pixel unpack
    // buffer or the copy of an upload from it, is mapped only after them. Replace it instead of
    // waiting.
    const bool usedByUnsubmittedCommands = mBuffer.valid() &&
                                           !mBuffer.getMappedState().has_value() &&
                                           mBuffer.isUsedByUnsubmittedCommands(contextWgpu);
    bool newBuffer = false;
    if (!mBuffer.valid() || mBuffer.requestedSize() != size ||
        (hasData && (!mBuffer.canMapForWrite() || usedByUnsubmittedCommands)))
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
    // SAFETY: glBufferSubData passes size bytes at data.
    angle::Span<const uint8_t> source =
        ANGLE_UNSAFE_BUFFERS(angle::Span<const uint8_t>(static_cast<const uint8_t *>(data), size));
    return writeData(webgpu::GetImpl(context), offset, source, feedback);
}

angle::Result BufferWgpu::writeData(ContextWgpu *contextWgpu,
                                    size_t offset,
                                    angle::Span<const uint8_t> source,
                                    BufferFeedback *feedback)
{
    const size_t size = source.size();
    ASSERT(mBuffer.valid());
    const bool aligned = offset % webgpu::kBufferCopyToBufferAlignment == 0 &&
                         size % webgpu::kBufferCopyToBufferAlignment == 0;
    bool fullShadow = hasFullShadow();
    if (!aligned && !mBuffer.canMapForWrite() && !fullShadow)
    {
        ANGLE_TRY(initShadowData(contextWgpu));
        fullShadow = hasFullShadow();
    }
    mContentsAreZero = false;
    if (fullShadow)
    {
        // unmap() writes the mapping, which is this range of the copy, from the copy itself. The
        // copy of a range onto itself is undefined.
        angle::Span<uint8_t> shadowRange = mShadowData.subspan(offset, size);
        if (shadowRange.data() != source.data())
        {
            shadowRange.copy_from(source);
        }
    }

    if (mBuffer.canMapForWrite())
    {
        if (!mBuffer.getMappedState().has_value())
        {
            // The buffer can't be mapped before the commands that are not submitted yet and use it,
            // such as a copy from a pixel unpack buffer or the copy of an upload from it: the write
            // would come before them, and their submission would fail as the buffer is mapped.
            // Submit them, so that the mapping waits for them.
            if (mBuffer.isUsedByUnsubmittedCommands(contextWgpu))
            {
                ANGLE_TRY(contextWgpu->flush(webgpu::RenderPassClosureReason::BufferUpdate));
            }
            // Map the whole buffer, which the writes after this one write to too.
            ANGLE_TRY(mBuffer.mapImmediate(contextWgpu, WGPUMapMode_Write, 0,
                                           static_cast<size_t>(mBuffer.requestedSize())));
        }

        mBuffer.getMapWritePointer(offset, size).copy_from(source);
        return angle::Result::Continue;
    }

    const bool usedByUnsubmittedCommands = mBuffer.isUsedByUnsubmittedCommands(contextWgpu);
    if (usedByUnsubmittedCommands && fullShadow &&
        (mShadowData.size() <= kMaxBufferSizeToReplaceOnWrite || size >= mShadowData.size() / 2))
    {
        return replaceWithShadowData(contextWgpu, feedback);
    }

    // Widen a write that is not aligned to the aligned range around it, which fits in the buffer as
    // its size is rounded up to kBufferSizeAlignment.
    size_t writeOffset                   = offset;
    angle::Span<const uint8_t> writeData = source;
    if (!aligned && fullShadow)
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
        // No unsubmitted command uses the buffer, so a queue write is in order. WebGPU drops writes
        // with an offset or a size that is not a multiple of 4, so the write is widened to the
        // aligned range around it, from the copy of the contents that every buffer that can't be
        // mapped for writing gets, as it can be copied from or mapped for reading.
        const DawnProcTable *wgpu = webgpu::GetProcs(contextWgpu);
        webgpu::QueueHandle queue = contextWgpu->getQueue();
        webgpu::GetPerfCounters().bufferWrites++;
        wgpu->queueWriteBuffer(queue.get(), mBuffer.getBuffer().get(), writeOffset,
                               writeData.data(), writeData.size());
    }

    return angle::Result::Continue;
}

bool BufferWgpu::hasFullShadow() const
{
    return mShadowOffset == 0 && !mShadowData.empty() && mShadowData.size() == mBuffer.actualSize();
}

angle::Result BufferWgpu::initShadowData(ContextWgpu *contextWgpu)
{
    // A partial copy exists only while the buffer is mapped, and no write reaches here then.
    ASSERT(mShadowData.empty());
    size_t size = static_cast<size_t>(mBuffer.actualSize());
    if (mContentsAreZero)
    {
        ANGLE_TRY(contextWgpu->resizeMemoryBuffer(&mShadowData, size));
        mShadowData.fill(0);
        return angle::Result::Continue;
    }

    if (!mBuffer.canCopyFrom())
    {
        if (!mBuffer.canMapForRead())
        {
            return angle::Result::Continue;
        }
        // The pixel pack buffers, which can't be copied from, are read with a mapping after the
        // commands that write them are submitted, as in readData().
        ANGLE_TRY(mBuffer.unmap());
        if (mBuffer.isUsedByUnsubmittedCommands(contextWgpu))
        {
            ANGLE_TRY(contextWgpu->flush(webgpu::RenderPassClosureReason::BufferReadback));
        }
        ANGLE_TRY(mBuffer.mapImmediate(contextWgpu, WGPUMapMode_Read, 0, size));
        ANGLE_TRY(contextWgpu->resizeMemoryBuffer(&mShadowData, size));
        mShadowData.span().copy_from(mBuffer.getMapReadPointer(0, size));
        return mBuffer.unmap();
    }

    webgpu::BufferReadback readback;
    ANGLE_TRY(mBuffer.readDataImmediate(contextWgpu, 0, size,
                                        webgpu::RenderPassClosureReason::BufferUpdate, &readback));
    // The contents replace all of the copy, so it is not filled.
    ANGLE_TRY(contextWgpu->resizeMemoryBuffer(&mShadowData, size));
    mShadowData.span().copy_from(readback.data);

    return angle::Result::Continue;
}

angle::Result BufferWgpu::replaceWithShadowData(ContextWgpu *contextWgpu, BufferFeedback *feedback)
{
    const DawnProcTable *wgpu = webgpu::GetProcs(contextWgpu);
    WGPUBufferUsage usage     = wgpu->bufferGetUsage(mBuffer.getBuffer().get());
    ASSERT(hasFullShadow());
    ANGLE_TRY(mBuffer.initBuffer(wgpu, contextWgpu->getDevice(),
                                 static_cast<size_t>(mBuffer.requestedSize()), usage,
                                 webgpu::MapAtCreation::Yes));
    mBuffer.getMapWritePointer(0, mShadowData.size()).copy_from(mShadowData.span());

    // The vertex arrays bind the new WGPUBuffer.
    feedback->internalMemoryAllocationChanged = true;
    return angle::Result::Continue;
}

angle::Result BufferWgpu::readData(ContextWgpu *contextWgpu,
                                   size_t offset,
                                   angle::Span<uint8_t> dest)
{
    const size_t size = dest.size();
    ASSERT(offset + size <= mBuffer.requestedSize());
    if (size == 0)
    {
        return angle::Result::Continue;
    }
    if (mContentsAreZero)
    {
        std::ranges::fill(dest, 0);
        return angle::Result::Continue;
    }
    if (hasFullShadow())
    {
        dest.copy_from(mShadowData.subspan(offset, size));
        return angle::Result::Continue;
    }

    // A buffer that is mapped for writing, as after glBufferData, has the contents of the mapped
    // range in the mapping, which no command can use while it is mapped.
    const std::optional<webgpu::BufferMapState> &mappedState = mBuffer.getMappedState();
    if (mappedState.has_value() && (mappedState->mode & WGPUMapMode_Write) &&
        mappedState->offset <= offset && offset + size <= mappedState->offset + mappedState->size)
    {
        dest.copy_from(mBuffer.getMapWritePointer(offset, size));
        return angle::Result::Continue;
    }

    const DawnProcTable *wgpu = webgpu::GetProcs(contextWgpu);
    if (!(wgpu->bufferGetUsage(mBuffer.getBuffer().get()) & WGPUBufferUsage_CopySrc))
    {
        // Only the pixel pack buffers have no CopySrc usage. They have MapRead usage instead, and
        // are read after the commands that write them are submitted.
        ASSERT(mBuffer.canMapForRead());
        ANGLE_TRY(mBuffer.unmap());
        ANGLE_TRY(contextWgpu->flush(webgpu::RenderPassClosureReason::BufferReadback));
        ANGLE_TRY(mBuffer.mapImmediate(contextWgpu, WGPUMapMode_Read, offset, size));
        dest.copy_from(mBuffer.getMapReadPointer(offset, size));
        return mBuffer.unmap();
    }

    // Copies the range to a staging buffer after the commands recorded so far, and waits for them.
    webgpu::BufferReadback readback;
    ANGLE_TRY(mBuffer.readDataImmediate(
        contextWgpu, offset, size, webgpu::RenderPassClosureReason::BufferReadback, &readback));
    dest.copy_from(readback.data);
    return angle::Result::Continue;
}

bool BufferWgpu::canReadDataWithoutWaiting(size_t offset, size_t size) const
{
    if (mContentsAreZero || hasFullShadow())
    {
        return true;
    }
    const std::optional<webgpu::BufferMapState> &mappedState = mBuffer.getMappedState();
    return mappedState.has_value() && (mappedState->mode & WGPUMapMode_Write) &&
           mappedState->offset <= offset &&
           offset + size <= mappedState->offset + mappedState->size;
}

angle::Result BufferWgpu::recordCopyToBuffer(ContextWgpu *contextWgpu,
                                             const webgpu::CommandEncoderHandle &commandEncoder,
                                             size_t offset,
                                             size_t size,
                                             const webgpu::BufferSlice &dest)
{
    ASSERT(mBuffer.canCopyFrom());
    ASSERT(offset % webgpu::kBufferCopyToBufferAlignment == 0 &&
           size % webgpu::kBufferCopyToBufferAlignment == 0);
    // The data written to a mapping, as by glBufferData, is in the buffer once it is unmapped. A
    // copy can't use a mapped buffer.
    ANGLE_TRY(mBuffer.unmap());

    webgpu::CopyBufferToBuffer(webgpu::GetProcs(contextWgpu), commandEncoder,
                               mBuffer.slice().subslice(offset, size), dest);
    mBuffer.markUsedByUnsubmittedCommands(contextWgpu);
    return angle::Result::Continue;
}

angle::Result BufferWgpu::copySubData(const gl::Context *context,
                                      BufferImpl *source,
                                      GLintptr sourceOffset,
                                      GLintptr destOffset,
                                      GLsizeiptr size,
                                      BufferFeedback *feedback)
{
    // The OpenGL ES 3.0 specification, section 2.10.5: the copy replaces the size bytes at
    // destOffset with those at sourceOffset of the source, which can be this buffer when the
    // ranges don't overlap. The front end validates the ranges.
    ContextWgpu *contextWgpu  = webgpu::GetImpl(context);
    const DawnProcTable *wgpu = webgpu::GetProcs(contextWgpu);
    BufferWgpu *sourceWgpu    = GetAs<BufferWgpu>(source);
    const size_t copySize     = static_cast<size_t>(size);
    const size_t srcOffset    = static_cast<size_t>(sourceOffset);
    const size_t dstOffset    = static_cast<size_t>(destOffset);
    if (copySize == 0)
    {
        return angle::Result::Continue;
    }
    ASSERT(sourceWgpu->mBuffer.valid() && mBuffer.valid());

    webgpu::BufferHelper &srcBuffer = sourceWgpu->mBuffer;
    const bool aligned              = srcOffset % webgpu::kBufferCopyToBufferAlignment == 0 &&
                                      dstOffset % webgpu::kBufferCopyToBufferAlignment == 0 &&
                                      copySize % webgpu::kBufferCopyToBufferAlignment == 0;
    const bool canCopy =
        (wgpu->bufferGetUsage(srcBuffer.getBuffer().get()) & WGPUBufferUsage_CopySrc) &&
        (wgpu->bufferGetUsage(mBuffer.getBuffer().get()) & WGPUBufferUsage_CopyDst);

    // WebGPU copies buffers in multiples of 4 bytes only, and only from a buffer of the CopySrc
    // usage to one of the CopyDst usage. The pixel unpack buffers, which can be mapped for writing,
    // have no CopyDst usage, and the pixel pack buffers, which can be mapped for reading, have no
    // CopySrc usage. Copy the others on the CPU: read the source as glMapBufferRange does, and
    // write the destination as glBufferSubData does, which handle the bytes around the range and
    // the buffers that can be mapped.
    if (!aligned || !canCopy)
    {
        angle::MemoryBuffer data;
        ANGLE_TRY(contextWgpu->resizeMemoryBuffer(&data, copySize));
        ANGLE_TRY(sourceWgpu->readData(contextWgpu, srcOffset, data.span()));
        return writeData(contextWgpu, dstOffset, data.span(), feedback);
    }

    // The data written to a mapping, as by glBufferData, is in the buffer once it is unmapped. A
    // copy can't use a mapped buffer.
    ANGLE_TRY(srcBuffer.unmap());
    ANGLE_TRY(mBuffer.unmap());

    // The copy comes after the commands recorded so far, which read the earlier contents.
    webgpu::CommandEncoderHandle commandEncoder;
    ANGLE_TRY(contextWgpu->getCurrentCommandEncoder(webgpu::RenderPassClosureReason::BufferCopy,
                                                    &commandEncoder));
    const webgpu::BufferSlice srcSlice = srcBuffer.slice().subslice(srcOffset, copySize);
    const webgpu::BufferSlice dstSlice = mBuffer.slice().subslice(dstOffset, copySize);
    if (sourceWgpu == this)
    {
        // WebGPU doesn't copy a buffer to itself. Copy through a temporary buffer.
        webgpu::BufferHelper temporary;
        ANGLE_TRY(temporary.initBuffer(wgpu, contextWgpu->getDevice(), copySize,
                                       WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst,
                                       webgpu::MapAtCreation::No));
        webgpu::CopyBufferToBuffer(wgpu, commandEncoder, srcSlice,
                                   temporary.slice().subslice(0, copySize));
        webgpu::CopyBufferToBuffer(wgpu, commandEncoder, temporary.slice().subslice(0, copySize),
                                   dstSlice);
    }
    else
    {
        webgpu::CopyBufferToBuffer(wgpu, commandEncoder, srcSlice, dstSlice);
    }
    srcBuffer.markUsedByUnsubmittedCommands(contextWgpu);
    mBuffer.markUsedByUnsubmittedCommands(contextWgpu);

    // The copy of the contents on the CPU is made again from the buffer when a write needs it.
    mShadowData.destroy();
    mContentsAreZero = false;
    return angle::Result::Continue;
}

angle::Result BufferWgpu::map(const gl::Context *context,
                              GLenum access,
                              void **mapPtr,
                              BufferFeedback *feedback)
{
    // OES_mapbuffer maps the whole buffer for writing.
    ASSERT(access == GL_WRITE_ONLY_OES);
    return mapRange(context, 0, static_cast<size_t>(mState.getSize()), GL_MAP_WRITE_BIT, mapPtr,
                    feedback);
}

angle::Result BufferWgpu::mapRange(const gl::Context *context,
                                   size_t offset,
                                   size_t length,
                                   GLbitfield access,
                                   void **mapPtr,
                                   BufferFeedback *feedback)
{
    // The OpenGL ES 3.0 specification, section 2.10.3: the mapping is the range of length bytes at
    // offset. The buffers of the GPU can't be mapped while commands use them, and WebGPU maps a
    // buffer only for reading or for writing, with a usage that excludes the others. So the
    // mapping is the range of mShadowData, the copy of the contents on the CPU, which unmap()
    // writes back to the buffer, after the commands that are recorded before it, if MAP_WRITE_BIT
    // is set.
    //
    // When mShadowData is a copy of the whole buffer, the mapping borrows the range of that copy,
    // which has the contents of the range. Otherwise mShadowData becomes a copy of the range only.
    // unmap() writes back the written range and drops either kind, so no copy outlives a mapping.
    // The contents of the range are read back for MAP_READ_BIT, and for MAP_WRITE_BIT without
    // MAP_INVALIDATE_RANGE_BIT and MAP_INVALIDATE_BUFFER_BIT, as the bytes that the application
    // doesn't write keep their contents when they are written back. That includes the bytes that
    // MAP_FLUSH_EXPLICIT_BIT doesn't flush, as glFlushMappedBufferRange() doesn't reach the
    // backend: their contents are undefined, and the earlier contents are fine. The invalidated
    // contents are undefined: they are the earlier contents in a copy of the whole buffer, and
    // zeros in a copy of the range, which exposes no uninitialized memory. MAP_UNSYNCHRONIZED_BIT
    // allows a mapping that doesn't wait for the commands that use the buffer, and the mapping
    // waits for them only to read.
    ContextWgpu *contextWgpu = webgpu::GetImpl(context);
    ASSERT(offset + length <= mBuffer.requestedSize());
    // A partial copy exists only while the buffer is mapped.
    ASSERT(mShadowData.empty() || hasFullShadow());
    mMapOffset = offset;
    mMapLength = length;
    mMapAccess = access;
    if (hasFullShadow())
    {
        *mapPtr = mShadowData.subspan(offset, length).data();
        return angle::Result::Continue;
    }

    angle::MemoryBuffer shadow;
    ANGLE_TRY(contextWgpu->resizeMemoryBuffer(&shadow, length));
    const bool invalidates =
        (access & (GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT));
    if ((access & GL_MAP_READ_BIT) || !invalidates)
    {
        ANGLE_TRY(readData(contextWgpu, offset, shadow.span()));
    }
    else
    {
        shadow.fill(0);
    }
    mShadowData   = std::move(shadow);
    mShadowOffset = offset;
    *mapPtr       = mShadowData.span().data();
    return angle::Result::Continue;
}

angle::Result BufferWgpu::unmap(const gl::Context *context,
                                GLboolean *result,
                                BufferFeedback *feedback)
{
    // The front end validates that the buffer is mapped.
    ContextWgpu *contextWgpu = webgpu::GetImpl(context);
    const size_t mapOffset   = mMapOffset;
    const size_t mapLength   = mMapLength;
    const bool writes        = (mMapAccess & GL_MAP_WRITE_BIT) && mapLength > 0;
    mMapOffset               = 0;
    mMapLength               = 0;
    mMapAccess               = 0;
    *result                  = GL_TRUE;

    if (writes)
    {
        if (hasFullShadow())
        {
            // The mapping is the range of the copy of the whole buffer, which has the written
            // bytes. Write the range to the buffer, widened from the copy.
            ANGLE_TRY(writeData(contextWgpu, mapOffset, mShadowData.subspan(mapOffset, mapLength),
                                feedback));
        }
        else
        {
            // The mapping is a copy of the range only. writeData() can make a copy of the whole
            // buffer with initShadowData(), which would overwrite the written bytes, so they are
            // moved out of mShadowData first.
            angle::MemoryBuffer data = std::move(mShadowData);
            mShadowOffset            = 0;
            ANGLE_TRY(writeData(contextWgpu, mapOffset, data.span(), feedback));
        }
    }

    // Drop the copy, whether the mapping borrowed the copy of the whole buffer or made a copy of
    // the range, and also a copy of the whole buffer that writeData() made above. The copy is
    // written through: every write updates the buffer in the same call, and the bytes written
    // through a mapping with MAP_WRITE_BIT were written back above, so the buffer has the
    // contents of the copy and there is no state to keep. Writes through a mapping without
    // MAP_WRITE_BIT are undefined, and are dropped. The next unaligned write that needs a copy
    // makes a new one.
    mShadowData.destroy();
    mShadowOffset = 0;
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
    *outRange = gl::ComputeIndexRange(type, readback.data.data(), count, primitiveRestartEnabled);

    return angle::Result::Continue;
}

}  // namespace rx
