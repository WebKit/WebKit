//
// Copyright 2015 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// ProvkingVertexTest:
//   Tests on the conformance of the provoking vertex, which applies to flat
//   shading and compatibility with D3D. See the section on 'flatshading'
//   in the ES 3 specs.
//

#include <array>
#include <cstdint>

#include "GLES2/gl2.h"
#include "common/span.h"
#include "common/unsafe_buffers.h"
#include "test_utils/ANGLETest.h"
#include "test_utils/gl_raii.h"

using namespace angle;

namespace
{

template <typename T>
size_t sizeOfVectorContents(const T &vector)
{
    return vector.size() * sizeof(typename T::value_type);
}

void checkFlatQuadColors(size_t width,
                         size_t height,
                         const GLColor &bottomLeftColor,
                         const GLColor &topRightColor)
{
    for (size_t x = 0; x < width; x += 2)
    {
        EXPECT_PIXEL_COLOR_EQ(x, 0, bottomLeftColor);
        EXPECT_PIXEL_COLOR_EQ(x + 1, height - 1, topRightColor);
    }
}

class ProvokingVertexTest : public ANGLETest<>
{
  protected:
    ProvokingVertexTest()
        : mProgram(0),
          mFramebuffer(0),
          mTexture(0),
          mTransformFeedback(0),
          mBuffer(0),
          mIntAttribLocation(-1)
    {
        setWindowWidth(64);
        setWindowHeight(64);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setConfigDepthBits(24);
    }

    void testSetUp() override
    {
        constexpr char kVS[] =
            "#version 300 es\n"
            "in int intAttrib;\n"
            "in vec2 position;\n"
            "flat out int attrib;\n"
            "void main() {\n"
            "  gl_Position = vec4(position, 0, 1);\n"
            "  attrib = intAttrib;\n"
            "}";

        constexpr char kFS[] =
            "#version 300 es\n"
            "flat in int attrib;\n"
            "out int fragColor;\n"
            "void main() {\n"
            "  fragColor = attrib;\n"
            "}";

        std::vector<std::string> tfVaryings;
        tfVaryings.push_back("attrib");
        mProgram = CompileProgramWithTransformFeedback(kVS, kFS, tfVaryings, GL_SEPARATE_ATTRIBS);
        ASSERT_NE(0u, mProgram);

        glGenTextures(1, &mTexture);
        glBindTexture(GL_TEXTURE_2D, mTexture);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_R32I, getWindowWidth(), getWindowHeight());

        glGenFramebuffers(1, &mFramebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, mTexture, 0);

        mIntAttribLocation = glGetAttribLocation(mProgram, "intAttrib");
        ASSERT_NE(-1, mIntAttribLocation);
        glEnableVertexAttribArray(mIntAttribLocation);

        ASSERT_GL_NO_ERROR();
    }

    void testTearDown() override
    {
        if (mProgram != 0)
        {
            glDeleteProgram(mProgram);
            mProgram = 0;
        }

        if (mFramebuffer != 0)
        {
            glDeleteFramebuffers(1, &mFramebuffer);
            mFramebuffer = 0;
        }

        if (mTexture != 0)
        {
            glDeleteTextures(1, &mTexture);
            mTexture = 0;
        }

        if (mTransformFeedback != 0)
        {
            glDeleteTransformFeedbacks(1, &mTransformFeedback);
            mTransformFeedback = 0;
        }

        if (mBuffer != 0)
        {
            glDeleteBuffers(1, &mBuffer);
            mBuffer = 0;
        }
    }

    GLuint mProgram;
    GLuint mFramebuffer;
    GLuint mTexture;
    GLuint mTransformFeedback;
    GLuint mBuffer;
    GLint mIntAttribLocation;
};

// Test drawing a simple triangle with flat shading, and different valued vertices.
TEST_P(ProvokingVertexTest, FlatTriangle)
{
    GLint vertexData[] = {1, 2, 3, 1, 2, 3};
    glVertexAttribIPointer(mIntAttribLocation, 1, GL_INT, 0, vertexData);

    drawQuad(mProgram, "position", 0.5f);

    GLint pixelValue[4] = {0};
    glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, &pixelValue);

    ASSERT_GL_NO_ERROR();
    EXPECT_EQ(vertexData[2], pixelValue[0]);
}

// Ensure that any provoking vertex shenanigans still gives correct vertex streams.
TEST_P(ProvokingVertexTest, FlatTriWithTransformFeedback)
{
    glGenTransformFeedbacks(1, &mTransformFeedback);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, mTransformFeedback);

    glGenBuffers(1, &mBuffer);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, mBuffer);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, 128, nullptr, GL_STREAM_DRAW);

    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, mBuffer);

    static constexpr std::array<GLint, 6> vertexData = {1, 2, 3, 1, 2, 3};
    glVertexAttribIPointer(mIntAttribLocation, 1, GL_INT, 0, vertexData.data());

    glUseProgram(mProgram);
    glBeginTransformFeedback(GL_TRIANGLES);
    drawQuad(mProgram, "position", 0.5f);
    glEndTransformFeedback();
    glUseProgram(0);

    GLint pixelValue[4] = {0};
    glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, &pixelValue);

    ASSERT_GL_NO_ERROR();
    EXPECT_EQ(vertexData[2], pixelValue[0]);

    const Span<const GLint> mappedInts = MapBufferRange<const GLint>(
        GL_TRANSFORM_FEEDBACK_BUFFER, 0, sizeof(vertexData), GL_MAP_READ_BIT);
    ASSERT_FALSE(mappedInts.empty());

    EXPECT_EQ(Span(vertexData), mappedInts);
}

