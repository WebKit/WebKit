//
// Copyright 2017 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// LinkAndRelinkFailureTest:
//   Link and relink failure tests for rendering pipeline and compute pipeline.

#include <algorithm>
#include <sstream>
#include <string>
#include <vector>
#include "test_utils/ANGLETest.h"
#include "test_utils/gl_raii.h"

using namespace angle;

namespace
{

class LinkAndRelinkTest : public ANGLETest<>
{
  protected:
    LinkAndRelinkTest() {}
};

class LinkAndRelinkTestES3 : public ANGLETest<>
{
  protected:
    LinkAndRelinkTestES3() {}
};

class LinkAndRelinkTestES31 : public ANGLETest<>
{
  protected:
    LinkAndRelinkTestES31() {}
};

// Test destruction of a context with a pending relink of the current in-use
// program.
TEST_P(LinkAndRelinkTest, DestructionWithPendingRelink)
{
    constexpr char kVS[] = "void main() {}";
    constexpr char kFS[] = "void main() {}";

    GLuint vs = CompileShader(GL_VERTEX_SHADER, kVS);
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, kFS);

    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);

    glLinkProgram(program);
    glUseProgram(program);
    glLinkProgram(program);
    EXPECT_GL_NO_ERROR();
}

// When a program link or relink fails, if you try to install the unsuccessfully
// linked program (via UseProgram) and start rendering or dispatch compute,
// We can not always report INVALID_OPERATION for rendering/compute pipeline.
// The result depends on the previous state: Whether a valid program is
// installed in current GL state before the link.
// If a program successfully relinks when it is in use, the program might
// change from a rendering program to a compute program in theory,
// or vice versa.

// When program link fails and no valid rendering program is installed in the GL
// state before the link, it should report an error for UseProgram
TEST_P(LinkAndRelinkTest, RenderingProgramFailsWithoutProgramInstalled)
{
    glUseProgram(0);
    GLuint program = glCreateProgram();

    glLinkProgram(program);
    GLint linkStatus;
    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_FALSE(linkStatus);

    glUseProgram(program);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();
}

// When program link or relink fails and a valid rendering program is installed
// in the GL state before the link, using the failed program via UseProgram
// should report an error, but starting rendering should succeed.
// However, dispatching compute always fails.
TEST_P(LinkAndRelinkTest, RenderingProgramFailsWithProgramInstalled)
{
    // Install a render program in current GL state via UseProgram, then render.
    // It should succeed.
    constexpr char kVS[] = "void main() {}";
    constexpr char kFS[] = "void main() {}";

    GLuint program = glCreateProgram();

    GLuint vs = CompileShader(GL_VERTEX_SHADER, kVS);
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, kFS);

    EXPECT_NE(0u, vs);
    EXPECT_NE(0u, fs);

    glAttachShader(program, vs);
    glDeleteShader(vs);

    glAttachShader(program, fs);
    glDeleteShader(fs);

    glLinkProgram(program);

    GLint linkStatus;
    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_TRUE(linkStatus);

    EXPECT_GL_NO_ERROR();

    glUseProgram(program);
    EXPECT_GL_NO_ERROR();
    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();

    glDispatchCompute(8, 4, 2);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // Link failure, and a valid program has been installed in the GL state.
    GLuint programNull = glCreateProgram();

    glLinkProgram(programNull);
    glGetProgramiv(programNull, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_FALSE(linkStatus);

    // Starting rendering should succeed.
    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();

    glDispatchCompute(8, 4, 2);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // Using the unsuccessfully linked program should report an error.
    glUseProgram(programNull);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // Using the unsuccessfully linked program, that program should not
    // replace the program binary residing in the GL state. It will not make
    // the installed program invalid either, like what UseProgram(0) can do.
    // So, starting rendering should succeed.
    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();

    glDispatchCompute(8, 4, 2);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // We try to relink the installed program, but make it fail.

    // No vertex shader, relink fails.
    glDetachShader(program, vs);
    glLinkProgram(program);
    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_FALSE(linkStatus);
    EXPECT_GL_NO_ERROR();

    // Starting rendering should succeed.
    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();

    glDispatchCompute(8, 4, 2);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // Using the unsuccessfully relinked program should report an error.
    glUseProgram(program);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // Using the unsuccessfully relinked program, that program should not
    // replace the program binary residing in the GL state. It will not make
    // the installed program invalid either, like what UseProgram(0) can do.
    // So, starting rendering should succeed.
    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();

    glDispatchCompute(8, 4, 2);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

// Tests uniform default values.
TEST_P(LinkAndRelinkTest, UniformDefaultValues)
{
    // TODO(anglebug.com/42262609): Understand why rectangle texture CLs made this fail.
    ANGLE_SKIP_TEST_IF(IsOzone() && IsIntel());
    constexpr char kFS[] = R"(precision mediump float;
uniform vec4 u_uniform;

bool isZero(vec4 value) {
    return value == vec4(0,0,0,0);
}

void main()
{
    gl_FragColor = isZero(u_uniform) ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1);
})";

    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), kFS);
    glUseProgram(program);

    drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);

    GLint loc = glGetUniformLocation(program, "u_uniform");
    ASSERT_NE(-1, loc);
    glUniform4f(loc, 0.1f, 0.2f, 0.3f, 0.4f);

    drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    glLinkProgram(program);
    ASSERT_GL_NO_ERROR();

    drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
}

// When program link fails and no valid compute program is installed in the GL
// state before the link, it should report an error for UseProgram and
// DispatchCompute.
TEST_P(LinkAndRelinkTestES31, ComputeProgramFailsWithoutProgramInstalled)
{
    glUseProgram(0);
    GLuint program = glCreateProgram();

    glLinkProgram(program);
    GLint linkStatus;
    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_FALSE(linkStatus);

    glUseProgram(program);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    glDispatchCompute(8, 4, 2);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

// When program link or relink fails and a valid compute program is installed in
// the GL state before the link, using the failed program via UseProgram should
// report an error, but dispatching compute should succeed.
TEST_P(LinkAndRelinkTestES31, ComputeProgramFailsWithProgramInstalled)
{
    // Install a compute program in the GL state via UseProgram, then dispatch
    // compute. It should succeed.
    constexpr char kCS[] =
        R"(#version 310 es
        layout(local_size_x=1) in;
        void main()
        {
        })";

    GLuint program = glCreateProgram();

    GLuint cs = CompileShader(GL_COMPUTE_SHADER, kCS);
    EXPECT_NE(0u, cs);

    glAttachShader(program, cs);
    glDeleteShader(cs);

    glLinkProgram(program);
    GLint linkStatus;
    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_TRUE(linkStatus);

    EXPECT_GL_NO_ERROR();

    glUseProgram(program);
    EXPECT_GL_NO_ERROR();
    glDispatchCompute(8, 4, 2);
    EXPECT_GL_NO_ERROR();

    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();

    // Link failure, and a valid program has been installed in the GL state.
    GLuint programNull = glCreateProgram();

    glLinkProgram(programNull);
    glGetProgramiv(programNull, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_FALSE(linkStatus);

    // Dispatching compute should succeed.
    glDispatchCompute(8, 4, 2);
    EXPECT_GL_NO_ERROR();

    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();

    // Using the unsuccessfully linked program should report an error.
    glUseProgram(programNull);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // Using the unsuccessfully linked program, that program should not
    // replace the program binary residing in the GL state. It will not make
    // the installed program invalid either, like what UseProgram(0) can do.
    // So, dispatching compute should succeed.
    glDispatchCompute(8, 4, 2);
    EXPECT_GL_NO_ERROR();

    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();

    // We try to relink the installed program, but make it fail.

    // No compute shader, relink fails.
    glDetachShader(program, cs);
    glLinkProgram(program);
    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_FALSE(linkStatus);
    EXPECT_GL_NO_ERROR();

    // Dispatching compute should succeed.
    glDispatchCompute(8, 4, 2);
    EXPECT_GL_NO_ERROR();

    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();

    // Using the unsuccessfully relinked program should report an error.
    glUseProgram(program);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // Using the unsuccessfully relinked program, that program should not
    // replace the program binary residing in the GL state. It will not make
    // the installed program invalid either, like what UseProgram(0) can do.
    // So, dispatching compute should succeed.
    glDispatchCompute(8, 4, 2);
    EXPECT_GL_NO_ERROR();

    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();
}

// If you compile and link a compute program successfully and use the program,
// then dispatching compute and rendering can succeed (with undefined behavior).
// If you relink the compute program to a rendering program when it is in use,
// then dispatching compute will fail, but starting rendering can succeed.
TEST_P(LinkAndRelinkTestES31, RelinkProgramSucceedsFromComputeToRendering)
{
    constexpr char kCS[] = R"(#version 310 es
layout(local_size_x=1) in;
void main()
{
})";

    GLuint program = glCreateProgram();

    GLuint cs = CompileShader(GL_COMPUTE_SHADER, kCS);
    EXPECT_NE(0u, cs);

    glAttachShader(program, cs);
    glDeleteShader(cs);

    glLinkProgram(program);
    glDetachShader(program, cs);
    GLint linkStatus;
    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_TRUE(linkStatus);

    EXPECT_GL_NO_ERROR();

    glUseProgram(program);
    EXPECT_GL_NO_ERROR();
    glDispatchCompute(8, 4, 2);
    EXPECT_GL_NO_ERROR();

    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();

    constexpr char kVS[] = "void main() {}";
    constexpr char kFS[] = "void main() {}";

    GLuint vs = CompileShader(GL_VERTEX_SHADER, kVS);
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, kFS);
    EXPECT_NE(0u, vs);
    EXPECT_NE(0u, fs);

    glAttachShader(program, vs);
    glDeleteShader(vs);

    glAttachShader(program, fs);
    glDeleteShader(fs);

    glLinkProgram(program);
    glDetachShader(program, vs);
    glDetachShader(program, fs);
    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_TRUE(linkStatus);

    EXPECT_GL_NO_ERROR();

    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();

    glDispatchCompute(8, 4, 2);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

// If you compile and link a rendering program successfully and use the program,
// then starting rendering can succeed, while dispatching compute will fail.
// If you relink the rendering program to a compute program when it is in use,
// then starting rendering will fail, but dispatching compute can succeed.
TEST_P(LinkAndRelinkTestES31, RelinkProgramSucceedsFromRenderingToCompute)
{
    // http://anglebug.com/42263641
    ANGLE_SKIP_TEST_IF(IsIntel() && IsLinux() && IsOpenGL());

    constexpr char kVS[] = "void main() {}";
    constexpr char kFS[] = "void main() {}";

    GLuint program = glCreateProgram();

    GLuint vs = CompileShader(GL_VERTEX_SHADER, kVS);
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, kFS);

    EXPECT_NE(0u, vs);
    EXPECT_NE(0u, fs);

    glAttachShader(program, vs);
    glDeleteShader(vs);

    glAttachShader(program, fs);
    glDeleteShader(fs);

    glLinkProgram(program);
    glDetachShader(program, vs);
    glDetachShader(program, fs);
    GLint linkStatus;
    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_TRUE(linkStatus);

    EXPECT_GL_NO_ERROR();

    glUseProgram(program);
    EXPECT_GL_NO_ERROR();
    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();

    glDispatchCompute(8, 4, 2);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    constexpr char kCS[] = R"(#version 310 es
layout(local_size_x=1) in;
void main()
{
})";

    GLuint cs = CompileShader(GL_COMPUTE_SHADER, kCS);
    EXPECT_NE(0u, cs);

    glAttachShader(program, cs);
    glDeleteShader(cs);

    glLinkProgram(program);
    glDetachShader(program, cs);
    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_TRUE(linkStatus);

    EXPECT_GL_NO_ERROR();

    glDispatchCompute(8, 4, 2);
    EXPECT_GL_NO_ERROR();

    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();
}

// Parallel link should continue unscathed even if the attached shaders to the program are modified.
TEST_P(LinkAndRelinkTestES31, ReattachShadersWhileParallelLinking)
{
    constexpr char kVS[]      = R"(#version 300 es
void main()
{
    vec2 position = vec2(-1, -1);
    if (gl_VertexID == 1)
        position = vec2(3, -1);
    else if (gl_VertexID == 2)
        position = vec2(-1, 3);
    gl_Position = vec4(position, 0, 1);
})";
    constexpr char kFSGreen[] = R"(#version 300 es
