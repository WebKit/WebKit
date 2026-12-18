//
// Copyright 2015 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#include "test_utils/ANGLETest.h"

#include <array>
#include <cstring>
#include <sstream>
#include <vector>
#include "test_utils/gl_raii.h"

using namespace angle;

class IncompleteTextureTest : public ANGLETest<>
{
  protected:
    IncompleteTextureTest()
    {
        setWindowWidth(128);
        setWindowHeight(128);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

    void testSetUp() override
    {
        constexpr char kVS[] = R"(precision highp float;
attribute vec4 position;
varying vec2 texcoord;

void main()
{
    gl_Position = position;
    texcoord = (position.xy * 0.5) + 0.5;
})";

        constexpr char kFS[] = R"(precision highp float;
uniform sampler2D tex;
varying vec2 texcoord;

void main()
{
    gl_FragColor = texture2D(tex, texcoord);
})";

        mProgram = CompileProgram(kVS, kFS);
        if (mProgram == 0)
        {
            FAIL() << "shader compilation failed.";
        }

        mTextureUniformLocation = glGetUniformLocation(mProgram, "tex");
    }

    void testTearDown() override { glDeleteProgram(mProgram); }

    GLuint mProgram;
    GLint mTextureUniformLocation;
};

class IncompleteTextureTestES3 : public ANGLETest<>
{
  protected:
    IncompleteTextureTestES3()
    {
        setWindowWidth(128);
        setWindowHeight(128);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

  public:
    void setupFramebuffer(const GLenum sizedInternalFormat)
    {
        glBindRenderbuffer(GL_RENDERBUFFER, mRenderbuffer);
        glRenderbufferStorage(GL_RENDERBUFFER, sizedInternalFormat, getWindowWidth(),
                              getWindowHeight());
        ASSERT_GL_NO_ERROR();

        glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffer);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                  mRenderbuffer);
        glViewport(0, 0, getWindowWidth(), getWindowHeight());
        ASSERT_GL_NO_ERROR();
    }

  private:
    GLRenderbuffer mRenderbuffer;
    GLFramebuffer mFramebuffer;
};

class IncompleteTextureTestES31 : public ANGLETest<>
{
  protected:
    IncompleteTextureTestES31()
    {
        setWindowWidth(128);
        setWindowHeight(128);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }
};

// Test rendering with an incomplete texture.
TEST_P(IncompleteTextureTest, IncompleteTexture2D)
{
    GLTexture tex;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);

    glUseProgram(mProgram);
    glUniform1i(mTextureUniformLocation, 0);

    constexpr GLsizei kTextureSize = 2;
    std::vector<GLColor> textureData(kTextureSize * kTextureSize, GLColor::red);

    // Make a complete texture.
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kTextureSize, kTextureSize, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, textureData.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);

    // Should be complete - expect red.
    drawQuad(mProgram, "position", 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red) << "complete texture should be red";

    // Make texture incomplete.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);

    // Should be incomplete - expect black.
    drawQuad(mProgram, "position", 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::black) << "incomplete texture should be black";

    // Make texture complete by defining the second mip.
    glTexImage2D(GL_TEXTURE_2D, 1, GL_RGBA, kTextureSize >> 1, kTextureSize >> 1, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, textureData.data());

    // Should be complete - expect red.
    drawQuad(mProgram, "position", 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red) << "mip-complete texture should be red";
}

// Tests redefining a texture with half the size works as expected.
TEST_P(IncompleteTextureTest, UpdateTexture)
{
    GLTexture tex;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);

    glUseProgram(mProgram);
    glUniform1i(mTextureUniformLocation, 0);

    constexpr GLsizei redTextureSize = 64;
    std::vector<GLColor> redTextureData(redTextureSize * redTextureSize, GLColor::red);
    for (GLint mip = 0; mip < 7; ++mip)
    {
        const GLsizei mipSize = redTextureSize >> mip;

        glTexImage2D(GL_TEXTURE_2D, mip, GL_RGBA, mipSize, mipSize, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     redTextureData.data());
    }

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    drawQuad(mProgram, "position", 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    constexpr GLsizei greenTextureSize = 32;
    std::vector<GLColor> greenTextureData(greenTextureSize * greenTextureSize, GLColor::green);

    for (GLint mip = 0; mip < 6; ++mip)
    {
        const GLsizei mipSize = greenTextureSize >> mip;

        glTexSubImage2D(GL_TEXTURE_2D, mip, mipSize, mipSize, mipSize, mipSize, GL_RGBA,
                        GL_UNSIGNED_BYTE, greenTextureData.data());
    }

    drawQuad(mProgram, "position", 0.5f);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() - greenTextureSize, getWindowHeight() - greenTextureSize,
                          GLColor::green);
}