// Test drawing a simple line with flat shading, and different valued vertices.
TEST_P(ProvokingVertexTest, FlatLine)
{
    GLfloat halfPixel = 1.0f / static_cast<GLfloat>(getWindowWidth());

    GLint vertexData[]     = {1, 2};
    GLfloat positionData[] = {-1.0f + halfPixel, -1.0f, -1.0f + halfPixel, 1.0f};

    glVertexAttribIPointer(mIntAttribLocation, 1, GL_INT, 0, vertexData);

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, positionData);

    glUseProgram(mProgram);
    glDrawArrays(GL_LINES, 0, 2);

    GLint pixelValue[4] = {0};
    glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, &pixelValue);

    ASSERT_GL_NO_ERROR();
    EXPECT_EQ(vertexData[1], pixelValue[0]);
}

// Test drawing a simple line with flat shading, and different valued vertices.
TEST_P(ProvokingVertexTest, FlatLineWithFirstIndex)
{
    GLfloat halfPixel = 1.0f / static_cast<GLfloat>(getWindowWidth());

    GLint vertexData[]     = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2};
    GLfloat positionData[] = {0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              0,
                              -1.0f + halfPixel,
                              -1.0f,
                              -1.0f + halfPixel,
                              1.0f};

    glVertexAttribIPointer(mIntAttribLocation, 1, GL_INT, 0, vertexData);

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, positionData);

    glUseProgram(mProgram);
    glDrawArrays(GL_LINES, 10, 2);

    GLint pixelValue[4] = {0};
    glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, &pixelValue);

    ASSERT_GL_NO_ERROR();
    EXPECT_EQ(vertexData[11], pixelValue[0]);
}

// Test drawing a simple triangle strip with flat shading, and different valued vertices.
TEST_P(ProvokingVertexTest, FlatTriStrip)
{
    static constexpr std::array<GLint, 6> vertexData      = {1, 2, 3, 4, 5, 6};
    static constexpr std::array<GLfloat, 12> positionData = {
        -1.0f, -1.0f, -1.0f, 1.0f, 0.0f, -1.0f, 0.0f, 1.0f, 1.0f, -1.0f, 1.0f, 1.0f};

    glVertexAttribIPointer(mIntAttribLocation, 1, GL_INT, 0, vertexData.data());

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, positionData.data());

    glUseProgram(mProgram);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 6);

    std::vector<GLint> pixelBuffer(getWindowWidth() * getWindowHeight() * 4, 0);
    glReadPixels(0, 0, getWindowWidth(), getWindowHeight(), GL_RGBA_INTEGER, GL_INT,
                 &pixelBuffer[0]);

    ASSERT_GL_NO_ERROR();

    for (unsigned int triIndex = 0; triIndex < 4; ++triIndex)
    {
        GLfloat sumX = positionData[triIndex * 2 + 0] + positionData[triIndex * 2 + 2] +
                       positionData[triIndex * 2 + 4];
        GLfloat sumY = positionData[triIndex * 2 + 1] + positionData[triIndex * 2 + 3] +
                       positionData[triIndex * 2 + 5];

        float centerX = sumX / 3.0f * 0.5f + 0.5f;
        float centerY = sumY / 3.0f * 0.5f + 0.5f;
        unsigned int pixelX =
            static_cast<unsigned int>(centerX * static_cast<GLfloat>(getWindowWidth()));
        unsigned int pixelY =
            static_cast<unsigned int>(centerY * static_cast<GLfloat>(getWindowHeight()));
        unsigned int pixelIndex = pixelY * getWindowWidth() + pixelX;

        unsigned int provokingVertexIndex = triIndex + 2;

        EXPECT_EQ(vertexData[provokingVertexIndex], pixelBuffer[pixelIndex * 4]);
    }
}

// Test drawing an indexed triangle strip with flat shading and primitive restart.
TEST_P(ProvokingVertexTest, FlatTriStripPrimitiveRestart)
{
    // TODO(jmadill): Implement on the D3D back-end.
    ANGLE_SKIP_TEST_IF(IsD3D11());

    static constexpr std::array<GLint, 12> indexData      = {0, 1, 2, -1, 1, 2, 3, 4, -1, 3, 4, 5};
    static constexpr std::array<GLint, 6> vertexData      = {1, 2, 3, 4, 5, 6};
    static constexpr std::array<GLfloat, 12> positionData = {
        -1.0f, -1.0f, -1.0f, 1.0f, 0.0f, -1.0f, 0.0f, 1.0f, 1.0f, -1.0f, 1.0f, 1.0f};

    glVertexAttribIPointer(mIntAttribLocation, 1, GL_INT, 0, vertexData.data());

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, positionData.data());

    glDisable(GL_CULL_FACE);
    glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    glUseProgram(mProgram);
    glDrawElements(GL_TRIANGLE_STRIP, 12, GL_UNSIGNED_INT, indexData.data());

    std::vector<GLint> pixelBuffer(getWindowWidth() * getWindowHeight() * 4, 0);
    glReadPixels(0, 0, getWindowWidth(), getWindowHeight(), GL_RGBA_INTEGER, GL_INT,
                 &pixelBuffer[0]);

    ASSERT_GL_NO_ERROR();

    // Account for primitive restart when checking the tris.
    static constexpr std::array<GLint, 4> triOffsets = {0, 4, 5, 9};

    for (unsigned int triIndex = 0; triIndex < 4; ++triIndex)
    {
        GLint vertexA = indexData[triOffsets[triIndex] + 0];
        GLint vertexB = indexData[triOffsets[triIndex] + 1];
        GLint vertexC = indexData[triOffsets[triIndex] + 2];

        GLfloat sumX =
            positionData[vertexA * 2] + positionData[vertexB * 2] + positionData[vertexC * 2];
        GLfloat sumY = positionData[vertexA * 2 + 1] + positionData[vertexB * 2 + 1] +
                       positionData[vertexC * 2 + 1];

        float centerX = sumX / 3.0f * 0.5f + 0.5f;
        float centerY = sumY / 3.0f * 0.5f + 0.5f;
        unsigned int pixelX =
            static_cast<unsigned int>(centerX * static_cast<GLfloat>(getWindowWidth()));
        unsigned int pixelY =
            static_cast<unsigned int>(centerY * static_cast<GLfloat>(getWindowHeight()));
        unsigned int pixelIndex = pixelY * getWindowWidth() + pixelX;

        unsigned int provokingVertexIndex = triIndex + 2;

        EXPECT_EQ(vertexData[provokingVertexIndex], pixelBuffer[pixelIndex * 4]);
    }
}

