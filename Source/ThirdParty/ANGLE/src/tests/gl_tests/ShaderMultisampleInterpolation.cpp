//
// Copyright 2023 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Test state requests and compilation of tokens added by OES_shader_multisample_interpolation

#include "gl_tests/ShaderMultisampleInterpolation.h"

#include <sstream>
#include <string>

#include "common/mathutil.h"
#include "test_utils/ANGLETest.h"
#include "test_utils/gl_raii.h"

namespace angle
{

void BuildManySampleVaryingsShaders(size_t numVaryings,
                                    const char *behavior,
                                    std::string *vsOut,
                                    std::string *fsOut)
{
    std::ostringstream vs;
    std::ostringstream fs;

    vs << R"(#version 300 es
#extension GL_OES_shader_multisample_interpolation : )"
       << behavior << R"(
in vec4 a_position;
uniform float u_scale;
)";
    fs << R"(#version 300 es
#extension GL_OES_shader_multisample_interpolation : )"
       << behavior << R"(
precision highp float;
uniform vec2 u_offset;
out vec4 color;
)";

    for (size_t i = 0; i < numVaryings; ++i)
    {
        vs << "sample out vec4 v" << i << ";\n";
        fs << "sample in vec4 v" << i << ";\n";
    }

    vs << R"(void main()
{
    gl_Position = a_position;
)";
    fs << R"(void main()
{
    color = vec4(0.0);
)";

    const float contribution = 1.0f / static_cast<float>(numVaryings * 2);
    for (size_t i = 0; i < numVaryings; ++i)
    {
        vs << "    v" << i << " = a_position * (u_scale * " << (i + 2)
           << ".0) + vec4(float(gl_VertexID) * u_scale * " << (i + 1) << ".0) + vec4(0.0, "
           << contribution << ", 0.0, " << contribution << ");\n";
        fs << "    color += v" << i << " + interpolateAtOffset(v" << i << ", u_offset);\n";
    }

    vs << "}\n";
    fs << "}\n";

    *vsOut = vs.str();
    *fsOut = fs.str();
}

}  // namespace angle

using namespace angle;

namespace
{

class SampleMultisampleInterpolationTest : public ANGLETest<>
{
  public:
    void basicPerSampleShading(std::vector<GLint> samples, bool verify);
    void simpleDraw(bool verify);
    void dispatch();

  protected:
    SampleMultisampleInterpolationTest()
    {
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setExtensionsEnabled(false);
    }
};

void SampleMultisampleInterpolationTest::basicPerSampleShading(std::vector<GLint> samples,
                                                               bool verify)
{
    ASSERT(IsGLExtensionEnabled("GL_OES_sample_variables"));
    ASSERT(IsGLExtensionEnabled("GL_OES_shader_multisample_interpolation"));

    const char kVS[] = R"(#version 300 es
#extension GL_OES_shader_multisample_interpolation : require

in vec4 a_position;
sample out float interpolant;

void main()
{
    gl_Position = a_position;
    interpolant = 0.5;
})";

    const char kFS[] = R"(#version 300 es
#extension GL_OES_sample_variables : require
#extension GL_OES_shader_multisample_interpolation : require

precision highp float;
sample in float interpolant;
out vec4 color;

bool isPow2(int v)
{
    return v != 0 && (v & (v - 1)) == 0;
}

void main()
{
    float r = float(isPow2(gl_SampleMaskIn[0]));
    color = vec4(r, interpolant, 0, 1);
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    for (GLint sampleCount : samples)
    {
        GLFramebuffer fbo;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);

        GLRenderbuffer rbo;
        glBindRenderbuffer(GL_RENDERBUFFER, rbo);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, sampleCount, GL_RGBA8, 1, 1);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
        drawQuad(program, "a_position", 0.0);
        ASSERT_GL_NO_ERROR();

        if (verify)
        {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
            glBlitFramebuffer(0, 0, 1, 1, 0, 0, 1, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST);

            glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
            GLubyte pixel[4];
            glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
            ASSERT_GL_NO_ERROR();

            EXPECT_EQ(pixel[0], 255) << "Samples: " << sampleCount;
        }
    }
}

void SampleMultisampleInterpolationTest::simpleDraw(bool verify)
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    ANGLE_GL_PROGRAM(simpleDrawProgram, essl1_shaders::vs::Simple(), essl1_shaders::fs::Green());
    glUseProgram(simpleDrawProgram);
    drawQuad(simpleDrawProgram, "a_position", 0.0);
    if (verify)
    {
        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    }
}