out mediump vec4 color;
void main()
{
    color = vec4(0, 1, 0, 1);
})";
    constexpr char kFSRed[]   = R"(#version 300 es
out mediump vec4 color;
void main()
{
    color = vec4(1, 0, 0, 1);
})";

    GLuint program = glCreateProgram();

    GLuint vs    = CompileShader(GL_VERTEX_SHADER, kVS);
    GLuint green = CompileShader(GL_FRAGMENT_SHADER, kFSGreen);
    GLuint red   = CompileShader(GL_FRAGMENT_SHADER, kFSRed);

    EXPECT_NE(0u, vs);
    EXPECT_NE(0u, green);
    EXPECT_NE(0u, red);

    glAttachShader(program, vs);
    glAttachShader(program, green);
    glLinkProgram(program);
    ASSERT_GL_NO_ERROR();

    // Immediately reattach another shader
    glDetachShader(program, green);
    glAttachShader(program, red);
    ASSERT_GL_NO_ERROR();

    // Make sure the linked program draws with green
    glUseProgram(program);
    ASSERT_GL_NO_ERROR();

    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    ASSERT_GL_NO_ERROR();

    glDeleteShader(vs);
    glDeleteShader(green);
    glDeleteShader(red);
    ASSERT_GL_NO_ERROR();
}

// Parallel link should continue unscathed even if new shaders are attached to the program.
TEST_P(LinkAndRelinkTestES31, AttachNewShadersWhileParallelLinking)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_geometry_shader"));

    constexpr char kVS[] = R"(#version 310 es
#extension GL_EXT_geometry_shader : require
void main()
{
    vec2 position = vec2(-1, -1);
    if (gl_VertexID == 1)
        position = vec2(3, -1);
    else if (gl_VertexID == 2)
        position = vec2(-1, 3);
    gl_Position = vec4(position, 0, 1);
})";
    constexpr char kFS[] = R"(#version 310 es
#extension GL_EXT_geometry_shader : require
out mediump vec4 color;
void main()
{
    color = vec4(0, 1, 0, 1);
})";
    constexpr char kGS[] = R"(#version 310 es
#extension GL_EXT_geometry_shader : require
layout (invocations = 3, triangles) in;
layout (triangle_strip, max_vertices = 3) out;
void main()
{
})";

    GLuint program = glCreateProgram();

    GLuint vs = CompileShader(GL_VERTEX_SHADER, kVS);
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, kFS);
    GLuint gs = CompileShader(GL_GEOMETRY_SHADER, kGS);

    EXPECT_NE(0u, vs);
    EXPECT_NE(0u, fs);
    EXPECT_NE(0u, gs);

    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    ASSERT_GL_NO_ERROR();

    // Immediately attach another shader
    glAttachShader(program, gs);
    ASSERT_GL_NO_ERROR();

    // Make sure the linked program draws with green
    glUseProgram(program);
    ASSERT_GL_NO_ERROR();

    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    ASSERT_GL_NO_ERROR();

    glDeleteShader(vs);
    glDeleteShader(fs);
    glDeleteShader(gs);
    ASSERT_GL_NO_ERROR();
}

// Switching to another program while the current program is being relinked in parallel should work.
TEST_P(LinkAndRelinkTest, UseOtherProgramWhileParallelLinking)
{
    ANGLE_GL_PROGRAM(red, essl1_shaders::vs::Simple(), essl1_shaders::fs::Red());
    ANGLE_GL_PROGRAM(green, essl1_shaders::vs::Simple(), essl1_shaders::fs::Green());

    // Relink the current program, then immediately switch programs while the link may be in
    // progress.  The new attribute binding makes the relink miss the program cache.
    glUseProgram(red);
    glBindAttribLocation(red, 3, essl1_shaders::PositionAttrib());
    glLinkProgram(red);
    glUseProgram(green);
    ASSERT_GL_NO_ERROR();

    drawQuad(green, essl1_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
}

// Make sure the shader can be compiled in between attach and link
TEST_P(LinkAndRelinkTest, AttachShaderThenCompile)
{
    GLuint program = glCreateProgram();

    GLShader vs(GL_VERTEX_SHADER);
    GLShader fs(GL_FRAGMENT_SHADER);

    // Attach the shaders to the program first.  This makes sure the program doesn't prematurely
    // attempt to look into the shader's compilation result.
    glAttachShader(program, vs);
    glAttachShader(program, fs);

    // Compile the shaders after that.
    const char *kVS = essl1_shaders::vs::Simple();
    const char *kFS = essl1_shaders::fs::Green();
    glShaderSource(vs, 1, &kVS, nullptr);
    glShaderSource(fs, 1, &kFS, nullptr);
    EXPECT_GL_NO_ERROR();

    glCompileShader(vs);
    glCompileShader(fs);

    // Then link
    glLinkProgram(program);
    ASSERT_GL_NO_ERROR();

    // Make sure it works
    drawQuad(program, essl1_shaders::PositionAttrib(), 0.5);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    ASSERT_GL_NO_ERROR();

    glDeleteProgram(program);
    ASSERT_GL_NO_ERROR();
}

// If a program is linked successfully once, it should retain its executable if a relink fails.
TEST_P(LinkAndRelinkTestES3, SuccessfulLinkThenFailingRelink)
{
    // Install a render program in current GL state via UseProgram, then render.
    // It should succeed.
    constexpr char kVS[]    = R"(#version 300 es
out vec4 color;
void main()
{
    vec2 position = vec2(-1, -1);
    if (gl_VertexID == 1)
        position = vec2(3, -1);
    else if (gl_VertexID == 2)
        position = vec2(-1, 3);

    gl_Position = vec4(position, 0, 1);
    color = vec4(0, 1, 0, 1);
})";
    constexpr char kBadFS[] = R"(#version 300 es
flat in uvec2 color;
out mediump vec4 colorOut;
void main()
{
    colorOut = vec4(1, color, 1);
})";

    GLuint program = glCreateProgram();
    GLuint vs      = CompileShader(GL_VERTEX_SHADER, kVS);
    GLuint fs      = CompileShader(GL_FRAGMENT_SHADER, essl3_shaders::fs::Green());
    GLuint badfs   = CompileShader(GL_FRAGMENT_SHADER, kBadFS);

    EXPECT_NE(0u, vs);
    EXPECT_NE(0u, fs);
    EXPECT_NE(0u, badfs);

    glAttachShader(program, vs);
    glAttachShader(program, fs);

    glLinkProgram(program);

    GLint linkStatus;
    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_TRUE(linkStatus);

    EXPECT_GL_NO_ERROR();

    const int w = getWindowWidth();
    const int h = getWindowHeight();

    glViewport(0, 0, w, h);

    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, w / 2, h / 2);

    glUseProgram(program);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_GL_NO_ERROR();

    // Cause the program to fail linking
    glDetachShader(program, fs);
    glAttachShader(program, badfs);

    glLinkProgram(program);

    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_FALSE(linkStatus);

    // Link failed, but the program should still be usable.
    glScissor(w / 2, h / 2, w / 2, h / 2);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_GL_NO_ERROR();

    EXPECT_PIXEL_RECT_EQ(0, 0, w / 2, h / 2, GLColor::green);
    EXPECT_PIXEL_RECT_EQ(w / 2, 0, w / 2, h / 2, GLColor::black);
    EXPECT_PIXEL_RECT_EQ(0, h / 2, w / 2, h / 2, GLColor::black);
    EXPECT_PIXEL_RECT_EQ(w / 2, h / 2, w / 2, h / 2, GLColor::green);

    glDeleteShader(vs);
    glDeleteShader(fs);
    glDeleteShader(badfs);
    glDeleteProgram(program);
}

// Similar to SuccessfulLinkThenFailingRelink, but with a more complicated mix of resources.
TEST_P(LinkAndRelinkTestES31, SuccessfulLinkThenFailingRelink2)
{
    GLint maxFragmentShaderStorageBlocks;
    glGetIntegerv(GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS, &maxFragmentShaderStorageBlocks);

    ANGLE_SKIP_TEST_IF(maxFragmentShaderStorageBlocks < 1);

    // Install a render program in current GL state via UseProgram, then render.
    // It should succeed.
    constexpr char kVS[]     = R"(#version 310 es
out vec4 color;
void main()
{
    vec2 position = vec2(-1, -1);
    if (gl_VertexID == 1)
        position = vec2(3, -1);
    else if (gl_VertexID == 2)
        position = vec2(-1, 3);

    gl_Position = vec4(position, 0, 1);
    color = vec4(0, 1, 0, 1);
})";
    constexpr char kGoodFS[] = R"(#version 310 es
precision highp int;
in mediump vec4 color;
out mediump vec4 colorOut;
mediump uniform float u;  // should be 0.5;
uniform UBO
{
    highp float b;  // should be 1.75
};
layout(std140, binding = 1) buffer SSBO
{
    uint s;  // should be 0x12345678
};
void main()
{
    if (abs(u - 0.5) > 0.01)
        colorOut = vec4(1, 0, 0, 1);
    else if (abs(b - 1.75) > 0.01)
        colorOut = vec4(0, 0, 1, 1);
    else if (s != 0x12345678u)
        colorOut = vec4(1, 0, 1, 1);
    else
        colorOut = color;
})";
    constexpr char kBadFS[]  = R"(#version 310 es
flat in uvec2 color;
layout(location = 0) out mediump vec4 colorOut;
layout(location = 1) out mediump vec4 colorOut2;
void main()
{
    colorOut = vec4(1, color, 1);
    colorOut2 = vec4(color, 0, 1);
})";

    GLuint program = glCreateProgram();
    GLuint vs      = CompileShader(GL_VERTEX_SHADER, kVS);
    GLuint fs      = CompileShader(GL_FRAGMENT_SHADER, kGoodFS);
    GLuint badfs   = CompileShader(GL_FRAGMENT_SHADER, kBadFS);

    EXPECT_NE(0u, vs);
    EXPECT_NE(0u, fs);
    EXPECT_NE(0u, badfs);

    glAttachShader(program, vs);
    glAttachShader(program, fs);

    glLinkProgram(program);

    GLint linkStatus;
    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_TRUE(linkStatus);

    EXPECT_GL_NO_ERROR();

    constexpr float kUBOValue = 1.75;
    GLBuffer ubo;
    glBindBuffer(GL_UNIFORM_BUFFER, ubo);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(kUBOValue), &kUBOValue, GL_STATIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, ubo);

    constexpr uint32_t kSSBOValue = 0x12345678;
    GLBuffer ssbo;
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssbo);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(kSSBOValue), &kSSBOValue, GL_STATIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, ssbo);

    EXPECT_GL_NO_ERROR();

    const int w = getWindowWidth();
    const int h = getWindowHeight();

    glViewport(0, 0, w, h);

    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, w / 2, h / 2);

    glUseProgram(program);

    const GLint uniLoc = glGetUniformLocation(program, "u");
    ASSERT_NE(uniLoc, -1);
    glUniform1f(uniLoc, 0.5);

    const GLint uboIndex = glGetUniformBlockIndex(program, "UBO");
    ASSERT_NE(uboIndex, -1);
    glUniformBlockBinding(program, uboIndex, 0);

    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_GL_NO_ERROR();

    // Cause the program to fail linking
    glDetachShader(program, fs);
    glAttachShader(program, badfs);

    glLinkProgram(program);

    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_FALSE(linkStatus);

    // Link failed, but the program should still be usable.
    glScissor(w / 2, h / 2, w / 2, h / 2);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_GL_NO_ERROR();

    EXPECT_PIXEL_RECT_EQ(0, 0, w / 2, h / 2, GLColor::green);
    EXPECT_PIXEL_RECT_EQ(w / 2, 0, w / 2, h / 2, GLColor::black);
    EXPECT_PIXEL_RECT_EQ(0, h / 2, w / 2, h / 2, GLColor::black);
    EXPECT_PIXEL_RECT_EQ(w / 2, h / 2, w / 2, h / 2, GLColor::green);

    glDeleteShader(vs);
    glDeleteShader(fs);
    glDeleteShader(badfs);
    glDeleteProgram(program);
}