TEST_P(ProvokingVertexTest, ANGLEProvokingVertexIsAvailable)
{
    const bool hasExt = IsGLExtensionEnabled("GL_ANGLE_provoking_vertex");
    if (IsD3D11())
    {
        EXPECT_TRUE(hasExt);
    }
    else if (IsMetal())
    {
        EXPECT_TRUE(hasExt);
    }
}

// Test with FRONT_CONVENTION if we have ANGLE_provoking_vertex.
TEST_P(ProvokingVertexTest, ANGLEProvokingVertex)
{
    static constexpr std::array<int32_t, 3> vertexData = {1, 2, 3};
    static constexpr std::array<float, 6> positionData = {-1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f};

    glEnableVertexAttribArray(mIntAttribLocation);
    glVertexAttribIPointer(mIntAttribLocation, 1, GL_INT, 0, vertexData.data());

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, positionData.data());

    glUseProgram(mProgram);
    ASSERT_GL_NO_ERROR();

    const auto &fnExpectId = [&](int id) {
        const int32_t zero[4] = {};
        glClearBufferiv(GL_COLOR, 0, zero);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        int32_t pixelValue[4] = {0};
        glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, &pixelValue);

        ASSERT_GL_NO_ERROR();
        EXPECT_EQ(vertexData[id], pixelValue[0]);
    };

    fnExpectId(2);

    const bool hasExt = IsGLExtensionEnabled("GL_ANGLE_provoking_vertex");
    if (hasExt)
    {
        GLint mode;
        glGetIntegerv(GL_PROVOKING_VERTEX_ANGLE, &mode);
        EXPECT_EQ(mode, GL_LAST_VERTEX_CONVENTION_ANGLE);

        glProvokingVertexANGLE(GL_FIRST_VERTEX_CONVENTION_ANGLE);
        glGetIntegerv(GL_PROVOKING_VERTEX_ANGLE, &mode);
        EXPECT_EQ(mode, GL_FIRST_VERTEX_CONVENTION_ANGLE);

        fnExpectId(0);
    }
}

// Tests that alternating between drawing with flat and interpolated varyings works.
TEST_P(ProvokingVertexTest, DrawWithBothFlatAndInterpolatedVarying)
{
    constexpr char kFlatVS[] = R"(#version 300 es
      layout(location = 0) in vec4 position;
      layout(location = 1) in vec4 color;
      flat out highp vec4 v_color;
      void main() {
        gl_Position = position;
        v_color = color;
      }
    )";

    constexpr char kFlatFS[] = R"(#version 300 es
        precision highp float;
        flat in highp vec4 v_color;
        out vec4 fragColor;
        void main() {
          fragColor = v_color;
        }
    )";

    constexpr char kVS[] = R"(#version 300 es
      layout(location = 0) in vec4 position;
      layout(location = 1) in vec4 color;
      out vec4 v_color;
      void main() {
        gl_Position = position;
        v_color = color;
      }
    )";

    constexpr char kFS[] = R"(#version 300 es
        precision highp float;
        in vec4 v_color;
        out vec4 fragColor;
        void main() {
          fragColor = v_color;
        }
    )";

    GLProgram varyingProgram;
    varyingProgram.makeRaster(kVS, kFS);
    GLProgram mProgram;
    mProgram.makeRaster(kFlatVS, kFlatFS);

    constexpr GLuint posNdx   = 0;
    constexpr GLuint colorNdx = 1;

    static float positions[] = {
        -1, -1, 1, -1, -1, 1,
    };

    static GLColor colors[] = {
        GLColor::red,
        GLColor::green,
        GLColor::blue,
    };

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);

    GLBuffer mPositionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, mPositionBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(positions), positions, GL_STATIC_DRAW);
    glEnableVertexAttribArray(posNdx);
    glVertexAttribPointer(posNdx, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    GLBuffer mColorBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, mColorBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(colors), colors, GL_STATIC_DRAW);
    glEnableVertexAttribArray(colorNdx);
    glVertexAttribPointer(colorNdx, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);

    glUseProgram(varyingProgram);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glUseProgram(mProgram);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glUseProgram(varyingProgram);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glUseProgram(mProgram);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::blue);
    ASSERT_GL_NO_ERROR();
}

class ProvokingVertexBufferUpdateTest : public ANGLETest<>
{
  protected:
    static constexpr size_t kWidth  = 64;
    static constexpr size_t kHeight = 64;
    ProvokingVertexBufferUpdateTest()
    {
        setWindowWidth(64);
        setWindowHeight(64);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setConfigDepthBits(24);
    }