void SampleMultisampleInterpolationTest::dispatch()
{
    constexpr char kCS[] = R"(#version 310 es
layout(local_size_x=4, local_size_y=3, local_size_z=2) in;
layout(rgba32ui) uniform highp writeonly uimage2D imageOut;
void main()
{
    uvec3 temp = gl_NumWorkGroups;
    imageStore(imageOut, ivec2(gl_GlobalInvocationID.xy), uvec4(temp, 0u));
})";

    ANGLE_GL_COMPUTE_PROGRAM(computeProgram, kCS);

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32UI, 4, 3);
    EXPECT_GL_NO_ERROR();

    glBindImageTexture(0, texture, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32UI);
    EXPECT_GL_NO_ERROR();

    glUseProgram(computeProgram);
    glDispatchCompute(8, 4, 2);
    EXPECT_GL_NO_ERROR();
}

// Test state queries
TEST_P(SampleMultisampleInterpolationTest, StateQueries)
{
    // New state queries fail without the extension
    {
        GLint bits = 0;
        glGetIntegerv(GL_FRAGMENT_INTERPOLATION_OFFSET_BITS_OES, &bits);
        EXPECT_GL_ERROR(GL_INVALID_ENUM);
        EXPECT_EQ(bits, 0);

        GLfloat minOffset = 0.0f;
        glGetFloatv(GL_MIN_FRAGMENT_INTERPOLATION_OFFSET_OES, &minOffset);
        EXPECT_GL_ERROR(GL_INVALID_ENUM);
        EXPECT_EQ(minOffset, 0.0f);

        GLfloat maxOffset = 0.0f;
        glGetFloatv(GL_MAX_FRAGMENT_INTERPOLATION_OFFSET_OES, &maxOffset);
        EXPECT_GL_ERROR(GL_INVALID_ENUM);
        EXPECT_EQ(maxOffset, 0.0f);

        ASSERT_GL_NO_ERROR();
    }

    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_shader_multisample_interpolation"));

    // Implementation-dependent values
    {
        GLint bits = 0;
        glGetIntegerv(GL_FRAGMENT_INTERPOLATION_OFFSET_BITS_OES, &bits);
        EXPECT_GE(bits, 4);

        GLfloat minOffset = 0.0f;
        glGetFloatv(GL_MIN_FRAGMENT_INTERPOLATION_OFFSET_OES, &minOffset);
        EXPECT_LE(minOffset, -0.5f + std::pow(2, -bits));

        GLfloat maxOffset = 0.0f;
        glGetFloatv(GL_MAX_FRAGMENT_INTERPOLATION_OFFSET_OES, &maxOffset);
        EXPECT_GE(maxOffset, 0.5f - std::pow(2, -bits));

        ASSERT_GL_NO_ERROR();
    }
}

// Test gl_SampleMaskIn values with per-sample shading
TEST_P(SampleMultisampleInterpolationTest, SampleMaskInPerSample)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_sample_variables"));
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_shader_multisample_interpolation"));

    basicPerSampleShading({0, 4}, true);
}

// Test gl_SampleMaskIn values with per-sample noperspective shading
TEST_P(SampleMultisampleInterpolationTest, SampleMaskInPerSampleNoPerspective)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_sample_variables"));
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_shader_multisample_interpolation"));
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_NV_shader_noperspective_interpolation"));

    const char kVS[] = R"(#version 300 es
#extension GL_OES_shader_multisample_interpolation : require
#extension GL_NV_shader_noperspective_interpolation : require

in vec4 a_position;
noperspective sample out float interpolant;

void main()
{
    gl_Position = a_position;
    interpolant = 0.5;
})";

    const char kFS[] = R"(#version 300 es
#extension GL_OES_sample_variables : require
#extension GL_OES_shader_multisample_interpolation : require
#extension GL_NV_shader_noperspective_interpolation : require

precision highp float;
noperspective sample in float interpolant;
out vec4 color;

bool isPow2(int v)
{
    return v != 0 && (v & (v - 1)) == 0;
}