// Same as SuccessfulLinkThenFailingRelink, but with PPOs.
TEST_P(LinkAndRelinkTestES31, SuccessfulLinkThenFailingRelinkWithPPO)
{
    // Only the Vulkan backend supports PPOs.
    ANGLE_SKIP_TEST_IF(!IsVulkan());
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_geometry_shader"));

    // Install a render program in current GL state via UseProgram, then render.
    // It should succeed.
    constexpr char kVS[]    = R"(#version 300 es
void main()
{
    vec2 position = vec2(-1, -1);
    if (gl_VertexID == 1)
        position = vec2(3, -1);
    else if (gl_VertexID == 2)
        position = vec2(-1, 3);

    gl_Position = vec4(position, 0, 1);
})";
    constexpr char kBadGS[] = R"(#version 310 es
#extension GL_EXT_geometry_shader : require
layout (invocations = 3, triangles) in;
layout (triangle_strip, max_vertices = 3) out;
void main()
{
})";

    GLuint vs    = CompileShader(GL_VERTEX_SHADER, kVS);
    GLuint fs    = CompileShader(GL_FRAGMENT_SHADER, essl3_shaders::fs::Green());
    GLuint badgs = CompileShader(GL_GEOMETRY_SHADER, kBadGS);

    EXPECT_NE(0u, vs);
    EXPECT_NE(0u, fs);
    EXPECT_NE(0u, badgs);

    GLuint vsProg = glCreateProgram();
    GLuint fsProg = glCreateProgram();

    glProgramParameteri(vsProg, GL_PROGRAM_SEPARABLE, GL_TRUE);
    glAttachShader(vsProg, vs);
    glLinkProgram(vsProg);
    EXPECT_GL_NO_ERROR();

    glProgramParameteri(fsProg, GL_PROGRAM_SEPARABLE, GL_TRUE);
    glAttachShader(fsProg, fs);
    glLinkProgram(fsProg);
    EXPECT_GL_NO_ERROR();

    GLuint pipeline;
    glGenProgramPipelines(1, &pipeline);
    glUseProgramStages(pipeline, GL_VERTEX_SHADER_BIT, vsProg);
    glUseProgramStages(pipeline, GL_FRAGMENT_SHADER_BIT, fsProg);
    EXPECT_GL_NO_ERROR();

    const int w = getWindowWidth();
    const int h = getWindowHeight();

    glViewport(0, 0, w, h);

    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, w / 2, h / 2);

    glUseProgram(0);
    glBindProgramPipeline(pipeline);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_GL_NO_ERROR();

    // Cause the fs program to fail linking
    glAttachShader(fsProg, badgs);
    glLinkProgram(fsProg);
    glUseProgramStages(pipeline, GL_GEOMETRY_SHADER_BIT, fsProg);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    GLint linkStatus;
    glGetProgramiv(fsProg, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_FALSE(linkStatus);

    // Program link failed, but the program pipeline should still be usable.
    glScissor(w / 2, h / 2, w / 2, h / 2);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_GL_NO_ERROR();

    EXPECT_PIXEL_RECT_EQ(0, 0, w / 2, h / 2, GLColor::green);
    EXPECT_PIXEL_RECT_EQ(w / 2, 0, w / 2, h / 2, GLColor::black);
    EXPECT_PIXEL_RECT_EQ(0, h / 2, w / 2, h / 2, GLColor::black);
    EXPECT_PIXEL_RECT_EQ(w / 2, h / 2, w / 2, h / 2, GLColor::green);

    glDeleteShader(vs);
    glDeleteShader(fs);
    glDeleteShader(badgs);
    glDeleteProgram(vsProg);
    glDeleteProgram(fsProg);
    glDeleteProgramPipelines(1, &pipeline);
}

// Test relinking a program with a shader that uses fewer textures.
TEST_P(LinkAndRelinkTestES3, RelinkRemovesOneTexture)
{
    // Create a program with two textures, then relink it with a shader that removes one of the
    // textures.
    constexpr char kFS1[] = R"(#version 300 es
precision mediump float;
uniform sampler2D t0;
uniform sampler2D t1;
out vec4 color;
void main()
{
    color = texture(t0, vec2(0)) + texture(t1, vec2(0));
})";
    constexpr char kFS2[] = R"(#version 300 es
precision mediump float;
uniform sampler2D t0;
out vec4 color;
void main()
{
    color = texture(t0, vec2(0));
})";

    GLuint program = glCreateProgram();

    GLuint vs  = CompileShader(GL_VERTEX_SHADER, essl3_shaders::vs::Simple());
    GLuint fs1 = CompileShader(GL_FRAGMENT_SHADER, kFS1);
    GLuint fs2 = CompileShader(GL_FRAGMENT_SHADER, kFS2);

    EXPECT_NE(0u, vs);
    EXPECT_NE(0u, fs1);
    EXPECT_NE(0u, fs2);

    glAttachShader(program, vs);
    glAttachShader(program, fs1);
    glLinkProgram(program);
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "t0"), 0);
    glUniform1i(glGetUniformLocation(program, "t1"), 1);
    ASSERT_GL_NO_ERROR();

    constexpr GLColor kTexture0Color = GLColor(20, 30, 0, 100);
    constexpr GLColor kTexture1Color = GLColor(70, 10, 55, 50);

    GLTexture texture0;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture0);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &kTexture0Color);

    GLTexture texture1;
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, texture1);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &kTexture1Color);

    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);

    // Draw once, which sums the two textures.
    drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();

    // Mark texture1 dirty so it's tracked for getting synced.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);

    // Attach the second fragment shader and relink the program
    glDetachShader(program, fs1);
    glAttachShader(program, fs2);
    glLinkProgram(program);
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "t0"), 0);

    // Delete the texture and bind another one in its place.
    texture1.reset();

    GLTexture texture2;
    glBindTexture(GL_TEXTURE_2D, texture2);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &kTexture1Color);

    // Draw again, which accumulates the color from the first texture.
    drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();

    // Verify results
    constexpr GLColor kExpect(
        kTexture0Color.R * 2 + kTexture1Color.R, kTexture0Color.G * 2 + kTexture1Color.G,
        kTexture0Color.B * 2 + kTexture1Color.B, kTexture0Color.A * 2 + kTexture1Color.A);
    EXPECT_PIXEL_COLOR_NEAR(0, 0, kExpect, 9);

    glDeleteShader(vs);
    glDeleteShader(fs1);
    glDeleteShader(fs2);
    glDeleteProgram(program);
    ASSERT_GL_NO_ERROR();
}

class LinkAndRelinkMaxTextureImageUnits13Test : public ANGLETest<>
{
  protected:
    LinkAndRelinkMaxTextureImageUnits13Test() {}

    static std::string BuildESSL1FragmentShader(int samplerCount)
    {
        std::ostringstream out;
        out << "precision mediump float;\n";
        for (int i = 0; i < samplerCount; ++i)
        {
            out << "uniform sampler2D u_tex" << i << ";\n";
        }
        out << "void main()\n{\n    vec4 acc = vec4(0.0);\n";
        for (int i = 0; i < samplerCount; ++i)
        {
            out << "    acc += texture2D(u_tex" << i << ", vec2(0.5));\n";
        }
        out << "    gl_FragColor = acc;\n}\n";
        return out.str();
    }

    static std::string BuildESSL3VertexShader(int samplerCount)
    {
        std::ostringstream out;
        out << "#version 300 es\nprecision mediump float;\n";
        for (int i = 0; i < samplerCount; ++i)
        {
            out << "uniform sampler2D u_vs" << i << ";\n";
        }
        out << "void main()\n{\n    vec4 acc = vec4(0.0);\n";
        for (int i = 0; i < samplerCount; ++i)
        {
            out << "    acc += texture(u_vs" << i << ", vec2(0.5));\n";
        }
        out << "    gl_Position = vec4(0.0, 0.0, 0.0, 1.0) + acc * 0.0001;\n}\n";
        return out.str();
    }

    static std::string BuildESSL3FragmentShader(int declaredCount, int activeCount)
    {
        std::ostringstream out;
        out << "#version 300 es\nprecision mediump float;\nout vec4 outColor;\n";
        for (int i = 0; i < declaredCount; ++i)
        {
            out << "uniform sampler2D u_fs" << i << ";\n";
        }
        out << "void main()\n{\n    vec4 acc = vec4(0.0);\n";
        for (int i = 0; i < activeCount; ++i)
        {
            out << "    acc += texture(u_fs" << i << ", vec2(0.5));\n";
        }
        out << "    outColor = acc;\n}\n";
        return out.str();
    }

    static std::string GetProgramInfoLog(GLuint program)
    {
        GLint logLength = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &logLength);
        if (logLength <= 1)
        {
            return std::string();
        }
        std::vector<char> buffer(static_cast<size_t>(logLength), 0);
        GLsizei written = 0;
        glGetProgramInfoLog(program, logLength, &written, buffer.data());
        return std::string(buffer.data(), static_cast<size_t>(std::max(0, written)));
    }
};

class LinkAndRelinkMaxTextureImageUnits13TestES3 : public LinkAndRelinkMaxTextureImageUnits13Test
{};

// Verify GL_MAX_TEXTURE_IMAGE_UNITS queries, gl_MaxTextureImageUnits built-in constant, and linking
// 13 active fragment samplers in ESSL 1.00 when LimitMaxTextureImageUnitsTo13 is enabled.
TEST_P(LinkAndRelinkMaxTextureImageUnits13Test, AllowsUpTo13SamplersAndMatchesBuiltInInESSL1)
{
    GLint maxUnitsInt = 0;
    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &maxUnitsInt);
    EXPECT_EQ(13, maxUnitsInt);

    GLfloat maxUnitsFloat = 0.0f;
    glGetFloatv(GL_MAX_TEXTURE_IMAGE_UNITS, &maxUnitsFloat);
    EXPECT_EQ(13.0f, maxUnitsFloat);

    GLboolean maxUnitsBool = GL_FALSE;
    glGetBooleanv(GL_MAX_TEXTURE_IMAGE_UNITS, &maxUnitsBool);
    EXPECT_GL_TRUE(maxUnitsBool);

    // gl_MaxTextureImageUnits in GLSL must match the clamped 13 value.
    constexpr char kBuiltInCheckFS[] = R"(precision mediump float;
void main()
{
    gl_FragColor = (gl_MaxTextureImageUnits == 13) ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1);
})";
    ANGLE_GL_PROGRAM(builtInProg, essl1_shaders::vs::Simple(), kBuiltInCheckFS);
    drawQuad(builtInProg, essl1_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);

    // 13 active fragment samplers link cleanly.
    ANGLE_GL_PROGRAM(prog13, essl1_shaders::vs::Simple(), BuildESSL1FragmentShader(13).c_str());
    EXPECT_NE(0u, prog13.get());
    EXPECT_GL_NO_ERROR();
}