    void testSetUp() override
    {
        constexpr char kFlatVS[] = R"(#version 300 es
          layout(location = 0) in vec4 position;
          layout(location = 1) in vec4 color;
          flat out highp vec4 v_color;
          void main() {
            gl_Position = position;
            v_color = color;
          }
        )";

        constexpr char kFlatFS[] = R"(#version 300 es
            precision highp float;
            flat in highp vec4 v_color;
            out vec4 fragColor;
            void main() {
              fragColor = v_color;
            }
        )";

        mProgram.makeRaster(kFlatVS, kFlatFS);
        glUseProgram(mProgram);

        ASSERT(kWidth % 2 == 0);
        ASSERT(kHeight > 1);

        constexpr GLuint posNdx   = 0;
        constexpr GLuint colorNdx = 1;

        const size_t numQuads        = kWidth / 2;
        const size_t numVertsPerQuad = 4;
        std::vector<Vector2> positions;
        std::vector<GLColor> colors;

        const size_t mNumVertsToDrawPerQuad = 6;
        mNumVertsToDraw                     = mNumVertsToDrawPerQuad * numQuads;

        for (size_t i = 0; i < numQuads; ++i)
        {
            float x0 = float(i + 0) / float(numQuads) * 2.0f - 1.0f;
            float x1 = float(i + 1) / float(numQuads) * 2.0f - 1.0f;

            positions.push_back(Vector2(x0, -1));  // 2--3
            positions.push_back(Vector2(x1, -1));  // |  |
            positions.push_back(Vector2(x0, 1));   // 0--1
            positions.push_back(Vector2(x1, 1));

            colors.push_back(GLColor::red);
            colors.push_back(GLColor::green);
            colors.push_back(GLColor::blue);
            colors.push_back(GLColor::yellow);

            size_t offset = i * numVertsPerQuad;

            mIndicesBlueYellow.push_back(offset + 0);
            mIndicesBlueYellow.push_back(offset + 1);
            mIndicesBlueYellow.push_back(offset + 2);  // blue
            mIndicesBlueYellow.push_back(offset + 2);
            mIndicesBlueYellow.push_back(offset + 1);
            mIndicesBlueYellow.push_back(offset + 3);  // yellow

            mIndicesRedGreen.push_back(offset + 1);
            mIndicesRedGreen.push_back(offset + 2);
            mIndicesRedGreen.push_back(offset + 0);  // red
            mIndicesRedGreen.push_back(offset + 3);
            mIndicesRedGreen.push_back(offset + 2);
            mIndicesRedGreen.push_back(offset + 1);  // green

            mIndicesGreenBlue.push_back(offset + 2);
            mIndicesGreenBlue.push_back(offset + 0);
            mIndicesGreenBlue.push_back(offset + 1);  // green
            mIndicesGreenBlue.push_back(offset + 1);
            mIndicesGreenBlue.push_back(offset + 3);
            mIndicesGreenBlue.push_back(offset + 2);  // blue
        }

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);

        glBindBuffer(GL_ARRAY_BUFFER, mPositionBuffer);
        glBufferData(GL_ARRAY_BUFFER, sizeOfVectorContents(positions), positions.data(),
                     GL_STATIC_DRAW);
        glEnableVertexAttribArray(posNdx);
        glVertexAttribPointer(posNdx, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

        glBindBuffer(GL_ARRAY_BUFFER, mColorBuffer);
        glBufferData(GL_ARRAY_BUFFER, sizeOfVectorContents(colors), colors.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(colorNdx);
        glVertexAttribPointer(colorNdx, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);

        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mIndexBuffer);
        ASSERT_GL_NO_ERROR();
    }

    void testTearDown() override {}

    size_t mNumVertsToDraw;
    GLProgram mProgram;
    GLBuffer mPositionBuffer;
    GLBuffer mColorBuffer;
    GLBuffer mIndexBuffer;
    std::vector<GLushort> mIndicesBlueYellow;
    std::vector<GLushort> mIndicesRedGreen;
    std::vector<GLushort> mIndicesGreenBlue;
};

// Tests that updating the index buffer via BufferData more than once works with flat interpolation
// The backend may queue the updates so the test tests that we draw after the buffer has been
// updated.
TEST_P(ProvokingVertexBufferUpdateTest, DrawFlatWith2BufferUpdates)
{
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesBlueYellow),
                 mIndicesBlueYellow.data(), GL_STREAM_DRAW);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesRedGreen),
                 mIndicesRedGreen.data(), GL_STREAM_DRAW);
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    checkFlatQuadColors(kWidth, kHeight, GLColor::red, GLColor::green);
}

// Tests that updating the index buffer more than once with a draw in between updates works with
// flat interpolation The backend may queue the updates so the test tests that we draw after the
// buffer has been updated.
TEST_P(ProvokingVertexBufferUpdateTest, DrawFlatWithBufferUpdateBetweenDraws)
{
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesBlueYellow),
                 mIndicesBlueYellow.data(), GL_STREAM_DRAW);
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesRedGreen),
                 mIndicesRedGreen.data(), GL_STREAM_DRAW);
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    checkFlatQuadColors(kWidth, kHeight, GLColor::red, GLColor::green);
}

// Tests that updating the index buffer with BufferSubData works with flat interpolation
// The backend may queue the updates so the test tests that we draw after the buffer has been
// updated.
TEST_P(ProvokingVertexBufferUpdateTest, DrawFlatWithBufferSubUpdate)
{
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesBlueYellow),
                 mIndicesBlueYellow.data(), GL_STREAM_DRAW);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, sizeOfVectorContents(mIndicesRedGreen),
                    mIndicesRedGreen.data());
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    checkFlatQuadColors(kWidth, kHeight, GLColor::red, GLColor::green);
}