// Tests binding an incomplete texture mid-render-pass without breaking the render pass.
TEST_P(IncompleteTextureTest, IncompleteTextureMidRenderPass)
{
    GLTexture tex;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);

    constexpr GLsizei kTextureSize = 2;
    std::vector<GLColor> textureData(kTextureSize * kTextureSize, GLColor::red);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kTextureSize, kTextureSize, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, textureData.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);

    glUseProgram(mProgram);
    glUniform1i(mTextureUniformLocation, 0);

    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Draw the left half using the complete texture, starting the render pass.
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, getWindowWidth() / 2, getWindowHeight());
    drawQuad(mProgram, "position", 0.5f);

    // Draw the right half using an unbound (incomplete) texture in the same render pass.
    glBindTexture(GL_TEXTURE_2D, 0);
    glScissor(getWindowWidth() / 2, 0, getWindowWidth() / 2, getWindowHeight());
    drawQuad(mProgram, "position", 0.5f);
    glDisable(GL_SCISSOR_TEST);
    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() - 1, 0, GLColor::black);
}

// Tests that incomplete textures don't get initialized with the unpack buffer contents.
TEST_P(IncompleteTextureTestES3, UnpackBufferBound)
{
    std::vector<GLColor> red(16, GLColor::red);

    GLBuffer unpackBuffer;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, red.size() * sizeof(GLColor), red.data(), GL_STATIC_DRAW);

    draw2DTexturedQuad(0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::black);
}

// Verify across backends (including IncompleteTextureSet backends) that sampling an incomplete
// texture after uploading from a PIXEL_UNPACK_BUFFER with custom unpack state does not corrupt the
// incomplete texture or disturb the client PBO/unpack state for subsequent uploads.
TEST_P(IncompleteTextureTestES3, UnpackBufferNativelyBoundAndCustomUnpackState)
{
    const std::array<GLColor, 4> kPboPixels = {
        GLColor::blue,
        GLColor::red,
        GLColor::yellow,
        GLColor::cyan,
    };
    GLBuffer pbo;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, sizeof(kPboPixels), kPboPixels.data(), GL_STATIC_DRAW);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 2);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 1);

    // Perform an upload so the backend natively binds pbo and applies the custom unpack state.
    GLTexture syncTex;
    glBindTexture(GL_TEXTURE_2D, syncTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    ASSERT_GL_NO_ERROR();

    // Draw using an incomplete texture while pbo is still natively bound.
    GLTexture incompleteTex;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, incompleteTex);
    draw2DTexturedQuad(0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::black);

    // Without rebinding PBO or resetting unpack state, verify both remain intact for uploads.
    GLTexture postDrawPboTex;
    glBindTexture(GL_TEXTURE_2D, postDrawPboTex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 2);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 2, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    ASSERT_GL_NO_ERROR();

    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);

    GLFramebuffer checkFbo;
    glBindFramebuffer(GL_FRAMEBUFFER, checkFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, postDrawPboTex, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(0, 1, GLColor::cyan);
}

// Tests that the incomplete multisample texture has the correct alpha value.
TEST_P(IncompleteTextureTestES31, MultisampleTexture)
{
    constexpr char kVS[] = R"(#version 310 es
in vec2 position;
out vec2 texCoord;
void main()
{
    gl_Position = vec4(position, 0, 1);
    texCoord = (position * 0.5) + 0.5;
})";

    constexpr char kFS[] = R"(#version 310 es
precision mediump float;
in vec2 texCoord;
out vec4 color;
uniform mediump sampler2DMS tex;
void main()
{
    ivec2 texSize = textureSize(tex);
    ivec2 texel = ivec2(vec2(texSize) * texCoord);
    color = texelFetch(tex, texel, 0);
})";

    glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    // The zero texture will be incomplete by default.
    ANGLE_GL_PROGRAM(program, kVS, kFS);
    drawQuad(program, "position", 0.5f);
    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::black);
}

// This mirrors a scenario seen in GFXBench Car Chase where a
// default CUBE_MAP_ARRAY texture is used without being setup.
// Its ends up sampling from an incomplete texture.
TEST_P(IncompleteTextureTestES31, IncompleteTextureCubeMapArray)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_texture_cube_map_array"));

    constexpr char kVS[] =
        R"(#version 310 es
        precision mediump float;
        in vec3 pos;
        void main() {
            gl_Position = vec4(pos, 1.0);
        })";

    constexpr char kFS[] =
        R"(#version 310 es
        #extension GL_EXT_texture_cube_map_array : enable
        precision mediump float;
        out vec4 color;
        uniform lowp samplerCubeArray uTex;
        void main(){
            vec4 outColor = vec4(0.0);

            // Pull a color from each cube face to ensure they are all initialized
            outColor += texture(uTex, vec4(1.0, 0.0, 0.0, 0.0));
            outColor += texture(uTex, vec4(-1.0, 0.0, 0.0, 0.0));
            outColor += texture(uTex, vec4(0.0, 1.0, 0.0, 0.0));
            outColor += texture(uTex, vec4(0.0, -1.0, 0.0, 0.0));
            outColor += texture(uTex, vec4(0.0, 0.0, 1.0, 0.0));
            outColor += texture(uTex, vec4(0.0, 0.0, -1.0, 0.0));

            color = outColor;
        })";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    glUniform1i(glGetUniformLocation(program, "uTex"), 0);
    glActiveTexture(GL_TEXTURE0);

    // Bind the default texture and don't set it up. This ends up being incomplete.
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, 0);

    drawQuad(program, "pos", 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_COLOR_EQ(0, 0, angle::GLColor::black);
}

