//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Helpers shared by OES_shader_multisample_interpolation tests.

#ifndef TESTS_GL_TESTS_SHADER_MULTISAMPLE_INTERPOLATION_H_
#define TESTS_GL_TESTS_SHADER_MULTISAMPLE_INTERPOLATION_H_

#include <cstddef>
#include <string>

namespace angle
{
void BuildManySampleVaryingsShaders(size_t numVaryings,
                                    const char *behavior,
                                    std::string *vsOut,
                                    std::string *fsOut);
}  // namespace angle

#endif  // TESTS_GL_TESTS_SHADER_MULTISAMPLE_INTERPOLATION_H_
