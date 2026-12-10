//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// BlitGeometry_unittest:
//   Unit tests for the blit geometry defined in BlitGeometry.h
//

#include "libANGLE/renderer/BlitGeometry.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>

#include "common/mathutil.h"
#include "libANGLE/renderer/FramebufferImpl_mock.h"

namespace
{

// A framebuffer whose attachments store the rows in the given order.
class BlitFramebufferImpl : public rx::MockFramebufferImpl
{
  public:
    explicit BlitFramebufferImpl(bool flipY) : mFlipY(flipY) {}
    bool getFlipY() const override { return mFlipY; }

  private:
    bool mFlipY;
};

void ExpectBlitAxis(const rx::BlitAxis &axis,
                    int dstBegin,
                    int dstEnd,
                    double texOffset,
                    double texScale)
{
    EXPECT_EQ(dstBegin, axis.dstBegin);
    EXPECT_EQ(dstEnd, axis.dstEnd);
    EXPECT_EQ(texOffset, axis.texOffset);
    EXPECT_EQ(texScale, axis.texScale);
}

// Returns the GL_NEAREST source pixel of destination pixel g0 + m * gStep of the mapping.
int64_t BlitNearestPixel(const rx::BlitNearestMapping &mapping, int64_t m)
{
    return mapping.q0 + m * mapping.a +
           rx::FloorDivide(mapping.r0 + m * mapping.b, mapping.denominator);
}

// Test GetBlitNearestMapping against the sample point computed in floating point, which is exact
// for small rectangles, and for rectangles with extents and coordinates near the limits of GLint.
TEST(BlitGeometryTest, GetBlitNearestMapping)
{
    for (int srcStart = -3; srcStart <= 3; ++srcStart)
    {
        for (int srcExtent = -7; srcExtent <= 7; ++srcExtent)
        {
            for (int dstStart = -3; dstStart <= 3; ++dstStart)
            {
                for (int dstExtent = -9; dstExtent <= 9; ++dstExtent)
                {
                    if (srcExtent == 0 || dstExtent == 0)
                    {
                        continue;
                    }
                    const int dstMin = std::min(dstStart, dstStart + dstExtent);
                    const int dstMax = std::max(dstStart, dstStart + dstExtent);
                    for (int gStep : {1, -1})
                    {
                        const int g0 = gStep == 1 ? dstMin : dstMax - 1;
                        rx::BlitNearestMapping mapping;
                        ASSERT_TRUE(rx::GetBlitNearestMapping(srcStart, srcExtent, dstStart,
                                                              dstExtent, g0, gStep, &mapping));
                        ASSERT_GT(mapping.denominator, 0);
                        ASSERT_GE(mapping.r0, 0);
                        ASSERT_LT(mapping.r0, mapping.denominator);
                        ASSERT_GE(mapping.b, 0);
                        ASSERT_LT(mapping.b, mapping.denominator);
                        for (int m = 0; m < 2 * (dstMax - dstMin); ++m)
                        {
                            const int g = g0 + m * gStep;
                            const double samplePoint =
                                srcStart + (g + 0.5 - dstStart) * srcExtent / dstExtent;
                            EXPECT_EQ(static_cast<int64_t>(std::floor(samplePoint)),
                                      BlitNearestPixel(mapping, m))
                                << srcStart << " " << srcExtent << " " << dstStart << " "
                                << dstExtent << " " << g;
                        }
                    }
                }
            }
        }
    }

    constexpr int kMax = std::numeric_limits<int>::max();
    constexpr int kMin = std::numeric_limits<int>::min();
    rx::BlitNearestMapping mapping;

    // Same size, with extents of kMax: pixel g reads pixel g.
    ASSERT_TRUE(rx::GetBlitNearestMapping(-kMax + 47, kMax, -kMax + 47, kMax, 0, 1, &mapping));
    EXPECT_EQ(0, mapping.q0);
    EXPECT_EQ(1, mapping.a);
    EXPECT_EQ(0, mapping.b);
    EXPECT_EQ(46, BlitNearestPixel(mapping, 46));

    // Magnify 2 pixels to 65537: the sample point of pixel 8 is the edge between them.
    ASSERT_TRUE(rx::GetBlitNearestMapping(0, 2, -32760, 65537, 0, 1, &mapping));
    EXPECT_EQ(0, BlitNearestPixel(mapping, 7));
    EXPECT_EQ(1, BlitNearestPixel(mapping, 8));

    // Minify kMax pixels to one, whose sample point is 5.5.
    ASSERT_TRUE(rx::GetBlitNearestMapping(-1073741818, kMax, 0, 1, 0, 1, &mapping));
    EXPECT_EQ(5, mapping.q0);
    EXPECT_EQ(kMax, mapping.a);

    // Extents of kMin, which need 2^32 as the denominator. The sample point of pixel -1 is
    // -2^31 + 0.5.
    ASSERT_TRUE(rx::GetBlitNearestMapping(0, kMin, kMax, kMin, -1, 1, &mapping));
    EXPECT_EQ(int64_t(kMin), mapping.q0);
    EXPECT_EQ(1, mapping.a);
    EXPECT_EQ(int64_t(1) << 31, mapping.r0);
    EXPECT_EQ(0, mapping.b);
    EXPECT_EQ(int64_t(1) << 32, mapping.denominator);

    // A first pixel far outside the destination rectangle overflows.
    EXPECT_FALSE(rx::GetBlitNearestMapping(0, kMax, 0, 1, int64_t(1) << 40, 1, &mapping));
}

constexpr uint32_t kMaxExactDstCount = 1 << 16;

// Returns the source texel of destination texel dstBegin + m of the exact mapping of the axis.
int64_t BlitAxisExactTexel(const rx::BlitAxis &axis, int64_t m)
{
    return axis.srcBase + axis.srcSign * (axis.q0 + m * axis.a +
                                          (axis.r0 + m * int64_t(axis.b)) / int64_t(axis.d));
}

// Test that GetBlitAxis flips a source or a destination by its own level size, and maps the centers
// of the destination texels to the source coordinates of the call, with the float mapping and with
// the exact one.
TEST(BlitGeometryTest, GetBlitAxis)
{
    // Magnify by 2 from source pixels [2, 6) to destination pixels [4, 12), of which [5, 9) are
    // written.
    rx::BlitAxis axis =
        rx::GetBlitAxis(2, 4, 16, false, 4, 8, 32, false, 5, 9, true, kMaxExactDstCount);
    EXPECT_EQ(5, axis.dstBegin);
    EXPECT_EQ(9, axis.dstEnd);
    EXPECT_EQ(2.75, axis.texOffset);
    EXPECT_EQ(0.5, axis.texScale);
    ASSERT_NE(0u, axis.d);
    EXPECT_EQ(2, BlitAxisExactTexel(axis, 0));
    EXPECT_EQ(3, BlitAxisExactTexel(axis, 1));
    EXPECT_EQ(3, BlitAxisExactTexel(axis, 2));
    EXPECT_EQ(4, BlitAxisExactTexel(axis, 3));

    // A flipped source of level size 16: the source coordinate c is 16 - c in texels.
    axis = rx::GetBlitAxis(2, 4, 16, true, 4, 8, 32, false, 5, 9, true, kMaxExactDstCount);
    EXPECT_EQ(5, axis.dstBegin);
    EXPECT_EQ(9, axis.dstEnd);
    EXPECT_EQ(13.25, axis.texOffset);
    EXPECT_EQ(-0.5, axis.texScale);
    ASSERT_NE(0u, axis.d);
    EXPECT_EQ(13, BlitAxisExactTexel(axis, 0));
    EXPECT_EQ(12, BlitAxisExactTexel(axis, 1));
    EXPECT_EQ(12, BlitAxisExactTexel(axis, 2));
    EXPECT_EQ(11, BlitAxisExactTexel(axis, 3));

    // A flipped destination of level size 32: GL pixel g is texel 31 - g, so texel 23 is the first
    // written, and it is GL pixel 8.
    axis = rx::GetBlitAxis(2, 4, 16, false, 4, 8, 32, true, 5, 9, true, kMaxExactDstCount);
    EXPECT_EQ(23, axis.dstBegin);
    EXPECT_EQ(27, axis.dstEnd);
    EXPECT_EQ(4.25, axis.texOffset);
    EXPECT_EQ(-0.5, axis.texScale);
    ASSERT_NE(0u, axis.d);
    EXPECT_EQ(4, BlitAxisExactTexel(axis, 0));
    EXPECT_EQ(3, BlitAxisExactTexel(axis, 1));
    EXPECT_EQ(3, BlitAxisExactTexel(axis, 2));
    EXPECT_EQ(2, BlitAxisExactTexel(axis, 3));

    // Both flipped, with other level sizes.
    axis = rx::GetBlitAxis(2, 4, 10, true, 4, 8, 12, true, 5, 9, true, kMaxExactDstCount);
    EXPECT_EQ(3, axis.dstBegin);
    EXPECT_EQ(7, axis.dstEnd);
    EXPECT_EQ(5.75, axis.texOffset);
    EXPECT_EQ(0.5, axis.texScale);
    ASSERT_NE(0u, axis.d);
    EXPECT_EQ(5, BlitAxisExactTexel(axis, 0));
    EXPECT_EQ(6, BlitAxisExactTexel(axis, 1));
    EXPECT_EQ(6, BlitAxisExactTexel(axis, 2));
    EXPECT_EQ(7, BlitAxisExactTexel(axis, 3));

    // Without exact, or with more written texels than the maximum, only the float mapping.
    EXPECT_EQ(0u,
              rx::GetBlitAxis(2, 4, 16, false, 4, 8, 32, false, 5, 9, false, kMaxExactDstCount).d);
    EXPECT_EQ(0u, rx::GetBlitAxis(2, 4, 16, false, 4, 8, 32, false, 5, 9, true, 3).d);
    EXPECT_NE(0u, rx::GetBlitAxis(2, 4, 16, false, 4, 8, 32, false, 5, 9, true, 4).d);
    EXPECT_NE(0u, rx::GetBlitAxis(2, 4, 16, false, 4, 8, 32, false, 5, 9, true,
                                  std::numeric_limits<uint32_t>::max())
                      .d);
}

// Test that GetBlitGeometry computes the axes for the written destination pixels, takes the flips
// from the framebuffers, which flip only the y axis, and flips each subresource by its own level
// size.
TEST(BlitGeometryTest, GetBlitGeometry)
{
    testing::NiceMock<BlitFramebufferImpl> unflipped(false);
    testing::NiceMock<BlitFramebufferImpl> flipped(true);

    // Magnify by 2 from source pixels [2, 6) to destination pixels [4, 12), of which [5, 9) are
    // written, in both axes.
    gl::BlitRanges ranges;
    ranges.callSrcArea = gl::Rectangle(2, 2, 4, 4);
    ranges.callDstArea = gl::Rectangle(4, 4, 8, 8);
    ranges.dstScissor  = gl::Rectangle(5, 5, 4, 4);
    ranges.mask        = GL_COLOR_BUFFER_BIT;
    ranges.filter      = GL_NEAREST;

    rx::BlitGeometry geometry =
        rx::GetBlitGeometry(ranges, unflipped, gl::Extents(16, 16, 1), unflipped,
                            gl::Extents(32, 32, 1), GL_NEAREST, kMaxExactDstCount);
    ExpectBlitAxis(geometry.x, 5, 9, 2.75, 0.5);
    ExpectBlitAxis(geometry.y, 5, 9, 2.75, 0.5);

    // A flipped source of level height 16.
    geometry = rx::GetBlitGeometry(ranges, flipped, gl::Extents(16, 16, 1), unflipped,
                                   gl::Extents(32, 32, 1), GL_NEAREST, kMaxExactDstCount);
    ExpectBlitAxis(geometry.x, 5, 9, 2.75, 0.5);
    ExpectBlitAxis(geometry.y, 5, 9, 13.25, -0.5);

    // A flipped destination of level height 32.
    geometry = rx::GetBlitGeometry(ranges, unflipped, gl::Extents(16, 16, 1), flipped,
                                   gl::Extents(32, 32, 1), GL_NEAREST, kMaxExactDstCount);
    ExpectBlitAxis(geometry.x, 5, 9, 2.75, 0.5);
    ExpectBlitAxis(geometry.y, 23, 27, 4.25, -0.5);

    // Both flipped, with level heights that differ from the widths.
    geometry = rx::GetBlitGeometry(ranges, flipped, gl::Extents(16, 10, 1), flipped,
                                   gl::Extents(32, 12, 1), GL_NEAREST, kMaxExactDstCount);
    ExpectBlitAxis(geometry.x, 5, 9, 2.75, 0.5);
    ExpectBlitAxis(geometry.y, 3, 7, 5.75, 0.5);
    ASSERT_NE(0u, geometry.x.d);
    ASSERT_NE(0u, geometry.y.d);
    EXPECT_EQ(2, BlitAxisExactTexel(geometry.x, 0));
    EXPECT_EQ(4, BlitAxisExactTexel(geometry.x, 3));
    EXPECT_EQ(5, BlitAxisExactTexel(geometry.y, 0));
    EXPECT_EQ(7, BlitAxisExactTexel(geometry.y, 3));
}

// Test that GetBlitGeometry gives GL_NEAREST the exact mapping in both axes, and GL_LINEAR only in
// the axes in which the blit doesn't scale, flipped or not, as no filtering is applied there
// (OpenGL ES 3.0 specification, section 4.3.3), for at most maxExactDstCount destination texels.
TEST(BlitGeometryTest, GetBlitGeometryExactAxes)
{
    testing::NiceMock<BlitFramebufferImpl> unflipped(false);
    testing::NiceMock<BlitFramebufferImpl> flipped(true);
    const gl::Extents srcLevelSize(16, 16, 1);
    const gl::Extents dstLevelSize(32, 32, 1);

    // Scaled in both axes.
    gl::BlitRanges ranges;
    ranges.callSrcArea = gl::Rectangle(2, 2, 4, 4);
    ranges.callDstArea = gl::Rectangle(4, 4, 8, 8);
    ranges.dstScissor  = gl::Rectangle(5, 5, 4, 4);
    ranges.mask        = GL_COLOR_BUFFER_BIT;
    ranges.filter      = GL_LINEAR;

    rx::BlitGeometry geometry = rx::GetBlitGeometry(ranges, unflipped, srcLevelSize, unflipped,
                                                    dstLevelSize, GL_NEAREST, kMaxExactDstCount);
    EXPECT_NE(0u, geometry.x.d);
    EXPECT_NE(0u, geometry.y.d);
    geometry = rx::GetBlitGeometry(ranges, unflipped, srcLevelSize, unflipped, dstLevelSize,
                                   GL_LINEAR, kMaxExactDstCount);
    EXPECT_EQ(0u, geometry.x.d);
    EXPECT_EQ(0u, geometry.y.d);

    // Unscaled in x, from source pixels [8, 0), flipped, to destination pixels [4, 12), of which
    // [5, 9) are written, and scaled in y.
    ranges.callSrcArea = gl::Rectangle(8, 2, -8, 4);
    geometry = rx::GetBlitGeometry(ranges, unflipped, srcLevelSize, unflipped, dstLevelSize,
                                   GL_LINEAR, kMaxExactDstCount);
    ASSERT_NE(0u, geometry.x.d);
    EXPECT_EQ(0u, geometry.y.d);
    EXPECT_EQ(6, BlitAxisExactTexel(geometry.x, 0));
    EXPECT_EQ(3, BlitAxisExactTexel(geometry.x, 3));

    // Unscaled in y, from a flipped source to a flipped destination, and scaled in x.
    ranges.callSrcArea = gl::Rectangle(2, 3, 4, 8);
    geometry = rx::GetBlitGeometry(ranges, flipped, srcLevelSize, flipped, dstLevelSize, GL_LINEAR,
                                   kMaxExactDstCount);
    EXPECT_EQ(0u, geometry.x.d);
    ASSERT_NE(0u, geometry.y.d);
    // Destination texel 23 is GL pixel 8, which reads GL pixel 7, texel 8 of the source.
    EXPECT_EQ(23, geometry.y.dstBegin);
    EXPECT_EQ(8, BlitAxisExactTexel(geometry.y, 0));
    EXPECT_EQ(11, BlitAxisExactTexel(geometry.y, 3));

    // More written texels than the maximum.
    geometry =
        rx::GetBlitGeometry(ranges, flipped, srcLevelSize, flipped, dstLevelSize, GL_NEAREST, 3);
    EXPECT_EQ(0u, geometry.x.d);
    EXPECT_EQ(0u, geometry.y.d);
}

// Test that IsBlitUnscaledAndUnflipped accepts the blits that map each destination texel to the
// source texel at the same offset, flipped or not, and only those.
TEST(BlitGeometryTest, IsBlitUnscaledAndUnflipped)
{
    rx::BlitGeometry geometry;
    gl::Offset srcOrigin;
    // Scaled in x.
    geometry.x = rx::GetBlitAxis(3, 5, 8, false, 1, 4, 6, false, 2, 5, true, kMaxExactDstCount);
    geometry.y = rx::GetBlitAxis(0, 4, 4, false, 2, 4, 6, false, 2, 6, true, kMaxExactDstCount);
    EXPECT_FALSE(rx::IsBlitUnscaledAndUnflipped(geometry, &srcOrigin));

    // Source rows [0, 4) of a source flipped with level size 4 to destination rows [2, 6) of a
    // destination flipped with level size 8: texels [2, 6) read texels [0, 4).
    geometry.x = rx::GetBlitAxis(3, 4, 8, false, 1, 4, 6, false, 2, 5, true, kMaxExactDstCount);
    geometry.y = rx::GetBlitAxis(0, 4, 4, true, 2, 4, 8, true, 2, 6, true, kMaxExactDstCount);
    ASSERT_TRUE(rx::IsBlitUnscaledAndUnflipped(geometry, &srcOrigin));
    EXPECT_EQ(4, srcOrigin.x);
    EXPECT_EQ(0, srcOrigin.y);
    EXPECT_EQ(gl::Rectangle(2, 2, 3, 4), geometry.dstScissor());

    // Without the exact mapping.
    geometry.y = rx::GetBlitAxis(0, 4, 4, true, 2, 4, 8, true, 2, 6, false, kMaxExactDstCount);
    EXPECT_FALSE(rx::IsBlitUnscaledAndUnflipped(geometry, &srcOrigin));

    // Only the source flipped.
    geometry.y = rx::GetBlitAxis(0, 4, 4, true, 2, 4, 8, false, 2, 6, true, kMaxExactDstCount);
    EXPECT_FALSE(rx::IsBlitUnscaledAndUnflipped(geometry, &srcOrigin));
}

}  // anonymous namespace