// Verifies that an incomplete integer texture has a signed integer type default value.
TEST_P(IncompleteTextureTestES3, IntegerType)
{
    // GLES backend on Adreno has a problem to create a incomplete texture, although it doesn't go
    // through the routine which creates a incomplete texture in the ANGLE driver.
    ANGLE_SKIP_TEST_IF(IsAdreno() && IsAndroid() && IsOpenGLES());

    constexpr char kVS[] = R"(#version 300 es
in highp vec2 position;
out highp vec2 texCoord;
void main()
{
    gl_Position = vec4(position, 0, 1);
    texCoord = (position * 0.5) + 0.5;
})";

    constexpr char kFS[] = R"(#version 300 es
in highp vec2 texCoord;
out highp ivec4 color;
uniform highp isampler2D tex;
void main()
{
    ivec2 texSize = textureSize(tex, 0);
    ivec2 texel = ivec2(vec2(texSize) * texCoord);
    color = texelFetch(tex, texel, 0);
})";

    constexpr GLint clearColori[4] = {-10, 20, -30, 40};
    constexpr GLint blackColori[4] = {0, 0, 0, 127};

    setupFramebuffer(GL_RGBA8I);
    glClearBufferiv(GL_COLOR, 0, clearColori);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_8I(0, 0, clearColori[0], clearColori[1], clearColori[2], clearColori[3]);

    // Since no texture attachment has been specified, it is incomplete by definition
    ANGLE_GL_PROGRAM(program, kVS, kFS);

    glUseProgram(program);

    drawQuad(program, "position", 0.5f);
    ASSERT_GL_NO_ERROR();

    const int width  = getWindowWidth() - 1;
    const int height = getWindowHeight() - 1;
    EXPECT_PIXEL_8I(0, 0, blackColori[0], blackColori[1], blackColori[2], blackColori[3]);
    EXPECT_PIXEL_8I(width, 0, blackColori[0], blackColori[1], blackColori[2], blackColori[3]);
    EXPECT_PIXEL_8I(0, height, blackColori[0], blackColori[1], blackColori[2], blackColori[3]);
    EXPECT_PIXEL_8I(width, height, blackColori[0], blackColori[1], blackColori[2], blackColori[3]);
}

// Verifies that an incomplete unsigned integer texture has an unsigned integer type default value.
TEST_P(IncompleteTextureTestES3, UnsignedIntegerType)
{
    // GLES backend on Adreno has a problem to create a incomplete texture, although it doesn't go
    // through the routine which creates a incomplete texture in the ANGLE driver.
    ANGLE_SKIP_TEST_IF(IsAdreno() && IsAndroid() && IsOpenGLES());

    constexpr char kVS[] = R"(#version 300 es
in highp vec2 position;
out highp vec2 texCoord;
void main()
{
    gl_Position = vec4(position, 0, 1);
    texCoord = (position * 0.5) + 0.5;
})";

    constexpr char kFS[] = R"(#version 300 es
in highp vec2 texCoord;
out highp uvec4 color;
uniform highp usampler2D tex;
void main()
{
    ivec2 texSize = textureSize(tex, 0);
    ivec2 texel = ivec2(vec2(texSize) * texCoord);
    color = texelFetch(tex, texel, 0);
})";

    constexpr GLuint clearColorui[4] = {40, 30, 20, 10};
    constexpr GLuint blackColorui[4] = {0, 0, 0, 255};

    setupFramebuffer(GL_RGBA8UI);
    glClearBufferuiv(GL_COLOR, 0, clearColorui);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_8UI(0, 0, clearColorui[0], clearColorui[1], clearColorui[2], clearColorui[3]);

    // Since no texture attachment has been specified, it is incomplete by definition
    ANGLE_GL_PROGRAM(program, kVS, kFS);

    glUseProgram(program);

    drawQuad(program, "position", 0.5f);
    ASSERT_GL_NO_ERROR();

    const int width  = getWindowWidth() - 1;
    const int height = getWindowHeight() - 1;
    EXPECT_PIXEL_8UI(0, 0, blackColorui[0], blackColorui[1], blackColorui[2], blackColorui[3]);
    EXPECT_PIXEL_8UI(width, 0, blackColorui[0], blackColorui[1], blackColorui[2], blackColorui[3]);
    EXPECT_PIXEL_8UI(0, height, blackColorui[0], blackColorui[1], blackColorui[2], blackColorui[3]);
    EXPECT_PIXEL_8UI(width, height, blackColorui[0], blackColorui[1], blackColorui[2],
                     blackColorui[3]);
}

