//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// BlitGeometry.cpp:
//    Implements the geometry of glBlitFramebuffer() that doesn't depend on the backend.
//

#include "libANGLE/renderer/BlitGeometry.h"

#include <cmath>
#include <limits>

#include "common/debug.h"
#include "common/mathutil.h"
#include "libANGLE/renderer/FramebufferImpl.h"

namespace rx
{

BlitAxis GetBlitAxis(int srcStart,
                     int srcExtent,
                     int srcLevelSize,
                     bool srcFlip,
                     int dstStart,
                     int dstExtent,
                     int dstLevelSize,
                     bool dstFlip,
                     int dstBegin,
                     int dstEnd)
{
    ASSERT(srcExtent != 0 && dstExtent != 0 && dstBegin < dstEnd);

    BlitAxis axis;
    axis.dstBegin = dstFlip ? dstLevelSize - dstEnd : dstBegin;
    axis.dstEnd   = dstFlip ? dstLevelSize - dstBegin : dstEnd;

    // The GL pixel of destination texel axis.dstBegin + m is g0 + m * gStep.
    const int g0    = dstFlip ? dstEnd - 1 : dstBegin;
    const int gStep = dstFlip ? -1 : 1;

    // The source coordinate of the center of GL pixel g is
    // srcStart + (g + 0.5 - dstStart) * srcExtent / dstExtent, and coordinate c of a flipped
    // source is srcLevelSize - c in texels.
    const double scale         = static_cast<double>(srcExtent) / dstExtent;
    const double srcCoordinate = srcStart + (g0 + 0.5 - dstStart) * scale;
    axis.texOffset             = srcFlip ? srcLevelSize - srcCoordinate : srcCoordinate;
    axis.texScale              = (srcFlip ? -scale : scale) * gStep;
    return axis;
}

BlitGeometry GetBlitGeometry(const gl::BlitRanges &ranges,
                             const FramebufferImpl &readFramebuffer,
                             const gl::Extents &srcLevelSize,
                             const FramebufferImpl &drawFramebuffer,
                             const gl::Extents &dstLevelSize)
{
    const gl::Rectangle &src        = ranges.callSrcArea;
    const gl::Rectangle &dst        = ranges.callDstArea;
    const gl::Rectangle &dstScissor = ranges.dstScissor;
    BlitGeometry geometry;
    geometry.x = GetBlitAxis(src.x, src.width, srcLevelSize.width, false, dst.x, dst.width,
                             dstLevelSize.width, false, dstScissor.x0(), dstScissor.x1());
    geometry.y = GetBlitAxis(src.y, src.height, srcLevelSize.height, readFramebuffer.getFlipY(),
                             dst.y, dst.height, dstLevelSize.height, drawFramebuffer.getFlipY(),
                             dstScissor.y0(), dstScissor.y1());
    return geometry;
}

bool IsBlitUnscaledAndUnflipped(const BlitGeometry &geometry, gl::Offset *srcOriginOut)
{
    auto getSourceOrigin = [](const BlitAxis &axis, int *srcOriginOut) {
        // The scale is exactly 1 only if the source and destination extents are the same, and then
        // the source coordinates of the texel centers, which are computed in doubles from the
        // integer rectangles, are exact, so that the source texel of destination texel
        // dstBegin + m is texOffset - 0.5 + m.
        if (axis.texScale != 1.0)
        {
            return false;
        }
        // The source texel of a texel that the blit writes is in the read framebuffer.
        const double srcOrigin = axis.texOffset - 0.5;
        ASSERT(srcOrigin >= 0 && srcOrigin <= std::numeric_limits<int>::max() &&
               srcOrigin == std::floor(srcOrigin));
        if (srcOrigin < 0 || srcOrigin > std::numeric_limits<int>::max() ||
            srcOrigin != std::floor(srcOrigin))
        {
            return false;
        }
        *srcOriginOut = static_cast<int>(srcOrigin);
        return true;
    };
    return getSourceOrigin(geometry.x, &srcOriginOut->x) &&
           getSourceOrigin(geometry.y, &srcOriginOut->y);
}

bool IsBlitOfWholeSubresource(const BlitGeometry &geometry,
                              const gl::Offset &srcOrigin,
                              const gl::Extents &srcLevelSize,
                              const gl::Extents &dstLevelSize)
{
    return srcOrigin.x == 0 && srcOrigin.y == 0 && srcLevelSize.width == dstLevelSize.width &&
           srcLevelSize.height == dstLevelSize.height &&
           geometry.dstScissor() == gl::Rectangle(0, 0, dstLevelSize.width, dstLevelSize.height);
}

}  // namespace rx