// Verify 14 active fragment samplers fail linking with a descriptive info log in ESSL 1.00 when
// LimitMaxTextureImageUnitsTo13 is enabled.
TEST_P(LinkAndRelinkMaxTextureImageUnits13Test, Rejects14SamplersInESSL1)
{
    GLShader vs14(GL_VERTEX_SHADER);
    GLShader fs14(GL_FRAGMENT_SHADER);
    const char *vsSrc       = essl1_shaders::vs::Simple();
    const std::string fsSrc = BuildESSL1FragmentShader(14);
    const char *fsSrcPtr    = fsSrc.c_str();
    glShaderSource(vs14, 1, &vsSrc, nullptr);
    glCompileShader(vs14);
    glShaderSource(fs14, 1, &fsSrcPtr, nullptr);
    glCompileShader(fs14);

    GLint compiled = GL_FALSE;
    glGetShaderiv(fs14, GL_COMPILE_STATUS, &compiled);
    EXPECT_GL_TRUE(compiled);

    GLProgram prog14;
    glAttachShader(prog14, vs14);
    glAttachShader(prog14, fs14);
    glLinkProgram(prog14);

    GLint linked = GL_TRUE;
    glGetProgramiv(prog14, GL_LINK_STATUS, &linked);
    EXPECT_GL_FALSE(linked);
    EXPECT_NE(std::string::npos, GetProgramInfoLog(prog14).find("MAX_TEXTURE_IMAGE_UNITS(13)"));

    glUseProgram(prog14);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

// Verify ESSL 3.00 active sampler counting, combined VS+FS samplers, and struct sampler arrays when
// LimitMaxTextureImageUnitsTo13 is enabled.
TEST_P(LinkAndRelinkMaxTextureImageUnits13TestES3, EnforcesLimitInESSL3)
{
    GLint64 maxUnitsInt64 = 0;
    glGetInteger64v(GL_MAX_TEXTURE_IMAGE_UNITS, &maxUnitsInt64);
    EXPECT_EQ(13, maxUnitsInt64);

    const std::string vs0 = BuildESSL3VertexShader(0);

    // 13 active fragment samplers link; 14 declared with only 13 active also link.
    {
        ANGLE_GL_PROGRAM(prog13, vs0.c_str(), BuildESSL3FragmentShader(13, 13).c_str());
        EXPECT_NE(0u, prog13.get());

        ANGLE_GL_PROGRAM(prog14Decl13Active, vs0.c_str(), BuildESSL3FragmentShader(14, 13).c_str());
        EXPECT_NE(0u, prog14Decl13Active.get());
    }

    // 4 vertex samplers + 12 fragment samplers (= 16 combined, 12 in fragment) must link.
    {
        GLint maxVertexUnits = 0;
        glGetIntegerv(GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, &maxVertexUnits);
        if (maxVertexUnits >= 4)
        {
            ANGLE_GL_PROGRAM(progCombined, BuildESSL3VertexShader(4).c_str(),
                             BuildESSL3FragmentShader(12, 12).c_str());
            EXPECT_NE(0u, progCombined.get());
        }
    }

    // Array of structs with samplers: 6 * 2 = 12 links; 7 * 2 = 14 fails.
    auto buildStructArrayFS = [](int pairCount) {
        std::ostringstream out;
        out << R"(#version 300 es
precision mediump float;
out vec4 outColor;
struct Pair
{
    mediump isampler2D a;
    mediump usampler2D b;
};
uniform Pair u_pairs[)"
            << pairCount << R"(];
void main()
{
    vec4 acc = vec4(0.0);
)";
        for (int i = 0; i < pairCount; ++i)
        {
            out << "    acc += vec4(texture(u_pairs[" << i
                << "].a, vec2(0.5))) + vec4(texture(u_pairs[" << i << "].b, vec2(0.5)));\n";
        }
        out << "    outColor = acc;\n}\n";
        return out.str();
    };
    {
        ANGLE_GL_PROGRAM(progStruct12, vs0.c_str(), buildStructArrayFS(6).c_str());
        EXPECT_NE(0u, progStruct12.get());

        GLuint vs = CompileShader(GL_VERTEX_SHADER, vs0.c_str());
        GLuint fs = CompileShader(GL_FRAGMENT_SHADER, buildStructArrayFS(7).c_str());
        ASSERT_NE(0u, vs);
        ASSERT_NE(0u, fs);

        GLProgram progStruct14;
        glAttachShader(progStruct14, vs);
        glAttachShader(progStruct14, fs);
        // Flag shaders for deletion and mutate source without recompiling before linking; the
        // compiled 14-sampler binary must still be rejected and remain attached.
        const std::string fs0 = BuildESSL3FragmentShader(0, 0);
        const char *fs0Ptr    = fs0.c_str();
        glShaderSource(fs, 1, &fs0Ptr, nullptr);
        glDeleteShader(vs);
        glDeleteShader(fs);
        glLinkProgram(progStruct14);

        GLint linked = GL_TRUE;
        glGetProgramiv(progStruct14, GL_LINK_STATUS, &linked);
        EXPECT_GL_FALSE(linked);
        GLint attached = 0;
        glGetProgramiv(progStruct14, GL_ATTACHED_SHADERS, &attached);
        EXPECT_EQ(2, attached);
        EXPECT_NE(std::string::npos,
                  GetProgramInfoLog(progStruct14).find("MAX_TEXTURE_IMAGE_UNITS(13)"));
    }
    EXPECT_GL_NO_ERROR();
}

// Verify recompile and relink transitions on the same program (14 fail -> 13 pass -> 14 fail) in
// ESSL 3.00 when LimitMaxTextureImageUnitsTo13 is enabled.
TEST_P(LinkAndRelinkMaxTextureImageUnits13TestES3, RecompileAndRelinkTransitionsInESSL3)
{
    const std::string vs0  = BuildESSL3VertexShader(0);
    const std::string fs14 = BuildESSL3FragmentShader(14, 14);
    const std::string fs13 = BuildESSL3FragmentShader(13, 13);
    const char *vsPtr      = vs0.c_str();
    const char *fs14Ptr    = fs14.c_str();
    const char *fs13Ptr    = fs13.c_str();

    GLShader vs(GL_VERTEX_SHADER);
    GLShader fs(GL_FRAGMENT_SHADER);
    glShaderSource(vs, 1, &vsPtr, nullptr);
    glCompileShader(vs);
    glShaderSource(fs, 1, &fs14Ptr, nullptr);
    glCompileShader(fs);

    GLProgram prog;
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    GLint linked = GL_TRUE;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    EXPECT_GL_FALSE(linked);

    glShaderSource(fs, 1, &fs13Ptr, nullptr);
    glCompileShader(fs);
    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    EXPECT_GL_TRUE(linked);

    glShaderSource(fs, 1, &fs14Ptr, nullptr);
    glCompileShader(fs);
    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    EXPECT_GL_FALSE(linked);
    EXPECT_GL_NO_ERROR();
}

class LinkAndRelinkVertexOutputLimitTest : public ANGLETest<>
{
  protected:
    LinkAndRelinkVertexOutputLimitTest()
    {
        setWindowWidth(16);
        setWindowHeight(16);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

    static std::string GetProgramInfoLogString(GLuint program)
    {
        GLint logLength = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &logLength);
        if (logLength <= 1)
        {
            return std::string();
        }
        std::vector<char> buffer(static_cast<size_t>(logLength), 0);
        GLsizei written = 0;
        glGetProgramInfoLog(program, logLength, &written, buffer.data());
        return std::string(buffer.data(), static_cast<size_t>(std::max(0, written)));
    }

    static std::string BuildOutputVS(int outputCount,
                                     const char *type     = "float",
                                     bool writeGlPosition = true)
    {
        std::ostringstream out;
        out << "#version 300 es\nprecision highp float;\n";
        for (int i = 0; i < outputCount; ++i)
        {
            out << "flat out highp " << type << " v" << i << ";\n";
        }
        out << "void main()\n{\n";
        if (writeGlPosition)
        {
            out << "    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);\n";
        }
        for (int i = 0; i < outputCount; ++i)
        {
            out << "    v" << i << " = " << type << "(" << (i + 1) << ".25);\n";
        }
        out << "}\n";
        return out.str();
    }

    static std::string BuildScalarInputFS(int inputCount, bool useInputs = true)
    {
        std::ostringstream out;
        out << "#version 300 es\nprecision highp float;\n";
        for (int i = 0; i < inputCount; ++i)
        {
            out << "flat in highp float v" << i << ";\n";
        }
        out << "out vec4 outColor;\nvoid main()\n{\n";
        if (useInputs)
        {
            out << "    float sum = 0.0;\n";
            for (int i = 0; i < inputCount; ++i)
            {
                out << "    sum += v" << i << ";\n";
            }
            out << "    outColor = vec4(0.0, (sum > 0.0) ? 1.0 : 0.0, 0.0, 1.0);\n";
        }
        else
        {
            out << "    outColor = vec4(0.0, 1.0, 0.0, 1.0);\n";
        }
        out << "}\n";
        return out.str();
    }

    static void SetScalarTransformFeedbackVaryings(GLuint program, int count)
    {
        if (count == 0)
        {
            glTransformFeedbackVaryings(program, 0, nullptr, GL_INTERLEAVED_ATTRIBS);
            return;
        }
        std::vector<std::string> names;
        std::vector<const char *> namePtrs;
        names.reserve(static_cast<size_t>(count));
        namePtrs.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i)
        {
            names.push_back("v" + std::to_string(i));
        }
        for (const std::string &name : names)
        {
            namePtrs.push_back(name.c_str());
        }
        glTransformFeedbackVaryings(program, count, namePtrs.data(), GL_INTERLEAVED_ATTRIBS);
    }

    struct VaryingLimits
    {
        int maxVaryingVectors          = 0;
        int maxVaryingComponents       = 0;
        int maxVertexOutputComponents  = 0;
        int maxFragmentInputComponents = 0;
    };

    VaryingLimits queryVaryingLimits() const
    {
        VaryingLimits limits;
        glGetIntegerv(GL_MAX_VARYING_VECTORS, &limits.maxVaryingVectors);
        glGetIntegerv(GL_MAX_VARYING_COMPONENTS, &limits.maxVaryingComponents);
        glGetIntegerv(GL_MAX_VERTEX_OUTPUT_COMPONENTS, &limits.maxVertexOutputComponents);
        glGetIntegerv(GL_MAX_FRAGMENT_INPUT_COMPONENTS, &limits.maxFragmentInputComponents);
        EXPECT_GL_NO_ERROR();
        EXPECT_EQ(limits.maxVaryingVectors * 4, limits.maxVaryingComponents);
        return limits;
    }

    static constexpr char kZeroInputGreenFS[] = R"(#version 300 es
precision highp float;
out highp vec4 outColor;
void main()
{
    outColor = vec4(0.0, 1.0, 0.0, 1.0);
})";

    static constexpr char kReadFirstFloatFS[] = R"(#version 300 es
precision highp float;
in highp float v_0;
out highp vec4 outColor;
void main()
{
    outColor = (abs(v_0 - 1.0) < 0.01) ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);
})";

    static std::string ExpectedDeclaredVaryingLimitMsg(const char *stage, bool isOutput, int limit)
    {
        return std::string(stage) + " shader declared " + (isOutput ? "output" : "input") +
               " varying locations exceed implementation limit (" + std::to_string(limit) + ")";
    }

    static std::string BuildDeclaredScalarVS(int count,
                                             bool writePointSize = false,
                                             int writtenCount    = -1)
    {
        const int numWritten = (writtenCount < 0) ? count : std::min(count, writtenCount);
        std::ostringstream vs;
        vs << "#version 300 es\nin highp vec4 a_position;\n";
        for (int i = 0; i < count; ++i)
        {
            vs << "out highp float v_" << i << ";\n";
        }
        vs << "void main()\n{\n    gl_Position = a_position;\n";
        if (writePointSize)
        {
            vs << "    gl_PointSize = 1.0;\n";
        }
        for (int i = 0; i < numWritten; ++i)
        {
            vs << "    v_" << i << " = 1.0;\n";
        }
        vs << "}\n";
        return vs.str();
    }

    void drawAndExpectGreen(GLuint program)
    {
        glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        drawQuad(program, "a_position", 0.5f);
        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
        ASSERT_GL_NO_ERROR();
    }

    // ParseContext::addAndCheckVaryings enforces a 256-component compile-time cap when
    // Feature::LimitVaryingsAtCompileTime is enabled (e.g. on PowerVR).
    static constexpr int kCompileTimeVaryingComponentLimit = 256;

    void expectProgramLinkRejected(const std::string &vsSrc,
                                   const std::string &fsSrc,
                                   const std::string &expectedMsg,
                                   int declaredVsComponents = 0)
    {
        const char *vsPtr = vsSrc.c_str();
        const char *fsPtr = fsSrc.c_str();

        GLShader vs(GL_VERTEX_SHADER);
        glShaderSource(vs, 1, &vsPtr, nullptr);
        glCompileShader(vs);
        GLint vsCompiled = GL_FALSE;
        glGetShaderiv(vs, GL_COMPILE_STATUS, &vsCompiled);
        const bool mayExceedCompileLimit =
            declaredVsComponents > kCompileTimeVaryingComponentLimit &&
            getEGLWindow()->isFeatureEnabled(Feature::LimitVaryingsAtCompileTime);
        if (!mayExceedCompileLimit)
        {
            ASSERT_GL_TRUE(vsCompiled);
        }
        if (vsCompiled == GL_FALSE)
        {
            return;
        }

        GLShader fs(GL_FRAGMENT_SHADER);
        glShaderSource(fs, 1, &fsPtr, nullptr);
        glCompileShader(fs);
        GLint fsCompiled = GL_FALSE;
        glGetShaderiv(fs, GL_COMPILE_STATUS, &fsCompiled);
        ASSERT_GL_TRUE(fsCompiled);

        GLProgram prog;
        glAttachShader(prog, vs);
        glAttachShader(prog, fs);
        glLinkProgram(prog);

        GLint linked = GL_TRUE;
        glGetProgramiv(prog, GL_LINK_STATUS, &linked);
        EXPECT_GL_FALSE(linked);
        EXPECT_NE(std::string::npos, GetProgramInfoLogString(prog).find(expectedMsg))
            << "log=" << GetProgramInfoLogString(prog);
        ASSERT_GL_NO_ERROR();
    }
};