void main()
{
    float r = float(isPow2(gl_SampleMaskIn[0]));
    color = vec4(r, interpolant, 0, 1);
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    for (GLint sampleCount : {0, 4})
    {
        GLFramebuffer fbo;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);

        GLRenderbuffer rbo;
        glBindRenderbuffer(GL_RENDERBUFFER, rbo);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, sampleCount, GL_RGBA8, 1, 1);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
        drawQuad(program, "a_position", 0.0);
        ASSERT_GL_NO_ERROR();

        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, 1, 1, 0, 0, 1, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST);

        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        GLubyte pixel[4];
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        ASSERT_GL_NO_ERROR();

        EXPECT_EQ(pixel[0], 255) << "Samples: " << sampleCount;
    }
}

// Test that a shader with interpolateAt* calls and directly used interpolants compiles
// successfully.
TEST_P(SampleMultisampleInterpolationTest, CompileInterpolateAt)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_shader_multisample_interpolation"));

    EnsureGLExtensionEnabled("GL_NV_shader_noperspective_interpolation");

    constexpr char kVS[] = R"(#version 300 es
#extension GL_OES_shader_multisample_interpolation : require
#extension GL_NV_shader_noperspective_interpolation : enable

precision highp float;

out float interpolant;
out float interpolantArray[2];

centroid out float interpolantCentroid;
centroid out float interpolantCentroidArray[2];

sample out float interpolantSample;
sample out float interpolantSampleArray[2];

smooth out float interpolantSmooth;
smooth out float interpolantSmoothArray[2];

flat out float interpolantFlat;
flat out float interpolantFlatArray[2];

#ifdef GL_NV_shader_noperspective_interpolation
noperspective out float interpolantNp;
noperspective out float interpolantNpArray[2];

noperspective centroid out float interpolantNpCentroid;
noperspective centroid out float interpolantNpCentroidArray[2];

noperspective sample out float interpolantNpSample;
noperspective sample out float interpolantNpSampleArray[2];
#endif

void main()
{
    gl_Position = vec4(0, 0, 0, 1);

    interpolant = 1.0;
    interpolantArray[1] = 2.0;

    interpolantCentroid = 3.0;
    interpolantCentroidArray[1] = 4.0;

    interpolantSample = 5.0;
    interpolantSampleArray[1] = 6.0;

    interpolantSmooth = 7.0;
    interpolantSmoothArray[1] = 8.0;

    interpolantFlat = 9.0;
    interpolantFlatArray[1] = 10.0;

#ifdef GL_NV_shader_noperspective_interpolation
    interpolantNp = 11.0;
    interpolantNpArray[1] = 12.0;

    interpolantNpCentroid = 13.0;
    interpolantNpCentroidArray[1] = 14.0;

    interpolantNpSample = 15.0;
    interpolantNpSampleArray[1] = 16.0;
#endif
})";

    constexpr char kFS[] = R"(#version 300 es
#extension GL_OES_shader_multisample_interpolation : require
#extension GL_NV_shader_noperspective_interpolation : enable

precision highp float;

in float interpolant;
in float interpolantArray[2];

centroid in float interpolantCentroid;
centroid in float interpolantCentroidArray[2];

sample in float interpolantSample;
sample in float interpolantSampleArray[2];

smooth in float interpolantSmooth;
smooth in float interpolantSmoothArray[2];

flat in float interpolantFlat;
flat in float interpolantFlatArray[2];

#ifdef GL_NV_shader_noperspective_interpolation
noperspective in float interpolantNp;
noperspective in float interpolantNpArray[2];

noperspective centroid in float interpolantNpCentroid;
noperspective centroid in float interpolantNpCentroidArray[2];

noperspective sample in float interpolantNpSample;
noperspective sample in float interpolantNpSampleArray[2];
#endif

out vec4 color;