// Verifies that we are able to create an incomplete shadow texture.
TEST_P(IncompleteTextureTestES3, ShadowType)
{
    // GLES backend on Adreno has a problem to create a incomplete texture, although it doesn't go
    // through the routine which creates a incomplete texture in the ANGLE driver.
    ANGLE_SKIP_TEST_IF(IsAdreno() && IsAndroid() && IsOpenGLES());

    // http://anglebug.com/42264125
    ANGLE_SKIP_TEST_IF(IsD3D11());

    constexpr char kVS[] = R"(#version 300 es
in highp vec2 position;
out highp vec3 texCoord;
void main()
{
    gl_Position = vec4(position, 0, 1);
    texCoord = vec3(((position * 0.5) + 0.5), 0.5);
})";

    constexpr char kFS[] = R"(#version 300 es
in highp vec3 texCoord;
out highp vec4 color;
uniform highp sampler2DShadow tex;
void main()
{
    color = vec4(vec3(texture(tex, texCoord)), 1.0f);
})";

    constexpr GLColor clearColor = {10, 40, 20, 30};
    constexpr GLColor blackColor = {0, 0, 0, 255};

    setupFramebuffer(GL_RGBA8);
    glClearBufferfv(GL_COLOR, 0, clearColor.toNormalizedVector().data());
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_EQ(0, 0, clearColor[0], clearColor[1], clearColor[2], clearColor[3]);

    // Since no texture attachment has been specified, it is incomplete by definition
    ANGLE_GL_PROGRAM(program, kVS, kFS);

    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "tex"), 1);
    ASSERT_GL_NO_ERROR();

    drawQuad(program, "position", 0.5f);
    ASSERT_GL_NO_ERROR();

    const int width  = getWindowWidth() - 1;
    const int height = getWindowHeight() - 1;
    EXPECT_PIXEL_EQ(0, 0, blackColor[0], blackColor[1], blackColor[2], blackColor[3]);
    EXPECT_PIXEL_EQ(width, 0, blackColor[0], blackColor[1], blackColor[2], blackColor[3]);
    EXPECT_PIXEL_EQ(0, height, blackColor[0], blackColor[1], blackColor[2], blackColor[3]);
    EXPECT_PIXEL_EQ(width, height, blackColor[0], blackColor[1], blackColor[2], blackColor[3]);
}