class LinkAndRelinkVertexOutputLimitTestES3 : public LinkAndRelinkVertexOutputLimitTest
{};

// Verify that LimitVertexOutputsAtLinkTime enforces GL_MAX_VARYING_COMPONENTS across packed vector
// varyings, scalar transform feedback, pure VS->FS varyings, and dual FS+XFB varyings.
TEST_P(LinkAndRelinkVertexOutputLimitTestES3, EnforcesVertexOutputLimit)
{
    GLint xfbLimit                   = 0;
    GLint maxVaryingVectors          = 0;
    GLint maxVaryingComponents       = 0;
    GLint maxVertexOutputComponents  = 0;
    GLint maxFragmentInputComponents = 0;
    glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS, &xfbLimit);
    glGetIntegerv(GL_MAX_VARYING_VECTORS, &maxVaryingVectors);
    glGetIntegerv(GL_MAX_VARYING_COMPONENTS, &maxVaryingComponents);
    glGetIntegerv(GL_MAX_VERTEX_OUTPUT_COMPONENTS, &maxVertexOutputComponents);
    glGetIntegerv(GL_MAX_FRAGMENT_INPUT_COMPONENTS, &maxFragmentInputComponents);
    ASSERT_GL_NO_ERROR();
    ASSERT_GE(xfbLimit, 64);
    ASSERT_GE(maxVaryingVectors, 15);
    ASSERT_EQ(maxVaryingVectors * 4, maxVaryingComponents);
    ASSERT_GE(maxVertexOutputComponents, 64);
    ASSERT_GE(maxFragmentInputComponents, 60);

    if (getEGLWindow()->isFeatureEnabled(Feature::LimitMaxVaryingVectorsTo15))
    {
        EXPECT_LE(maxVaryingVectors, 15);
        EXPECT_LE(maxVaryingComponents, 60);
    }

    const int maxVertexOutputs          = maxVaryingComponents;
    const std::string expectedLimitText = "Vertex shader outputs exceed implementation limit (" +
                                          std::to_string(maxVertexOutputs) + ")";

    constexpr char kSimpleFS[] = R"(#version 300 es
precision highp float;
out vec4 outColor;
void main()
{
    outColor = vec4(1.0);
})";

    auto linkProgramWithOutputs = [&](const std::string &vsSrc, const std::string &fsSrc,
                                      int xfbVaryingCount, std::string *infoLogOut,
                                      GLProgram *progOut = nullptr) {
        GLuint vs = CompileShader(GL_VERTEX_SHADER, vsSrc.c_str());
        GLuint fs = CompileShader(GL_FRAGMENT_SHADER, fsSrc.c_str());
        EXPECT_NE(0u, vs);
        EXPECT_NE(0u, fs);

        GLProgram localProg;
        GLProgram &prog = progOut != nullptr ? *progOut : localProg;
        glAttachShader(prog, vs);
        glAttachShader(prog, fs);
        glDeleteShader(vs);
        glDeleteShader(fs);

        if (xfbVaryingCount > 0)
        {
            SetScalarTransformFeedbackVaryings(prog, xfbVaryingCount);
        }

        glLinkProgram(prog);
        GLint linked = GL_FALSE;
        glGetProgramiv(prog, GL_LINK_STATUS, &linked);
        if (infoLogOut != nullptr)
        {
            *infoLogOut = GetProgramInfoLogString(prog);
        }
        return linked == GL_TRUE;
    };

    // Packed vec4 XFB outputs up to the platform's vector/XFB limits succeed and capture data.
    const int vec4XfbCount =
        std::min({maxVaryingVectors, xfbLimit / 4, maxVertexOutputComponents / 4});
    const size_t vec4FloatCount = static_cast<size_t>(vec4XfbCount) * 4u;
    {
        GLProgram vec4Prog;
        ASSERT_TRUE(linkProgramWithOutputs(BuildOutputVS(vec4XfbCount, "vec4"), kSimpleFS,
                                           vec4XfbCount, nullptr, &vec4Prog));
        glUseProgram(vec4Prog);
        GLBuffer xfbBuffer;
        glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, xfbBuffer);
        glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, vec4FloatCount * sizeof(float), nullptr,
                     GL_STATIC_READ);
        glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, xfbBuffer);

        glEnable(GL_RASTERIZER_DISCARD);
        glBeginTransformFeedback(GL_POINTS);
        glDrawArrays(GL_POINTS, 0, 1);
        glEndTransformFeedback();
        glDisable(GL_RASTERIZER_DISCARD);

        const Span<const float> mapped = MapBufferRange<const float>(
            GL_TRANSFORM_FEEDBACK_BUFFER, 0, vec4FloatCount * sizeof(float), GL_MAP_READ_BIT);
        ASSERT_EQ(vec4FloatCount, mapped.size());
        EXPECT_NEAR(1.25f, mapped[0], 1e-4f);
        EXPECT_NEAR(static_cast<float>(vec4XfbCount) + 0.25f, mapped[vec4FloatCount - 1], 1e-4f);
        glUnmapBuffer(GL_TRANSFORM_FEEDBACK_BUFFER);
        glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    }

    // NVIDIA's native OpenGL ES driver fails to pack more than 2 * GL_MAX_VARYING_VECTORS active
    // scalar varyings (error C7595: "OpenGL/ES does not allow greater than 31 varying variables",
    // see anglebug.com/42262492). Cap the positive scalar varying counts to maxVaryingVectors on
    // NVIDIA OpenGL ES so they fit without relying on scalar varying packing.
    const int maxPassScalarVaryings =
        (IsNVIDIA() && IsOpenGLES()) ? maxVaryingVectors : (maxVertexOutputs - 1);

    // Scalar XFB outputs: up to min(xfbLimit, maxPassScalarVaryings) succeed; when xfbLimit >=
    // maxVertexOutputs, maxVertexOutputs scalar XFB outputs (maxVertexOutputs + 1 total outputs
    // including gl_Position) fail whether or not gl_Position is explicitly written.
    const int passScalarXfbCount = std::min(xfbLimit, maxPassScalarVaryings);
    EXPECT_TRUE(linkProgramWithOutputs(BuildOutputVS(passScalarXfbCount), kSimpleFS,
                                       passScalarXfbCount, nullptr));
    if (xfbLimit >= maxVertexOutputs)
    {
        std::string logOverXfb;
        EXPECT_FALSE(linkProgramWithOutputs(BuildOutputVS(maxVertexOutputs), kSimpleFS,
                                            maxVertexOutputs, &logOverXfb));
        EXPECT_NE(std::string::npos, logOverXfb.find(expectedLimitText));

        std::string logOverXfbNoPos;
        EXPECT_FALSE(linkProgramWithOutputs(BuildOutputVS(maxVertexOutputs, "float", false),
                                            kSimpleFS, maxVertexOutputs, &logOverXfbNoPos));
        EXPECT_NE(std::string::npos, logOverXfbNoPos.find(expectedLimitText));
    }

    // Pure VS -> FS without XFB: passFsCount matched active scalars succeed;
    // maxVertexOutputs matched active scalars fail; declared scalars unused in FS succeed.
    const int maxFsScalars =
        std::min({maxVertexOutputs - 1, maxVertexOutputComponents, maxFragmentInputComponents});
    const int passFsCount = std::min(maxFsScalars, maxPassScalarVaryings);
    EXPECT_TRUE(linkProgramWithOutputs(BuildOutputVS(passFsCount), BuildScalarInputFS(passFsCount),
                                       0, nullptr));

    std::string logOverFs;
    EXPECT_FALSE(linkProgramWithOutputs(BuildOutputVS(maxVertexOutputs),
                                        BuildScalarInputFS(maxVertexOutputs), 0, &logOverFs));
    EXPECT_NE(std::string::npos, logOverFs.find(expectedLimitText));

    const int unusedFsCount =
        std::min({maxVertexOutputs, maxVertexOutputComponents, maxFragmentInputComponents});
    EXPECT_TRUE(linkProgramWithOutputs(BuildOutputVS(unusedFsCount),
                                       BuildScalarInputFS(unusedFsCount, false), 0, nullptr));

    // Dual FS + XFB scalars: 1 + fsDualPassCount + xfbDualPassCount == maxVertexOutputs succeeds;
    // 1 + fsDualFailCount + xfbDualFailCount == maxVertexOutputs + 1 fails.
    const int xfbDualPassCount = std::min(xfbLimit, (maxVertexOutputs - 1) / 2);
    const int fsDualPassCount  = (maxVertexOutputs - 1) - xfbDualPassCount;
    ASSERT_LE(fsDualPassCount, maxFsScalars);
    EXPECT_TRUE(linkProgramWithOutputs(BuildOutputVS(fsDualPassCount),
                                       BuildScalarInputFS(fsDualPassCount), xfbDualPassCount,
                                       nullptr));

    const int xfbDualFailCount = std::min(xfbLimit, maxVertexOutputs / 2);
    const int fsDualFailCount  = maxVertexOutputs - xfbDualFailCount;
    std::string logOverDual;
    EXPECT_FALSE(linkProgramWithOutputs(BuildOutputVS(fsDualFailCount),
                                        BuildScalarInputFS(fsDualFailCount), xfbDualFailCount,
                                        &logOverDual));
    EXPECT_NE(std::string::npos, logOverDual.find(expectedLimitText));

    EXPECT_GL_NO_ERROR();
}

// Verify relinking a single program clears prior native transform feedback varyings and preserves
// clean state across rejected and accepted links.
TEST_P(LinkAndRelinkVertexOutputLimitTestES3, RelinkTransitionsPreserveCleanNativeState)
{
    GLint xfbLimit                   = 0;
    GLint maxVaryingVectors          = 0;
    GLint maxVaryingComponents       = 0;
    GLint maxVertexOutputComponents  = 0;
    GLint maxFragmentInputComponents = 0;
    glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS, &xfbLimit);
    glGetIntegerv(GL_MAX_VARYING_VECTORS, &maxVaryingVectors);
    glGetIntegerv(GL_MAX_VARYING_COMPONENTS, &maxVaryingComponents);
    glGetIntegerv(GL_MAX_VERTEX_OUTPUT_COMPONENTS, &maxVertexOutputComponents);
    glGetIntegerv(GL_MAX_FRAGMENT_INPUT_COMPONENTS, &maxFragmentInputComponents);
    ASSERT_GL_NO_ERROR();

    const int maxVertexOutputs = maxVaryingComponents;
    // NVIDIA's native OpenGL ES driver fails to pack more than 2 * GL_MAX_VARYING_VECTORS active
    // scalar varyings (error C7595, see anglebug.com/42262492). Cap the positive scalar varying
    // counts to maxVaryingVectors on NVIDIA OpenGL ES.
    const int maxPassScalarVaryings =
        (IsNVIDIA() && IsOpenGLES()) ? maxVaryingVectors : (maxVertexOutputs - 1);
    const int passXfbCount = std::min(xfbLimit, maxPassScalarVaryings);
    const int passFsCount =
        std::min({maxPassScalarVaryings, maxVertexOutputComponents, maxFragmentInputComponents});
    const std::string expectedLimitText = "Vertex shader outputs exceed implementation limit (" +
                                          std::to_string(maxVertexOutputs) + ")";

    constexpr char kSimpleFS[] = R"(#version 300 es