// Tests that updating the index buffer with BufferSubData after drawing works with flat
// interpolation The backend may queue the updates so the test tests that we draw after the buffer
// has been updated.
TEST_P(ProvokingVertexBufferUpdateTest, DrawFlatWithBufferSubUpdateBetweenDraws)
{
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesBlueYellow),
                 mIndicesBlueYellow.data(), GL_STREAM_DRAW);
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, sizeOfVectorContents(mIndicesRedGreen),
                    mIndicesRedGreen.data());
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    checkFlatQuadColors(kWidth, kHeight, GLColor::red, GLColor::green);
}

// Tests that updating the index buffer twice with BufferSubData works with flat interpolation
// The backend may queue the updates so the test tests that we draw after the buffer has been
// updated.
TEST_P(ProvokingVertexBufferUpdateTest, DrawFlatWith2BufferSubUpdates)
{
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesBlueYellow),
                 mIndicesBlueYellow.data(), GL_STREAM_DRAW);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, sizeOfVectorContents(mIndicesRedGreen),
                    mIndicesRedGreen.data());
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, sizeOfVectorContents(mIndicesGreenBlue),
                    mIndicesGreenBlue.data());
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    checkFlatQuadColors(kWidth, kHeight, GLColor::green, GLColor::blue);
}

// Tests that updating the index buffer with BufferSubData works after drawing with flat
// interpolation The backend may queue the updates so the test tests that we draw after the buffer
// has been updated.
TEST_P(ProvokingVertexBufferUpdateTest, DrawFlatWith2BufferSubUpdatesBetweenDraws)
{
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesBlueYellow),
                 mIndicesBlueYellow.data(), GL_STREAM_DRAW);
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, sizeOfVectorContents(mIndicesRedGreen),
                    mIndicesRedGreen.data());
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, sizeOfVectorContents(mIndicesGreenBlue),
                    mIndicesGreenBlue.data());
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    checkFlatQuadColors(kWidth, kHeight, GLColor::green, GLColor::blue);
}

// Tests that updating the index buffer via multiple calls to BufferSubData works with flat
// interpolation The backend may queue the updates so the test tests that we draw after the buffer
// has been updated.
TEST_P(ProvokingVertexBufferUpdateTest, DrawFlatWithPartialBufferSubUpdates)
{
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesBlueYellow),
                 mIndicesBlueYellow.data(), GL_STREAM_DRAW);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, sizeOfVectorContents(mIndicesRedGreen) / 2,
                    mIndicesRedGreen.data());
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesRedGreen) / 2,
                    sizeOfVectorContents(mIndicesRedGreen) / 2,
                    &mIndicesRedGreen[mIndicesRedGreen.size() / 2]);
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    checkFlatQuadColors(kWidth, kHeight, GLColor::red, GLColor::green);
}

// Tests that updating the index buffer via multiple calls to BufferSubData and drawing before the
// update works with flat interpolation The backend may queue the updates so the test tests that we
// draw after the buffer has been updated.
TEST_P(ProvokingVertexBufferUpdateTest, DrawFlatWithPartialBufferSubUpdatesBetweenDraws)
{
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesBlueYellow),
                 mIndicesBlueYellow.data(), GL_STREAM_DRAW);
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, sizeOfVectorContents(mIndicesRedGreen) / 2,
                    mIndicesRedGreen.data());
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesRedGreen) / 2,
                    sizeOfVectorContents(mIndicesRedGreen) / 2,
                    &mIndicesRedGreen[mIndicesRedGreen.size() / 2]);
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    checkFlatQuadColors(kWidth, kHeight, GLColor::red, GLColor::green);
}

// Reusing a converted index buffer must remain valid after other buffers have been drawn and their
// GPU work has completed. In particular, a shared streaming pool must not overwrite cached indices.
TEST_P(ProvokingVertexBufferUpdateTest, DrawFlatWithOtherIndexBuffers)
{
    std::array<GLBuffer, 8> buffers;
    for (size_t i = 0; i < buffers.size(); ++i)
    {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers[i]);
        const std::vector<GLushort> &indices = i % 2 == 0 ? mIndicesBlueYellow : mIndicesRedGreen;
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(indices), indices.data(),
                     GL_STATIC_DRAW);
    }
    for (size_t round = 0; round < 3; ++round)
    {
        for (size_t i = 0; i < buffers.size(); ++i)
        {
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers[i]);
            glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
            checkFlatQuadColors(kWidth, kHeight, i % 2 == 0 ? GLColor::blue : GLColor::red,
                                i % 2 == 0 ? GLColor::yellow : GLColor::green);
        }
    }
    ASSERT_GL_NO_ERROR();
}

// CopyBufferSubData invalidates cached index conversions just like a direct CPU update.
TEST_P(ProvokingVertexBufferUpdateTest, DrawFlatWithBufferCopyBetweenDraws)
{
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesBlueYellow),
                 mIndicesBlueYellow.data(), GL_STATIC_DRAW);
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    checkFlatQuadColors(kWidth, kHeight, GLColor::blue, GLColor::yellow);

    GLBuffer source;
    glBindBuffer(GL_COPY_READ_BUFFER, source);
    glBufferData(GL_COPY_READ_BUFFER, sizeOfVectorContents(mIndicesRedGreen),
                 mIndicesRedGreen.data(), GL_STATIC_DRAW);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_ELEMENT_ARRAY_BUFFER, 0, 0,
                        sizeOfVectorContents(mIndicesRedGreen));
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    checkFlatQuadColors(kWidth, kHeight, GLColor::red, GLColor::green);
    ASSERT_GL_NO_ERROR();
}

