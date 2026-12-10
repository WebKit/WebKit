//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// BlitGeometry.h:
//    The geometry of glBlitFramebuffer() in texels of the subresources, which doesn't depend on the
//    backend: the destination texels that a blit writes (gl::BlitRanges) and the source
//    coordinates that they read.
//

#ifndef LIBANGLE_RENDERER_BLITGEOMETRY_H_
#define LIBANGLE_RENDERER_BLITGEOMETRY_H_

#include "libANGLE/BlitRanges.h"
#include "libANGLE/angletypes.h"

namespace rx
{
class FramebufferImpl;

// In one axis, glBlitFramebuffer() samples the source of destination pixel g at
// srcStart + (g + 0.5 - dstStart) * srcExtent / dstExtent, where the starts and the nonzero signed
// extents are those of the rectangles of the call (gl::GetBlitWrittenRange()). The function below
// computes with this exactly, in integers. Validation accepts any rectangles whose extents fit in
// a GLint, and KHR_no_error contexts skip even that, so it checks the arithmetic, in 64 bits, and
// returns false if it overflows.

// The GL_NEAREST source pixel, which contains the sample point, of destination pixel g0 + m * gStep
// is q0 + m * a + floor((r0 + m * b) / denominator), with 0 <= r0, b < denominator.
struct BlitNearestMapping
{
    int64_t q0          = 0;
    int64_t a           = 0;
    int64_t r0          = 0;
    int64_t b           = 0;
    int64_t denominator = 1;
};

// Computes the mapping, for a gStep of 1 or -1. It doesn't overflow if g0 is in the destination
// rectangle.
bool GetBlitNearestMapping(int srcStart,
                           int srcExtent,
                           int dstStart,
                           int dstExtent,
                           int64_t g0,
                           int gStep,
                           BlitNearestMapping *mappingOut);

// One axis of a blit, in texels of the source and destination subresources, with row 0 first.
struct BlitAxis
{
    // The destination texels that the blit writes, [dstBegin, dstEnd): those whose sample point
    // is inside the read framebuffer, inside the scissor. It isn't empty.
    int dstBegin = 0;
    int dstEnd   = 0;
    // The source texel of destination texel dstBegin + m. If d isn't 0, it is computed exactly in
    // integers as srcBase + srcSign * (q0 + m * a + floor((r0 + m * b) / d)), with 0 <= r0, b < d,
    // for m less than the maximum count of destination texels given to GetBlitAxis(). If d is 0,
    // it is the texel that contains the source coordinate of the center of the destination texel,
    // texOffset + m * texScale, in texels, which GL_LINEAR also samples.
    int32_t srcBase  = 0;
    int32_t srcSign  = 1;
    int32_t q0       = 0;
    int32_t a        = 0;
    uint32_t r0      = 0;
    uint32_t b       = 0;
    uint32_t d       = 0;
    double texOffset = 0;
    double texScale  = 0;
};

struct BlitGeometry
{
    BlitAxis x;
    BlitAxis y;

    // The destination texels that the blit writes.
    gl::Rectangle dstScissor() const
    {
        return gl::Rectangle(x.dstBegin, y.dstBegin, x.dstEnd - x.dstBegin, y.dstEnd - y.dstBegin);
    }
};

// Computes one axis of a blit that writes the destination pixels [dstBegin, dstEnd) in GL window
// coordinates, in texels of the subresources, with row 0 first. A flipped subresource has the
// rows of GL's window coordinates in reverse order: its texel j is GL's level size - 1 - j, where
// the level size is that of the subresource in the axis, so that the flip of a source or a
// destination doesn't depend on the other attachments of its framebuffer. The source texel of
// each destination texel is computed exactly in integers from the rectangles of the blit call if
// exact is set, the axis writes at most maxExactDstCount texels, which a backend sets to what its
// shader computes exactly, and the integers fit in 32 bits, and from the float mapping otherwise.
BlitAxis GetBlitAxis(int srcStart,
                     int srcExtent,
                     int srcLevelSize,
                     bool srcFlip,
                     int dstStart,
                     int dstExtent,
                     int dstLevelSize,
                     bool dstFlip,
                     int dstBegin,
                     int dstEnd,
                     bool exact,
                     uint32_t maxExactDstCount);

// Computes the geometry of a blit with the given ranges, which writes ranges.dstScissor, from a
// source subresource of the read framebuffer to a destination subresource of the draw framebuffer,
// with the given level sizes. The flips are the row orders of the framebuffers
// (FramebufferImpl::getFlipY()). The attachments of a flipped user framebuffer
// (GL_MESA_framebuffer_flip_y) can have different sizes (OpenGL ES 3.0 specification, section
// 4.4.4.2), and each subresource is flipped by its own level size, as glReadPixels() reads it.
//
// An axis has the exact mapping for GL_NEAREST, and for GL_LINEAR if the blit doesn't scale in it,
// as section 4.3.3 says that no filtering is applied if the source and destination dimensions are
// identical, so that GL_LINEAR samples the center of the GL_NEAREST texel there. filter is
// GL_NEAREST for depth and stencil blits. maxExactDstCount is the number of destination texels up
// to which the shader of the backend computes the exact mapping (GetBlitAxis()).
BlitGeometry GetBlitGeometry(const gl::BlitRanges &ranges,
                             const FramebufferImpl &readFramebuffer,
                             const gl::Extents &srcLevelSize,
                             const FramebufferImpl &drawFramebuffer,
                             const gl::Extents &dstLevelSize,
                             GLenum filter,
                             uint32_t maxExactDstCount);

// Whether a blit maps each destination texel to the source texel at the same offset, so that it
// can be a copy, which needs the exact mapping in both axes. If so, *srcOriginOut is the source
// texel of the first destination texel that the blit writes.
bool IsBlitUnscaledAndUnflipped(const BlitGeometry &geometry, gl::Offset *srcOriginOut);

// Whether a blit that can be a copy, whose first destination texel reads source texel srcOrigin,
// writes all of a destination subresource from all of a source subresource of the same size.
bool IsBlitOfWholeSubresource(const BlitGeometry &geometry,
                              const gl::Offset &srcOrigin,
                              const gl::Extents &srcLevelSize,
                              const gl::Extents &dstLevelSize);

}  // namespace rx

#endif  // LIBANGLE_RENDERER_BLITGEOMETRY_H_
