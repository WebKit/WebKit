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

// Test that GetBlitAxis flips a source or a destination by its own level size, and maps the centers
// of the destination texels to the source coordinates of the call.
TEST(BlitGeometryTest, GetBlitAxis)
{
    // Magnify by 2 from source pixels [2, 6) to destination pixels [4, 12), of which [5, 9) are
    // written.
    rx::BlitAxis axis = rx::GetBlitAxis(2, 4, 16, false, 4, 8, 32, false, 5, 9);
    EXPECT_EQ(5, axis.dstBegin);
    EXPECT_EQ(9, axis.dstEnd);
    EXPECT_EQ(2.75, axis.texOffset);
    EXPECT_EQ(0.5, axis.texScale);

    // A flipped source of level size 16: the source coordinate c is 16 - c in texels.
    axis = rx::GetBlitAxis(2, 4, 16, true, 4, 8, 32, false, 5, 9);
    EXPECT_EQ(5, axis.dstBegin);
    EXPECT_EQ(9, axis.dstEnd);
    EXPECT_EQ(13.25, axis.texOffset);
    EXPECT_EQ(-0.5, axis.texScale);

    // A flipped destination of level size 32: GL pixel g is texel 31 - g, so texel 23 is the first
    // written, and it is GL pixel 8.
    axis = rx::GetBlitAxis(2, 4, 16, false, 4, 8, 32, true, 5, 9);
    EXPECT_EQ(23, axis.dstBegin);
    EXPECT_EQ(27, axis.dstEnd);
    EXPECT_EQ(4.25, axis.texOffset);
    EXPECT_EQ(-0.5, axis.texScale);

    // Both flipped, with other level sizes.
    axis = rx::GetBlitAxis(2, 4, 10, true, 4, 8, 12, true, 5, 9);
    EXPECT_EQ(3, axis.dstBegin);
    EXPECT_EQ(7, axis.dstEnd);
    EXPECT_EQ(5.75, axis.texOffset);
    EXPECT_EQ(0.5, axis.texScale);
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

    rx::BlitGeometry geometry = rx::GetBlitGeometry(ranges, unflipped, gl::Extents(16, 16, 1),
                                                    unflipped, gl::Extents(32, 32, 1));
    ExpectBlitAxis(geometry.x, 5, 9, 2.75, 0.5);
    ExpectBlitAxis(geometry.y, 5, 9, 2.75, 0.5);

    // A flipped source of level height 16.
    geometry = rx::GetBlitGeometry(ranges, flipped, gl::Extents(16, 16, 1), unflipped,
                                   gl::Extents(32, 32, 1));
    ExpectBlitAxis(geometry.x, 5, 9, 2.75, 0.5);
    ExpectBlitAxis(geometry.y, 5, 9, 13.25, -0.5);

    // A flipped destination of level height 32.
    geometry = rx::GetBlitGeometry(ranges, unflipped, gl::Extents(16, 16, 1), flipped,
                                   gl::Extents(32, 32, 1));
    ExpectBlitAxis(geometry.x, 5, 9, 2.75, 0.5);
    ExpectBlitAxis(geometry.y, 23, 27, 4.25, -0.5);

    // Both flipped, with level heights that differ from the widths.
    geometry = rx::GetBlitGeometry(ranges, flipped, gl::Extents(16, 10, 1), flipped,
                                   gl::Extents(32, 12, 1));
    ExpectBlitAxis(geometry.x, 5, 9, 2.75, 0.5);
    ExpectBlitAxis(geometry.y, 3, 7, 5.75, 0.5);
}

// Test that IsBlitUnscaledAndUnflipped accepts the blits that map each destination texel to the
// source texel at the same offset, flipped or not, and only those.
TEST(BlitGeometryTest, IsBlitUnscaledAndUnflipped)
{
    rx::BlitGeometry geometry;
    gl::Offset srcOrigin;
    // Scaled in x.
    geometry.x = rx::GetBlitAxis(3, 5, 8, false, 1, 4, 6, false, 2, 5);
    geometry.y = rx::GetBlitAxis(0, 4, 4, false, 2, 4, 6, false, 2, 6);
    EXPECT_FALSE(rx::IsBlitUnscaledAndUnflipped(geometry, &srcOrigin));

    // Source rows [0, 4) of a source flipped with level size 4 to destination rows [2, 6) of a
    // destination flipped with level size 8: texels [2, 6) read texels [0, 4).
    geometry.x = rx::GetBlitAxis(3, 4, 8, false, 1, 4, 6, false, 2, 5);
    geometry.y = rx::GetBlitAxis(0, 4, 4, true, 2, 4, 8, true, 2, 6);
    ASSERT_TRUE(rx::IsBlitUnscaledAndUnflipped(geometry, &srcOrigin));
    EXPECT_EQ(4, srcOrigin.x);
    EXPECT_EQ(0, srcOrigin.y);
    EXPECT_EQ(gl::Rectangle(2, 2, 3, 4), geometry.dstScissor());

    // Only the source flipped.
    geometry.y = rx::GetBlitAxis(0, 4, 4, true, 2, 4, 8, false, 2, 6);
    EXPECT_FALSE(rx::IsBlitUnscaledAndUnflipped(geometry, &srcOrigin));
}

}  // anonymous namespace
