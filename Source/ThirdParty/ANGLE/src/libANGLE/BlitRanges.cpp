//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// BlitRanges.cpp:
//    Implements the destination pixels that glBlitFramebuffer() writes.
//

#include "libANGLE/BlitRanges.h"

#include <algorithm>

#include "common/debug.h"
#include "common/mathutil.h"

namespace gl
{

namespace
{
using CheckedInt64 = angle::CheckedNumeric<int64_t>;
}  // namespace

bool GetBlitWrittenRange(int srcStart,
                         int srcExtent,
                         int srcSize,
                         int dstStart,
                         int dstExtent,
                         int dstSize,
                         int *beginOut,
                         int *endOut)
{
    ASSERT(srcExtent != 0 && dstExtent != 0);

    // The sample point of destination pixel g is (a + g * b) / denominator, which is in
    // [0, srcSize) when 0 <= a + g * b < denominator * srcSize.
    CheckedInt64 a           = CheckedInt64(2) * srcStart * dstExtent +
                               (CheckedInt64(1) - CheckedInt64(2) * dstStart) * srcExtent;
    CheckedInt64 b           = CheckedInt64(2) * srcExtent;
    CheckedInt64 denominator = CheckedInt64(2) * dstExtent;
    if (dstExtent < 0)
    {
        a           = -a;
        b           = -b;
        denominator = -denominator;
    }
    const CheckedInt64 limitMinusA = denominator * srcSize - a;
    int64_t aValue, bValue, limitMinusAValue;
    if (!a.AssignIfValid(&aValue) || !b.AssignIfValid(&bValue) ||
        !limitMinusA.AssignIfValid(&limitMinusAValue))
    {
        return false;
    }

    // |b| is at least 2, so the quotients below are less than 2^62 in magnitude.
    const int64_t dstEnd = int64_t(dstStart) + dstExtent;
    int64_t begin        = std::max<int64_t>(std::min<int64_t>(dstStart, dstEnd), 0);
    int64_t end          = std::min<int64_t>(std::max<int64_t>(dstStart, dstEnd), dstSize);
    if (bValue > 0)
    {
        // -a <= g * b < limit - a.
        begin = std::max(begin, -rx::FloorDivide(aValue, bValue));
        end   = std::min(end, rx::CeilDivide(limitMinusAValue, bValue));
    }
    else
    {
        // a - limit < g * -b <= a.
        begin = std::max(begin, 1 - rx::CeilDivide(limitMinusAValue, -bValue));
        end   = std::min(end, rx::FloorDivide(aValue, -bValue) + 1);
    }
    if (begin >= end)
    {
        *beginOut = 0;
        *endOut   = 0;
        return true;
    }
    *beginOut = static_cast<int>(begin);
    *endOut   = static_cast<int>(end);
    return true;
}

BlitRanges ComputeBlitRanges(const Rectangle &callSrcArea,
                             const Rectangle &callDstArea,
                             const Extents &readFramebufferSize,
                             const Extents &drawFramebufferSize,
                             bool scissorTestEnabled,
                             const Rectangle &scissor,
                             GLbitfield mask,
                             GLenum filter)
{
    BlitRanges ranges;
    ranges.callSrcArea = callSrcArea;
    ranges.callDstArea = callDstArea;
    ranges.mask        = mask;
    ranges.filter      = filter;

    if (callSrcArea.width == 0 || callSrcArea.height == 0 || callDstArea.width == 0 ||
        callDstArea.height == 0)
    {
        return ranges;
    }

    // Destination pixels whose source pixel is outside the read framebuffer are not written: the
    // OpenGL ES 3.0 specification, section 4.3.3, limits the region read to the read framebuffer
    // without changing the scaling and offset. Find the written pixels exactly, so that a sample
    // point exactly on the first edge of the read framebuffer is written and one on the last edge
    // isn't. If the computation overflows, which needs rectangles with coordinates near the limits
    // of GLint, nothing is written.
    int dstX0, dstX1, dstY0, dstY1;
    if (!GetBlitWrittenRange(callSrcArea.x, callSrcArea.width, readFramebufferSize.width,
                             callDstArea.x, callDstArea.width, drawFramebufferSize.width, &dstX0,
                             &dstX1) ||
        !GetBlitWrittenRange(callSrcArea.y, callSrcArea.height, readFramebufferSize.height,
                             callDstArea.y, callDstArea.height, drawFramebufferSize.height, &dstY0,
                             &dstY1) ||
        dstX0 == dstX1 || dstY0 == dstY1)
    {
        return ranges;
    }
    const Rectangle writtenArea(dstX0, dstY0, dstX1 - dstX0, dstY1 - dstY0);

    if (!scissorTestEnabled)
    {
        ranges.dstScissor = writtenArea;
        return ranges;
    }
    Rectangle scissoredArea;
    if (ClipRectangle(writtenArea, scissor, &scissoredArea))
    {
        ranges.dstScissor = scissoredArea;
    }
    return ranges;
}

}  // namespace gl