void main()
{
    float r;

    r += interpolateAtCentroid(interpolant);
    r += interpolateAtSample(interpolant, int(interpolant));
    r += interpolateAtOffset(interpolant, vec2(interpolant));

    r += interpolateAtCentroid(interpolantArray[1]);
    r += interpolateAtSample(interpolantArray[1], int(interpolantArray[0]));
    r += interpolateAtOffset(interpolantArray[1], vec2(interpolantArray[0]));

    r += interpolateAtCentroid(interpolantCentroid);
    r += interpolateAtSample(interpolantCentroid, int(interpolantCentroid));
    r += interpolateAtOffset(interpolantCentroid, vec2(interpolantCentroid));

    r += interpolateAtCentroid(interpolantCentroidArray[1]);
    r += interpolateAtSample(interpolantCentroidArray[1], int(interpolantCentroidArray[0]));
    r += interpolateAtOffset(interpolantCentroidArray[1], vec2(interpolantCentroidArray[0]));

    r += interpolateAtCentroid(interpolantSample);
    r += interpolateAtSample(interpolantSample, int(interpolantSample));
    r += interpolateAtOffset(interpolantSample, vec2(interpolantSample));

    r += interpolateAtCentroid(interpolantSampleArray[1]);
    r += interpolateAtSample(interpolantSampleArray[1], int(interpolantSampleArray[0]));
    r += interpolateAtOffset(interpolantSampleArray[1], vec2(interpolantSampleArray[0]));

    r += interpolateAtCentroid(interpolantSmooth);
    r += interpolateAtSample(interpolantSmooth, int(interpolantSmooth));
    r += interpolateAtOffset(interpolantSmooth, vec2(interpolantSmooth));

    r += interpolateAtCentroid(interpolantSmoothArray[1]);
    r += interpolateAtSample(interpolantSmoothArray[1], int(interpolantSmoothArray[0]));
    r += interpolateAtOffset(interpolantSmoothArray[1], vec2(interpolantSmoothArray[0]));

    r += interpolateAtCentroid(interpolantFlat);
    r += interpolateAtSample(interpolantFlat, int(interpolantFlat));
    r += interpolateAtOffset(interpolantFlat, vec2(interpolantFlat));

    r += interpolateAtCentroid(interpolantFlatArray[1]);
    r += interpolateAtSample(interpolantFlatArray[1], int(interpolantFlatArray[0]));
    r += interpolateAtOffset(interpolantFlatArray[1], vec2(interpolantFlatArray[0]));

#ifdef GL_NV_shader_noperspective_interpolation
    r += interpolateAtCentroid(interpolantNp);
    r += interpolateAtSample(interpolantNp, int(interpolantNp));
    r += interpolateAtOffset(interpolantNp, vec2(interpolantNp));

    r += interpolateAtCentroid(interpolantNpArray[1]);
    r += interpolateAtSample(interpolantNpArray[1], int(interpolantNpArray[0]));
    r += interpolateAtOffset(interpolantNpArray[1], vec2(interpolantNpArray[0]));

    r += interpolateAtCentroid(interpolantNpCentroid);
    r += interpolateAtSample(interpolantNpCentroid, int(interpolantNpCentroid));
    r += interpolateAtOffset(interpolantNpCentroid, vec2(interpolantNpCentroid));

    r += interpolateAtCentroid(interpolantNpCentroidArray[1]);
    r += interpolateAtSample(interpolantNpCentroidArray[1], int(interpolantNpCentroidArray[0]));
    r += interpolateAtOffset(interpolantNpCentroidArray[1], vec2(interpolantNpCentroidArray[0]));

    r += interpolateAtCentroid(interpolantNpSample);
    r += interpolateAtSample(interpolantNpSample, int(interpolantNpSample));
    r += interpolateAtOffset(interpolantNpSample, vec2(interpolantNpSample));

    r += interpolateAtCentroid(interpolantNpSampleArray[1]);
    r += interpolateAtSample(interpolantNpSampleArray[1], int(interpolantNpSampleArray[0]));
    r += interpolateAtOffset(interpolantNpSampleArray[1], vec2(interpolantNpSampleArray[0]));
#endif

    color = vec4(r);
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
}

// Test that nested interpolateAtOffset calls (the offset argument is itself an interpolateAtOffset)
// compile and draw correctly.
TEST_P(SampleMultisampleInterpolationTest, CompileNestedInterpolateAtOffset)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_shader_multisample_interpolation"));

    constexpr char kVS[] = R"(#version 300 es
in vec4 a_position;
out vec2 interpolant;

void main()
{
    gl_Position = a_position;
    // Keep the interpolant constant across the primitive: interpolateAtOffset samples at an
    // implementation-defined location, so a constant keeps the drawn result the same everywhere.
    // 0.25 also keeps the nested call's result within [-0.4375, 0.4375], the offset range that is
    // safe on all drivers (some do not include the pixel edges).
    interpolant = vec2(0.0, 0.25);
})";

    constexpr char kFS[] = R"(#version 300 es
#extension GL_OES_shader_multisample_interpolation : require

precision highp float;

in vec2 interpolant;

out vec4 color;

