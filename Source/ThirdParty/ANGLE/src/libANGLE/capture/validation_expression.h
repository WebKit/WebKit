//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// validation_expression.h:
//   Evaluates frame-capture validation checkpoint expressions (ANGLE_CAPTURE_VALIDATION_EXPR)
//   using ANGLE's built-in preprocessor constant-expression parser.
//

#ifndef LIBANGLE_CAPTURE_VALIDATION_EXPRESSION_H_
#define LIBANGLE_CAPTURE_VALIDATION_EXPRESSION_H_

#include <cstddef>
#include <cstdint>
#include <string>

namespace angle
{

// Evaluates a C-style 32-bit signed integer/boolean expression over `frame` and `call` counters
// (for example: `((frame == 2) && (call < 1189) && (call > 1100) && ((call % 5) == 0))`).
// Counters exceeding INT32_MAX are clamped to INT32_MAX.
// Returns true if the expression is valid and evaluates to a positive (> 0) integer.
bool EvaluateValidationExpression(const std::string &expression,
                                  uint32_t frameIndex,
                                  size_t callCount);

}  // namespace angle

#endif  // LIBANGLE_CAPTURE_VALIDATION_EXPRESSION_H_
