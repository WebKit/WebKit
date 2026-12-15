//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// BufferWgpu.h:
//    Defines the class interface for BufferWgpu, implementing BufferImpl.
//

#ifndef LIBANGLE_RENDERER_WGPU_BUFFERWGPU_H_
#define LIBANGLE_RENDERER_WGPU_BUFFERWGPU_H_

#include "common/MemoryBuffer.h"
#include "libANGLE/renderer/BufferImpl.h"

#include "libANGLE/renderer/wgpu/wgpu_helpers.h"

#include <webgpu/webgpu.h>

namespace rx
{

class BufferWgpu : public BufferImpl
{
  public:
    BufferWgpu(const gl::BufferState &state);
    ~BufferWgpu() override;

    angle::Result setData(const gl::Context *context,
                          gl::BufferBinding target,
                          const void *data,
                          size_t size,
                          gl::BufferUsage usage,
                          BufferFeedback *feedback,
                          gl::ZeroFillRequired zeroFillRequired) override;
    angle::Result setSubData(const gl::Context *context,
                             gl::BufferBinding target,
                             const void *data,
                             size_t size,
                             size_t offset,
                             BufferFeedback *feedback) override;
    angle::Result copySubData(const gl::Context *context,
                              BufferImpl *source,
                              GLintptr sourceOffset,
                              GLintptr destOffset,
                              GLsizeiptr size,
                              BufferFeedback *feedback) override;
    angle::Result map(const gl::Context *context,
                      GLenum access,
                      void **mapPtr,
                      BufferFeedback *feedback) override;
    angle::Result mapRange(const gl::Context *context,
                           size_t offset,
                           size_t length,
                           GLbitfield access,
                           void **mapPtr,
                           BufferFeedback *feedback) override;
    angle::Result unmap(const gl::Context *context,
                        GLboolean *result,
                        BufferFeedback *feedback) override;

    angle::Result getIndexRange(const gl::Context *context,
                                gl::DrawElementsType type,
                                size_t offset,
                                size_t count,
                                bool primitiveRestartEnabled,
                                gl::IndexRange *outRange) override;

    webgpu::BufferHelper &getBuffer() { return mBuffer; }

    // Reads the dest.size() bytes at |offset| to |dest|, after the commands recorded so far. Waits
    // for the commands when the contents are only on the GPU.
    angle::Result readData(ContextWgpu *contextWgpu, size_t offset, angle::Span<uint8_t> dest);
    // Whether readData() reads the |size| bytes at |offset| without waiting for the GPU, from a
    // copy of the contents in memory or from a mapping of the buffer.
    bool canReadDataWithoutWaiting(size_t offset, size_t size) const;
    // Records a copy of the |size| bytes at |offset| to |dest| in |commandEncoder|, which reads the
    // contents that the commands issued so far leave in the buffer, as the render passes don't
    // write to buffers, even when the copy comes before the current render pass. The buffer has the
    // usage WGPUBufferUsage_CopySrc (webgpu::BufferHelper::canCopyFrom()). |offset| and |size| are
    // multiples of webgpu::kBufferCopyToBufferAlignment.
    angle::Result recordCopyToBuffer(ContextWgpu *contextWgpu,
                                     const webgpu::CommandEncoderHandle &commandEncoder,
                                     size_t offset,
                                     size_t size,
                                     const webgpu::BufferSlice &dest);

    // Writes |source| at |offset|, after the commands recorded so far, as glBufferSubData.
    angle::Result writeData(ContextWgpu *contextWgpu,
                            size_t offset,
                            angle::Span<const uint8_t> source,
                            BufferFeedback *feedback);

  private:
    // Whether mShadowData is a copy of all of the buffer, as opposed to empty or a copy of the
    // mapped range only (see mShadowData).
    bool hasFullShadow() const;
    // Makes mShadowData the contents of the whole buffer: zeros when mContentsAreZero, otherwise
    // read back from the buffer, with a copy or a mapping. Leaves mShadowData empty when the buffer
    // can be neither copied from nor mapped for reading.
    angle::Result initShadowData(ContextWgpu *contextWgpu);
    // Replaces mBuffer with a new buffer that has the contents of the full mShadowData.
    angle::Result replaceWithShadowData(ContextWgpu *contextWgpu, BufferFeedback *feedback);

    webgpu::BufferHelper mBuffer;

    // A copy of the contents of a range of mBuffer on the CPU, the mShadowData.size() bytes at
    // mShadowOffset, or empty. It is either full or partial:
    //
    // - Full (hasFullShadow()): the mBuffer.actualSize() bytes of mBuffer. Copies and queue writes
    //   need offsets and sizes that are multiples of kBufferCopyToBufferAlignment, so a write of
    //   other bytes is widened to the aligned range around it, which takes the other bytes of that
    //   range from this copy. The copy is made at the first such write that cannot write to a
    //   mapping, is kept up to date by every write after it, and is dropped by glBufferData,
    //   glCopyBufferSubData and unmap(). A mapping borrows a range of this copy.
    // - Partial: the mapped range, when there is no full copy (see mapRange()). The OpenGL ES 3.0
    //   specification, sections 2.10.3 and 2.10.5, makes glBufferSubData, glCopyBufferSubData,
    //   draws and the other uses of a mapped buffer errors, so no other path sees a partial copy.
    //
    // unmap() writes back the range written through a mapping with MAP_WRITE_BIT, then drops
    // either kind, so no copy outlives a mapping, and the next unaligned write makes a new full
    // copy. The copy is written through: every write updates mBuffer in the same call, so the only
    // bytes of the copy that can differ from mBuffer are the ones written through a mapping, which
    // unmap() writes back, and no dirty state is needed.
    angle::MemoryBuffer mShadowData;
    size_t mShadowOffset = 0;
    // The mapped range of the buffer and the access of the mapping, which a full mShadowData
    // doesn't express (see mapRange()).
    size_t mMapOffset     = 0;
    size_t mMapLength     = 0;
    GLbitfield mMapAccess = 0;
    // Whether all bytes of mBuffer are zero: after glBufferData made a new buffer without data or
    // filled it with zeros, until the next write.
    bool mContentsAreZero = false;
};

}  // namespace rx

#endif  // LIBANGLE_RENDERER_WGPU_BUFFERWGPU_H_