namespace
{
// The formats of the textures that IncompleteTextureSamplingTestES3 samples.
enum class SampledFormat
{
    // RGBA8, which is texture-filterable.
    Float,
    // RGBA32F, which isn't texture-filterable without GL_OES_texture_float_linear.
    NonFilterableFloat,
    Signed,
    Unsigned,
    Depth,
};

// The ways that IncompleteTextureSamplingTestES3 makes a texture incomplete (OpenGL ES 3.0 section
// 3.8.13).
enum class Incompleteness
{
    // No image is specified.
    NoImage,
    // Only level 0 of a 2x2 texture is specified, and the minification filter requires a mipmap.
    MipmapFilterWithoutMipmaps,
    // Only level 0 is specified, and the base level is 1.
    BaseLevelWithoutImage,
    // The texture is complete, but the sampler object bound to the texture unit has a minification
    // filter that requires a mipmap (OpenGL ES 3.0 section 3.8.13.1).
    SamplerObjectMipmapFilter,
    // The format isn't texture-filterable, and the magnification filter is LINEAR.
    LinearFilterOfNonFilterableFormat,
    // Only the positive X face of a cube map texture is specified.
    NotCubeComplete,
};

const char *IncompletenessName(Incompleteness incompleteness)
{
    switch (incompleteness)
    {
        case Incompleteness::NoImage:
            return "NoImage";
        case Incompleteness::MipmapFilterWithoutMipmaps:
            return "MipmapFilterWithoutMipmaps";
        case Incompleteness::BaseLevelWithoutImage:
            return "BaseLevelWithoutImage";
        case Incompleteness::SamplerObjectMipmapFilter:
            return "SamplerObjectMipmapFilter";
        case Incompleteness::LinearFilterOfNonFilterableFormat:
            return "LinearFilterOfNonFilterableFormat";
        case Incompleteness::NotCubeComplete:
            return "NotCubeComplete";
    }
    return "";
}

// Tests that texture lookups of incomplete textures return (0, 0, 0, 1) for non-shadow samplers
// and 0 for shadow samplers (OpenGL ES 3.0 sections 2.12.9.4 and 3.9.2.1), in vertex and fragment
// shaders, for each way that a texture is incomplete, and that the texture is sampled once it is
// complete.
class IncompleteTextureSamplingTestES3 : public ANGLETest<>
{
  protected:
    IncompleteTextureSamplingTestES3()
    {
        setWindowWidth(16);
        setWindowHeight(16);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

    void testIncompleteTextures(GLenum textureType, SampledFormat format)
    {
        if (format == SampledFormat::NonFilterableFloat)
        {
            // RGBA32F is texture-filterable with GL_OES_texture_float_linear.
            ANGLE_SKIP_TEST_IF(IsGLExtensionEnabled("GL_OES_texture_float_linear"));
        }

        std::vector<Incompleteness> incompletenesses = {
            Incompleteness::NoImage, Incompleteness::MipmapFilterWithoutMipmaps,
            Incompleteness::BaseLevelWithoutImage, Incompleteness::SamplerObjectMipmapFilter};
        if (format == SampledFormat::NonFilterableFloat || format == SampledFormat::Signed ||
            format == SampledFormat::Unsigned)
        {
            incompletenesses.push_back(Incompleteness::LinearFilterOfNonFilterableFormat);
        }
        if (textureType == GL_TEXTURE_CUBE_MAP)
        {
            incompletenesses.push_back(Incompleteness::NotCubeComplete);
        }

        for (bool vertexShaderSamples : {false, true})
        {
            GLuint program = compileProgram(textureType, format, vertexShaderSamples);
            ASSERT_NE(program, 0u);
            for (Incompleteness incompleteness : incompletenesses)
            {
                SCOPED_TRACE(::testing::Message()
                             << (vertexShaderSamples ? "vertex shader, " : "fragment shader, ")
                             << IncompletenessName(incompleteness));
                testIncompleteTexture(program, textureType, format, incompleteness);
            }
            glDeleteProgram(program);
        }
    }

  private:
    static constexpr GLsizei kSize = 2;

    GLuint compileProgram(GLenum textureType, SampledFormat format, bool vertexShaderSamples)
    {
        const char *prefix      = format == SampledFormat::Signed     ? "i"
                                  : format == SampledFormat::Unsigned ? "u"
                                                                      : "";
        const char *shadow      = format == SampledFormat::Depth ? "Shadow" : "";
        const char *samplerType = nullptr;
        const char *coordinates = nullptr;
        switch (textureType)
        {
            case GL_TEXTURE_2D:
                samplerType = "sampler2D";
                coordinates = format == SampledFormat::Depth ? "vec3(0.5, 0.5, kReference)"
                                                             : "vec2(0.5, 0.5)";
                break;
            case GL_TEXTURE_3D:
                samplerType = "sampler3D";
                coordinates = "vec3(0.5, 0.5, 0.5)";
                break;
            case GL_TEXTURE_2D_ARRAY:
                samplerType = "sampler2DArray";
                coordinates = format == SampledFormat::Depth ? "vec4(0.5, 0.5, 1.0, kReference)"
                                                             : "vec3(0.5, 0.5, 1.0)";
                break;
            case GL_TEXTURE_CUBE_MAP:
                samplerType = "samplerCube";
                coordinates = format == SampledFormat::Depth ? "vec4(1.0, 0.5, 0.5, kReference)"
                                                             : "vec3(1.0, 0.5, 0.5)";
                break;
            default:
                ADD_FAILURE() << "Unexpected texture type";
                return 0;
        }
        const char *expectedType = format == SampledFormat::Depth      ? "float"
                                   : format == SampledFormat::Signed   ? "ivec4"
                                   : format == SampledFormat::Unsigned ? "uvec4"
                                                                       : "vec4";

        std::stringstream common;
        common << "uniform highp " << prefix << samplerType << shadow << " tex;\n"
               << "uniform highp " << expectedType << " expected;\n"
               << "const highp float kReference = 0.25;\n"
               << "vec4 sampleColor()\n"
               << "{\n"
               << "    return texture(tex, " << coordinates
               << ") == expected ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1);\n"
               << "}\n";

        std::stringstream vs;
        vs << "#version 300 es\n"
           << "precision highp float;\n"
           << "in vec4 position;\n";
        if (vertexShaderSamples)
        {
            vs << "out vec4 vertexColor;\n" << common.str();
        }
        vs << "void main()\n"
           << "{\n"
           << "    gl_Position = position;\n"
           << (vertexShaderSamples ? "    vertexColor = sampleColor();\n" : "") << "}\n";

        std::stringstream fs;
        fs << "#version 300 es\n"
           << "precision highp float;\n"
           << "out vec4 color;\n"
           << (vertexShaderSamples ? "in vec4 vertexColor;\n" : common.str());
        fs << "void main()\n"
           << "{\n"
           << "    color = " << (vertexShaderSamples ? "vertexColor" : "sampleColor()") << ";\n"
           << "}\n";

        return CompileProgram(vs.str().c_str(), fs.str().c_str());
    }

    // Specifies the images of |level|, or of |level| of the positive X face only.
    void specifyLevel(GLenum textureType, SampledFormat format, GLint level, bool positiveXFaceOnly)
    {
        const GLsizei size = kSize >> level;
        // The texels of the complete texture differ from (0, 0, 0, 1) in each component.
        constexpr std::array<GLubyte, 4> kUnormTexel    = {0xFF, 0, 0xFF, 0};
        constexpr std::array<GLfloat, 4> kFloatTexel    = {1.0f, 0.0f, 1.0f, 0.0f};
        constexpr std::array<GLbyte, 4> kSignedTexel    = {5, -6, 7, -8};
        constexpr std::array<GLubyte, 4> kUnsignedTexel = {5, 6, 7, 8};
        // 0.5, to which the reference 0.25 compares as true with the comparison function LEQUAL.
        constexpr GLushort kDepthTexel = 0x8000;

        GLenum internalFormat  = GL_NONE;
        GLenum pixelFormat     = GL_NONE;
        GLenum type            = GL_NONE;
        size_t texelSize       = 0;
        const void *texelValue = nullptr;
        switch (format)
        {
            case SampledFormat::Float:
                internalFormat = GL_RGBA8;
                pixelFormat    = GL_RGBA;
                type           = GL_UNSIGNED_BYTE;
                texelSize      = 4;
                texelValue     = kUnormTexel.data();
                break;
            case SampledFormat::NonFilterableFloat:
                internalFormat = GL_RGBA32F;
                pixelFormat    = GL_RGBA;
                type           = GL_FLOAT;
                texelSize      = 16;
                texelValue     = kFloatTexel.data();
                break;
            case SampledFormat::Signed:
                internalFormat = GL_RGBA8I;
                pixelFormat    = GL_RGBA_INTEGER;
                type           = GL_BYTE;
                texelSize      = 4;
                texelValue     = kSignedTexel.data();
                break;
            case SampledFormat::Unsigned:
                internalFormat = GL_RGBA8UI;
                pixelFormat    = GL_RGBA_INTEGER;
                type           = GL_UNSIGNED_BYTE;
                texelSize      = 4;
                texelValue     = kUnsignedTexel.data();
                break;
            case SampledFormat::Depth:
                internalFormat = GL_DEPTH_COMPONENT16;
                pixelFormat    = GL_DEPTH_COMPONENT;
                type           = GL_UNSIGNED_SHORT;
                texelSize      = 2;
                texelValue     = &kDepthTexel;
                break;
        }

        // 2D array textures have kSize layers at each level.
        const GLsizei depth = textureType == GL_TEXTURE_3D         ? size
                              : textureType == GL_TEXTURE_2D_ARRAY ? kSize
                                                                   : 1;
        std::vector<uint8_t> texels(size * size * depth * texelSize);
        for (size_t offset = 0; offset < texels.size(); offset += texelSize)
        {
            memcpy(texels.data() + offset, texelValue, texelSize);
        }

        switch (textureType)
        {
            case GL_TEXTURE_2D:
                glTexImage2D(GL_TEXTURE_2D, level, internalFormat, size, size, 0, pixelFormat, type,
                             texels.data());
                break;
            case GL_TEXTURE_3D:
            case GL_TEXTURE_2D_ARRAY:
                glTexImage3D(textureType, level, internalFormat, size, size, depth, 0, pixelFormat,
                             type, texels.data());
                break;
            case GL_TEXTURE_CUBE_MAP:
                for (GLenum face = GL_TEXTURE_CUBE_MAP_POSITIVE_X;
                     face <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z; ++face)
                {
                    glTexImage2D(face, level, internalFormat, size, size, 0, pixelFormat, type,
                                 texels.data());
                    if (positiveXFaceOnly)
                    {
                        break;
                    }
                }
                break;
            default:
                FAIL() << "Unexpected texture type";
        }
        ASSERT_GL_NO_ERROR();
    }

    void setExpectedValue(GLuint program, SampledFormat format, bool complete)
    {
        GLint location = glGetUniformLocation(program, "expected");
        ASSERT_NE(location, -1);
        switch (format)
        {
            case SampledFormat::Float:
            case SampledFormat::NonFilterableFloat:
                if (complete)
                {
                    glUniform4f(location, 1.0f, 0.0f, 1.0f, 0.0f);
                }
                else
                {
                    glUniform4f(location, 0.0f, 0.0f, 0.0f, 1.0f);
                }
                break;
            // The incomplete integer textures of ANGLE have the largest alpha of RGBA8I and
            // RGBA8UI, which IncompleteTextureTestES3.IntegerType and UnsignedIntegerType check,
            // instead of the alpha 1 of OpenGL ES 3.0 sections 2.12.9.4 and 3.9.2.1.
            case SampledFormat::Signed:
                if (complete)
                {
                    glUniform4i(location, 5, -6, 7, -8);
                }
                else
                {
                    glUniform4i(location, 0, 0, 0, 127);
                }
                break;
            case SampledFormat::Unsigned:
                if (complete)
                {
                    glUniform4ui(location, 5u, 6u, 7u, 8u);
                }
                else
                {
                    glUniform4ui(location, 0u, 0u, 0u, 255u);
                }
                break;
            case SampledFormat::Depth:
                glUniform1f(location, complete ? 1.0f : 0.0f);
                break;
        }
        ASSERT_GL_NO_ERROR();
    }

    void drawAndExpectGreen(GLuint program)
    {
        glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        drawQuad(program, "position", 0.5f);
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 2, getWindowHeight() / 2, GLColor::green);
    }