precision highp float;
out vec4 outColor;
void main()
{
    outColor = vec4(1.0);
})";

    GLShader vs(GL_VERTEX_SHADER);
    GLShader fs(GL_FRAGMENT_SHADER);
    GLProgram prog;
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);

    auto compileAndLink = [&](const std::string &vsSrc, const std::string &fsSrc, int xfbCount) {
        const char *vsPtr = vsSrc.c_str();
        const char *fsPtr = fsSrc.c_str();
        glShaderSource(vs, 1, &vsPtr, nullptr);
        glCompileShader(vs);
        GLint compiled = GL_FALSE;
        glGetShaderiv(vs, GL_COMPILE_STATUS, &compiled);
        EXPECT_GL_TRUE(compiled);

        glShaderSource(fs, 1, &fsPtr, nullptr);
        glCompileShader(fs);
        glGetShaderiv(fs, GL_COMPILE_STATUS, &compiled);
        EXPECT_GL_TRUE(compiled);

        SetScalarTransformFeedbackVaryings(prog, xfbCount);
        glLinkProgram(prog);
        GLint linked = GL_FALSE;
        glGetProgramiv(prog, GL_LINK_STATUS, &linked);
        return linked == GL_TRUE;
    };

    // 1. Over-limit link with transform feedback configured fails cleanly.
    const int xfbFailCount = std::min(xfbLimit, maxVertexOutputs);
    const int fsFailCount  = maxVertexOutputs - xfbFailCount;
    const int vsFailCount  = std::max(xfbFailCount, fsFailCount);
    EXPECT_FALSE(compileAndLink(BuildOutputVS(vsFailCount),
                                fsFailCount > 0 ? BuildScalarInputFS(fsFailCount) : kSimpleFS,
                                xfbFailCount));
    EXPECT_NE(std::string::npos, GetProgramInfoLogString(prog).find(expectedLimitText));

    // 2. Relink with passXfbCount XFB scalars succeeds and captures expected values.
    const size_t xfbByteSize = static_cast<size_t>(passXfbCount) * sizeof(float);
    ASSERT_TRUE(compileAndLink(BuildOutputVS(passXfbCount), kSimpleFS, passXfbCount));
    glUseProgram(prog);
    GLBuffer xfbBuffer;
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, xfbBuffer);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, xfbByteSize, nullptr, GL_STATIC_READ);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, xfbBuffer);

    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 0, 1);
    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);

    const Span<const float> mapped =
        MapBufferRange<const float>(GL_TRANSFORM_FEEDBACK_BUFFER, 0, xfbByteSize, GL_MAP_READ_BIT);
    ASSERT_EQ(static_cast<size_t>(passXfbCount), mapped.size());
    EXPECT_NEAR(1.25f, mapped[0], 1e-4f);
    EXPECT_NEAR(static_cast<float>(passXfbCount) + 0.25f, mapped[passXfbCount - 1], 1e-4f);
    glUnmapBuffer(GL_TRANSFORM_FEEDBACK_BUFFER);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);

    // 3. Clear XFB varyings and relink with passFsCount active FS scalars. Native XFB varyings
    // must be cleared on mProgramID so the native link sees only the active FS varyings.
    ASSERT_TRUE(compileAndLink(BuildOutputVS(passFsCount), BuildScalarInputFS(passFsCount), 0));
    GLint xfbCount = -1;
    glGetProgramiv(prog, GL_TRANSFORM_FEEDBACK_VARYINGS, &xfbCount);
    EXPECT_EQ(0, xfbCount);

    // 4. Relink with maxVertexOutputs active FS scalars fails cleanly.
    EXPECT_FALSE(
        compileAndLink(BuildOutputVS(maxVertexOutputs), BuildScalarInputFS(maxVertexOutputs), 0));
    EXPECT_NE(std::string::npos, GetProgramInfoLogString(prog).find(expectedLimitText));

    // 5. Relink back to passXfbCount XFB scalars succeeds cleanly.
    EXPECT_TRUE(compileAndLink(BuildOutputVS(passXfbCount), kSimpleFS, passXfbCount));
    EXPECT_GL_NO_ERROR();
}

class LinkAndRelinkVertexOutputLimitTestES31 : public LinkAndRelinkVertexOutputLimitTestES3
{};

// Verify LimitVertexOutputsAtLinkTime also counts unmatched outputs on separable vertex-only
// programs.
TEST_P(LinkAndRelinkVertexOutputLimitTestES31, SeparableVertexOnlyProgram)
{
    GLint xfbLimit                  = 0;
    GLint maxVaryingVectors         = 0;
    GLint maxVaryingComponents      = 0;
    GLint maxVertexOutputComponents = 0;
    glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS, &xfbLimit);
    glGetIntegerv(GL_MAX_VARYING_VECTORS, &maxVaryingVectors);
    glGetIntegerv(GL_MAX_VARYING_COMPONENTS, &maxVaryingComponents);
    glGetIntegerv(GL_MAX_VERTEX_OUTPUT_COMPONENTS, &maxVertexOutputComponents);
    ASSERT_GL_NO_ERROR();

    const int maxVertexOutputs          = maxVaryingComponents;
    const std::string expectedLimitText = "Vertex shader outputs exceed implementation limit (" +
                                          std::to_string(maxVertexOutputs) + ")";

    auto linkSeparableVS = [&](int outputCount, const char *type, int xfbCount,
                               std::string *infoLogOut) {
        std::ostringstream out;
        out << "#version 310 es\n";
        if (IsDesktopOpenGL() && IsGLExtensionEnabled("GL_EXT_shader_io_blocks"))
        {
            // Desktop OpenGL (ARB_separate_shader_objects) requires separable vertex shaders to
            // redeclare gl_PerVertex before accessing gl_Position.
            out << "#extension GL_EXT_shader_io_blocks : require\n"
                   "out gl_PerVertex { highp vec4 gl_Position; };\n";
        }
        out << "precision highp float;\n";
        for (int i = 0; i < outputCount; ++i)
        {
            out << "flat out highp " << type << " v" << i << ";\n";
        }
        out << "void main()\n{\n    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);\n";
        for (int i = 0; i < outputCount; ++i)
        {
            out << "    v" << i << " = " << type << "(" << (i + 1) << ".25);\n";
        }
        out << "}\n";

        const std::string vsSrc = out.str();
        GLuint vs               = CompileShader(GL_VERTEX_SHADER, vsSrc.c_str());
        EXPECT_NE(0u, vs);

        GLProgram prog;
        glProgramParameteri(prog, GL_PROGRAM_SEPARABLE, GL_TRUE);
        glAttachShader(prog, vs);
        glDeleteShader(vs);

        if (xfbCount > 0)
        {
            SetScalarTransformFeedbackVaryings(prog, xfbCount);
        }

        glLinkProgram(prog);
        GLint linked = GL_FALSE;
        glGetProgramiv(prog, GL_LINK_STATUS, &linked);
        if (infoLogOut != nullptr)
        {
            *infoLogOut = GetProgramInfoLogString(prog);
        }
        return linked == GL_TRUE;
    };

    // Valid separable vertex-only programs with packed vec4 or scalar outputs succeed. Cap at the
    // ES 3.1 minimum GL_MAX_VARYING_VECTORS (15) because some GLES drivers (e.g. Qualcomm Adreno
    // 640 on Pixel 4) fail to link separable vertex-only programs with >= 24 output variables even
    // when reporting a larger GL_MAX_VARYING_VECTORS.
    constexpr int kES31MinMaxVaryingVectors = 15;
    const int passOutputCount =
        std::min({maxVaryingVectors, maxVertexOutputComponents / 4, kES31MinMaxVaryingVectors});
    EXPECT_TRUE(linkSeparableVS(passOutputCount, "vec4", 0, nullptr));
    EXPECT_TRUE(linkSeparableVS(passOutputCount, "float", 0, nullptr));

    // maxVertexOutputs scalar outputs + gl_Position exceed maxVertexOutputs and fail cleanly.
    std::string logOverSeparable;
    EXPECT_FALSE(linkSeparableVS(maxVertexOutputs, "float", 0, &logOverSeparable));
    EXPECT_NE(std::string::npos, logOverSeparable.find(expectedLimitText));

    // Separable vertex outputs also captured by XFB count both consumers and fail cleanly when
    // 1 + vsDualFailCount + xfbDualFailCount == maxVertexOutputs + 1.
    const int xfbDualFailCount = std::min(xfbLimit, maxVertexOutputs / 2);
    const int vsDualFailCount  = maxVertexOutputs - xfbDualFailCount;
    std::string logOverSeparableXfb;
    EXPECT_FALSE(linkSeparableVS(vsDualFailCount, "float", xfbDualFailCount, &logOverSeparableXfb));
    EXPECT_NE(std::string::npos, logOverSeparableXfb.find(expectedLimitText));

    EXPECT_GL_NO_ERROR();
}

// Verify LimitVertexOutputsAtLinkTime rejects unmatched declared scalar/vec4 VS outputs and FS
// inputs exceeding GL_MAX_VARYING_COMPONENTS (regression test for crbug.com/589315759).
TEST_P(LinkAndRelinkVertexOutputLimitTestES3, DeclaredScalarAndVec4VaryingLimit)
{
    const VaryingLimits limits    = queryVaryingLimits();
    const int maxVaryingLocations = limits.maxVaryingComponents;
    const std::string expectedVsLimitText =
        ExpectedDeclaredVaryingLimitMsg("Vertex", true, maxVaryingLocations);
    const std::string expectedFsLimitText =
        ExpectedDeclaredVaryingLimitMsg("Fragment", false, maxVaryingLocations);

    // Up to maxVaryingLocations written unmatched scalar outputs link and render green.
    {
        const int validCount =
            std::min(maxVaryingLocations, std::max(1, limits.maxVertexOutputComponents - 4));
        ANGLE_GL_PROGRAM(progValid, BuildDeclaredScalarVS(validCount).c_str(), kZeroInputGreenFS);
        drawAndExpectGreen(progValid);
    }

    // Unmatched vec4 outputs count as 1 location per vec4 (not 4).
    {
        const int validVec4Count =
            std::min(maxVaryingLocations, std::max(1, (limits.maxVertexOutputComponents - 4) / 4));
        std::ostringstream vsVec4Valid;
        vsVec4Valid << "#version 300 es\nin highp vec4 a_position;\n";
        for (int i = 0; i < validVec4Count; ++i)
        {
            vsVec4Valid << "out highp vec4 v_" << i << ";\n";
        }
        vsVec4Valid << "void main()\n{\n    gl_Position = a_position;\n";
        for (int i = 0; i < validVec4Count; ++i)
        {
            vsVec4Valid << "    v_" << i << " = vec4(1.0);\n";
        }
        vsVec4Valid << "}\n";
        ANGLE_GL_PROGRAM(progVec4Valid, vsVec4Valid.str().c_str(), kZeroInputGreenFS);
        drawAndExpectGreen(progVec4Valid);
    }

    // Up to maxVaryingLocations declared scalar FS inputs (1 active + rest unmatched) render green.
    {
        const int validFsCount =
            std::min(maxVaryingLocations, std::max(1, limits.maxFragmentInputComponents));
        std::ostringstream fsValid;
        fsValid << "#version 300 es\nprecision highp float;\n";
        for (int i = 0; i < validFsCount; ++i)
        {
            fsValid << "in highp float v_" << i << ";\n";
        }
        fsValid << "out highp vec4 outColor;\nvoid main()\n{\n"
                << "    outColor = (abs(v_0 - 1.0) < 0.01) ? vec4(0.0, 1.0, 0.0, 1.0) : "
                   "vec4(1.0, 0.0, 0.0, 1.0);\n}\n";
        ANGLE_GL_PROGRAM(progFsValid, BuildDeclaredScalarVS(1).c_str(), fsValid.str().c_str());
        drawAndExpectGreen(progFsValid);
    }

    // Unmatched written scalar outputs exceeding maxVaryingLocations (+1, +4, +7 matching 61, 64,
    // and 67 on PowerVR) must be rejected before native glLinkProgram.
    for (int extra : {1, 4, 7})
    {
        const int overCount = maxVaryingLocations + extra;
        expectProgramLinkRejected(BuildDeclaredScalarVS(overCount), kZeroInputGreenFS,
                                  expectedVsLimitText, overCount);
    }

    // Unmatched vec4 outputs exceeding maxVaryingLocations fail linking.
    {
        std::ostringstream vsVec4Over;
        vsVec4Over << "#version 300 es\n";
        for (int i = 0; i < maxVaryingLocations + 1; ++i)
        {
            vsVec4Over << "out highp vec4 v_" << i << ";\n";
        }
        vsVec4Over << "void main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
        expectProgramLinkRejected(vsVec4Over.str(), kZeroInputGreenFS, expectedVsLimitText,
                                  (maxVaryingLocations + 1) * 4);
    }

    // Unmatched declared scalar inputs in FS exceeding maxVaryingLocations fail linking.
    {
        std::ostringstream fsOver;
        fsOver << "#version 300 es\nprecision highp float;\n";
        for (int i = 0; i < maxVaryingLocations + 1; ++i)
        {
            fsOver << "in highp float v_" << i << ";\n";
        }
        fsOver << "out highp vec4 outColor;\n"
               << "void main() { outColor = vec4(0.0, 1.0, 0.0, 1.0); }\n";
        expectProgramLinkRejected(essl3_shaders::vs::Simple(), fsOver.str(), expectedFsLimitText);
    }
}

