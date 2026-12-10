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

// One axis of a blit, in texels of the source and destination subresources, with row 0 first.
struct BlitAxis
{
    // The destination texels that the blit writes, [dstBegin, dstEnd): those whose sample point
    // is inside the read framebuffer, inside the scissor. It isn't empty.
    int dstBegin = 0;
    int dstEnd   = 0;
    // The source coordinate of the center of destination texel dstBegin + m, in texels, is
    // texOffset + m * texScale. GL_NEAREST takes the texel that contains it.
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
// destination doesn't depend on the other attachments of its framebuffer.
BlitAxis GetBlitAxis(int srcStart,
                     int srcExtent,
                     int srcLevelSize,
                     bool srcFlip,
                     int dstStart,
                     int dstExtent,
                     int dstLevelSize,
                     bool dstFlip,
                     int dstBegin,
                     int dstEnd);

// Computes the geometry of a blit with the given ranges, which writes ranges.dstScissor, from a
// source subresource of the read framebuffer to a destination subresource of the draw framebuffer,
// with the given level sizes. The flips are the row orders of the framebuffers
// (FramebufferImpl::getFlipY()). The attachments of a flipped user framebuffer
// (GL_MESA_framebuffer_flip_y) can have different sizes (OpenGL ES 3.0 specification, section
// 4.4.4.2), and each subresource is flipped by its own level size, as glReadPixels() reads it.
BlitGeometry GetBlitGeometry(const gl::BlitRanges &ranges,
                             const FramebufferImpl &readFramebuffer,
                             const gl::Extents &srcLevelSize,
                             const FramebufferImpl &drawFramebuffer,
                             const gl::Extents &dstLevelSize);

// Whether a blit maps each destination texel to the source texel at the same offset, so that it
// can be a copy. If so, *srcOriginOut is the source texel of the first destination texel that the
// blit writes.
bool IsBlitUnscaledAndUnflipped(const BlitGeometry &geometry, gl::Offset *srcOriginOut);

// Whether a blit that can be a copy, whose first destination texel reads source texel srcOrigin,
// writes all of a destination subresource from all of a source subresource of the same size.
bool IsBlitOfWholeSubresource(const BlitGeometry &geometry,
                              const gl::Offset &srcOrigin,
                              const gl::Extents &srcLevelSize,
                              const gl::Extents &dstLevelSize);

}  // namespace rx

#endif  // LIBANGLE_RENDERER_BLITGEOMETRY_H_
