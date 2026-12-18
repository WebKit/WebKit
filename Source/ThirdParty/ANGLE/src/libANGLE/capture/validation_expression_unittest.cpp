//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// validation_expression_unittest.cpp:
//   Unit tests for ANGLE_CAPTURE_VALIDATION_EXPR evaluation via ANGLE's preprocessor parser.
//

#include "libANGLE/capture/validation_expression.h"

#include <gtest/gtest.h>

#include <limits>
#include <string>

namespace angle
{
namespace
{

// Verify the canonical frame/call range and modulo expression documented in restricted_traces.
TEST(ValidationExpressionTest, DocumentedCaptureReplayFilter)
{
    const std::string expr =
        "((frame == 2) && (call < 1189) && (call > 1100) && ((call % 5) == 0))";

    EXPECT_TRUE(EvaluateValidationExpression(expr, 2, 1105));
    EXPECT_TRUE(EvaluateValidationExpression(expr, 2, 1185));
    EXPECT_FALSE(EvaluateValidationExpression(expr, 2, 1104));
    EXPECT_FALSE(EvaluateValidationExpression(expr, 2, 1100));
    EXPECT_FALSE(EvaluateValidationExpression(expr, 2, 1189));
    EXPECT_FALSE(EvaluateValidationExpression(expr, 1, 1105));
}

// Verify inclusive >= and <= frame range comparisons combined with call equality and modulo.
TEST(ValidationExpressionTest, FrameRangeAndModuloFilter)
{
    const std::string expr =
        "(call == 2) && (frame >= 100) && (frame <= 120) && ((frame % 10) == 0)";

    EXPECT_TRUE(EvaluateValidationExpression(expr, 100, 2));
    EXPECT_TRUE(EvaluateValidationExpression(expr, 110, 2));
    EXPECT_TRUE(EvaluateValidationExpression(expr, 120, 2));
    EXPECT_FALSE(EvaluateValidationExpression(expr, 115, 2));
    EXPECT_FALSE(EvaluateValidationExpression(expr, 110, 3));
}

// Verify boolean, arithmetic, bitwise, shift, unary, precedence, and counter boundary behavior.
TEST(ValidationExpressionTest, OperatorsPrecedenceAndBoundaries)
{
    EXPECT_TRUE(EvaluateValidationExpression("frame == 1 || frame == 2 && call == 5", 1, 99));
    EXPECT_FALSE(EvaluateValidationExpression("frame == 1 || frame == 2 && call == 5", 2, 99));
    EXPECT_TRUE(EvaluateValidationExpression("frame == 2 && call > 100 && call % 5 == 0", 2, 105));
    EXPECT_TRUE(EvaluateValidationExpression("!(frame == 2) && (frame != 2)", 1, 10));

    // Arithmetic expressions follow positive (> 0) result semantics.
    EXPECT_TRUE(EvaluateValidationExpression("call - 10", 1, 15));
    EXPECT_FALSE(EvaluateValidationExpression("call - 10", 1, 10));
    EXPECT_FALSE(EvaluateValidationExpression("call - 10", 1, 5));
    EXPECT_TRUE(EvaluateValidationExpression("(frame * 10 + call / 4) == 23", 2, 15));
    EXPECT_TRUE(EvaluateValidationExpression("(-frame + 5) == 3", 2, 1));

    // Bitwise, shifts, hex/octal literals, zero and INT32_MAX boundaries.
    EXPECT_TRUE(EvaluateValidationExpression("(call & 0xf) == 0", 1, 32));
    EXPECT_TRUE(EvaluateValidationExpression("((call | 1) ^ 3) == 2", 1, 0));
    EXPECT_FALSE(EvaluateValidationExpression("~0", 0, 0));
    EXPECT_TRUE(EvaluateValidationExpression("((1 << frame) >> 1) == 2", 2, 1));
    EXPECT_TRUE(EvaluateValidationExpression("call == 010 && frame == 0", 0, 8));
    EXPECT_TRUE(EvaluateValidationExpression("frame == 0x7fffffff",
                                             std::numeric_limits<uint32_t>::max(), 0));
}

// Verify short-circuit && and || evaluation skips division-by-zero and shift errors in dead
// branches.
TEST(ValidationExpressionTest, ShortCircuitSkipsDeadBranchErrors)
{
    EXPECT_FALSE(EvaluateValidationExpression("(frame != 0) && ((100 / frame) == 50)", 0, 1));
    EXPECT_TRUE(EvaluateValidationExpression("(frame == 0) || ((100 / frame) == 50)", 0, 1));
    EXPECT_FALSE(EvaluateValidationExpression("(frame != 0) && ((1 << 32) != 0)", 0, 1));
}

// Verify malformed syntax, unknown identifiers, floats, overflow, directives, bad shifts, and
// division by zero return false.
TEST(ValidationExpressionTest, RejectsInvalidExpressions)
{
    EXPECT_FALSE(EvaluateValidationExpression("", 1, 1));
    EXPECT_FALSE(EvaluateValidationExpression("   ", 1, 1));
    EXPECT_FALSE(EvaluateValidationExpression("(frame == 2", 2, 1));
    EXPECT_FALSE(EvaluateValidationExpression("frame = 2", 2, 1));
    EXPECT_FALSE(EvaluateValidationExpression("frame == 2;", 2, 1));
    EXPECT_FALSE(EvaluateValidationExpression("unknown_var == 1", 1, 1));
    EXPECT_FALSE(EvaluateValidationExpression("frame_index == 2", 2, 1));
    EXPECT_FALSE(EvaluateValidationExpression("defined(frame)", 1, 1));
    EXPECT_FALSE(EvaluateValidationExpression("frame == 1 call == 1", 1, 1));
    EXPECT_FALSE(EvaluateValidationExpression("1.5 > 1", 1, 1));
    EXPECT_FALSE(EvaluateValidationExpression("#define foo 1\nfoo", 1, 1));
    EXPECT_FALSE(EvaluateValidationExpression("frame == 2147483648", 1, 1));
    EXPECT_FALSE(EvaluateValidationExpression("10 / 0", 1, 1));
    EXPECT_FALSE(EvaluateValidationExpression("10 % 0", 1, 1));
    EXPECT_FALSE(EvaluateValidationExpression("1 << 32", 1, 1));
}

}  // namespace
}  // namespace angle