// Verify declared struct, array, and square/non-square matrix column expansion against
// GL_MAX_VARYING_COMPONENTS (both positive at-boundary and negative over-limit cases).
TEST_P(LinkAndRelinkVertexOutputLimitTestES3, DeclaredStructArrayMatrixVaryingLimit)
{
    const VaryingLimits limits    = queryVaryingLimits();
    const int maxVaryingLocations = limits.maxVaryingComponents;
    const std::string expectedVsLimitText =
        ExpectedDeclaredVaryingLimitMsg("Vertex", true, maxVaryingLocations);

    // Positive at-boundary struct, float array, mat4 array, and non-square mat2x4/mat4x2 arrays.
    const int validScalarCount =
        std::min(maxVaryingLocations, std::max(1, limits.maxVertexOutputComponents - 4));
    {
        std::ostringstream vsStructValid;
        vsStructValid << "#version 300 es\nin highp vec4 a_position;\nstruct S {\n";
        for (int i = 0; i < validScalarCount; ++i)
        {
            vsStructValid << "    highp float f_" << i << ";\n";
        }
        vsStructValid << "};\nout S s;\nvoid main() { gl_Position = a_position; }\n";
        ANGLE_GL_PROGRAM(progStructValid, vsStructValid.str().c_str(), kZeroInputGreenFS);
        drawAndExpectGreen(progStructValid);

        std::ostringstream vsArrayValid;
        vsArrayValid << "#version 300 es\nin highp vec4 a_position;\nout highp float v["
                     << validScalarCount << "];\nvoid main() { gl_Position = a_position; }\n";
        ANGLE_GL_PROGRAM(progArrayValid, vsArrayValid.str().c_str(), kZeroInputGreenFS);
        drawAndExpectGreen(progArrayValid);

        const int validMat4Count = std::min(
            maxVaryingLocations / 4, std::max(1, (limits.maxVertexOutputComponents - 4) / 16));
        std::ostringstream vsMat4Valid;
        vsMat4Valid << "#version 300 es\nin highp vec4 a_position;\nout highp mat4 m["
                    << validMat4Count << "];\nvoid main() { gl_Position = a_position; }\n";
        ANGLE_GL_PROGRAM(progMat4Valid, vsMat4Valid.str().c_str(), kZeroInputGreenFS);
        drawAndExpectGreen(progMat4Valid);

        const int validMat2x4Count = std::min(
            maxVaryingLocations / 2, std::max(1, (limits.maxVertexOutputComponents - 4) / 8));
        std::ostringstream vsMat2x4Valid;
        vsMat2x4Valid << "#version 300 es\nin highp vec4 a_position;\nout highp mat2x4 m["
                      << validMat2x4Count << "];\nvoid main() { gl_Position = a_position; }\n";
        ANGLE_GL_PROGRAM(progMat2x4Valid, vsMat2x4Valid.str().c_str(), kZeroInputGreenFS);
        drawAndExpectGreen(progMat2x4Valid);

        const int validMat4x2Count = std::min(
            maxVaryingLocations / 4, std::max(1, (limits.maxVertexOutputComponents - 4) / 8));
        std::ostringstream vsMat4x2Valid;
        vsMat4x2Valid << "#version 300 es\nin highp vec4 a_position;\nout highp mat4x2 m["
                      << validMat4x2Count << "];\nvoid main() { gl_Position = a_position; }\n";
        ANGLE_GL_PROGRAM(progMat4x2Valid, vsMat4x2Valid.str().c_str(), kZeroInputGreenFS);
        drawAndExpectGreen(progMat4x2Valid);
    }

    // Negative over-limit struct, float array, mat4 array, and non-square mat2x4/mat4x2 arrays.
    std::ostringstream vsStructOver;
    vsStructOver << "#version 300 es\nstruct S {\n";
    for (int i = 0; i < maxVaryingLocations + 1; ++i)
    {
        vsStructOver << "    highp float f_" << i << ";\n";
    }
    vsStructOver << "};\nout S s;\nvoid main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
    expectProgramLinkRejected(vsStructOver.str(), kZeroInputGreenFS, expectedVsLimitText,
                              maxVaryingLocations + 1);

    std::ostringstream vsArrayOver;
    vsArrayOver << "#version 300 es\nout highp float v[" << (maxVaryingLocations + 1)
                << "];\nvoid main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
    expectProgramLinkRejected(vsArrayOver.str(), kZeroInputGreenFS, expectedVsLimitText,
                              maxVaryingLocations + 1);

    const int mat4Count = (maxVaryingLocations / 4) + 1;
    std::ostringstream vsMatOver;
    vsMatOver << "#version 300 es\nout highp mat4 m[" << mat4Count
              << "];\nvoid main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
    expectProgramLinkRejected(vsMatOver.str(), kZeroInputGreenFS, expectedVsLimitText,
                              mat4Count * 16);

    // Non-square matrices consume column-count locations (2 for mat2x4, 4 for mat4x2).
    const int mat2x4Count = (maxVaryingLocations / 2) + 1;
    std::ostringstream vsMat2x4Over;
    vsMat2x4Over << "#version 300 es\nout highp mat2x4 m[" << mat2x4Count
                 << "];\nvoid main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
    expectProgramLinkRejected(vsMat2x4Over.str(), kZeroInputGreenFS, expectedVsLimitText,
                              mat2x4Count * 8);

    const int mat4x2Count = (maxVaryingLocations / 4) + 1;
    std::ostringstream vsMat4x2Over;
    vsMat4x2Over << "#version 300 es\nout highp mat4x2 m[" << mat4x2Count
                 << "];\nvoid main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
    expectProgramLinkRejected(vsMat4x2Over.str(), kZeroInputGreenFS, expectedVsLimitText,
                              mat4x2Count * 8);
}

// Verify active gl_PointSize consumes 1 declared varying location.
TEST_P(LinkAndRelinkVertexOutputLimitTestES3, DeclaredPointSizeVaryingLimit)
{
    const VaryingLimits limits    = queryVaryingLimits();
    const int maxVaryingLocations = limits.maxVaryingComponents;
    const std::string expectedVsLimitText =
        ExpectedDeclaredVaryingLimitMsg("Vertex", true, maxVaryingLocations);

    const int validPointSizeCount =
        std::min(maxVaryingLocations - 1, std::max(1, limits.maxVertexOutputComponents - 5));
    ANGLE_GL_PROGRAM(progPointSizeValid,
                     BuildDeclaredScalarVS(validPointSizeCount, true, 1).c_str(),
                     kReadFirstFloatFS);
    drawAndExpectGreen(progPointSizeValid);

    expectProgramLinkRejected(BuildDeclaredScalarVS(maxVaryingLocations, true, 1),
                              kReadFirstFloatFS, expectedVsLimitText, maxVaryingLocations);
}

// Verify VS and FS gl_ClipDistance/gl_CullDistance declared varying accounting (including implicit
// vertex gl_PointSize).
TEST_P(LinkAndRelinkVertexOutputLimitTestES3, DeclaredClipCullDistanceVaryingLimit)
{
    const char *clipExt = nullptr;
    if (EnsureGLExtensionEnabled("GL_EXT_clip_cull_distance"))
    {
        clipExt = "GL_EXT_clip_cull_distance";
    }
    else if (EnsureGLExtensionEnabled("GL_ANGLE_clip_cull_distance"))
    {
        clipExt = "GL_ANGLE_clip_cull_distance";
    }
    ANGLE_SKIP_TEST_IF(clipExt == nullptr);

    const VaryingLimits limits    = queryVaryingLimits();
    const int maxVaryingLocations = limits.maxVaryingComponents;
    const std::string expectedVsLimitText =
        ExpectedDeclaredVaryingLimitMsg("Vertex", true, maxVaryingLocations);
    const std::string expectedFsLimitText =
        ExpectedDeclaredVaryingLimitMsg("Fragment", false, maxVaryingLocations);

    auto buildClipCullVS = [&](const char *builtInName, int scalarCount) {
        std::ostringstream vs;
        vs << "#version 300 es\n#extension " << clipExt << " : require\n"
           << "in highp vec4 a_position;\n";
        for (int i = 0; i < scalarCount; ++i)
        {
            vs << "out highp float v_" << i << ";\n";
        }
        vs << "void main()\n{\n    gl_Position = a_position;\n    " << builtInName
           << "[0] = 1.0;\n}\n";
        return vs.str();
    };

    auto buildClipCullFS = [&](const char *builtInName, int scalarCount) {
        std::ostringstream fs;
        fs << "#version 300 es\n#extension " << clipExt << " : require\nprecision highp float;\n";
        for (int i = 0; i < scalarCount; ++i)
        {
            fs << "in highp float v_" << i << ";\n";
        }
        fs << "out highp vec4 outColor;\nvoid main()\n{\n"
           << "    outColor = (" << builtInName
           << "[0] > 0.5) ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);\n}\n";
        return fs.str();
    };

    const int validVsCount =
        std::min(maxVaryingLocations - 2, std::max(1, limits.maxVertexOutputComponents - 6));
    const int validFsCount =
        std::min(maxVaryingLocations - 1, std::max(1, limits.maxFragmentInputComponents - 1));

    ANGLE_GL_PROGRAM(progVsClipValid, buildClipCullVS("gl_ClipDistance", validVsCount).c_str(),
                     kZeroInputGreenFS);
    drawAndExpectGreen(progVsClipValid);
    expectProgramLinkRejected(buildClipCullVS("gl_ClipDistance", maxVaryingLocations - 1),
                              kZeroInputGreenFS, expectedVsLimitText, maxVaryingLocations - 1);

    ANGLE_GL_PROGRAM(progFsClipValid, buildClipCullVS("gl_ClipDistance", 0).c_str(),
                     buildClipCullFS("gl_ClipDistance", validFsCount).c_str());
    glEnable(GL_CLIP_DISTANCE0_EXT);
    drawAndExpectGreen(progFsClipValid);
    glDisable(GL_CLIP_DISTANCE0_EXT);
    expectProgramLinkRejected(buildClipCullVS("gl_ClipDistance", 0),
                              buildClipCullFS("gl_ClipDistance", maxVaryingLocations),
                              expectedFsLimitText);

    GLint maxCullDistances = 0;
    glGetIntegerv(GL_MAX_CULL_DISTANCES_EXT, &maxCullDistances);
    ASSERT_GL_NO_ERROR();
    if (maxCullDistances > 0)
    {
        ANGLE_GL_PROGRAM(progVsCullValid, buildClipCullVS("gl_CullDistance", validVsCount).c_str(),
                         kZeroInputGreenFS);
        drawAndExpectGreen(progVsCullValid);
        expectProgramLinkRejected(buildClipCullVS("gl_CullDistance", maxVaryingLocations - 1),
                                  kZeroInputGreenFS, expectedVsLimitText, maxVaryingLocations - 1);
        expectProgramLinkRejected(buildClipCullVS("gl_CullDistance", 0),
                                  buildClipCullFS("gl_CullDistance", maxVaryingLocations),
                                  expectedFsLimitText);
    }
}

