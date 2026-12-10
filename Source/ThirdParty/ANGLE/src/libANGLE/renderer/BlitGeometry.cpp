//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// BlitGeometry.cpp:
//    Implements the geometry of glBlitFramebuffer() that doesn't depend on the backend.
//

#include "libANGLE/renderer/BlitGeometry.h"

#include <cstdlib>
#include <limits>

#include "common/debug.h"
#include "common/mathutil.h"
#include "libANGLE/renderer/FramebufferImpl.h"

namespace rx
{

namespace
{
using CheckedInt64 = angle::CheckedNumeric<int64_t>;
}  // namespace

bool GetBlitNearestMapping(int srcStart,
                           int srcExtent,
                           int dstStart,
                           int dstExtent,
                           int64_t g0,
                           int gStep,
                           BlitNearestMapping *mappingOut)
{
    ASSERT(srcExtent != 0 && dstExtent != 0 && (gStep == 1 || gStep == -1));

    // The sample point of destination pixel g is srcStart + numerator(g) / denominator, with
    // numerator(g) = (2 * (g - dstStart) + 1) * srcExtent, and numerator(g0 + m * gStep) is
    // numerator0 + m * step. If g0 is in the destination rectangle, |2 * (g0 - dstStart) + 1| is
    // less than 2^32, so numerator0 is less than 2^63 in magnitude.
    CheckedInt64 denominator = CheckedInt64(2) * dstExtent;
    CheckedInt64 numerator0  = (CheckedInt64(2) * (CheckedInt64(g0) - dstStart) + 1) * srcExtent;
    CheckedInt64 step        = CheckedInt64(2) * gStep * srcExtent;
    if (dstExtent < 0)
    {
        denominator = -denominator;
        numerator0  = -numerator0;
        step        = -step;
    }
    int64_t denominatorValue, numerator0Value, stepValue;
    if (!denominator.AssignIfValid(&denominatorValue) ||
        !numerator0.AssignIfValid(&numerator0Value) || !step.AssignIfValid(&stepValue))
    {
        return false;
    }

    // numerator0 = q * denominator + r0 and step = a * denominator + b.
    const CheckedInt64 q0 = CheckedInt64(srcStart) + FloorDivide(numerator0Value, denominatorValue);
    int64_t q0Value;
    if (!q0.AssignIfValid(&q0Value))
    {
        return false;
    }
    mappingOut->q0          = q0Value;
    mappingOut->a           = FloorDivide(stepValue, denominatorValue);
    mappingOut->r0          = FloorModulo(numerator0Value, denominatorValue);
    mappingOut->b           = FloorModulo(stepValue, denominatorValue);
    mappingOut->denominator = denominatorValue;
    return true;
}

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
                     uint32_t maxExactDstCount)
{
    ASSERT(srcExtent != 0 && dstExtent != 0 && dstBegin < dstEnd);

    BlitAxis axis;
    axis.dstBegin = dstFlip ? dstLevelSize - dstEnd : dstBegin;
    axis.dstEnd   = dstFlip ? dstLevelSize - dstBegin : dstEnd;

    // The GL pixel of destination texel axis.dstBegin + m is g0 + m * gStep.
    const int g0    = dstFlip ? dstEnd - 1 : dstBegin;
    const int gStep = dstFlip ? -1 : 1;

    // The float mapping. The source coordinate of the center of GL pixel g is
    // srcStart + (g + 0.5 - dstStart) * srcExtent / dstExtent, and coordinate c of a flipped
    // source is srcLevelSize - c in texels.
    const double scale         = static_cast<double>(srcExtent) / dstExtent;
    const double srcCoordinate = srcStart + (g0 + 0.5 - dstStart) * scale;
    axis.texOffset             = srcFlip ? srcLevelSize - srcCoordinate : srcCoordinate;
    axis.texScale              = (srcFlip ? -scale : scale) * gStep;

    // The exact mapping. g0 is in the destination rectangle, so GetBlitNearestMapping() doesn't
    // overflow for rectangles that validation accepts. The source texel of g0 is in the read
    // framebuffer, so q0 fits in 32 bits, and q0 + m * a doesn't overflow for the texels that the
    // blit writes. d is twice the destination extent, so up to 2^32 - 2, and r0 and b are less
    // than d, so r0 + m * b is less than maxExactDstCount * d.
    BlitNearestMapping mapping;
    if (!exact || static_cast<uint32_t>(axis.dstEnd - axis.dstBegin) > maxExactDstCount ||
        !GetBlitNearestMapping(srcStart, srcExtent, dstStart, dstExtent, g0, gStep, &mapping))
    {
        return axis;
    }
    int32_t q0 = 0, a = 0;
    uint32_t r0 = 0, b = 0, d = 0;
    if (!angle::CheckedNumeric<int64_t>(mapping.q0).AssignIfValid(&q0) ||
        !angle::CheckedNumeric<int64_t>(mapping.a).AssignIfValid(&a) ||
        !angle::CheckedNumeric<int64_t>(mapping.r0).AssignIfValid(&r0) ||
        !angle::CheckedNumeric<int64_t>(mapping.b).AssignIfValid(&b) ||
        !angle::CheckedNumeric<int64_t>(mapping.denominator).AssignIfValid(&d))
    {
        return axis;
    }
    axis.srcBase = srcFlip ? srcLevelSize - 1 : 0;
    axis.srcSign = srcFlip ? -1 : 1;
    axis.q0      = q0;
    axis.a       = a;
    axis.r0      = r0;
    axis.b       = b;
    axis.d       = d;
    return axis;
}