// Writable mappings must invalidate previously cached provoking vertex indices.
TEST_P(ProvokingVertexBufferUpdateTest, DrawFlatWithMappedBufferUpdate)
{
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(mIndicesBlueYellow),
                 mIndicesBlueYellow.data(), GL_STATIC_DRAW);
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    checkFlatQuadColors(kWidth, kHeight, GLColor::blue, GLColor::yellow);

    void *mapped = glMapBufferRange(GL_ELEMENT_ARRAY_BUFFER, 0,
                                    sizeOfVectorContents(mIndicesRedGreen), GL_MAP_WRITE_BIT);
    ASSERT_NE(nullptr, mapped);
    // SAFETY: The range mapped above is sizeOfVectorContents(mIndicesRedGreen) bytes, which is
    // exactly the size of the copy.
    ANGLE_UNSAFE_BUFFERS(
        memcpy(mapped, mIndicesRedGreen.data(), sizeOfVectorContents(mIndicesRedGreen)));
    ASSERT_GL_TRUE(glUnmapBuffer(GL_ELEMENT_ARRAY_BUFFER));
    glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
    checkFlatQuadColors(kWidth, kHeight, GLColor::red, GLColor::green);
    ASSERT_GL_NO_ERROR();
}

// The same source buffer may be converted for several independent draw ranges.
TEST_P(ProvokingVertexBufferUpdateTest, DrawFlatWithDifferentIndexRanges)
{
    std::vector<GLushort> indices = mIndicesBlueYellow;
    indices.insert(indices.end(), mIndicesRedGreen.begin(), mIndicesRedGreen.end());
    // More ranges than fit in the conversion cache exercise eviction while draws are in flight.
    for (size_t i = 0; i < 4; ++i)
    {
        const std::vector<GLushort> &range = i % 2 == 0 ? mIndicesBlueYellow : mIndicesRedGreen;
        indices.insert(indices.end(), range.begin(), range.end());
    }
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(indices), indices.data(),
                 GL_STATIC_DRAW);
    for (size_t round = 0; round < 3; ++round)
    {
        glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT, nullptr);
        checkFlatQuadColors(kWidth, kHeight, GLColor::blue, GLColor::yellow);
        glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT,
                       reinterpret_cast<void *>(sizeOfVectorContents(mIndicesBlueYellow)));
        checkFlatQuadColors(kWidth, kHeight, GLColor::red, GLColor::green);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawElements(GL_TRIANGLES, mNumVertsToDraw / 2, GL_UNSIGNED_SHORT, nullptr);
        checkFlatQuadColors(kWidth / 2, kHeight, GLColor::blue, GLColor::yellow);
        EXPECT_PIXEL_COLOR_EQ(kWidth - 1, 0, GLColor::transparentBlack);
        for (size_t i = 0; i < 6; ++i)
        {
            glDrawElements(GL_TRIANGLES, mNumVertsToDraw, GL_UNSIGNED_SHORT,
                           reinterpret_cast<void *>(i * sizeOfVectorContents(mIndicesBlueYellow)));
        }
        checkFlatQuadColors(kWidth, kHeight, GLColor::red, GLColor::green);
    }
    ASSERT_GL_NO_ERROR();
}

// A cached conversion depends on both the input index type and primitive topology.
TEST_P(ProvokingVertexTest, FlatIndexedDrawStateChanges)
{
    // Give each corner a distinct integer value so the provoking vertex can be identified.
    constexpr std::array<GLint, 4> kValues      = {1, 2, 3, 4};
    constexpr std::array<GLfloat, 8> kPositions = {-1, -1, 1, -1, -1, 1, 1, 1};
    glVertexAttribIPointer(mIntAttribLocation, 1, GL_INT, 0, kValues.data());
    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, kPositions.data());

    // Keep the source bytes unchanged while changing how each draw interprets them.
    constexpr std::array<GLuint, 4> kIndices = {0, 1, 2, 3};
    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kIndices), kIndices.data(), GL_STATIC_DRAW);
    glUseProgram(mProgram);

    // Cycle through the configurations to exercise changes to the conversion cache key.
    constexpr std::array<GLint, 4> kZero = {};
    for (size_t round = 0; round < 3; ++round)
    {
        for (GLenum mode : {GL_TRIANGLES, GL_TRIANGLE_STRIP})
        {
            for (GLenum type : {GL_UNSIGNED_INT, GL_UNSIGNED_SHORT, GL_UNSIGNED_BYTE})
            {
                glClearBufferiv(GL_COLOR, 0, kZero.data());
                glDrawElements(mode, 4, type, nullptr);

                std::array<GLint, 4> bottomLeft = {};
                std::array<GLint, 4> topRight   = {};
                glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, bottomLeft.data());
                glReadPixels(getWindowWidth() - 1, getWindowHeight() - 1, 1, 1, GL_RGBA_INTEGER,
                             GL_INT, topRight.data());

                // The 32-bit indices produce one triangle or a two-triangle strip. The smaller
                // index types read repeated zero indices, leaving the sampled pixels untouched.
                EXPECT_EQ(type == GL_UNSIGNED_INT ? 3 : 0, bottomLeft[0]);
                EXPECT_EQ(type == GL_UNSIGNED_INT && mode == GL_TRIANGLE_STRIP ? 4 : 0,
                          topRight[0]);
            }
        }
    }
    ASSERT_GL_NO_ERROR();
}

