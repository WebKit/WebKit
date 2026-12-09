//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// BlitRanges.h:
//    The destination pixels that glBlitFramebuffer() writes, which depend only on the rectangles
//    of the call and on the front-end state.
//

#ifndef LIBANGLE_BLITRANGES_H_
#define LIBANGLE_BLITRANGES_H_

#include "angle_gl.h"
#include "libANGLE/angletypes.h"

namespace gl
{

// In one axis, glBlitFramebuffer() samples the source of destination pixel g, whose center is
// g + 0.5 in window coordinates, at srcStart + (g + 0.5 - dstStart) * srcExtent / dstExtent, where
// the starts and the nonzero signed extents are those of the rectangles of the call (OpenGL ES 3.0
// specification, section 4.3.3). The functions below compute with this exactly, in integers.
// Validation accepts any rectangles whose extents fit in a GLint, and KHR_no_error contexts skip
// even that, so they check the arithmetic, in 64 bits.

// Computes [*beginOut, *endOut), the destination pixels in the destination rectangle and in
// [0, dstSize) whose sample point is in [0, srcSize). These are the pixels whose GL_NEAREST source
// pixel is inside the read framebuffer, which are those that a blit writes. The range is empty if
// there are none. Returns false if the arithmetic overflows.
bool GetBlitWrittenRange(int srcStart,
                         int srcExtent,
                         int srcSize,
                         int dstStart,
                         int dstExtent,
                         int dstSize,
                         int *beginOut,
                         int *endOut);

// A glBlitFramebuffer() call and the destination pixels that it writes.
struct BlitRanges
{
    // The source and destination rectangles of the call, with signed extents. The front end calls
    // the backend only if the extents of the destination rectangle aren't 0.
    Rectangle callSrcArea;
    Rectangle callDstArea;
    // The destination pixels, in GL window coordinates, whose sample point is inside the read
    // framebuffer, inside the scissor if the scissor test is enabled. Empty if the blit writes
    // nothing, also if the source rectangle is empty or the arithmetic overflows.
    Rectangle dstScissor;
    // The buffers of the call that both framebuffers have.
    GLbitfield mask = 0;
    GLenum filter   = GL_NEAREST;
};

// Computes the ranges of a blit. The framebuffer sizes are the intersections of all the attachments
// of each framebuffer (FramebufferState::getExtents()), as the Vulkan and Metal backends use. The
// OpenGL ES 3.0 specification, section 4.3.3, limits the regions to the intersection of the
// buffers being transferred instead, which differs only for attachments of different sizes.
BlitRanges ComputeBlitRanges(const Rectangle &callSrcArea,
                             const Rectangle &callDstArea,
                             const Extents &readFramebufferSize,
                             const Extents &drawFramebufferSize,
                             bool scissorTestEnabled,
                             const Rectangle &scissor,
                             GLbitfield mask,
                             GLenum filter);

}  // namespace gl

#endif  // LIBANGLE_BLITRANGES_H_