BlitGeometry GetBlitGeometry(const gl::BlitRanges &ranges,
                             const FramebufferImpl &readFramebuffer,
                             const gl::Extents &srcLevelSize,
                             const FramebufferImpl &drawFramebuffer,
                             const gl::Extents &dstLevelSize,
                             GLenum filter,
                             uint32_t maxExactDstCount)
{
    const gl::Rectangle &src        = ranges.callSrcArea;
    const gl::Rectangle &dst        = ranges.callDstArea;
    const gl::Rectangle &dstScissor = ranges.dstScissor;
    auto isExact                    = [filter](int srcExtent, int dstExtent) {
        return filter == GL_NEAREST || std::abs(int64_t(srcExtent)) == std::abs(int64_t(dstExtent));
    };
    BlitGeometry geometry;
    geometry.x = GetBlitAxis(src.x, src.width, srcLevelSize.width, false, dst.x, dst.width,
                             dstLevelSize.width, false, dstScissor.x0(), dstScissor.x1(),
                             isExact(src.width, dst.width), maxExactDstCount);
    geometry.y =
        GetBlitAxis(src.y, src.height, srcLevelSize.height, readFramebuffer.getFlipY(), dst.y,
                    dst.height, dstLevelSize.height, drawFramebuffer.getFlipY(), dstScissor.y0(),
                    dstScissor.y1(), isExact(src.height, dst.height), maxExactDstCount);
    return geometry;
}

bool IsBlitUnscaledAndUnflipped(const BlitGeometry &geometry, gl::Offset *srcOriginOut)
{
    auto getSourceOrigin = [](const BlitAxis &axis, int *srcOriginOut) {
        // The source texel of destination texel dstBegin + m is srcBase + srcSign * (q0 + m * a),
        // since b is 0, which is srcOrigin + m if a is srcSign.
        if (axis.d == 0 || axis.b != 0 || axis.a != axis.srcSign)
        {
            return false;
        }
        // The source texel of a texel that the blit writes is in the read framebuffer.
        const int64_t srcOrigin = int64_t(axis.srcBase) + int64_t(axis.srcSign) * axis.q0;
        ASSERT(srcOrigin >= 0 && srcOrigin <= std::numeric_limits<int>::max());
        if (srcOrigin < 0 || srcOrigin > std::numeric_limits<int>::max())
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