// Indexed draws at a non-zero offset keep the last vertex through each draw command path.
TEST_P(ProvokingVertexTest, FlatIndexedDrawWithOffset)
{
    // Give each corner a distinct integer value so the provoking vertex can be identified.
    constexpr std::array<GLint, 4> kValues      = {1, 2, 3, 4};
    constexpr std::array<GLfloat, 8> kPositions = {-1, -1, 1, -1, -1, 1, 1, 1};
    glVertexAttribIPointer(mIntAttribLocation, 1, GL_INT, 0, kValues.data());
    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, kPositions.data());
    glUseProgram(mProgram);

    // Unused leading indices put the draw at a non-zero offset in the element buffer.
    constexpr GLuint kRestart              = 0xFFFFFFFF;
    constexpr size_t kFirstIndex           = 5;
    const std::vector<GLuint> kTriangles   = {0, 1, 2, 1, 2, 3};
    const std::vector<GLuint> kStrip       = {0, 1, 2, 3};
    const std::vector<GLuint> kWithRestart = {0, 1, 2, kRestart, 1, 2, 3};
    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);

    // Draw each configuration twice so the second draw reuses the cached conversion.
    constexpr std::array<GLint, 4> kZero = {};
    for (bool primitiveRestart : {false, true})
    {
        if (primitiveRestart)
        {
            glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
        }
        for (GLenum mode : {GL_TRIANGLES, GL_TRIANGLE_STRIP})
        {
            const std::vector<GLuint> &drawIndices =
                primitiveRestart ? kWithRestart : (mode == GL_TRIANGLES ? kTriangles : kStrip);
            std::vector<GLuint> indices(kFirstIndex, 0);
            indices.insert(indices.end(), drawIndices.begin(), drawIndices.end());
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeOfVectorContents(indices), indices.data(),
                         GL_STATIC_DRAW);

            for (size_t round = 0; round < 2; ++round)
            {
                glClearBufferiv(GL_COLOR, 0, kZero.data());
                glDrawElements(mode, static_cast<GLsizei>(drawIndices.size()), GL_UNSIGNED_INT,
                               reinterpret_cast<void *>(kFirstIndex * sizeof(GLuint)));

                // Each triangle ends on its highest-valued vertex.
                std::array<GLint, 4> bottomLeft = {};
                std::array<GLint, 4> topRight   = {};
                glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, bottomLeft.data());
                glReadPixels(getWindowWidth() - 1, getWindowHeight() - 1, 1, 1, GL_RGBA_INTEGER,
                             GL_INT, topRight.data());
                EXPECT_EQ(3, bottomLeft[0]);
                EXPECT_EQ(4, topRight[0]);
            }
        }
    }
    ASSERT_GL_NO_ERROR();
}

// GPU writes to an element buffer must invalidate previously cached conversions as well.
TEST_P(ProvokingVertexTest, FlatIndexBufferWrittenByTransformFeedback)
{
    constexpr std::array<GLint, 3> kValues      = {1, 2, 3};
    constexpr std::array<GLfloat, 6> kPositions = {-1, -1, 1, -1, -1, 1};
    constexpr std::array<GLuint, 3> kIndices    = {0, 1, 2};
    glVertexAttribIPointer(mIntAttribLocation, 1, GL_INT, 0, kValues.data());
    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, kPositions.data());
    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kIndices), kIndices.data(), GL_STATIC_DRAW);

    // Populate the conversion cache using the original last vertex, whose value is 3.
    glUseProgram(mProgram);
    glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_INT, nullptr);
    std::array<GLint, 4> pixel = {};
    glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, pixel.data());
    EXPECT_EQ(3, pixel[0]);

    constexpr char kVS[] = R"(#version 300 es
flat out highp uint index;
void main()
{
    index = 2u - uint(gl_VertexID);
    gl_Position = vec4(0, 0, 0, 1);
}
)";
    constexpr char kFS[] = R"(#version 300 es
out highp int result;
void main()
{
    result = 0;
}
)";
    GLProgram feedbackProgram;
    feedbackProgram.makeRasterWithTransformFeedback(kVS, kFS, {"index"}, GL_INTERLEAVED_ATTRIBS);
    ASSERT_TRUE(feedbackProgram.valid());

    // Reverse the index order through a GPU write, without modifying it from the CPU.
    GLVertexArray feedbackVAO;
    GLTransformFeedback feedback;
    glBindVertexArray(feedbackVAO);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, feedback);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, indexBuffer);
    glUseProgram(feedbackProgram);
    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 0, 3);
    glEndTransformFeedback();
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, 0);
    glBindVertexArray(0);

    // The updated conversion must use vertex 0 as the last vertex and produce value 1.
    glUseProgram(mProgram);
    glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_INT, nullptr);
    glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, pixel.data());
    EXPECT_EQ(1, pixel[0]);
    ASSERT_GL_NO_ERROR();
}