    void testIncompleteTexture(GLuint program,
                               GLenum textureType,
                               SampledFormat format,
                               Incompleteness incompleteness)
    {
        glUseProgram(program);
        glUniform1i(glGetUniformLocation(program, "tex"), 0);

        GLTexture texture;
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(textureType, texture);
        glTexParameteri(textureType, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(textureType, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        if (format == SampledFormat::Depth)
        {
            glTexParameteri(textureType, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
            glTexParameteri(textureType, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        }

        GLSampler sampler;
        switch (incompleteness)
        {
            case Incompleteness::NoImage:
                break;
            case Incompleteness::MipmapFilterWithoutMipmaps:
                specifyLevel(textureType, format, 0, false);
                glTexParameteri(textureType, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
                break;
            case Incompleteness::BaseLevelWithoutImage:
                specifyLevel(textureType, format, 0, false);
                glTexParameteri(textureType, GL_TEXTURE_BASE_LEVEL, 1);
                break;
            case Incompleteness::SamplerObjectMipmapFilter:
                specifyLevel(textureType, format, 0, false);
                glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
                glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                if (format == SampledFormat::Depth)
                {
                    glSamplerParameteri(sampler, GL_TEXTURE_COMPARE_MODE,
                                        GL_COMPARE_REF_TO_TEXTURE);
                    glSamplerParameteri(sampler, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
                }
                glBindSampler(0, sampler);
                break;
            case Incompleteness::LinearFilterOfNonFilterableFormat:
                specifyLevel(textureType, format, 0, false);
                glTexParameteri(textureType, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                break;
            case Incompleteness::NotCubeComplete:
                specifyLevel(textureType, format, 0, true);
                break;
        }
        ASSERT_GL_NO_ERROR();

        setExpectedValue(program, format, false);
        drawAndExpectGreen(program);

        // Make the texture complete.
        switch (incompleteness)
        {
            case Incompleteness::NoImage:
            case Incompleteness::NotCubeComplete:
                specifyLevel(textureType, format, 0, false);
                break;
            case Incompleteness::MipmapFilterWithoutMipmaps:
                specifyLevel(textureType, format, 1, false);
                break;
            case Incompleteness::BaseLevelWithoutImage:
                glTexParameteri(textureType, GL_TEXTURE_BASE_LEVEL, 0);
                break;
            case Incompleteness::SamplerObjectMipmapFilter:
                glBindSampler(0, 0);
                break;
            case Incompleteness::LinearFilterOfNonFilterableFormat:
                glTexParameteri(textureType, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                break;
        }
        ASSERT_GL_NO_ERROR();

        setExpectedValue(program, format, true);
        drawAndExpectGreen(program);
    }
};

}  // namespace

// Tests sampling incomplete RGBA8 2D textures with sampler2D.
TEST_P(IncompleteTextureSamplingTestES3, Float2D)
{
    testIncompleteTextures(GL_TEXTURE_2D, SampledFormat::Float);
}

// Tests sampling incomplete RGBA8 3D textures with sampler3D.
TEST_P(IncompleteTextureSamplingTestES3, Float3D)
{
    testIncompleteTextures(GL_TEXTURE_3D, SampledFormat::Float);
}

// Tests sampling incomplete RGBA8 2D array textures with sampler2DArray.
TEST_P(IncompleteTextureSamplingTestES3, Float2DArray)
{
    testIncompleteTextures(GL_TEXTURE_2D_ARRAY, SampledFormat::Float);
}

// Tests sampling incomplete RGBA8 cube map textures with samplerCube.
TEST_P(IncompleteTextureSamplingTestES3, FloatCube)
{
    testIncompleteTextures(GL_TEXTURE_CUBE_MAP, SampledFormat::Float);
}

// Tests sampling incomplete RGBA32F 2D textures with sampler2D.
TEST_P(IncompleteTextureSamplingTestES3, NonFilterableFloat2D)
{
    testIncompleteTextures(GL_TEXTURE_2D, SampledFormat::NonFilterableFloat);
}

// Tests sampling incomplete RGBA32F 3D textures with sampler3D.
TEST_P(IncompleteTextureSamplingTestES3, NonFilterableFloat3D)
{
    testIncompleteTextures(GL_TEXTURE_3D, SampledFormat::NonFilterableFloat);
}

// Tests sampling incomplete RGBA32F 2D array textures with sampler2DArray.
TEST_P(IncompleteTextureSamplingTestES3, NonFilterableFloat2DArray)
{
    testIncompleteTextures(GL_TEXTURE_2D_ARRAY, SampledFormat::NonFilterableFloat);
}

// Tests sampling incomplete RGBA32F cube map textures with samplerCube.
TEST_P(IncompleteTextureSamplingTestES3, NonFilterableFloatCube)
{
    testIncompleteTextures(GL_TEXTURE_CUBE_MAP, SampledFormat::NonFilterableFloat);
}

// Tests sampling incomplete RGBA8I 2D textures with isampler2D.
TEST_P(IncompleteTextureSamplingTestES3, Signed2D)
{
    testIncompleteTextures(GL_TEXTURE_2D, SampledFormat::Signed);
}

// Tests sampling incomplete RGBA8I 3D textures with isampler3D.
TEST_P(IncompleteTextureSamplingTestES3, Signed3D)
{
    testIncompleteTextures(GL_TEXTURE_3D, SampledFormat::Signed);
}

// Tests sampling incomplete RGBA8I 2D array textures with isampler2DArray.
TEST_P(IncompleteTextureSamplingTestES3, Signed2DArray)
{
    testIncompleteTextures(GL_TEXTURE_2D_ARRAY, SampledFormat::Signed);
}

// Tests sampling incomplete RGBA8I cube map textures with isamplerCube.
TEST_P(IncompleteTextureSamplingTestES3, SignedCube)
{
    testIncompleteTextures(GL_TEXTURE_CUBE_MAP, SampledFormat::Signed);
}

// Tests sampling incomplete RGBA8UI 2D textures with usampler2D.
TEST_P(IncompleteTextureSamplingTestES3, Unsigned2D)
{
    testIncompleteTextures(GL_TEXTURE_2D, SampledFormat::Unsigned);
}

// Tests sampling incomplete RGBA8UI 3D textures with usampler3D.
TEST_P(IncompleteTextureSamplingTestES3, Unsigned3D)
{
    testIncompleteTextures(GL_TEXTURE_3D, SampledFormat::Unsigned);
}

// Tests sampling incomplete RGBA8UI 2D array textures with usampler2DArray.
TEST_P(IncompleteTextureSamplingTestES3, Unsigned2DArray)
{
    testIncompleteTextures(GL_TEXTURE_2D_ARRAY, SampledFormat::Unsigned);
}

// Tests sampling incomplete RGBA8UI cube map textures with usamplerCube.
TEST_P(IncompleteTextureSamplingTestES3, UnsignedCube)
{
    testIncompleteTextures(GL_TEXTURE_CUBE_MAP, SampledFormat::Unsigned);
}

// Tests sampling incomplete DEPTH_COMPONENT16 2D textures with sampler2DShadow.
TEST_P(IncompleteTextureSamplingTestES3, Shadow2D)
{
    testIncompleteTextures(GL_TEXTURE_2D, SampledFormat::Depth);
}

// Tests sampling incomplete DEPTH_COMPONENT16 2D array textures with sampler2DArrayShadow.
TEST_P(IncompleteTextureSamplingTestES3, Shadow2DArray)
{
    testIncompleteTextures(GL_TEXTURE_2D_ARRAY, SampledFormat::Depth);
}

// Tests sampling incomplete DEPTH_COMPONENT16 cube map textures with samplerCubeShadow.
TEST_P(IncompleteTextureSamplingTestES3, ShadowCube)
{
    testIncompleteTextures(GL_TEXTURE_CUBE_MAP, SampledFormat::Depth);
}

ANGLE_INSTANTIATE_TEST_ES2(IncompleteTextureTest);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(IncompleteTextureTestES3);
ANGLE_INSTANTIATE_TEST_ES3(IncompleteTextureTestES3);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(IncompleteTextureSamplingTestES3);
ANGLE_INSTANTIATE_TEST_ES3(IncompleteTextureSamplingTestES3);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(IncompleteTextureTestES31);
ANGLE_INSTANTIATE_TEST_ES31(IncompleteTextureTestES31);