// Verify OVR_multiview2 synthesized varying accounting on vertex shaders declaring num_views.
TEST_P(LinkAndRelinkVertexOutputLimitTestES3, DeclaredMultiviewVaryingLimit)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OVR_multiview2"));

    const VaryingLimits limits    = queryVaryingLimits();
    const int maxVaryingLocations = limits.maxVaryingComponents;
    const std::string expectedVsLimitText =
        ExpectedDeclaredVaryingLimitMsg("Vertex", true, maxVaryingLocations);

    auto buildMultiviewVS = [](int scalarCount) {
        std::ostringstream vs;
        vs << "#version 300 es\n#extension GL_OVR_multiview2 : require\n"
           << "layout(num_views = 2) in;\nin highp vec4 a_position;\n";
        for (int i = 0; i < scalarCount; ++i)
        {
            vs << "out highp float v_" << i << ";\n";
        }
        vs << "void main()\n{\n    gl_Position = a_position;\n}\n";
        return vs.str();
    };

    const int validCount =
        std::min(maxVaryingLocations - 2, std::max(1, limits.maxVertexOutputComponents - 6));
    ANGLE_GL_PROGRAM(progMultiviewValid, buildMultiviewVS(validCount).c_str(), kZeroInputGreenFS);
    EXPECT_NE(0u, progMultiviewValid.get());
    ASSERT_GL_NO_ERROR();

    expectProgramLinkRejected(buildMultiviewVS(maxVaryingLocations - 1), kZeroInputGreenFS,
                              expectedVsLimitText, maxVaryingLocations - 1);
}

// Verify relinking a bound valid program with > maxVaryingComponents unmatched outputs fails
// cleanly while preserving the installed executable, and subsequent valid relink succeeds.
TEST_P(LinkAndRelinkVertexOutputLimitTestES3,
       PreservesInstalledExecutableAcrossFailedDeclaredVaryingRelink)
{
    const VaryingLimits limits = queryVaryingLimits();
    const int validCount =
        std::min(limits.maxVaryingComponents, std::max(1, limits.maxVertexOutputComponents - 4));
    const int overCount = limits.maxVaryingComponents + 7;
    const std::string expectedVsLimitText =
        ExpectedDeclaredVaryingLimitMsg("Vertex", true, limits.maxVaryingComponents);

    auto buildVS = [](int varyingCount, bool writeOne) {
        std::ostringstream out;
        out << "#version 300 es\nin highp vec4 a_position;\n";
        for (int i = 0; i < varyingCount; ++i)
        {
            out << "out highp float v_" << i << ";\n";
        }
        out << "void main()\n{\n    gl_Position = a_position;\n";
        if (varyingCount > 0)
        {
            out << "    v_0 = " << (writeOne ? "1.0" : "0.0") << ";\n";
        }
        out << "}\n";
        return out.str();
    };

    constexpr char kFS[] = R"(#version 300 es
precision highp float;
in highp float v_0;
out highp vec4 outColor;
void main()
{
    outColor = (v_0 > 0.5) ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(0.0, 0.0, 1.0, 1.0);
})";

    const std::string vsGreen = buildVS(validCount, true);
    const std::string vsOver  = buildVS(overCount, false);
    const std::string vsBlue  = buildVS(validCount, false);
    const char *vsGreenPtr    = vsGreen.c_str();
    const char *vsOverPtr     = vsOver.c_str();
    const char *vsBluePtr     = vsBlue.c_str();
    const char *fsPtr         = kFS;

    GLShader vs(GL_VERTEX_SHADER);
    GLShader fs(GL_FRAGMENT_SHADER);
    glShaderSource(vs, 1, &vsGreenPtr, nullptr);
    glCompileShader(vs);
    GLint compiled = GL_FALSE;
    glGetShaderiv(vs, GL_COMPILE_STATUS, &compiled);
    ASSERT_GL_TRUE(compiled);

    glShaderSource(fs, 1, &fsPtr, nullptr);
    glCompileShader(fs);
    glGetShaderiv(fs, GL_COMPILE_STATUS, &compiled);
    ASSERT_GL_TRUE(compiled);

    GLProgram prog;
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    GLint linked = GL_FALSE;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    ASSERT_GL_TRUE(linked);

    glUseProgram(prog);
    GLint posLoc = glGetAttribLocation(prog, "a_position");
    ASSERT_NE(-1, posLoc);
    drawAndExpectGreen(prog);

    // Recompile VS to exceed the declared varying limit, replace source without compiling, and
    // relink: link must fail while the previously installed green executable stays intact.
    glShaderSource(vs, 1, &vsOverPtr, nullptr);
    glCompileShader(vs);
    glGetShaderiv(vs, GL_COMPILE_STATUS, &compiled);
    ASSERT_GL_TRUE(compiled);
    glShaderSource(vs, 1, &vsBluePtr, nullptr);

    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    EXPECT_GL_FALSE(linked);
    EXPECT_NE(std::string::npos, GetProgramInfoLogString(prog).find(expectedVsLimitText))
        << "log=" << GetProgramInfoLogString(prog);
    GLint attached = 0;
    glGetProgramiv(prog, GL_ATTACHED_SHADERS, &attached);
    EXPECT_EQ(2, attached);

    // Clear to red and draw with the preserved installed executable without calling glUseProgram.
    glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    setupQuadVertexBuffer(0.5f, 1.0f);
    glEnableVertexAttribArray(posLoc);
    glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);

    // Recompile VS to valid blue and relink: succeeds and updates installed executable.
    glCompileShader(vs);
    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    ASSERT_GL_TRUE(linked);
    glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(prog, "a_position", 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::blue);
    EXPECT_GL_NO_ERROR();
}

// Verify ESSL 1.00 programs up to GL_MAX_VARYING_VECTORS * 4 declared varyings link and render,
// while exceeding that limit in VS or FS fails linking cleanly.
TEST_P(LinkAndRelinkVertexOutputLimitTest, EnforcesDeclaredVaryingLimitInESSL1)
{
    GLint maxVaryingVectors = 0;
    glGetIntegerv(GL_MAX_VARYING_VECTORS, &maxVaryingVectors);
    ASSERT_GL_NO_ERROR();
    const int maxVaryingLocations = maxVaryingVectors * 4;
    const int validCount          = maxVaryingLocations;

    auto buildESSL1VS = [](int varyingCount) {
        std::ostringstream out;
        out << "attribute highp vec4 a_position;\n";
        for (int i = 0; i < varyingCount; ++i)
        {
            out << "varying highp float v_" << i << ";\n";
        }
        out << "void main()\n{\n    gl_Position = a_position;\n";
        if (varyingCount > 0)
        {
            out << "    v_0 = 1.0;\n";
        }
        out << "}\n";
        return out.str();
    };

    constexpr char kFS[] = R"(precision highp float;
varying highp float v_0;
void main()
{
    gl_FragColor = (abs(v_0 - 1.0) < 0.01) ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);
})";

    ANGLE_GL_PROGRAM(validProg, buildESSL1VS(validCount).c_str(), kFS);
    drawAndExpectGreen(validProg);

    expectProgramLinkRejected(buildESSL1VS(maxVaryingLocations + 1), kFS,
                              ExpectedDeclaredVaryingLimitMsg("Vertex", true, maxVaryingLocations));

    std::ostringstream fsOver;
    fsOver << "precision highp float;\n";
    for (int i = 0; i < maxVaryingLocations + 1; ++i)
    {
        fsOver << "varying highp float v_" << i << ";\n";
    }
    fsOver << "void main() { gl_FragColor = vec4(0.0, 1.0, 0.0, 1.0); }\n";
    expectProgramLinkRejected(
        buildESSL1VS(0), fsOver.str(),
        ExpectedDeclaredVaryingLimitMsg("Fragment", false, maxVaryingLocations));
}

ANGLE_INSTANTIATE_TEST_ES2_AND_ES3(LinkAndRelinkTest);

ANGLE_INSTANTIATE_TEST_ES3(LinkAndRelinkTestES3);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(LinkAndRelinkTestES31);
ANGLE_INSTANTIATE_TEST_ES31(LinkAndRelinkTestES31);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(LinkAndRelinkMaxTextureImageUnits13Test);
ANGLE_INSTANTIATE_TEST(LinkAndRelinkMaxTextureImageUnits13Test,
                       ES2_OPENGL().enable(Feature::LimitMaxTextureImageUnitsTo13),
                       ES2_OPENGLES().enable(Feature::LimitMaxTextureImageUnitsTo13),
                       ES3_OPENGL().enable(Feature::LimitMaxTextureImageUnitsTo13),
                       ES3_OPENGLES().enable(Feature::LimitMaxTextureImageUnitsTo13));

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(LinkAndRelinkMaxTextureImageUnits13TestES3);
ANGLE_INSTANTIATE_TEST(LinkAndRelinkMaxTextureImageUnits13TestES3,
                       ES3_OPENGL().enable(Feature::LimitMaxTextureImageUnitsTo13),
                       ES3_OPENGLES().enable(Feature::LimitMaxTextureImageUnitsTo13));

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(LinkAndRelinkVertexOutputLimitTest);
ANGLE_INSTANTIATE_TEST(LinkAndRelinkVertexOutputLimitTest,
                       ES2_OPENGL()
                           .enable(Feature::LimitVertexOutputsAtLinkTime)
                           .enable(Feature::LimitMaxVaryingVectorsTo15),
                       ES2_OPENGLES()
                           .enable(Feature::LimitVertexOutputsAtLinkTime)
                           .enable(Feature::LimitMaxVaryingVectorsTo15),
                       ES3_OPENGL()
                           .enable(Feature::LimitVertexOutputsAtLinkTime)
                           .enable(Feature::LimitMaxVaryingVectorsTo15),
                       ES3_OPENGLES()
                           .enable(Feature::LimitVertexOutputsAtLinkTime)
                           .enable(Feature::LimitMaxVaryingVectorsTo15));

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(LinkAndRelinkVertexOutputLimitTestES3);
ANGLE_INSTANTIATE_TEST(LinkAndRelinkVertexOutputLimitTestES3,
                       ES3_OPENGL().enable(Feature::LimitVertexOutputsAtLinkTime),
                       ES3_OPENGLES().enable(Feature::LimitVertexOutputsAtLinkTime),
                       ES3_OPENGL()
                           .enable(Feature::LimitVertexOutputsAtLinkTime)
                           .enable(Feature::LimitMaxVaryingVectorsTo15),
                       ES3_OPENGLES()
                           .enable(Feature::LimitVertexOutputsAtLinkTime)
                           .enable(Feature::LimitMaxVaryingVectorsTo15));

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(LinkAndRelinkVertexOutputLimitTestES31);
ANGLE_INSTANTIATE_TEST(LinkAndRelinkVertexOutputLimitTestES31,
                       ES31_OPENGL().enable(Feature::LimitVertexOutputsAtLinkTime),
                       ES31_OPENGLES().enable(Feature::LimitVertexOutputsAtLinkTime),
                       ES31_OPENGL()
                           .enable(Feature::LimitVertexOutputsAtLinkTime)
                           .enable(Feature::LimitMaxVaryingVectorsTo15),
                       ES31_OPENGLES()
                           .enable(Feature::LimitVertexOutputsAtLinkTime)
                           .enable(Feature::LimitMaxVaryingVectorsTo15));

}  // namespace