void main()
{
    // The offset (second) argument of the outer interpolateAtOffset is itself an
    // interpolateAtOffset call.
    color = vec4(interpolateAtOffset(interpolant, interpolateAtOffset(interpolant, vec2(0.25))),
                 0.0, 1.0);
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);

    // Draw and verify: with a constant interpolant of (0.0, 0.25), both interpolateAtOffset calls
    // return it, so the fragment output is vec4(0.0, 0.25, 0.0, 1.0). 0.25 becomes 63 or 64 after
    // unorm8 conversion, so allow an off-by-one.
    drawQuad(program, "a_position", 0.0f);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_NEAR(0, 0, GLColor(0, 64, 0, 255), 1);
}

class SampleMultisampleInterpolationTest31 : public SampleMultisampleInterpolationTest
{};

// Test per-sample shading draw -> simple draw -> per-sample shading draw
TEST_P(SampleMultisampleInterpolationTest31, SampleShadingThenSimpleDraw)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_sample_variables"));
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_shader_multisample_interpolation"));

    // Draw with sample shading
    basicPerSampleShading({4}, false);

    // Draw without sample shading
    simpleDraw(false);

    // Draw with sample shading, again
    basicPerSampleShading({4}, true);
}

// Test per-sample shading draw -> dispatch
TEST_P(SampleMultisampleInterpolationTest31, SampleShadingThenCompute)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_sample_variables"));
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_shader_multisample_interpolation"));

    // Draw with sample shading
    basicPerSampleShading({4}, false);

    // Dispatch with compute shader
    dispatch();
}

// Test dispatch -> per-sample shading draw
TEST_P(SampleMultisampleInterpolationTest31, ComputeThenSampleShading)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_sample_variables"));
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_shader_multisample_interpolation"));

    // Dispatch with compute shader
    dispatch();

    // Draw with sample shading
    basicPerSampleShading({4}, false);
}

// Test per-sample shading draw -> dispatch -> simple draw
TEST_P(SampleMultisampleInterpolationTest31, SampleShadingThenComputeThenSimpleDraw)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_sample_variables"));
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_shader_multisample_interpolation"));

    // Draw with sample shading
    basicPerSampleShading({4}, false);

    // Dispatch with compute shader
    dispatch();

    // Draw without sample shading
    simpleDraw(true);
}

// Test per-sample shading draw -> dispatch -> per-sample shading draw
TEST_P(SampleMultisampleInterpolationTest31, SampleShadingThenComputeThenSampleShading)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_sample_variables"));
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_shader_multisample_interpolation"));

    // Draw with sample shading
    basicPerSampleShading({4}, false);

    // Dispatch with compute shader
    dispatch();

    // Draw with sample shading, again
    basicPerSampleShading({4}, true);
}

// Test simple draw -> dispatch -> per-sample shading draw
TEST_P(SampleMultisampleInterpolationTest31, SimpleDrawThenComputeThenSampleShading)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_sample_variables"));
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_shader_multisample_interpolation"));

    // Draw without sample shading
    simpleDraw(false);

    // Dispatch with compute shader
    dispatch();

    // Draw with sample shading
    basicPerSampleShading({4}, true);
}

// Test linking and drawing with more than 16 sample-qualified varyings that are each read both
// directly and through interpolateAtOffset().
TEST_P(SampleMultisampleInterpolationTest, ManySampleVaryingsWithInterpolateAtOffset)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_shader_multisample_interpolation"));

    constexpr size_t kNumVaryings = 24;
    GLint maxVaryingVectors       = 0;
    glGetIntegerv(GL_MAX_VARYING_VECTORS, &maxVaryingVectors);
    ANGLE_SKIP_TEST_IF(maxVaryingVectors < static_cast<GLint>(kNumVaryings));

    std::string vs;
    std::string fs;
    BuildManySampleVaryingsShaders(kNumVaryings, "require", &vs, &fs);

    ANGLE_GL_PROGRAM(program, vs.c_str(), fs.c_str());
    glUseProgram(program);
    glUniform1f(glGetUniformLocation(program, "u_scale"), 0.0f);
    glUniform2f(glGetUniformLocation(program, "u_offset"), 0.0f, 0.0f);

    drawQuad(program, "a_position", 0.5f);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_NEAR(0, 0, GLColor::green, 1);
}

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(SampleMultisampleInterpolationTest);
ANGLE_INSTANTIATE_TEST_ES3(SampleMultisampleInterpolationTest);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(SampleMultisampleInterpolationTest31);
ANGLE_INSTANTIATE_TEST_ES31(SampleMultisampleInterpolationTest31);

}  // anonymous namespace
