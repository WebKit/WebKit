//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// BlitRanges_unittest:
//   Unit tests for the blit ranges defined in BlitRanges.h
//

#include "libANGLE/BlitRanges.h"

#include <algorithm>
#include <limits>

#include <gtest/gtest.h>

namespace
{

// Test GetBlitWrittenRange against the sample points computed in floating point, which is exact
// for small rectangles, and for rectangles with extents and coordinates near the limits of GLint.
TEST(BlitRangesTest, GetBlitWrittenRange)
{
    constexpr int kSrcSize = 5;
    constexpr int kDstSize = 12;
    for (int srcStart = -4; srcStart <= 8; ++srcStart)
    {
        for (int srcExtent = -7; srcExtent <= 7; ++srcExtent)
        {
            for (int dstStart = -4; dstStart <= 14; ++dstStart)
            {
                for (int dstExtent = -9; dstExtent <= 9; ++dstExtent)
                {
                    if (srcExtent == 0 || dstExtent == 0)
                    {
                        continue;
                    }
                    int expectedBegin = 0;
                    int expectedEnd   = 0;
                    for (int g = std::min(dstStart, dstStart + dstExtent);
                         g < std::max(dstStart, dstStart + dstExtent); ++g)
                    {
                        const double samplePoint =
                            srcStart + (g + 0.5 - dstStart) * srcExtent / dstExtent;
                        if (g < 0 || g >= kDstSize || samplePoint < 0 || samplePoint >= kSrcSize)
                        {
                            continue;
                        }
                        if (expectedBegin == expectedEnd)
                        {
                            expectedBegin = g;
                        }
                        else
                        {
                            // The written pixels are contiguous.
                            ASSERT_EQ(expectedEnd, g);
                        }
                        expectedEnd = g + 1;
                    }
                    int begin = -1;
                    int end   = -1;
                    ASSERT_TRUE(gl::GetBlitWrittenRange(srcStart, srcExtent, kSrcSize, dstStart,
                                                        dstExtent, kDstSize, &begin, &end));
                    EXPECT_EQ(expectedBegin, begin)
                        << srcStart << " " << srcExtent << " " << dstStart << " " << dstExtent;
                    EXPECT_EQ(expectedEnd, end)
                        << srcStart << " " << srcExtent << " " << dstStart << " " << dstExtent;
                }
            }
        }
    }

    constexpr int kMax = std::numeric_limits<int>::max();
    constexpr int kMin = std::numeric_limits<int>::min();
    int begin          = -1;
    int end            = -1;

    // Minify by 2: the sample point of pixel 0 is the first edge of the source, which is read, and
    // that of pixel 6 is the last edge, which isn't.
    ASSERT_TRUE(gl::GetBlitWrittenRange(-1, 16, 12, 0, 8, 40, &begin, &end));
    EXPECT_EQ(0, begin);
    EXPECT_EQ(6, end);
    // Minify by 2: the sample point of pixel 1 is -1, and that of pixel 2 is 1.
    ASSERT_TRUE(gl::GetBlitWrittenRange(-2, 16, 13, 1, 8, 40, &begin, &end));
    EXPECT_EQ(2, begin);
    EXPECT_EQ(8, end);

    // Same size, with extents of kMax.
    ASSERT_TRUE(gl::GetBlitWrittenRange(-kMax + 47, kMax, 12, -kMax + 47, kMax, 32, &begin, &end));
    EXPECT_EQ(0, begin);
    EXPECT_EQ(12, end);
    // As above, with only the destination reversed, so that nothing is written.
    ASSERT_TRUE(gl::GetBlitWrittenRange(-kMax + 47, kMax, 12, 47, -kMax, 32, &begin, &end));
    EXPECT_EQ(begin, end);
    // Minify kMax pixels to one, whose sample point is 5.5.
    ASSERT_TRUE(gl::GetBlitWrittenRange(-1073741818, kMax, 12, 0, 1, 32, &begin, &end));
    EXPECT_EQ(0, begin);
    EXPECT_EQ(1, end);
    // Minify kMax pixels to 24, whose sample points are all negative.
    ASSERT_TRUE(gl::GetBlitWrittenRange(-2147483000, kMax, 9, 0, 24, 24, &begin, &end));
    EXPECT_EQ(begin, end);

    // 2 * srcStart * dstExtent is 2^63, which overflows.
    EXPECT_FALSE(gl::GetBlitWrittenRange(kMin, 1, 12, kMax, kMin, 32, &begin, &end));
}

// Test that ComputeBlitRanges keeps the call, intersects the written range with the scissor only
// if the scissor test is enabled, and writes nothing for empty source rectangles and overflows.
TEST(BlitRangesTest, ComputeBlitRanges)
{
    const gl::Extents kReadSize(5, 6, 1);
    const gl::Extents kDrawSize(12, 10, 1);
    const gl::Rectangle kScissor(3, 1, 4, 20);

    // Magnify by 2 in x and reverse in y: source columns [-1, 4) to destination columns [0, 10),
    // of which [2, 10) have their sample point in the read framebuffer, and source rows [4, 7)
    // to destination rows [9, 3), of which [5, 9) have.
    const gl::Rectangle kSrcArea(-1, 4, 5, 3);
    const gl::Rectangle kDstArea(0, 9, 10, -6);
    gl::BlitRanges ranges =
        gl::ComputeBlitRanges(kSrcArea, kDstArea, kReadSize, kDrawSize, false, kScissor,
                              GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_LINEAR);
    EXPECT_EQ(kSrcArea, ranges.callSrcArea);
    EXPECT_EQ(kDstArea, ranges.callDstArea);
    EXPECT_EQ(gl::Rectangle(2, 5, 8, 4), ranges.dstScissor);
    EXPECT_EQ(static_cast<GLbitfield>(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT), ranges.mask);
    EXPECT_EQ(static_cast<GLenum>(GL_LINEAR), ranges.filter);

    // The scissor cuts the columns to [3, 7) and doesn't cut the rows.
    ranges = gl::ComputeBlitRanges(kSrcArea, kDstArea, kReadSize, kDrawSize, true, kScissor,
                                   GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_EQ(gl::Rectangle(3, 5, 4, 4), ranges.dstScissor);
    EXPECT_EQ(static_cast<GLbitfield>(GL_COLOR_BUFFER_BIT), ranges.mask);
    EXPECT_EQ(static_cast<GLenum>(GL_NEAREST), ranges.filter);

    // The draw framebuffer cuts the columns to [2, 6).
    ranges = gl::ComputeBlitRanges(kSrcArea, kDstArea, kReadSize, gl::Extents(6, 10, 1), false,
                                   kScissor, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_EQ(gl::Rectangle(2, 5, 4, 4), ranges.dstScissor);

    // A scissor outside the written range.
    ranges = gl::ComputeBlitRanges(kSrcArea, kDstArea, kReadSize, kDrawSize, true,
                                   gl::Rectangle(10, 0, 2, 10), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_TRUE(ranges.dstScissor.empty());

    // An empty source rectangle.
    ranges = gl::ComputeBlitRanges(gl::Rectangle(1, 1, 0, 3), kDstArea, kReadSize, kDrawSize, false,
                                   kScissor, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_TRUE(ranges.dstScissor.empty());
    EXPECT_EQ(gl::Rectangle(1, 1, 0, 3), ranges.callSrcArea);

    // No sample point in the read framebuffer.
    ranges = gl::ComputeBlitRanges(gl::Rectangle(5, 0, 2, 6), kDstArea, kReadSize, kDrawSize, false,
                                   kScissor, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_TRUE(ranges.dstScissor.empty());

    // The arithmetic of the y axis overflows.
    constexpr int kMax = std::numeric_limits<int>::max();
    constexpr int kMin = std::numeric_limits<int>::min();
    ranges = gl::ComputeBlitRanges(gl::Rectangle(0, kMin, 5, 1), gl::Rectangle(0, kMax, 10, kMin),
                                   kReadSize, kDrawSize, false, kScissor, GL_COLOR_BUFFER_BIT,
                                   GL_NEAREST);
    EXPECT_TRUE(ranges.dstScissor.empty());
}

}  // anonymous namespace