TEST_P(ProvokingVertexTest, PrimitiveRestartNoCompletePrimitives)
{
    ANGLE_SKIP_TEST_IF(IsD3D11());

    constexpr std::array<GLint, 3> kValues      = {1, 2, 3};
    constexpr std::array<GLfloat, 6> kPositions = {-1, -1, 1, -1, -1, 1};
    constexpr GLushort kRestart                 = 0xFFFF;
    constexpr std::array<GLushort, 7> kIndices  = {0, 1, kRestart, 0, 1, kRestart, 0};
    constexpr std::array<GLint, 4> kZero        = {};

    glVertexAttribIPointer(mIntAttribLocation, 1, GL_INT, 0, kValues.data());
    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, kPositions.data());

    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kIndices), kIndices.data(), GL_STATIC_DRAW);

    glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    glUseProgram(mProgram);
    glClearBufferiv(GL_COLOR, 0, kZero.data());

    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(kIndices.size()), GL_UNSIGNED_SHORT, nullptr);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(kIndices.size()), GL_UNSIGNED_SHORT, nullptr);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(kIndices.size()), GL_UNSIGNED_SHORT,
                   kIndices.data());

    std::array<GLint, 4> pixel = {};
    glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, pixel.data());
    EXPECT_EQ(0, pixel[0]);
    ASSERT_GL_NO_ERROR();

    constexpr GLushort kThirdVertex = 2;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 2 * sizeof(GLushort), sizeof(GLushort), &kThirdVertex);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(kIndices.size()), GL_UNSIGNED_SHORT, nullptr);
    glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, pixel.data());
    EXPECT_EQ(3, pixel[0]);
    ASSERT_GL_NO_ERROR();
}

// Only run these tests on Metal. Other backends tend to time out the test suite but not crash.
class ProvokingVertexTestMetal : public ProvokingVertexTest
{};

// Test that a very large draw call with flat shading doesn't cause an integer overflow in the Metal
// backend.
TEST_P(ProvokingVertexTestMetal, LargeDrawTriangleFan)
{
    GLsizei count = 1431655768;
    glUseProgram(mProgram);
    glDrawArrays(GL_TRIANGLE_FAN, 0, count);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

// Test that a very large draw call with flat shading doesn't cause an integer overflow in the Metal
// backend.
TEST_P(ProvokingVertexTestMetal, LargeDrawTriangleStrip)
{
    GLsizei count = 1431655768;
    glUseProgram(mProgram);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, count);
}

// Test that drawing TriangleStrip with primitive restart and flat shading doesn't read out of
// bounds. Regression test for GPU memory disclosure vulnerability during index rewriting.
TEST_P(ProvokingVertexTestMetal, PrimitiveRestartWithTriangleStrip)
{
    glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);

    GLfloat halfPixel = 1.0f / static_cast<GLfloat>(getWindowWidth());

    // 3 vertices
    GLint vertexData[]     = {1, 2, 3};
    GLfloat positionData[] = {-1.0f + halfPixel, -1.0f, -1.0f + halfPixel, 1.0f,
                              1.0f - halfPixel,  -1.0f};

    glVertexAttribIPointer(mIntAttribLocation, 1, GL_INT, 0, vertexData);

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, positionData);

    // [0, 1, 2, R, R, R, R] -> Triangle Strip with 10 indices
    const GLuint R     = 0xFFFFFFFF;
    GLuint indexData[] = {0, 1, 2, R, R, R, R, R, R, R};

    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indexData), indexData, GL_STATIC_DRAW);

    glUseProgram(mProgram);
    glDrawElements(GL_TRIANGLE_STRIP, 10, GL_UNSIGNED_INT, 0);

    ASSERT_GL_NO_ERROR();

    // Verify it rendered the single triangle correctly
    GLint pixelValue[4] = {0};
    glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, &pixelValue);
    EXPECT_EQ(vertexData[2], pixelValue[0]);  // Flat shading with provoking vertex last (index 2)
}

// Verify that Metal rejects generated index buffers exceeding 2 GiB with GL_OUT_OF_MEMORY while
// recovering cleanly for subsequent valid draws.
TEST_P(ProvokingVertexTestMetal, LargeDrawIndexBufferLimit)
{
    ANGLE_SKIP_TEST_IF(sizeof(size_t) <= 4);

    constexpr std::array<GLint, 3> kValues      = {11, 22, 33};
    constexpr std::array<GLfloat, 6> kPositions = {-1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f};

    GLBuffer valueBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, valueBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kValues), kValues.data(), GL_STATIC_DRAW);
    glVertexAttribIPointer(mIntAttribLocation, 1, GL_INT, 0, nullptr);
    glVertexAttribDivisor(mIntAttribLocation, 1);

    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kPositions), kPositions.data(), GL_STATIC_DRAW);
    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glVertexAttribDivisor(positionLocation, 1);

    glUseProgram(mProgram);

    // 250M strip vertices expands to ~750M uint32 indices (fits in uint32_t) totaling ~2.79 GiB
    // (> 2 GiB), which must fail cleanly with GL_OUT_OF_MEMORY.
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 250000000);
    EXPECT_GL_ERROR(GL_OUT_OF_MEMORY);

    // Subsequent normal draw must succeed cleanly with the expected provoking vertex.
    glVertexAttribDivisor(mIntAttribLocation, 0);
    glVertexAttribDivisor(positionLocation, 0);
    constexpr std::array<GLint, 4> kZero = {};
    glClearBufferiv(GL_COLOR, 0, kZero.data());
    glDrawArrays(GL_TRIANGLES, 0, 3);
    ASSERT_GL_NO_ERROR();

    std::array<GLint, 4> pixel = {};
    glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, pixel.data());
    EXPECT_EQ(33, pixel[0]);
}

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ProvokingVertexTest);
ANGLE_INSTANTIATE_TEST_ES3(ProvokingVertexTest);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ProvokingVertexTestMetal);
ANGLE_INSTANTIATE_TEST(ProvokingVertexTestMetal, ES3_METAL());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ProvokingVertexBufferUpdateTest);
ANGLE_INSTANTIATE_TEST_ES3(ProvokingVertexBufferUpdateTest);

}  // anonymous namespace
