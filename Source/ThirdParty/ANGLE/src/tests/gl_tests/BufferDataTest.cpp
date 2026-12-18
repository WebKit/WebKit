//
// Copyright 2015 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#include "common/span.h"
#include "test_utils/ANGLETest.h"
#include "test_utils/gl_raii.h"

#include "util/random_utils.h"

#include <stdint.h>
#include <algorithm>
#include <array>
#include <bit>
#include <functional>
#include <thread>

using namespace angle;

class BufferDataTest : public ANGLETest<>
{
  protected:
    BufferDataTest()
    {
        setWindowWidth(16);
        setWindowHeight(16);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setConfigDepthBits(24);

        mBuffer         = 0;
        mProgram        = 0;
        mAttribLocation = -1;
    }

    void testSetUp() override
    {
        constexpr char kVS[] = R"(attribute vec4 position;
attribute float in_attrib;
varying float v_attrib;
void main()
{
    v_attrib = in_attrib;
    gl_Position = position;
})";

        constexpr char kFS[] = R"(precision mediump float;
varying float v_attrib;
void main()
{
    gl_FragColor = vec4(v_attrib, 0, 0, 1);
})";

        glGenBuffers(1, &mBuffer);
        ASSERT_NE(mBuffer, 0U);

        mProgram = CompileProgram(kVS, kFS);
        ASSERT_NE(mProgram, 0U);

        mAttribLocation = glGetAttribLocation(mProgram, "in_attrib");
        ASSERT_NE(mAttribLocation, -1);

        glClearColor(0, 0, 0, 0);
        glClearDepthf(0.0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glDisable(GL_DEPTH_TEST);

        ASSERT_GL_NO_ERROR();
    }

    void testTearDown() override
    {
        glDeleteBuffers(1, &mBuffer);
        glDeleteProgram(mProgram);
    }

    GLuint mBuffer;
    GLuint mProgram;
    GLint mAttribLocation;
};

// If glBufferData was not called yet the capturing must not try to
// read the data. http://anglebug.com/42264622
TEST_P(BufferDataTest, Uninitialized)
{
    // Trigger frame capture to try capturing the
    // generated but uninitialized buffer
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    swapBuffers();
}

TEST_P(BufferDataTest, ZeroNonNULLData)
{
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    EXPECT_GL_NO_ERROR();

    char *zeroData = new char[0];
    glBufferData(GL_ARRAY_BUFFER, 0, zeroData, GL_STATIC_DRAW);
    EXPECT_GL_NO_ERROR();

    glBufferSubData(GL_ARRAY_BUFFER, 0, 0, zeroData);
    EXPECT_GL_NO_ERROR();

    delete[] zeroData;
}

TEST_P(BufferDataTest, NULLResolvedData)
{
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, 128, nullptr, GL_DYNAMIC_DRAW);

    glUseProgram(mProgram);
    glVertexAttribPointer(mAttribLocation, 1, GL_FLOAT, GL_FALSE, 4, nullptr);
    glEnableVertexAttribArray(mAttribLocation);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    drawQuad(mProgram, "position", 0.5f);
}

// Internally in D3D, we promote dynamic data to static after many draw loops. This code tests
// path.
TEST_P(BufferDataTest, RepeatedDrawWithDynamic)
{
    std::vector<GLfloat> data;
    for (int i = 0; i < 16; ++i)
    {
        data.push_back(static_cast<GLfloat>(i));
    }

    glUseProgram(mProgram);
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLfloat) * data.size(), data.data(), GL_DYNAMIC_DRAW);
    glVertexAttribPointer(mAttribLocation, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(mAttribLocation);

    for (int drawCount = 0; drawCount < 40; ++drawCount)
    {
        drawQuad(mProgram, "position", 0.5f);
    }

    EXPECT_GL_NO_ERROR();
}

// Tests for a bug where vertex attribute translation was not being invalidated when switching to
// DYNAMIC
TEST_P(BufferDataTest, RepeatedDrawDynamicBug)
{
    // http://anglebug.com/42261546: Seems to be an Intel driver bug.
    ANGLE_SKIP_TEST_IF(IsVulkan() && IsIntel() && IsWindows());

    glUseProgram(mProgram);

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);

    auto quadVertices = GetQuadVertices();
    for (angle::Vector3 &vertex : quadVertices)
    {
        vertex.x() *= 1.0f;
        vertex.y() *= 1.0f;
        vertex.z() = 0.0f;
    }

    // Set up quad vertices with DYNAMIC data
    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLfloat) * quadVertices.size() * 3, quadVertices.data(),
                 GL_DYNAMIC_DRAW);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    EXPECT_GL_NO_ERROR();

    // Set up color data so red is drawn
    std::vector<GLfloat> data(6, 1.0f);

    // Set data to DYNAMIC
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLfloat) * data.size(), data.data(), GL_DYNAMIC_DRAW);
    glVertexAttribPointer(mAttribLocation, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(mAttribLocation);
    EXPECT_GL_NO_ERROR();

    // Draw enough times to promote data to DIRECT mode
    for (int i = 0; i < 20; i++)
    {
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    // Verify red was drawn
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    // Set up color value so black is drawn
    std::fill(data.begin(), data.end(), 0.0f);

    // Update the data, changing back to DYNAMIC mode.
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLfloat) * data.size(), data.data(), GL_DYNAMIC_DRAW);

    // This draw should produce a black quad
    glDrawArrays(GL_TRIANGLES, 0, 6);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::black);
    EXPECT_GL_NO_ERROR();
}

// Test the draws with vertex buffers that have no data store, or a data store of size 0, both of
// which have the size 0 (the OpenGL ES 3.0 specification, section 2.10.1). The attributes read past
// the end of the buffers, whose values are undefined, and the draws don't crash. The draws of
// indices from an index buffer that has no data store, or a data store of size 0, fail, except
// those of no indices.
TEST_P(BufferDataTest, DrawWithBuffersWithoutDataStore)
{
    ANGLE_GL_PROGRAM(drawRed, essl1_shaders::vs::Simple(), essl1_shaders::fs::Red());
    glUseProgram(drawRed);
    const GLint position = glGetAttribLocation(drawRed, essl1_shaders::PositionAttrib());
    ASSERT_NE(-1, position);

    constexpr std::array<GLushort, 4> kIndices = {0, 1, 2, 3};
    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kIndices), kIndices.data(), GL_STATIC_DRAW);

    for (bool zeroSizeDataStore : {false, true})
    {
        SCOPED_TRACE(zeroSizeDataStore);
        GLBuffer buffer;
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        if (zeroSizeDataStore)
        {
            glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_STATIC_DRAW);
        }
        glEnableVertexAttribArray(position);
        // An attribute of floats, and one of bytes that are converted to floats.
        for (GLenum type : {GL_FLOAT, GL_UNSIGNED_BYTE})
        {
            SCOPED_TRACE(type);
            glVertexAttribPointer(position, 4, type, GL_FALSE, 0, nullptr);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            glDrawArrays(GL_LINE_LOOP, 0, 4);
            glDrawArrays(GL_TRIANGLES, 0, 0);
            glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, nullptr);
            glDrawElements(GL_LINE_LOOP, 4, GL_UNSIGNED_SHORT, nullptr);
            ASSERT_GL_NO_ERROR();
        }
        glDisableVertexAttribArray(position);
        glBindBuffer(GL_ARRAY_BUFFER, 0);

        GLBuffer emptyIndexBuffer;
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, emptyIndexBuffer);
        if (zeroSizeDataStore)
        {
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, 0, nullptr, GL_STATIC_DRAW);
        }
        glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, nullptr);
        EXPECT_GL_ERROR(GL_INVALID_OPERATION);
        glDrawElements(GL_LINE_LOOP, 4, GL_UNSIGNED_SHORT, nullptr);
        EXPECT_GL_ERROR(GL_INVALID_OPERATION);
        glDrawElements(GL_TRIANGLES, 0, GL_UNSIGNED_SHORT, nullptr);
        ASSERT_GL_NO_ERROR();
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    }

    // A draw after them draws.
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(drawRed, essl1_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
    ASSERT_GL_NO_ERROR();
}

using BufferSubDataTestParams = std::tuple<angle::PlatformParameters, bool>;

std::string BufferSubDataTestPrint(
    const ::testing::TestParamInfo<BufferSubDataTestParams> &paramsInfo)
{
    const BufferSubDataTestParams &params = paramsInfo.param;
    std::ostringstream out;

    out << std::get<0>(params) << "__";

    const bool useCopySubData = std::get<1>(params);
    if (useCopySubData)
    {
        out << "CopyBufferSubData";
    }
    else
    {
        out << "BufferSubData";
    }

    return out.str();
}

class BufferSubDataTest : public ANGLETest<BufferSubDataTestParams>
{
  protected:
    BufferSubDataTest()
    {
        setWindowWidth(16);
        setWindowHeight(16);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setConfigDepthBits(24);

        mBuffer = 0;
    }

    void testSetUp() override
    {
        glGenBuffers(1, &mBuffer);
        ASSERT_NE(mBuffer, 0U);

        glClearColor(0, 0, 0, 0);
        glClearDepthf(0.0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glDisable(GL_DEPTH_TEST);

        ASSERT_GL_NO_ERROR();
    }

    void updateBuffer(GLenum target, GLintptr offset, GLsizeiptr size, const void *data)
    {
        const bool useCopySubData = std::get<1>(GetParam());
        if (!useCopySubData)
        {
            // If using glBufferSubData, directly upload data on the specified target (where the
            // buffer is already bound)
            glBufferSubData(target, offset, size, data);
        }
        else
        {
            // Otherwise copy through a temp buffer.  Use a non-zero offset for more coverage.
            constexpr GLintptr kStagingOffset = 935;
            GLBuffer staging;
            glBindBuffer(GL_COPY_READ_BUFFER, staging);
            glBufferData(GL_COPY_READ_BUFFER, offset + size + kStagingOffset * 3 / 2, nullptr,
                         GL_STATIC_DRAW);
            glBufferSubData(GL_COPY_READ_BUFFER, kStagingOffset, size, data);
            glCopyBufferSubData(GL_COPY_READ_BUFFER, target, kStagingOffset, offset, size);
        }
    }

    void testTearDown() override { glDeleteBuffers(1, &mBuffer); }
    GLuint mBuffer;
};

// Test that updating a small index buffer after drawing with it works.
// In the Vulkan backend, the CPU may be used to perform this copy.
TEST_P(BufferSubDataTest, SmallIndexBufferUpdateAfterDraw)
{
    constexpr std::array<GLfloat, 4> kRed   = {1.0f, 0.0f, 0.0f, 1.0f};
    constexpr std::array<GLfloat, 4> kGreen = {0.0f, 1.0f, 0.0f, 1.0f};
    // Index buffer data
    GLuint indexData[] = {0, 1, 2, 0};
    // Vertex buffer data fully cover the screen
    float vertexData[] = {-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};

    GLBuffer indexBuffer;
    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    GLint vPos = glGetAttribLocation(program, essl1_shaders::PositionAttrib());
    ASSERT_NE(vPos, -1);
    glUseProgram(program);
    GLint colorUniformLocation =
        glGetUniformLocation(program, angle::essl1_shaders::ColorUniform());
    ASSERT_NE(colorUniformLocation, -1);

    // Bind vertex buffer
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertexData), vertexData, GL_STATIC_DRAW);
    glVertexAttribPointer(vPos, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(vPos);

    // Bind index buffer
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indexData), indexData, GL_DYNAMIC_DRAW);

    glUniform4fv(colorUniformLocation, 1, kRed.data());
    // Draw left red triangle
    glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_INT, nullptr);
    // Update the index buffer data.
    indexData[1] = 1;
    indexData[2] = 2;
    indexData[3] = 3;
    // Partial copy to trigger the buffer pool allocation
    updateBuffer(GL_ELEMENT_ARRAY_BUFFER, sizeof(GLuint), 3 * sizeof(GLuint), &indexData[1]);
    // Draw triangle with index (1, 2, 3).
    glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_INT, (const void *)sizeof(GLuint));
    // Update the index buffer again
    indexData[0] = 0;
    indexData[1] = 0;
    indexData[2] = 2;
    glUniform4fv(colorUniformLocation, 1, kGreen.data());
    updateBuffer(GL_ELEMENT_ARRAY_BUFFER, 0, 3 * sizeof(GLuint), &indexData[0]);
    // Draw triangle with index (0, 2, 3), hope angle copy the last index 3 back.
    glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_INT, (const void *)sizeof(GLuint));

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() - 1, 0, GLColor::red);
    // Verify pixel top left corner is green
    EXPECT_PIXEL_COLOR_EQ(0, getWindowHeight() - 1, GLColor::green);
}

// Test that updating a small index buffer after drawing with it works.
// In the Vulkan backend, the CPU may be used to perform this copy.
TEST_P(BufferSubDataTest, SmallVertexDataUpdateAfterDraw)
{
    constexpr std::array<GLfloat, 4> kGreen = {0.0f, 1.0f, 0.0f, 1.0f};
    // Index buffer data
    GLuint indexData[] = {0, 1, 2, 0};
    // Vertex buffer data lower left triangle
    // 2
    //
    // o    1
    float vertexData1[] = {
        -1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f,
    };
    // Vertex buffer data upper right triangle
    // 2      1
    //
    //        0
    float vertexData2[] = {
        1.0f, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f,
    };
    GLBuffer indexBuffer;
    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    GLint vPos = glGetAttribLocation(program, essl1_shaders::PositionAttrib());
    ASSERT_NE(vPos, -1);
    glUseProgram(program);
    GLint colorUniformLocation =
        glGetUniformLocation(program, angle::essl1_shaders::ColorUniform());
    ASSERT_NE(colorUniformLocation, -1);

    // Bind vertex buffer
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertexData1), vertexData1, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(vPos, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(vPos);

    // Bind index buffer
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indexData), indexData, GL_DYNAMIC_DRAW);

    glUniform4fv(colorUniformLocation, 1, kGreen.data());
    // Draw left red triangle
    glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_INT, nullptr);
    // Update the vertex buffer data.
    // Partial copy to trigger the buffer pool allocation
    updateBuffer(GL_ARRAY_BUFFER, 0, sizeof(vertexData2), vertexData2);
    // Draw triangle with index (0,1,2).
    glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_INT, (const void *)sizeof(GLuint));
    // Verify pixel corners are green
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(0, getWindowHeight() - 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() - 1, 0, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() - 1, getWindowHeight() - 1, GLColor::green);
}
class IndexedBufferCopyTest : public ANGLETest<>
{
  protected:
    IndexedBufferCopyTest()
    {
        setWindowWidth(16);
        setWindowHeight(16);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setConfigDepthBits(24);
    }

    void testSetUp() override
    {
        constexpr char kVS[] = R"(attribute vec3 in_attrib;
varying vec3 v_attrib;
void main()
{
    v_attrib = in_attrib;
    gl_Position = vec4(0.0, 0.0, 0.5, 1.0);
    gl_PointSize = 100.0;
})";

        constexpr char kFS[] = R"(precision mediump float;
varying vec3 v_attrib;
void main()
{
    gl_FragColor = vec4(v_attrib, 1);
})";

        glGenBuffers(2, mBuffers);
        ASSERT_NE(mBuffers[0], 0U);
        ASSERT_NE(mBuffers[1], 0U);

        glGenBuffers(1, &mElementBuffer);
        ASSERT_NE(mElementBuffer, 0U);

        mProgram = CompileProgram(kVS, kFS);
        ASSERT_NE(mProgram, 0U);

        mAttribLocation = glGetAttribLocation(mProgram, "in_attrib");
        ASSERT_NE(mAttribLocation, -1);

        glClearColor(0, 0, 0, 0);
        glDisable(GL_DEPTH_TEST);
        glClear(GL_COLOR_BUFFER_BIT);

        ASSERT_GL_NO_ERROR();
    }

    void testTearDown() override
    {
        glDeleteBuffers(2, mBuffers);
        glDeleteBuffers(1, &mElementBuffer);
        glDeleteProgram(mProgram);
    }

    GLuint mBuffers[2];
    GLuint mElementBuffer;
    GLuint mProgram;
    GLint mAttribLocation;
};

// The following test covers an ANGLE bug where our index ranges
// weren't updated from CopyBufferSubData calls
// https://code.google.com/p/angleproject/issues/detail?id=709
TEST_P(IndexedBufferCopyTest, IndexRangeBug)
{
    // TODO(geofflang): Figure out why this fails on AMD OpenGL (http://anglebug.com/42260302)
    ANGLE_SKIP_TEST_IF(IsAMD() && IsOpenGL());

    unsigned char vertexData[] = {255, 0, 0, 0, 0, 0};
    unsigned int indexData[]   = {0, 1};

    glBindBuffer(GL_ARRAY_BUFFER, mBuffers[0]);
    glBufferData(GL_ARRAY_BUFFER, sizeof(char) * 6, vertexData, GL_STATIC_DRAW);

    glUseProgram(mProgram);
    glVertexAttribPointer(mAttribLocation, 3, GL_UNSIGNED_BYTE, GL_TRUE, 3, nullptr);
    glEnableVertexAttribArray(mAttribLocation);

    ASSERT_GL_NO_ERROR();

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mElementBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(int) * 1, indexData, GL_STATIC_DRAW);

    glUseProgram(mProgram);

    ASSERT_GL_NO_ERROR();

    glDrawElements(GL_POINTS, 1, GL_UNSIGNED_INT, nullptr);

    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_EQ(0, 0, 255, 0, 0, 255);

    glBindBuffer(GL_COPY_READ_BUFFER, mBuffers[1]);
    glBufferData(GL_COPY_READ_BUFFER, 4, &indexData[1], GL_STATIC_DRAW);

    glBindBuffer(GL_COPY_WRITE_BUFFER, mElementBuffer);

    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, sizeof(int));

    ASSERT_GL_NO_ERROR();

    glClear(GL_COLOR_BUFFER_BIT);
    EXPECT_PIXEL_EQ(0, 0, 0, 0, 0, 0);

    unsigned char newData[] = {0, 255, 0};
    glBufferSubData(GL_ARRAY_BUFFER, 3, 3, newData);

    glDrawElements(GL_POINTS, 1, GL_UNSIGNED_INT, nullptr);

    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
}

class BufferDataTestES3 : public BufferDataTest
{};

// The following test covers an ANGLE bug where the buffer storage
// is not resized by Buffer11::getLatestBufferStorage when needed.
// https://code.google.com/p/angleproject/issues/detail?id=897
TEST_P(BufferDataTestES3, BufferResizing)
{
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    ASSERT_GL_NO_ERROR();

    // Allocate a buffer with one byte
    uint8_t singleByte[] = {0xaa};
    glBufferData(GL_ARRAY_BUFFER, 1, singleByte, GL_STATIC_DRAW);

    // Resize the buffer
    // To trigger the bug, the buffer need to be big enough because some hardware copy buffers
    // by chunks of pages instead of the minimum number of bytes needed.
    const size_t numBytes = 4096 * 4;
    glBufferData(GL_ARRAY_BUFFER, numBytes, nullptr, GL_STATIC_DRAW);

    // Copy the original data to the buffer
    std::array<uint8_t, numBytes> srcBytes;
    for (size_t i = 0; i < numBytes; ++i)
    {
        srcBytes[i] = static_cast<uint8_t>(i);
    }

    const Span<uint8_t> dest = MapBufferRange<uint8_t>(
        GL_ARRAY_BUFFER, 0, numBytes, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);

    ASSERT_GL_NO_ERROR();
    ASSERT_FALSE(dest.empty());

    dest.copy_from(Span(srcBytes));
    glUnmapBuffer(GL_ARRAY_BUFFER);

    EXPECT_GL_NO_ERROR();

    // Create a new buffer and copy the data to it
    GLuint readBuffer;
    glGenBuffers(1, &readBuffer);
    glBindBuffer(GL_COPY_WRITE_BUFFER, readBuffer);
    std::array<uint8_t, numBytes> zeros;
    for (size_t i = 0; i < numBytes; ++i)
    {
        zeros[i] = 0;
    }
    glBufferData(GL_COPY_WRITE_BUFFER, numBytes, zeros.data(), GL_STATIC_DRAW);
    glCopyBufferSubData(GL_ARRAY_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, numBytes);

    ASSERT_GL_NO_ERROR();

    // Read back the data and compare it to the original
    const Span<const uint8_t> data =
        MapBufferRange<const uint8_t>(GL_COPY_WRITE_BUFFER, 0, numBytes, GL_MAP_READ_BIT);

    ASSERT_GL_NO_ERROR();

    EXPECT_EQ(Span(srcBytes), data);
    glUnmapBuffer(GL_COPY_WRITE_BUFFER);

    glDeleteBuffers(1, &readBuffer);

    EXPECT_GL_NO_ERROR();
}

// Tests that allocating and accessing a large number of small buffers works correctly.
TEST_P(BufferDataTestES3, MapWriteAndReadManySmallDynamicBuffers)
{
    // Allocate a large number of small buffers.
    constexpr size_t kBufferCount = 5000;
    constexpr size_t kBufferSize  = 64;

    std::vector<GLBuffer> bufs(kBufferCount);
    for (size_t i = 0; i < kBufferCount; i++)
    {
        glBindBuffer(GL_COPY_READ_BUFFER, bufs[i]);
        glBufferData(GL_COPY_READ_BUFFER, kBufferSize, nullptr, GL_DYNAMIC_READ);
        EXPECT_GL_NO_ERROR();
    }

    // Write to the buffers via mapping. Skip once every few buffers.
    constexpr size_t kBufferSkipFactor = 17;
    auto getValueFunc                  = [](size_t bufferIdx, size_t byteIdx) {
        return static_cast<uint8_t>((bufferIdx + byteIdx) % 200);
    };

    std::vector<uint8_t> src(kBufferSize);
    for (size_t i = 0; i < kBufferCount; i++)
    {
        if (i % kBufferSkipFactor == 0)
        {
            continue;
        }

        glBindBuffer(GL_COPY_READ_BUFFER, bufs[i]);
        const Span<uint8_t> mapped =
            MapBufferRange<uint8_t>(GL_COPY_READ_BUFFER, 0, kBufferSize, GL_MAP_READ_BIT);
        ASSERT_FALSE(mapped.empty());

        for (size_t j = 0; j < kBufferSize; j++)
        {
            src[j] = getValueFunc(i, j);
        }

        mapped.copy_from(src);
        glUnmapBuffer(GL_COPY_READ_BUFFER);
        EXPECT_GL_NO_ERROR();
    }

    // Read back from the filled buffers via mapping and validate.
    std::vector<uint8_t> dst(kBufferSize);
    for (size_t i = 0; i < kBufferCount; i++)
    {
        if (i % kBufferSkipFactor == 0)
        {
            continue;
        }

        glBindBuffer(GL_COPY_READ_BUFFER, bufs[i]);
        const Span<const uint8_t> mapped =
            MapBufferRange<const uint8_t>(GL_COPY_READ_BUFFER, 0, kBufferSize, GL_MAP_READ_BIT);
        ASSERT_FALSE(mapped.empty());

        Span(dst).copy_from(mapped);
        glUnmapBuffer(GL_COPY_READ_BUFFER);
        EXPECT_GL_NO_ERROR();

        for (size_t j = 0; j < kBufferSize; j++)
        {
            uint8_t expectedValue = getValueFunc(i, j);
            if (dst[j] != expectedValue)
            {
                EXPECT_EQ(dst[j], expectedValue) << "Buffer " << i << ", Index " << j;
                return;
            }
        }
    }
}

namespace
{
// Returns the size bytes at offset of the buffer bound to target, read with glMapBufferRange.
std::vector<uint8_t> ReadBufferRange(GLenum target, GLintptr offset, GLsizeiptr size)
{
    std::vector<uint8_t> data(size);
    const void *mapped = glMapBufferRange(target, offset, size, GL_MAP_READ_BIT);
    EXPECT_NE(nullptr, mapped);
    if (mapped)
    {
        memcpy(data.data(), mapped, size);
    }
    EXPECT_GL_TRUE(glUnmapBuffer(target));
    return data;
}

std::vector<uint8_t> MakePattern(size_t size, uint8_t first)
{
    std::vector<uint8_t> data(size);
    for (size_t i = 0; i < size; ++i)
    {
        data[i] = static_cast<uint8_t>(first + i);
    }
    return data;
}
}  // namespace

// Test to verify mapping a buffer after copying to it contains flushed/updated data
TEST_P(BufferDataTestES3, CopyBufferSubDataMapReadTest)
{
    const char simpleVertex[]   = R"(attribute vec2 position;
attribute vec4 color;
varying vec4 vColor;
void main()
{
    gl_Position = vec4(position, 0, 1);
    vColor = color;
}
)";
    const char simpleFragment[] = R"(precision mediump float;
varying vec4 vColor;
void main()
{
    gl_FragColor = vColor;
}
)";

    const uint32_t numComponents = 3;
    const uint32_t width         = 4;
    const uint32_t height        = 4;
    const size_t numElements     = width * height * numComponents;
    std::vector<uint8_t> srcData(numElements, 128);
    std::vector<uint8_t> dstData(numElements, 0);

    GLBuffer srcBuffer;
    GLBuffer dstBuffer;

    glBindBuffer(GL_ARRAY_BUFFER, srcBuffer);
    glBufferData(GL_ARRAY_BUFFER, srcData.size(), srcData.data(), GL_STATIC_DRAW);
    ASSERT_GL_NO_ERROR();

    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, dstBuffer);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, dstData.size(), dstData.data(), GL_STATIC_READ);
    ASSERT_GL_NO_ERROR();

    ANGLE_GL_PROGRAM(program, simpleVertex, simpleFragment);
    glUseProgram(program);

    GLint colorLoc = glGetAttribLocation(program, "color");
    ASSERT_NE(-1, colorLoc);

    glBindBuffer(GL_ARRAY_BUFFER, srcBuffer);
    glVertexAttribPointer(colorLoc, 3, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);
    glEnableVertexAttribArray(colorLoc);

    drawQuad(program, "position", 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();

    glCopyBufferSubData(GL_ARRAY_BUFFER, GL_PIXEL_UNPACK_BUFFER, 0, 0, numElements);

    // With GL_MAP_READ_BIT, we expect the data to be flushed and updated to match srcData
    const Span<const uint8_t> data =
        MapBufferRange<const uint8_t>(GL_PIXEL_UNPACK_BUFFER, 0, numElements, GL_MAP_READ_BIT);
    EXPECT_GL_NO_ERROR();
    EXPECT_EQ(Span(srcData), data);
    glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
    EXPECT_GL_NO_ERROR();
}

// Test to verify mapping a buffer after copying to it contains expected data
// with GL_MAP_UNSYNCHRONIZED_BIT
TEST_P(BufferDataTestES3, MapBufferUnsynchronizedReadTest)
{
    const char simpleVertex[]   = R"(attribute vec2 position;
attribute vec4 color;
varying vec4 vColor;
void main()
{
    gl_Position = vec4(position, 0, 1);
    vColor = color;
}
)";
    const char simpleFragment[] = R"(precision mediump float;
varying vec4 vColor;
void main()
{
    gl_FragColor = vColor;
}
)";

    const uint32_t numComponents = 3;
    const uint32_t width         = 4;
    const uint32_t height        = 4;
    const size_t numElements     = width * height * numComponents;
    std::vector<uint8_t> srcData(numElements, 128);
    std::vector<uint8_t> dstData(numElements, 0);

    GLBuffer srcBuffer;
    GLBuffer dstBuffer;

    glBindBuffer(GL_ARRAY_BUFFER, srcBuffer);
    glBufferData(GL_ARRAY_BUFFER, srcData.size(), srcData.data(), GL_STATIC_DRAW);
    ASSERT_GL_NO_ERROR();

    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, dstBuffer);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, dstData.size(), dstData.data(), GL_STATIC_READ);
    ASSERT_GL_NO_ERROR();

    ANGLE_GL_PROGRAM(program, simpleVertex, simpleFragment);
    glUseProgram(program);

    GLint colorLoc = glGetAttribLocation(program, "color");
    ASSERT_NE(-1, colorLoc);

    glBindBuffer(GL_ARRAY_BUFFER, srcBuffer);
    glVertexAttribPointer(colorLoc, 3, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);
    glEnableVertexAttribArray(colorLoc);

    drawQuad(program, "position", 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();

    glCopyBufferSubData(GL_ARRAY_BUFFER, GL_PIXEL_UNPACK_BUFFER, 0, 0, numElements);

    // Synchronize.
    glFinish();

    // Map with GL_MAP_UNSYNCHRONIZED_BIT and overwrite buffers data with srcData
    Span<uint8_t> data = MapBufferRange<uint8_t>(GL_PIXEL_UNPACK_BUFFER, 0, numElements,
                                                 GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    EXPECT_GL_NO_ERROR();
    ASSERT_FALSE(data.empty());
    data.copy_from(srcData);
    glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
    EXPECT_GL_NO_ERROR();

    // Map without GL_MAP_UNSYNCHRONIZED_BIT and read data. We expect it to be srcData
    data = MapBufferRange<uint8_t>(GL_PIXEL_UNPACK_BUFFER, 0, numElements, GL_MAP_READ_BIT);
    EXPECT_GL_NO_ERROR();
    EXPECT_EQ(Span(srcData), data);
    glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
    EXPECT_GL_NO_ERROR();
}

// Verify the functionality of glMapBufferRange()'s GL_MAP_UNSYNCHRONIZED_BIT
// NOTE: On Vulkan, if we ever use memory that's not `VK_MEMORY_PROPERTY_HOST_COHERENT_BIT`, then
// this could incorrectly pass.
TEST_P(BufferDataTestES3, MapBufferRangeUnsynchronizedBit)
{
    // We can currently only control the behavior of the Vulkan backend's synchronizing operation's
    ANGLE_SKIP_TEST_IF(!IsVulkan());

    const size_t numElements = 10;
    std::vector<uint8_t> srcData(numElements);
    std::vector<uint8_t> dstData(numElements);

    for (uint8_t i = 0; i < srcData.size(); i++)
    {
        srcData[i] = i;
    }
    for (uint8_t i = 0; i < dstData.size(); i++)
    {
        dstData[i] = static_cast<uint8_t>(i + dstData.size());
    }

    GLBuffer srcBuffer;
    GLBuffer dstBuffer;

    glBindBuffer(GL_COPY_READ_BUFFER, srcBuffer);
    ASSERT_GL_NO_ERROR();
    glBindBuffer(GL_COPY_WRITE_BUFFER, dstBuffer);
    ASSERT_GL_NO_ERROR();

    glBufferData(GL_COPY_READ_BUFFER, srcData.size(), srcData.data(), GL_STATIC_DRAW);
    ASSERT_GL_NO_ERROR();
    glBufferData(GL_COPY_WRITE_BUFFER, dstData.size(), dstData.data(), GL_STATIC_READ);
    ASSERT_GL_NO_ERROR();

    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, numElements);

    // With GL_MAP_UNSYNCHRONIZED_BIT, we expect the data to be stale and match dstData
    // NOTE: We are specifying GL_MAP_WRITE_BIT so we can use GL_MAP_UNSYNCHRONIZED_BIT. This is
    // venturing into undefined behavior, since we are actually planning on reading from this
    // pointer.
    Span<uint8_t> data = MapBufferRange<uint8_t>(GL_COPY_WRITE_BUFFER, 0, numElements,
                                                 GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    EXPECT_GL_NO_ERROR();
    ASSERT_FALSE(data.empty());
    for (size_t i = 0; i < numElements; ++i)
    {
        // Allow for the possibility that data matches either "dstData" or "srcData"
        if (dstData[i] != data[i])
        {
            EXPECT_EQ(srcData[i], data[i]);
        }
    }
    glUnmapBuffer(GL_COPY_WRITE_BUFFER);
    EXPECT_GL_NO_ERROR();

    // Without GL_MAP_UNSYNCHRONIZED_BIT, we expect the data to be copied and match srcData
    data = MapBufferRange<uint8_t>(GL_COPY_WRITE_BUFFER, 0, numElements, GL_MAP_READ_BIT);
    EXPECT_GL_NO_ERROR();
    EXPECT_EQ(Span(srcData), data);
    glUnmapBuffer(GL_COPY_WRITE_BUFFER);
    EXPECT_GL_NO_ERROR();
}

// Verify OES_mapbuffer is present if EXT_map_buffer_range is.
TEST_P(BufferDataTest, ExtensionDependency)
{
    if (IsGLExtensionEnabled("GL_EXT_map_buffer_range"))
    {
        ASSERT_TRUE(IsGLExtensionEnabled("GL_OES_mapbuffer"));
    }
}

// Test mapping with the OES extension.
TEST_P(BufferDataTest, MapBufferOES)
{
    if (!IsGLExtensionEnabled("GL_EXT_map_buffer_range"))
    {
        // Needed for test validation.
        return;
    }

    std::vector<uint8_t> data(1024);
    FillVectorWithRandomUBytes(&data);

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, data.size(), nullptr, GL_STATIC_DRAW);

    // Validate that other map flags don't work.
    void *badMapPtr = glMapBufferOES(GL_ARRAY_BUFFER, GL_MAP_READ_BIT);
    EXPECT_EQ(nullptr, badMapPtr);
    EXPECT_GL_ERROR(GL_INVALID_ENUM);

    // Map and write.
    const Span<uint8_t> mapped = MapBufferOES<uint8_t>(GL_ARRAY_BUFFER, GL_WRITE_ONLY_OES);
    ASSERT_FALSE(mapped.empty());
    ASSERT_GL_NO_ERROR();
    mapped.copy_from(data);
    glUnmapBufferOES(GL_ARRAY_BUFFER);

    // Validate data with EXT_map_buffer_range
    const Span<const uint8_t> readMapped =
        MapBufferRangeEXT<const uint8_t>(GL_ARRAY_BUFFER, 0, data.size(), GL_MAP_READ_BIT_EXT);
    ASSERT_FALSE(readMapped.empty());
    ASSERT_GL_NO_ERROR();
    EXPECT_EQ(Span(data), readMapped);
    glUnmapBufferOES(GL_ARRAY_BUFFER);
}

// Test to verify mapping a dynamic buffer with GL_MAP_UNSYNCHRONIZED_BIT to modify a portion
// won't affect draw calls using other portions.
TEST_P(BufferDataTest, MapDynamicBufferUnsynchronizedEXTTest)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_map_buffer_range"));

    const char simpleVertex[]   = R"(attribute vec2 position;
attribute vec4 color;
varying vec4 vColor;
void main()
{
    gl_Position = vec4(position, 0, 1);
    vColor = color;
}
)";
    const char simpleFragment[] = R"(precision mediump float;
varying vec4 vColor;
void main()
{
    gl_FragColor = vColor;
}
)";

    constexpr int kNumVertices = 6;

    std::vector<GLubyte> color(8 * kNumVertices);
    for (int i = 0; i < kNumVertices; ++i)
    {
        color[4 * i]     = 255;
        color[4 * i + 3] = 255;
    }
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, color.size(), color.data(), GL_DYNAMIC_DRAW);

    ANGLE_GL_PROGRAM(program, simpleVertex, simpleFragment);
    glUseProgram(program);

    GLint colorLoc = glGetAttribLocation(program, "color");
    ASSERT_NE(-1, colorLoc);

    glVertexAttribPointer(colorLoc, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);
    glEnableVertexAttribArray(colorLoc);

    glViewport(0, 0, 2, 2);
    drawQuad(program, "position", 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();

    // Map with GL_MAP_UNSYNCHRONIZED_BIT and overwrite buffers data at offset 24
    const Span<GLColor> colors =
        MapBufferRangeEXT<GLColor>(GL_ARRAY_BUFFER, 4 * kNumVertices, 4 * kNumVertices,
                                   GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    EXPECT_GL_NO_ERROR();
    ASSERT_FALSE(colors.empty());
    std::ranges::fill(colors, GLColor::green);
    glUnmapBufferOES(GL_ARRAY_BUFFER);
    EXPECT_GL_NO_ERROR();

    // Re-draw using offset = 0 but to different viewport
    glViewport(0, 2, 2, 2);
    drawQuad(program, "position", 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();

    // Change vertex attribute to use buffer starting from offset 24
    glVertexAttribPointer(colorLoc, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0,
                          reinterpret_cast<void *>(4 * kNumVertices));

    glViewport(2, 2, 2, 2);
    drawQuad(program, "position", 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_COLOR_EQ(1, 1, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(1, 3, GLColor::red);

    // The result below is undefined. The glBufferData at the top puts
    // [red, red, red, ..., zero, zero, zero, ...]
    // in the buffer and the glMap,glUnmap tries to overwrite the zeros with green
    // but because UNSYNCHRONIZED was passed in there's no guarantee those
    // zeros have been written yet. If they haven't they'll overwrite the
    // greens.
    // EXPECT_PIXEL_COLOR_EQ(3, 3, GLColor::green);
}

// Verify that we can map and write the buffer between draws and the second draw sees the new buffer
// data, using drawQuad().
TEST_P(BufferDataTest, MapWriteArrayBufferDataDrawQuad)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_map_buffer_range"));

    std::vector<GLfloat> data(6, 0.0f);

    glUseProgram(mProgram);
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLfloat) * data.size(), nullptr, GL_STATIC_DRAW);
    glVertexAttribPointer(mAttribLocation, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(mAttribLocation);

    // Don't read back to verify black, so we don't break the render pass.
    drawQuad(mProgram, "position", 0.5f);
    EXPECT_GL_NO_ERROR();

    // Map and write.
    const Span<GLfloat> mapped = MapBufferOES<GLfloat>(GL_ARRAY_BUFFER, GL_WRITE_ONLY_OES);
    ASSERT_FALSE(mapped.empty());
    ASSERT_GL_NO_ERROR();
    std::ranges::fill(mapped, 1.0f);
    glUnmapBufferOES(GL_ARRAY_BUFFER);

    drawQuad(mProgram, "position", 0.5f);
    EXPECT_PIXEL_COLOR_EQ(8, 8, GLColor::red);
    EXPECT_GL_NO_ERROR();
}

// Verify that we can map and write the buffer between draws and the second draw sees the new buffer
// data, calling glDrawArrays() directly.
TEST_P(BufferDataTest, MapWriteArrayBufferDataDrawArrays)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_map_buffer_range"));

    std::vector<GLfloat> data(6, 0.0f);

    glUseProgram(mProgram);

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);

    // Set up position attribute, don't use drawQuad.
    auto quadVertices = GetQuadVertices();

    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLfloat) * quadVertices.size() * 3, quadVertices.data(),
                 GL_DYNAMIC_DRAW);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);
    EXPECT_GL_NO_ERROR();

    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLfloat) * data.size(), nullptr, GL_STATIC_DRAW);
    glVertexAttribPointer(mAttribLocation, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(mAttribLocation);
    EXPECT_GL_NO_ERROR();

    // Don't read back to verify black, so we don't break the render pass.
    glDrawArrays(GL_TRIANGLES, 0, 6);
    EXPECT_GL_NO_ERROR();

    // Map and write.
    const Span<GLfloat> mapped = MapBufferOES<GLfloat>(GL_ARRAY_BUFFER, GL_WRITE_ONLY_OES);
    ASSERT_FALSE(mapped.empty());
    ASSERT_GL_NO_ERROR();
    std::ranges::fill(mapped, 1.0f);
    glUnmapBufferOES(GL_ARRAY_BUFFER);

    glDrawArrays(GL_TRIANGLES, 0, 6);
    EXPECT_PIXEL_COLOR_EQ(8, 8, GLColor::red);
    EXPECT_GL_NO_ERROR();
}

// Verify that buffer sub data uploads are properly validated within the buffer size range on 32-bit
// systems.
TEST_P(BufferDataTest, BufferSizeValidation32Bit)
{
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, 100, nullptr, GL_STATIC_DRAW);

    GLubyte data = 0;
    glBufferSubData(GL_ARRAY_BUFFER, std::numeric_limits<uint32_t>::max(), 1, &data);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);
}

// Test that glBufferData generates GL_OUT_OF_MEMORY when it can't create a data store of the
// requested size, and that the buffer can get a data store of a smaller size and be drawn with
// afterwards.
TEST_P(BufferDataTest, DataStoreTooLargeIsOutOfMemory)
{
    ANGLE_SKIP_TEST_IF(sizeof(GLsizeiptr) < 8);
    constexpr GLsizeiptr kTooLargeSize = GLsizeiptr{1} << 40;

    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, kTooLargeSize, nullptr, GL_STATIC_DRAW);
    EXPECT_GL_ERROR(GL_OUT_OF_MEMORY);

    const std::array<GLfloat, 6> data = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    glBufferData(GL_ARRAY_BUFFER, sizeof(data), data.data(), GL_STATIC_DRAW);
    ASSERT_GL_NO_ERROR();
    GLint bufferSize = 0;
    glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &bufferSize);
    EXPECT_EQ(static_cast<GLint>(sizeof(data)), bufferSize);

    glVertexAttribPointer(mAttribLocation, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(mAttribLocation);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    drawQuad(mProgram, "position", 0.5f);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 2, getWindowHeight() / 2, GLColor::red);
}

// Some drivers generate errors when array buffer bindings are left mapped during draw calls.
// crbug.com/1345777
TEST_P(BufferDataTestES3, GLDriverErrorWhenMappingArrayBuffersDuringDraw)
{
    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::Red());
    ASSERT_NE(program, 0u);

    glUseProgram(program);

    auto quadVertices = GetQuadVertices();

    GLBuffer vb;
    glBindBuffer(GL_ARRAY_BUFFER, vb);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices[0]) * quadVertices.size(),
                 quadVertices.data(), GL_STATIC_DRAW);

    GLint positionLocation = glGetAttribLocation(program, essl3_shaders::PositionAttrib());
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    glDrawArrays(GL_TRIANGLES, 0, 6);
    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    GLBuffer pb;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pb);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, 1024, nullptr, GL_STREAM_DRAW);
    glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, 1024, GL_MAP_WRITE_BIT);
    EXPECT_GL_NO_ERROR();

    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
}

// Tests a null crash bug caused by copying from null back-end buffer pointer
// when calling bufferData again after drawing without calling bufferData in D3D11.
TEST_P(BufferDataTestES3, DrawWithNotCallingBufferData)
{
    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    glUseProgram(drawRed);

    GLint mem = 0;
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindBuffer(GL_COPY_WRITE_BUFFER, buffer);
    glBufferData(GL_COPY_WRITE_BUFFER, 1, &mem, GL_STREAM_DRAW);
    ASSERT_GL_NO_ERROR();
}

// Test the instanced draws, the draws of index ranges and the integer attributes with vertex
// buffers that have no data store, or a data store of size 0, both of which have the size 0 (the
// OpenGL ES 3.0 specification, section 2.10.1). The attributes read past the end of the buffers,
// whose values are undefined, and the draws don't crash.
TEST_P(BufferDataTestES3, DrawWithVertexBuffersWithoutDataStore)
{
    constexpr char kVS[] = R"(#version 300 es
in vec4 position;
in uvec4 integer;
void main()
{
    gl_Position = position + vec4(integer);
})";
    ANGLE_GL_PROGRAM(program, kVS, essl3_shaders::fs::Red());
    glUseProgram(program);
    const GLint position = glGetAttribLocation(program, "position");
    const GLint integer  = glGetAttribLocation(program, "integer");
    ASSERT_NE(-1, position);
    ASSERT_NE(-1, integer);

    constexpr std::array<GLushort, 3> kIndices = {0, 1, 2};
    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kIndices), kIndices.data(), GL_STATIC_DRAW);

    for (bool zeroSizeDataStore : {false, true})
    {
        SCOPED_TRACE(zeroSizeDataStore);
        GLBuffer buffer;
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        if (zeroSizeDataStore)
        {
            glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_STATIC_DRAW);
        }
        glVertexAttribPointer(position, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
        glVertexAttribIPointer(integer, 4, GL_UNSIGNED_INT, 0, nullptr);
        glEnableVertexAttribArray(position);
        glEnableVertexAttribArray(integer);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 3, 2);
        glDrawElementsInstanced(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, nullptr, 2);
        glDrawRangeElements(GL_TRIANGLES, 0, 2, 3, GL_UNSIGNED_SHORT, nullptr);
        ASSERT_GL_NO_ERROR();
        glDisableVertexAttribArray(position);
        glDisableVertexAttribArray(integer);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }

    // A draw after them draws.
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
    ASSERT_GL_NO_ERROR();
}

// Test the instanced draws with a per-instance attribute (section 2.9) of a vertex buffer that has
// no data store, or a data store of size 0, both of which have the size 0 (the OpenGL ES 3.0
// specification, section 2.10.1). The attribute reads past the end of the buffer, whose values are
// undefined, and the draws don't crash.
TEST_P(BufferDataTestES3, DrawWithPerInstanceVertexBufferWithoutDataStore)
{
    constexpr char kVS[] = R"(#version 300 es
in vec4 position;
in vec4 perInstance;
void main()
{
    gl_Position = position + perInstance;
})";
    ANGLE_GL_PROGRAM(program, kVS, essl3_shaders::fs::Red());
    glUseProgram(program);
    const GLint position    = glGetAttribLocation(program, "position");
    const GLint perInstance = glGetAttribLocation(program, "perInstance");
    ASSERT_NE(-1, position);
    ASSERT_NE(-1, perInstance);

    constexpr std::array<GLushort, 3> kIndices = {0, 1, 2};
    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kIndices), kIndices.data(), GL_STATIC_DRAW);

    for (bool zeroSizeDataStore : {false, true})
    {
        SCOPED_TRACE(zeroSizeDataStore);
        GLBuffer buffer;
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        if (zeroSizeDataStore)
        {
            glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_STATIC_DRAW);
        }
        glVertexAttribPointer(position, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
        glVertexAttribPointer(perInstance, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
        glVertexAttribDivisor(perInstance, 1);
        glEnableVertexAttribArray(position);
        glEnableVertexAttribArray(perInstance);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 3, 2);
        glDrawElementsInstanced(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, nullptr, 2);
        ASSERT_GL_NO_ERROR();
        glDisableVertexAttribArray(position);
        glDisableVertexAttribArray(perInstance);
        glVertexAttribDivisor(perInstance, 0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }

    // A draw after them draws.
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
    ASSERT_GL_NO_ERROR();
}

// Test the draws with uniform buffers that have no data store, or a data store of size 0, both of
// which have the size 0 (the OpenGL ES 3.0 specification, section 2.10.1), and are smaller than the
// block. The results of the shaders are undefined (section 2.12.6.5), and the draws don't crash.
TEST_P(BufferDataTestES3, DrawWithUniformBufferWithoutDataStore)
{
    constexpr char kFS[] = R"(#version 300 es
precision highp float;
uniform Block { vec4 color; } block;
out vec4 color;
void main()
{
    color = block.color;
})";
    ANGLE_GL_PROGRAM(blockProgram, essl3_shaders::vs::Simple(), kFS);
    const GLuint blockIndex = glGetUniformBlockIndex(blockProgram, "Block");
    ASSERT_NE(GL_INVALID_INDEX, blockIndex);
    glUniformBlockBinding(blockProgram, blockIndex, 0);

    for (bool zeroSizeDataStore : {false, true})
    {
        SCOPED_TRACE(zeroSizeDataStore);
        // The whole buffer, and a range of it that is past its end.
        for (bool bindRange : {false, true})
        {
            SCOPED_TRACE(bindRange);
            GLBuffer uniformBuffer;
            glBindBuffer(GL_UNIFORM_BUFFER, uniformBuffer);
            if (zeroSizeDataStore)
            {
                glBufferData(GL_UNIFORM_BUFFER, 0, nullptr, GL_STATIC_DRAW);
            }
            if (bindRange)
            {
                glBindBufferRange(GL_UNIFORM_BUFFER, 0, uniformBuffer, 0, 16);
            }
            else
            {
                glBindBufferBase(GL_UNIFORM_BUFFER, 0, uniformBuffer);
            }
            drawQuad(blockProgram, essl3_shaders::PositionAttrib(), 0.5f);
            ASSERT_GL_NO_ERROR();
        }
    }

    // A draw after them draws.
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, 0);
    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
    ASSERT_GL_NO_ERROR();
}

// Test the copies, uploads and readbacks of no data with buffers that have no data store, or a
// data store of size 0, both of which have the size 0 (the OpenGL ES 3.0 specification, section
// 2.10.1), that those of data fail, and the data stores that the buffers get later.
TEST_P(BufferDataTestES3, CopiesWithBuffersWithoutDataStore)
{
    for (bool zeroSizeDataStore : {false, true})
    {
        SCOPED_TRACE(zeroSizeDataStore);
        GLBuffer source;
        GLBuffer destination;
        glBindBuffer(GL_COPY_READ_BUFFER, source);
        glBindBuffer(GL_COPY_WRITE_BUFFER, destination);
        if (zeroSizeDataStore)
        {
            glBufferData(GL_COPY_READ_BUFFER, 0, nullptr, GL_STATIC_DRAW);
            glBufferData(GL_COPY_WRITE_BUFFER, 0, nullptr, GL_STATIC_DRAW);
        }
        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 0);
        glBufferSubData(GL_COPY_WRITE_BUFFER, 0, 0, nullptr);
        ASSERT_GL_NO_ERROR();
        // Section 2.10.5: the copies of ranges past the end of a buffer fail.
        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 4);
        EXPECT_GL_ERROR(GL_INVALID_VALUE);

        // The copies of no data to and from a buffer that has data.
        constexpr std::array<GLubyte, 8> kBytes = {1, 2, 3, 4, 5, 6, 7, 8};
        GLBuffer data;
        glBindBuffer(GL_ARRAY_BUFFER, data);
        glBufferData(GL_ARRAY_BUFFER, kBytes.size(), kBytes.data(), GL_STATIC_DRAW);
        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_ARRAY_BUFFER, 0, 0, 0);
        glCopyBufferSubData(GL_ARRAY_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 0);
        ASSERT_GL_NO_ERROR();

        // Sections 3.8.3 and 4.3.2: the uploads and readbacks of pixels with the buffers as the
        // pixel unpack and pack buffers fail, except those of no pixels.
        GLTexture texture;
        glBindTexture(GL_TEXTURE_2D, texture);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, source);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        EXPECT_GL_ERROR(GL_INVALID_OPERATION);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        ASSERT_GL_NO_ERROR();
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, source);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        EXPECT_GL_ERROR(GL_INVALID_OPERATION);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        ASSERT_GL_NO_ERROR();
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, destination);
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        EXPECT_GL_ERROR(GL_INVALID_OPERATION);
        glReadPixels(0, 0, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        ASSERT_GL_NO_ERROR();
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);

        // The data stores that the buffers get later, the first without data.
        glBufferData(GL_COPY_WRITE_BUFFER, kBytes.size(), nullptr, GL_STATIC_READ);
        glBufferSubData(GL_COPY_WRITE_BUFFER, 4, 4, kBytes.data());
        glCopyBufferSubData(GL_ARRAY_BUFFER, GL_COPY_WRITE_BUFFER, 4, 0, 4);
        const GLubyte *mapped = static_cast<const GLubyte *>(
            glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, kBytes.size(), GL_MAP_READ_BIT));
        ASSERT_NE(nullptr, mapped);
        constexpr std::array<GLubyte, 8> kExpected = {5, 6, 7, 8, 1, 2, 3, 4};
        EXPECT_EQ(0, memcmp(mapped, kExpected.data(), kExpected.size()));
        glUnmapBuffer(GL_COPY_WRITE_BUFFER);
        ASSERT_GL_NO_ERROR();
    }
}

// Tests a bug where copying buffer data immediately after creation hit a nullptr in D3D11.
TEST_P(BufferDataTestES3, NoBufferInitDataCopyBug)
{
    constexpr GLsizei size = 64;

    GLBuffer sourceBuffer;
    glBindBuffer(GL_COPY_READ_BUFFER, sourceBuffer);
    glBufferData(GL_COPY_READ_BUFFER, size, nullptr, GL_STATIC_DRAW);

    GLBuffer destBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, destBuffer);
    glBufferData(GL_ARRAY_BUFFER, size, nullptr, GL_STATIC_DRAW);

    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_ARRAY_BUFFER, 0, 0, size);
    ASSERT_GL_NO_ERROR();
}

// This a shortened version of dEQP functional.buffer.copy.basic.array_copy_read. It provoked
// a bug in copyBufferSubData. The bug appeared to be that conversion buffers were not marked
// as dirty and therefore after copyBufferSubData the next draw call using the buffer that
// just had data copied to it was not re-converted. It's not clear to me how this ever worked
// or why changes to bufferSubData from
// https://chromium-review.googlesource.com/c/angle/angle/+/3842641 made this issue appear and
// why it wasn't already broken.
TEST_P(BufferDataTestES3, CopyBufferSubDataDraw)
{
    const char simpleVertex[]   = R"(attribute vec2 position;
attribute vec4 color;
varying vec4 vColor;
void main()
{
    gl_Position = vec4(position, 0, 1);
    vColor = color;
}
)";
    const char simpleFragment[] = R"(precision mediump float;
varying vec4 vColor;
void main()
{
    gl_FragColor = vColor;
}
)";

    ANGLE_GL_PROGRAM(program, simpleVertex, simpleFragment);
    glUseProgram(program);

    GLint colorLoc = glGetAttribLocation(program, "color");
    ASSERT_NE(-1, colorLoc);
    GLint posLoc = glGetAttribLocation(program, "position");
    ASSERT_NE(-1, posLoc);

    glClearColor(0, 0, 0, 0);

    GLBuffer srcBuffer;  // green
    GLBuffer dstBuffer;  // red

    constexpr size_t numElements = 399;
    std::vector<GLColorRGB> reds(numElements, GLColorRGB::red);
    std::vector<GLColorRGB> greens(numElements, GLColorRGB::green);
    constexpr size_t sizeOfElem  = sizeof(decltype(greens)::value_type);
    constexpr size_t sizeInBytes = numElements * sizeOfElem;

    glBindBuffer(GL_ARRAY_BUFFER, srcBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeInBytes, greens.data(), GL_STREAM_DRAW);

    glBindBuffer(GL_COPY_READ_BUFFER, dstBuffer);
    glBufferData(GL_COPY_READ_BUFFER, sizeInBytes, reds.data(), GL_STREAM_DRAW);
    ASSERT_GL_NO_ERROR();

    constexpr size_t numQuads = numElements / 4;

    // Generate quads that fill clip space to use all the vertex colors
    std::vector<float> positions(numQuads * 4 * 2);
    for (size_t quad = 0; quad < numQuads; ++quad)
    {
        size_t offset = quad * 4 * 2;
        float x0      = float(quad + 0) / numQuads * 2.0f - 1.0f;
        float x1      = float(quad + 1) / numQuads * 2.0f - 1.0f;

        /*
           2--3
           |  |
           0--1
        */
        positions[offset + 0] = x0;
        positions[offset + 1] = -1;
        positions[offset + 2] = x1;
        positions[offset + 3] = -1;
        positions[offset + 4] = x0;
        positions[offset + 5] = 1;
        positions[offset + 6] = x1;
        positions[offset + 7] = 1;
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(posLoc);
    glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0, positions.data());
    ASSERT_GL_NO_ERROR();

    glBindBuffer(GL_ARRAY_BUFFER, srcBuffer);
    glEnableVertexAttribArray(colorLoc);
    glVertexAttribPointer(colorLoc, 3, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);
    ASSERT_GL_NO_ERROR();

    glClear(GL_COLOR_BUFFER_BIT);

    std::vector<GLushort> indices(numQuads * 6);
    for (size_t quad = 0; quad < numQuads; ++quad)
    {
        size_t ndx          = quad * 4;
        size_t offset       = quad * 6;
        indices[offset + 0] = ndx;
        indices[offset + 1] = ndx + 1;
        indices[offset + 2] = ndx + 2;
        indices[offset + 3] = ndx + 2;
        indices[offset + 4] = ndx + 1;
        indices[offset + 5] = ndx + 3;
    }
    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(decltype(indices)::value_type),
                 indices.data(), GL_STATIC_DRAW);

    // Draw with srcBuffer (green)
    glDrawElements(GL_TRIANGLES, numQuads * 6, GL_UNSIGNED_SHORT, 0);
    EXPECT_PIXEL_RECT_EQ(0, 0, 16, 16, GLColor::green);
    ASSERT_GL_NO_ERROR();

    // Draw with dstBuffer (red)
    glBindBuffer(GL_ARRAY_BUFFER, dstBuffer);
    glEnableVertexAttribArray(colorLoc);
    glVertexAttribPointer(colorLoc, 3, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);
    glDrawElements(GL_TRIANGLES, numQuads * 6, GL_UNSIGNED_SHORT, 0);
    EXPECT_PIXEL_RECT_EQ(0, 0, 16, 16, GLColor::red);
    ASSERT_GL_NO_ERROR();

    // Copy src to dst. Yes, we're using GL_COPY_READ_BUFFER as dest because that's what the dEQP
    // test was testing.
    glBindBuffer(GL_ARRAY_BUFFER, srcBuffer);
    glBindBuffer(GL_COPY_READ_BUFFER, dstBuffer);
    glCopyBufferSubData(GL_ARRAY_BUFFER, GL_COPY_READ_BUFFER, 0, 0, sizeInBytes);
    ASSERT_GL_NO_ERROR();

    // Draw with srcBuffer. It should still be green.
    glBindBuffer(GL_ARRAY_BUFFER, srcBuffer);
    glEnableVertexAttribArray(colorLoc);
    glVertexAttribPointer(colorLoc, 3, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);
    glDrawElements(GL_TRIANGLES, numQuads * 6, GL_UNSIGNED_SHORT, 0);
    EXPECT_PIXEL_RECT_EQ(0, 0, 16, 16, GLColor::green);
    ASSERT_GL_NO_ERROR();

    // Draw with dstBuffer. It should now be green too.
    glBindBuffer(GL_ARRAY_BUFFER, dstBuffer);
    glEnableVertexAttribArray(colorLoc);
    glVertexAttribPointer(colorLoc, 3, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);
    glDrawElements(GL_TRIANGLES, numQuads * 6, GL_UNSIGNED_SHORT, 0);
    EXPECT_PIXEL_RECT_EQ(0, 0, 16, 16, GLColor::green);

    ASSERT_GL_NO_ERROR();
}

// Ensures that calling glBufferData on a mapped buffer results in an unmapped buffer
TEST_P(BufferDataTestES3, BufferDataUnmap)
{
    // Per the OpenGL ES 3.0 spec, buffers are implicity unmapped when a call to
    // BufferData happens on a mapped buffer:
    //
    //    If any portion of the buffer object is mapped in the current context or
    //    any context current to another thread, it is as though UnmapBuffer
    //    (see section 2.10.3) is executed in each such context prior to deleting
    //    the existing data store.
    //

    std::vector<uint8_t> data1(16);
    std::vector<uint8_t> data2(16);

    GLBuffer dataBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, dataBuffer);
    glBufferData(GL_ARRAY_BUFFER, data1.size(), data1.data(), GL_STATIC_DRAW);

    // Map the buffer once
    glMapBufferRange(GL_ARRAY_BUFFER, 0, data1.size(),
                     GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT | GL_MAP_FLUSH_EXPLICIT_BIT |
                         GL_MAP_UNSYNCHRONIZED_BIT);

    // Then repopulate the buffer. This should cause the buffer to become unmapped.
    glBufferData(GL_ARRAY_BUFFER, data2.size(), data2.data(), GL_STATIC_DRAW);
    ASSERT_GL_NO_ERROR();

    // Try to unmap the buffer, this should fail
    bool result = glUnmapBuffer(GL_ARRAY_BUFFER);
    ASSERT_EQ(result, false);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // Try to map the buffer again, which should succeed
    glMapBufferRange(GL_ARRAY_BUFFER, 0, data2.size(),
                     GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT | GL_MAP_FLUSH_EXPLICIT_BIT |
                         GL_MAP_UNSYNCHRONIZED_BIT);
    ASSERT_GL_NO_ERROR();
}

// Ensures that mapping buffer with GL_MAP_INVALIDATE_BUFFER_BIT followed by glBufferSubData calls
// works.  Regression test for the Vulkan backend where that flag caused use after free.
TEST_P(BufferSubDataTest, MapInvalidateThenBufferSubData)
{
    // http://anglebug.com/42264515
    ANGLE_SKIP_TEST_IF(IsWindows() && IsOpenGL() && IsIntel());

    // http://anglebug.com/42264516
    ANGLE_SKIP_TEST_IF(IsNexus5X() && IsOpenGLES());

    const std::array<GLColor, 4> kInitialData = {GLColor::red, GLColor::red, GLColor::red,
                                                 GLColor::red};
    const std::array<GLColor, 4> kUpdateData1 = {GLColor::white, GLColor::white, GLColor::white,
                                                 GLColor::white};
    const std::array<GLColor, 4> kUpdateData2 = {GLColor::blue, GLColor::blue, GLColor::blue,
                                                 GLColor::blue};

    GLBuffer buffer;
    glBindBuffer(GL_UNIFORM_BUFFER, buffer);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(kInitialData), kInitialData.data(), GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, buffer);
    EXPECT_GL_NO_ERROR();

    // Draw
    constexpr char kVerifyUBO[] = R"(#version 300 es
precision mediump float;
uniform block {
    uvec4 data;
} ubo;
uniform highp uint expect;
uniform vec4 successOutput;
out vec4 colorOut;
void main()
{
    if (all(equal(ubo.data, uvec4(expect))))
        colorOut = successOutput;
    else
        colorOut = vec4(1.0, 0, 0, 1.0);
})";

    ANGLE_GL_PROGRAM(verifyUbo, essl3_shaders::vs::Simple(), kVerifyUBO);
    glUseProgram(verifyUbo);

    GLint expectLoc = glGetUniformLocation(verifyUbo, "expect");
    EXPECT_NE(-1, expectLoc);
    GLint successLoc = glGetUniformLocation(verifyUbo, "successOutput");
    EXPECT_NE(-1, successLoc);

    glUniform1ui(expectLoc, kInitialData[0].asUint());
    glUniform4f(successLoc, 0, 1, 0, 1);

    drawQuad(verifyUbo, essl3_shaders::PositionAttrib(), 0.5);
    EXPECT_GL_NO_ERROR();

    // Dont't verify the buffer.  This is testing GL_MAP_INVALIDATE_BUFFER_BIT while the buffer is
    // in use by the GPU.

    // Map the buffer and update it.
    const Span<GLColor> mappedBuffer =
        MapBufferRange<GLColor>(GL_UNIFORM_BUFFER, 0, sizeof(kInitialData),
                                GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    ASSERT_FALSE(mappedBuffer.empty());

    mappedBuffer.copy_from(Span(kUpdateData1));

    glUnmapBuffer(GL_UNIFORM_BUFFER);
    EXPECT_GL_NO_ERROR();

    // Verify that the buffer has the updated value.
    glUniform1ui(expectLoc, kUpdateData1[0].asUint());
    glUniform4f(successLoc, 0, 0, 1, 1);

    drawQuad(verifyUbo, essl3_shaders::PositionAttrib(), 0.5);
    EXPECT_GL_NO_ERROR();

    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::blue);

    // Update the buffer with glBufferSubData or glCopyBufferSubData
    updateBuffer(GL_UNIFORM_BUFFER, 0, sizeof(kUpdateData2), kUpdateData2.data());
    EXPECT_GL_NO_ERROR();

    // Verify that the buffer has the updated value.
    glUniform1ui(expectLoc, kUpdateData2[0].asUint());
    glUniform4f(successLoc, 0, 1, 1, 1);

    drawQuad(verifyUbo, essl3_shaders::PositionAttrib(), 0.5);
    EXPECT_GL_NO_ERROR();

    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::cyan);
}

// Tests unaligned vertex attribute pointer, which should get to convertVertexBufferCPU in vulkan
// backend.
TEST_P(BufferDataTest, UnalignedVertexAttribPointer)
{
    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    glUseProgram(program);

    GLint positionLocation = glGetAttribLocation(program, essl1_shaders::PositionAttrib());
    ASSERT_NE(positionLocation, -1);
    glEnableVertexAttribArray(positionLocation);

    GLint colorUniformLocation =
        glGetUniformLocation(program, angle::essl1_shaders::ColorUniform());
    ASSERT_NE(colorUniformLocation, -1);

    // Allocate 8MB buffer to force non sub-allocation path
    constexpr GLsizeiptr kBufferSize = 8 * 1024 * 1024;
    std::vector<uint8_t> initialData(kBufferSize, 0);

    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, kBufferSize, initialData.data(), GL_DYNAMIC_DRAW);

    // Trigger CPU downgrade conversion with unaligned stride/offset
    const GLsizei stride      = 13;
    const GLintptr offset     = 1;
    const GLint components    = 3;
    const GLsizei typeSize    = sizeof(GLfloat);
    const GLsizei elementSize = components * typeSize;  // 12

    // Calculate vertexCount equivalent to Math.floor in JS
    GLsizei vertexCount     = (kBufferSize - offset - elementSize) / stride + 1;
    GLsizei quadVertexCount = (vertexCount / 6) * 6;
    GLsizei firstVertex     = vertexCount - quadVertexCount;

    glVertexAttribPointer(positionLocation, components, GL_FLOAT, GL_FALSE, stride,
                          reinterpret_cast<const void *>(offset));

    // First draw: establishes the conversion buffer
    glDrawArrays(GL_TRIANGLES, firstVertex, quadVertexCount);
    // CRITICAL: glFinish() forces GPU pipeline flush, preventing buffer reallocation
    glFinish();

    // SubData near the end - must be >= 12 bytes to break ANGLE's dirty-range short-circuit
    const std::array<Vector3, 6> &quadVertices = GetQuadVertices();
    std::vector<uint8_t> updateData(stride * 6);
    for (int vertexIndex = 0; vertexIndex < 6; vertexIndex++)
    {
        Span<const uint8_t> vertex = as_byte_span(quadVertices[vertexIndex]);
        Span(updateData).subspan(stride * vertexIndex).copy_prefix_from(vertex);
    }
    GLintptr lastQuadVertexStartPtr = offset + (vertexCount - 6) * stride;
    glBufferSubData(GL_ARRAY_BUFFER, lastQuadVertexStartPtr, updateData.size(), updateData.data());

    // Draw green quad. This should trigger partial update but should not access out of bounds
    glClear(GL_COLOR_BUFFER_BIT);
    glUniform4fv(colorUniformLocation, 1, &kFloatGreen.R);
    glDrawArrays(GL_TRIANGLES, firstVertex, quadVertexCount);
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
}

// Verify that previous draws are not affected when a buffer is respecified with null data
// and updated by calling map.
TEST_P(BufferDataTestES3, BufferDataWithNullFollowedByMap)
{
    // Draw without using drawQuad.
    glUseProgram(mProgram);

    // Set up position attribute
    const auto &quadVertices = GetQuadVertices();
    GLint positionLocation   = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLfloat) * quadVertices.size() * 3, quadVertices.data(),
                 GL_DYNAMIC_DRAW);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);
    EXPECT_GL_NO_ERROR();

    // Set up "in_attrib" attribute
    const std::vector<GLfloat> kData(6, 1.0f);
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLfloat) * kData.size(), kData.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(mAttribLocation, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(mAttribLocation);
    EXPECT_GL_NO_ERROR();

    // This draw (draw_0) renders red to the entire window.
    glDrawArrays(GL_TRIANGLES, 0, 6);
    EXPECT_GL_NO_ERROR();

    // Respecify buffer bound to "in_attrib" attribute then map it and fill it with zeroes.
    const std::vector<GLfloat> kZeros(6, 0.0f);
    glBufferData(GL_ARRAY_BUFFER, Span(kZeros).size_bytes(), nullptr, GL_STATIC_DRAW);
    const Span<GLfloat> mapped =
        MapBufferRange<GLfloat>(GL_ARRAY_BUFFER, 0, Span(kZeros).size_bytes(),
                                GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    ASSERT_FALSE(mapped.empty());
    ASSERT_GL_NO_ERROR();
    mapped.copy_from(kZeros);
    glUnmapBuffer(GL_ARRAY_BUFFER);
    ASSERT_GL_NO_ERROR();

    // This draw (draw_1) renders black to the upper right triangle.
    glDrawArrays(GL_TRIANGLES, 3, 3);
    EXPECT_GL_NO_ERROR();

    // Respecification and data update of mBuffer should not have affected draw_0.
    // Expect bottom left to be red and top right to be black.
    EXPECT_PIXEL_COLOR_EQ(1, 1, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() - 1, getWindowHeight() - 1, GLColor::black);
    EXPECT_GL_NO_ERROR();
}

// Test glFenceSync call breaks renderPass followed by glCopyBufferSubData that read access the same
// buffer that renderPass reads. There was a bug that this triggers assertion angleproject.com/7903.
TEST_P(BufferDataTestES3, bufferReadFromRenderPassAndOutsideRenderPassWithFenceSyncInBetween)
{
    glUseProgram(mProgram);
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    std::vector<GLfloat> data(6, 1.0f);
    GLsizei bufferSize = sizeof(GLfloat) * data.size();
    glBufferData(GL_ARRAY_BUFFER, bufferSize, data.data(), GL_DYNAMIC_DRAW);
    glVertexAttribPointer(mAttribLocation, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(mAttribLocation);
    glScissor(0, 0, getWindowWidth() / 2, getWindowHeight());
    drawQuad(mProgram, "position", 0.5f);
    EXPECT_GL_NO_ERROR();

    GLsync sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    EXPECT_GL_NO_ERROR();

    GLBuffer dstBuffer;
    glBindBuffer(GL_COPY_WRITE_BUFFER, dstBuffer);
    glBufferData(GL_COPY_WRITE_BUFFER, bufferSize, nullptr, GL_STATIC_DRAW);
    glCopyBufferSubData(GL_ARRAY_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, bufferSize);

    glBindBuffer(GL_ARRAY_BUFFER, dstBuffer);
    glScissor(getWindowWidth() / 2, 0, getWindowWidth() / 2, getWindowHeight());
    drawQuad(mProgram, "position", 0.5f);
    EXPECT_GL_NO_ERROR();
    glClientWaitSync(sync, GL_SYNC_FLUSH_COMMANDS_BIT, GL_TIMEOUT_IGNORED);
    EXPECT_PIXEL_COLOR_EQ(1, 1, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() - 1, getWindowHeight() - 1, GLColor::red);
}

class BufferStorageTestES3 : public BufferDataTest
{};

// Tests that proper error value is returned when bad size is passed in
TEST_P(BufferStorageTestES3, BufferStorageInvalidSize)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    std::vector<GLfloat> data(6, 1.0f);

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferStorageEXT(GL_ARRAY_BUFFER, 0, data.data(), 0);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);
}

// Tests that buffer storage can be allocated with the GL_MAP_PERSISTENT_BIT_EXT and
// GL_MAP_COHERENT_BIT_EXT flags
TEST_P(BufferStorageTestES3, BufferStorageFlagsPersistentCoherentWrite)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    std::vector<GLfloat> data(6, 1.0f);

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferStorageEXT(GL_ARRAY_BUFFER, data.size(), data.data(),
                       GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);
    ASSERT_GL_NO_ERROR();
}

// Verify that glBufferStorage makes a buffer immutable
TEST_P(BufferStorageTestES3, StorageBufferBufferData)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    std::vector<GLfloat> data(6, 1.0f);

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferStorageEXT(GL_ARRAY_BUFFER, sizeof(GLfloat) * data.size(), data.data(), 0);
    ASSERT_GL_NO_ERROR();

    // Verify that calling glBufferStorageEXT again produces an error.
    glBufferStorageEXT(GL_ARRAY_BUFFER, sizeof(GLfloat) * data.size(), data.data(), 0);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // Verify that calling glBufferData after calling glBufferStorageEXT produces an error.
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLfloat) * data.size(), data.data(), GL_STATIC_DRAW);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

// Verify that glBufferStorageEXT can be called after glBufferData
TEST_P(BufferStorageTestES3, BufferDataStorageBuffer)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    std::vector<GLfloat> data(6, 1.0f);

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLfloat) * data.size(), data.data(), GL_STATIC_DRAW);
    ASSERT_GL_NO_ERROR();

    // Verify that calling glBufferStorageEXT produces no error
    glBufferStorageEXT(GL_ARRAY_BUFFER, sizeof(GLfloat) * data.size(), data.data(), 0);
    ASSERT_GL_NO_ERROR();
}

// Verify that consecutive BufferStorage calls don't clobber data
// This is a regression test for an AllocateNonZeroMemory bug, where the offset
// of the suballocation wasn't being used properly
TEST_P(BufferStorageTestES3, BufferStorageClobber)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    constexpr size_t largeSizes[] = {101, 103, 107, 109, 113, 127, 131, 137, 139};
    constexpr size_t smallSizes[] = {7, 11, 13, 17, 19, 23, 29, 31, 37, 41};
    constexpr size_t readBackSize = 16;

    for (size_t largeSize : largeSizes)
    {
        std::vector<GLubyte> data0(largeSize * 1024, 0x1E);

        // Check for a test author error, we can't read back more than the size of data0.
        ASSERT(readBackSize <= data0.size());

        // Do a large write first, ensure this is a device-local buffer only (no storage flags)
        GLBuffer buffer0;
        glBindBuffer(GL_ARRAY_BUFFER, buffer0);
        glBufferStorageEXT(GL_ARRAY_BUFFER, sizeof(GLubyte) * data0.size(), data0.data(), 0);
        ASSERT_GL_NO_ERROR();

        // Do a bunch of smaller writes next, creating/deleting buffers as
        // we go (we just want to try to fuzz it so we might write to the
        // same suballocation as the above)
        for (size_t smallSize : smallSizes)
        {
            std::vector<GLubyte> data1(smallSize, 0x4A);
            GLBuffer buffer1;
            glBindBuffer(GL_ARRAY_BUFFER, buffer1);
            glBufferStorageEXT(GL_ARRAY_BUFFER, sizeof(GLubyte) * data1.size(), data1.data(), 0);
            ASSERT_GL_NO_ERROR();

            // Force the buffer write (and other buffer creation setup work) to
            // flush
            glFinish();
        }

        // Create a staging area to read back the buffer
        GLBuffer mappable;
        glBindBuffer(GL_ARRAY_BUFFER, mappable);
        glBufferStorageEXT(GL_ARRAY_BUFFER, sizeof(GLubyte) * readBackSize, nullptr,
                           GL_MAP_READ_BIT);
        ASSERT_GL_NO_ERROR();

        glBindBuffer(GL_COPY_READ_BUFFER, buffer0);
        glBindBuffer(GL_COPY_WRITE_BUFFER, mappable);
        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0,
                            sizeof(GLubyte) * readBackSize);
        ASSERT_GL_NO_ERROR();
        glBindBuffer(GL_COPY_READ_BUFFER, 0);
        glBindBuffer(GL_COPY_WRITE_BUFFER, 0);

        const Span<const GLubyte> mapped = MapBufferRange<const GLubyte>(
            GL_ARRAY_BUFFER, 0, sizeof(GLubyte) * readBackSize, GL_MAP_READ_BIT);
        ASSERT_FALSE(mapped.empty());
        ASSERT_GL_NO_ERROR();
        for (size_t i = 0; i < readBackSize; i++)
        {
            EXPECT_EQ(mapped[i], data0[i])
                << "Expected " << static_cast<int>(data0[i]) << " at index " << i << ", got "
                << static_cast<int>(mapped[i]);
        }
    }
}

// Verify that we can perform subdata updates to a buffer marked with GL_DYNAMIC_STORAGE_BIT_EXT
// usage flag
TEST_P(BufferStorageTestES3, StorageBufferSubData)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    std::vector<GLfloat> data(6, 0.0f);

    glUseProgram(mProgram);
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferStorageEXT(GL_ARRAY_BUFFER, sizeof(GLfloat) * data.size(), nullptr,
                       GL_DYNAMIC_STORAGE_BIT_EXT);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(GLfloat) * data.size(), data.data());
    glVertexAttribPointer(mAttribLocation, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(mAttribLocation);

    drawQuad(mProgram, "position", 0.5f);
    EXPECT_PIXEL_COLOR_EQ(8, 8, GLColor::black);
    EXPECT_GL_NO_ERROR();

    std::vector<GLfloat> data2(6, 1.0f);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(GLfloat) * data2.size(), data2.data());

    drawQuad(mProgram, "position", 0.5f);
    EXPECT_PIXEL_COLOR_EQ(8, 8, GLColor::red);
    EXPECT_GL_NO_ERROR();
}

// Test interaction between GL_OES_mapbuffer and GL_EXT_buffer_storage extensions.
TEST_P(BufferStorageTestES3, StorageBufferMapBufferOES)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage") ||
                       !IsGLExtensionEnabled("GL_EXT_map_buffer_range"));

    std::vector<uint8_t> data(1024);
    FillVectorWithRandomUBytes(&data);

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferStorageEXT(GL_ARRAY_BUFFER, data.size(), nullptr, GL_MAP_READ_BIT | GL_MAP_WRITE_BIT);

    // Validate that other map flags don't work.
    void *badMapPtr = glMapBufferOES(GL_ARRAY_BUFFER, GL_MAP_READ_BIT);
    EXPECT_EQ(nullptr, badMapPtr);
    EXPECT_GL_ERROR(GL_INVALID_ENUM);

    // Map and write.
    const Span<uint8_t> mapped = MapBufferOES<uint8_t>(GL_ARRAY_BUFFER, GL_WRITE_ONLY_OES);
    ASSERT_FALSE(mapped.empty());
    ASSERT_GL_NO_ERROR();
    mapped.copy_from(data);
    glUnmapBufferOES(GL_ARRAY_BUFFER);

    // Validate data with EXT_map_buffer_range
    const Span<const uint8_t> readMapped =
        MapBufferRangeEXT<const uint8_t>(GL_ARRAY_BUFFER, 0, data.size(), GL_MAP_READ_BIT_EXT);
    ASSERT_FALSE(readMapped.empty());
    ASSERT_GL_NO_ERROR();
    EXPECT_EQ(Span(data), readMapped);
    glUnmapBufferOES(GL_ARRAY_BUFFER);
}

// Verify persistently mapped buffers can use glCopyBufferSubData
// Tests a pattern used by Fortnite's GLES backend
TEST_P(BufferStorageTestES3, StorageCopyBufferSubDataMapped)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    const std::array<GLColor, 4> kInitialData = {GLColor::red, GLColor::green, GLColor::blue,
                                                 GLColor::yellow};

    // Set up the read buffer
    GLBuffer readBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, readBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kInitialData), kInitialData.data(), GL_DYNAMIC_DRAW);

    // Set up the write buffer to be persistently mapped
    GLBuffer writeBuffer;
    glBindBuffer(GL_COPY_WRITE_BUFFER, writeBuffer);
    glBufferStorageEXT(GL_COPY_WRITE_BUFFER, sizeof(kInitialData), nullptr,
                       GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);
    const Span<const GLColor> readMapped = MapBufferRange<const GLColor>(
        GL_COPY_WRITE_BUFFER, 0, sizeof(kInitialData),
        GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);
    ASSERT_FALSE(readMapped.empty());
    ASSERT_GL_NO_ERROR();

    // Verify we can copy into the write buffer
    glBindBuffer(GL_COPY_READ_BUFFER, readBuffer);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, sizeof(kInitialData));
    ASSERT_GL_NO_ERROR();

    // Flush the buffer.
    glFinish();

    // Check the contents
    EXPECT_EQ(Span(kInitialData), readMapped);
    glUnmapBuffer(GL_COPY_WRITE_BUFFER);
    ASSERT_GL_NO_ERROR();
}

// Verify persistently mapped element array buffers can use glDrawElements
TEST_P(BufferStorageTestES3, DrawElementsElementArrayBufferMapped)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    GLfloat kVertexBuffer[] = {-1.0f, -1.0f, 1.0f,  // (x, y, R)
                               -1.0f, 1.0f,  1.0f, 1.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    // Set up array buffer
    GLBuffer readBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, readBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kVertexBuffer), kVertexBuffer, GL_DYNAMIC_DRAW);
    GLint vLoc = glGetAttribLocation(mProgram, "position");
    GLint cLoc = mAttribLocation;
    glVertexAttribPointer(vLoc, 2, GL_FLOAT, GL_FALSE, 3 * sizeof(GLfloat), nullptr);
    glEnableVertexAttribArray(vLoc);
    glVertexAttribPointer(cLoc, 1, GL_FLOAT, GL_FALSE, 3 * sizeof(GLfloat), (const GLvoid *)8);
    glEnableVertexAttribArray(cLoc);

    // Set up the element array buffer to be persistently mapped
    GLshort kElementArrayBuffer[] = {0, 0, 0, 0, 0, 0};

    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferStorageEXT(GL_ELEMENT_ARRAY_BUFFER, sizeof(kElementArrayBuffer), kElementArrayBuffer,
                       GL_DYNAMIC_STORAGE_BIT_EXT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT |
                           GL_MAP_COHERENT_BIT_EXT);

    glUseProgram(mProgram);

    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);

    glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_SHORT, 0);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::transparentBlack);

    const Span<GLshort> mapped = MapBufferRange<GLshort>(
        GL_ELEMENT_ARRAY_BUFFER, 0, sizeof(kElementArrayBuffer),
        GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);
    ASSERT_FALSE(mapped.empty());
    ASSERT_GL_NO_ERROR();

    mapped[0] = 0;
    mapped[1] = 1;
    mapped[2] = 2;
    mapped[3] = 2;
    mapped[4] = 1;
    mapped[5] = 3;
    glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_SHORT, 0);

    glUnmapBuffer(GL_ELEMENT_ARRAY_BUFFER);

    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
}

// Test that maps a coherent buffer storage and does not call glUnmapBuffer.
TEST_P(BufferStorageTestES3, NoUnmap)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    GLsizei size = sizeof(GLfloat) * 128;

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferStorageEXT(GL_ARRAY_BUFFER, size, nullptr,
                       GL_DYNAMIC_STORAGE_BIT_EXT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT |
                           GL_MAP_COHERENT_BIT_EXT);

    GLshort *mappedPtr = (GLshort *)glMapBufferRange(
        GL_ARRAY_BUFFER, 0, size,
        GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);
    ASSERT_NE(nullptr, mappedPtr);

    ASSERT_GL_NO_ERROR();
}

// Test that we are able to perform glTex*D calls while a pixel unpack buffer is bound
// and persistently mapped.
TEST_P(BufferStorageTestES3, TexImage2DPixelUnpackBufferMappedPersistently)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    std::vector<uint8_t> data(64);
    FillVectorWithRandomUBytes(&data);

    GLBuffer buffer;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
    glBufferStorageEXT(GL_PIXEL_UNPACK_BUFFER, data.size(), data.data(),
                       GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT);

    // Map the buffer.
    void *mapPtr = glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, data.size(),
                                    GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT);
    ASSERT_NE(nullptr, mapPtr);
    ASSERT_GL_NO_ERROR();

    // Create a 2D texture and fill it using the persistenly mapped unpack buffer
    GLTexture tex;
    glBindTexture(GL_TEXTURE_2D, tex);

    constexpr GLsizei kTextureWidth  = 4;
    constexpr GLsizei kTextureHeight = 4;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kTextureWidth, kTextureHeight, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, 0);
    ASSERT_GL_NO_ERROR();

    glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
    ASSERT_GL_NO_ERROR();
}

// Verify persistently mapped buffers can use glBufferSubData
TEST_P(BufferStorageTestES3, StorageBufferSubDataMapped)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    const std::array<GLColor, 4> kUpdateData1 = {GLColor::red, GLColor::green, GLColor::blue,
                                                 GLColor::yellow};

    // Set up the buffer to be persistently mapped and dynamic
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferStorageEXT(GL_ARRAY_BUFFER, sizeof(kUpdateData1), nullptr,
                       GL_MAP_READ_BIT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT |
                           GL_MAP_COHERENT_BIT_EXT | GL_DYNAMIC_STORAGE_BIT_EXT);
    const Span<const GLColor> readMapped = MapBufferRange<const GLColor>(
        GL_ARRAY_BUFFER, 0, sizeof(kUpdateData1),
        GL_MAP_READ_BIT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);
    ASSERT_FALSE(readMapped.empty());
    ASSERT_GL_NO_ERROR();

    // Verify we can push new data into the buffer
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(GLColor) * kUpdateData1.size(), kUpdateData1.data());
    ASSERT_GL_NO_ERROR();

    // Flush the buffer.
    glFinish();

    // Check the contents
    EXPECT_EQ(Span(kUpdateData1), readMapped);
    glUnmapBuffer(GL_ARRAY_BUFFER);
    ASSERT_GL_NO_ERROR();
}

// Verify that persistently mapped coherent buffers can be used as uniform buffers,
// and written to by using the pointer from glMapBufferRange.
TEST_P(BufferStorageTestES3, UniformBufferMapped)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    const char *mkFS = R"(#version 300 es
precision highp float;
uniform uni { vec4 color; };
out vec4 fragColor;
void main()
{
    fragColor = color;
})";

    ANGLE_GL_PROGRAM(program, essl3_shaders::vs::Simple(), mkFS);
    ASSERT_NE(program, 0u);

    GLint uniformBufferIndex = glGetUniformBlockIndex(program, "uni");
    ASSERT_NE(uniformBufferIndex, -1);

    GLBuffer uniformBuffer;

    ASSERT_GL_NO_ERROR();

    glViewport(0, 0, getWindowWidth(), getWindowHeight());
    glClear(GL_COLOR_BUFFER_BIT);

    glBindBuffer(GL_UNIFORM_BUFFER, uniformBuffer);

    glBufferStorageEXT(GL_UNIFORM_BUFFER, sizeof(float) * 4, nullptr,
                       GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);

    const Span<float> mapped =
        MapBufferRange<float>(GL_UNIFORM_BUFFER, 0, sizeof(float) * 4,
                              GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT |
                                  GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);

    ASSERT_FALSE(mapped.empty());

    glBindBufferBase(GL_UNIFORM_BUFFER, 0, uniformBuffer);

    glUniformBlockBinding(program, uniformBufferIndex, 0);

    mapped[0] = 0.5f;
    mapped[1] = 0.75f;
    mapped[2] = 0.25f;
    mapped[3] = 1.0f;

    drawQuad(program, essl3_shaders::PositionAttrib(), 0.5f);

    EXPECT_PIXEL_NEAR(0, 0, 128, 191, 64, 255, 1);

    glUnmapBuffer(GL_UNIFORM_BUFFER);

    glDeleteProgram(program);

    ASSERT_GL_NO_ERROR();
}

// Verify that persistently mapped coherent buffers can be used as vertex array buffers,
// and written to by using the pointer from glMapBufferRange.
TEST_P(BufferStorageTestES3, VertexBufferMapped)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    ANGLE_GL_PROGRAM(program, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    ASSERT_NE(program, 0u);

    glUseProgram(program);

    auto quadVertices = GetQuadVertices();

    size_t bufferSize = sizeof(GLfloat) * quadVertices.size() * 3;

    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);

    glBufferStorageEXT(GL_ARRAY_BUFFER, bufferSize, nullptr,
                       GL_DYNAMIC_STORAGE_BIT_EXT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT |
                           GL_MAP_COHERENT_BIT_EXT);

    GLint positionLocation = glGetAttribLocation(program, essl3_shaders::PositionAttrib());
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    const Span<Vector3> mapped = MapBufferRange<Vector3>(
        GL_ARRAY_BUFFER, 0, bufferSize,
        GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);
    ASSERT_FALSE(mapped.empty());

    mapped.copy_from(Span(quadVertices));

    glDrawArrays(GL_TRIANGLES, 0, quadVertices.size());
    EXPECT_PIXEL_COLOR_EQ(8, 8, GLColor::red);

    glUnmapBuffer(GL_ARRAY_BUFFER);
    glDeleteProgram(program);

    EXPECT_GL_NO_ERROR();
}

// Verify that glReadPixels works with a persistently mapped buffer.
TEST_P(BufferStorageTestES3, ReadPixelsPersistentBuffer)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    GLBuffer buffer;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
    glBufferStorageEXT(GL_PIXEL_PACK_BUFFER, 4, nullptr,
                       GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);
    ASSERT_GL_NO_ERROR();

    const Span<const GLColor> mapped = MapBufferRange<const GLColor>(
        GL_PIXEL_PACK_BUFFER, 0, 4,
        GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);
    ASSERT_FALSE(mapped.empty());
    ASSERT_GL_NO_ERROR();

    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    ASSERT_GL_NO_ERROR();

    glFinish();

    GLColor actual = mapped[0];

    glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    ASSERT_GL_NO_ERROR();

    EXPECT_EQ(GLColor::green, actual);
}

void TestPageSharingBuffers(std::function<void(void)> swapCallback,
                            size_t bufferSize,
                            const std::array<Vector3, 6> &quadVertices,
                            GLint positionLocation)
{
    size_t dataSize = sizeof(GLfloat) * quadVertices.size() * 3;

    if (bufferSize == 0)
    {
        bufferSize = dataSize;
    }

    constexpr size_t bufferCount = 10;

    std::vector<GLBuffer> buffers(bufferCount);
    std::vector<Span<GLfloat>> mappings(bufferCount);

    // Init and map
    for (uint32_t i = 0; i < bufferCount; i++)
    {
        glBindBuffer(GL_ARRAY_BUFFER, buffers[i]);

        glBufferStorageEXT(GL_ARRAY_BUFFER, bufferSize, nullptr,
                           GL_DYNAMIC_STORAGE_BIT_EXT | GL_MAP_WRITE_BIT |
                               GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);

        glEnableVertexAttribArray(positionLocation);

        mappings[i] = MapBufferRange<GLfloat>(
            GL_ARRAY_BUFFER, 0, bufferSize,
            GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);
        ASSERT_FALSE(mappings[i].empty());
    }

    // Write, draw and unmap
    for (uint32_t i = 0; i < bufferCount; i++)
    {
        as_writable_bytes(mappings[i]).copy_prefix_from(as_byte_span(quadVertices));

        // Write something to last float
        if (bufferSize > dataSize + sizeof(GLfloat))
        {
            mappings[i].back() = 1.0f;
        }

        glBindBuffer(GL_ARRAY_BUFFER, buffers[i]);
        glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
        glDrawArrays(GL_TRIANGLES, 0, quadVertices.size());
        EXPECT_PIXEL_COLOR_EQ(8, 8, GLColor::red);
        swapCallback();
        glUnmapBuffer(GL_ARRAY_BUFFER);
    }
}

// Create multiple persistently mapped coherent buffers of different sizes that will likely share a
// page. Map all buffers together and unmap each buffer after writing to it and using it for a draw.
// This tests the behaviour of the coherent buffer tracker in frame capture when buffers that share
// a page are written to after the other one is removed.
TEST_P(BufferStorageTestES3, PageSharingBuffers)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    ANGLE_GL_PROGRAM(program, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    ASSERT_NE(program, 0u);

    glUseProgram(program);

    auto quadVertices = GetQuadVertices();

    std::function<void(void)> swapCallback = [this]() { swapBuffers(); };

    GLint positionLocation = glGetAttribLocation(program, essl3_shaders::PositionAttrib());
    ASSERT_NE(-1, positionLocation);

    TestPageSharingBuffers(swapCallback, 0, quadVertices, positionLocation);
    TestPageSharingBuffers(swapCallback, 1000, quadVertices, positionLocation);
    TestPageSharingBuffers(swapCallback, 4096, quadVertices, positionLocation);
    TestPageSharingBuffers(swapCallback, 6144, quadVertices, positionLocation);
    TestPageSharingBuffers(swapCallback, 40960, quadVertices, positionLocation);

    glDeleteProgram(program);

    EXPECT_GL_NO_ERROR();
}

class BufferStorageTestES3Threaded : public ANGLETest<>
{
  protected:
    BufferStorageTestES3Threaded()
    {
        setWindowWidth(16);
        setWindowHeight(16);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setConfigDepthBits(24);

        mProgram = 0;
    }

    void testSetUp() override
    {
        constexpr char kVS[] = R"(#version 300 es

in vec4 position;
in vec4 color;
out vec4 out_color;

void main()
{
    out_color = color;
    gl_Position = position;
})";

        constexpr char kFS[] = R"(#version 300 es
precision highp float;

in vec4 out_color;
out vec4 fragColor;

void main()
{
    fragColor = vec4(out_color);
})";

        mProgram = CompileProgram(kVS, kFS);
        ASSERT_NE(mProgram, 0U);

        glClearColor(0, 0, 0, 0);
        glClearDepthf(0.0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glDisable(GL_DEPTH_TEST);

        ASSERT_GL_NO_ERROR();
    }

    void testTearDown() override { glDeleteProgram(mProgram); }

    void updateColors(int i, int offset, const GLColor &color)
    {
        Vector4 colorVec = color.toNormalizedVector();
        mMapped.subspan(offset + i * colorVec.size(), colorVec.size()).copy_from(colorVec);
    }

    void updateThreadedAndDraw(int offset, const GLColor &color)
    {
        std::mutex mutex;
        std::vector<std::thread> threads(4);
        for (size_t i = 0; i < 4; i++)
        {
            threads[i] = std::thread([&, i]() {
                std::lock_guard<decltype(mutex)> lock(mutex);
                updateColors(i, offset, color);
            });
        }

        glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0);

        for (std::thread &thread : threads)
        {
            thread.join();
        }
    }

    GLuint mProgram;
    Span<GLfloat> mMapped;
};

// Test using a large buffer storage for a color vertex array buffer, which is
// off set every iteration step via glVertexAttribPointer.
// Write to the buffer storage map pointer from multiple threads for the next iteration,
// while drawing the current one.
TEST_P(BufferStorageTestES3Threaded, VertexBuffer)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 ||
                       !IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    auto vertices = GetIndexedQuadVertices();

    // Set up position buffer
    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices[0]) * vertices.size(), vertices.data(),
                 GL_STATIC_DRAW);

    GLint positionLoc = glGetAttribLocation(mProgram, "position");
    glVertexAttribPointer(positionLoc, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(GLfloat), nullptr);
    glEnableVertexAttribArray(positionLoc);

    // Set up color buffer
    GLBuffer colorBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, colorBuffer);

    // Let's create a big buffer which fills 10 pages at pagesize 4096
    GLint bufferSize   = sizeof(GLfloat) * 1024 * 10;
    GLint offsetFloats = 0;

    glBufferStorageEXT(GL_ARRAY_BUFFER, bufferSize, nullptr,
                       GL_DYNAMIC_STORAGE_BIT_EXT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT |
                           GL_MAP_COHERENT_BIT_EXT);
    GLint colorLoc = glGetAttribLocation(mProgram, "color");
    glEnableVertexAttribArray(colorLoc);

    auto indices = GetQuadIndices();

    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices[0]) * indices.size(), indices.data(),
                 GL_STATIC_DRAW);

    glUseProgram(mProgram);

    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);

    ASSERT_GL_NO_ERROR();

    mMapped = MapBufferRange<GLfloat>(
        GL_ARRAY_BUFFER, 0, bufferSize,
        GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);
    ASSERT_FALSE(mMapped.empty());
    ASSERT_GL_NO_ERROR();

    // Initial color
    for (int i = 0; i < 4; i++)
    {
        updateColors(i, offsetFloats, GLColor::black);
    }

    std::vector<GLColor> colors = {GLColor::red, GLColor::green, GLColor::blue};

    // 4 vertices, 4 floats
    GLint contentSize = 4 * 4;

    // Update and draw last
    int i = 0;
    while (bufferSize > (int)((offsetFloats + contentSize) * sizeof(GLfloat)))
    {
        glVertexAttribPointer(colorLoc, 4, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat),
                              reinterpret_cast<const GLvoid *>(offsetFloats * sizeof(GLfloat)));

        offsetFloats += contentSize;
        GLColor color = colors[i % colors.size()];
        updateThreadedAndDraw(offsetFloats, color);

        if (i > 0)
        {
            GLColor lastColor = colors[(i - 1) % colors.size()];
            EXPECT_PIXEL_COLOR_EQ(0, 0, lastColor);
        }
        ASSERT_GL_NO_ERROR();
        i++;
    }

    // Last draw
    glVertexAttribPointer(colorLoc, 3, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat),
                          reinterpret_cast<const GLvoid *>(offsetFloats * sizeof(GLfloat)));
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0);

    glUnmapBuffer(GL_ARRAY_BUFFER);

    ASSERT_GL_NO_ERROR();
}

// Test that buffer self-copy works when buffer is used as UBO
TEST_P(BufferDataTestES3, CopyBufferSubDataSelfDependency)
{
    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
out vec4 color;

uniform UBO
{
    vec4 data[128];
};

void main()
{
    color = data[12];
})";

    ANGLE_GL_PROGRAM(program, essl3_shaders::vs::Simple(), kFS);
    glUseProgram(program);

    constexpr uint32_t kVec4Size   = 4 * sizeof(float);
    constexpr uint32_t kUBOSize    = 128 * kVec4Size;
    constexpr uint32_t kDataOffset = 12 * kVec4Size;

    // Init data is 4 times the size of UBO as the buffer is created larger than the UBO throughout
    // the test.
    const std::vector<float> kInitData(kUBOSize, 123.45);

    // Set up a throw-away buffer just to make buffer suballocations not use offset 0.
    GLBuffer throwaway;
    glBindBuffer(GL_UNIFORM_BUFFER, throwaway);
    glBufferData(GL_UNIFORM_BUFFER, 1024, nullptr, GL_DYNAMIC_DRAW);

    // Set up the buffer
    GLBuffer buffer;
    glBindBuffer(GL_UNIFORM_BUFFER, buffer);
    glBufferData(GL_UNIFORM_BUFFER, kUBOSize * 2, kInitData.data(), GL_DYNAMIC_DRAW);

    const std::vector<float> kColorData = {
        0.75,
        0.5,
        0.25,
        1.0,
    };
    glBufferSubData(GL_UNIFORM_BUFFER, kDataOffset, kVec4Size, kColorData.data());

    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    const int w = getWindowWidth();
    const int h = getWindowHeight();

    // Use the buffer, then do a big self-copy
    glBindBufferRange(GL_UNIFORM_BUFFER, 0, buffer, 0, kUBOSize);
    glScissor(0, 0, w / 2, h / 2);
    glEnable(GL_SCISSOR_TEST);
    drawQuad(program, essl3_shaders::PositionAttrib(), 0.5);

    // Duplicate the buffer in the second half
    glCopyBufferSubData(GL_UNIFORM_BUFFER, GL_UNIFORM_BUFFER, 0, kUBOSize, kUBOSize);

    // Draw again, making sure the copy succeeded.
    glBindBufferRange(GL_UNIFORM_BUFFER, 0, buffer, kUBOSize, kUBOSize);
    glScissor(w / 2, 0, w / 2, h / 2);
    drawQuad(program, essl3_shaders::PositionAttrib(), 0.5);

    // Do a small self-copy
    constexpr uint32_t kCopySrcOffset = 4 * kVec4Size;
    constexpr uint32_t kCopyDstOffset = (64 + 4) * kVec4Size;
    glCopyBufferSubData(GL_UNIFORM_BUFFER, GL_UNIFORM_BUFFER, kCopySrcOffset, kCopyDstOffset,
                        kDataOffset);

    // color data was previously at [12], and is now available at [68 + 12 - 4]
    glBindBufferRange(GL_UNIFORM_BUFFER, 0, buffer, kCopyDstOffset - kCopySrcOffset, kUBOSize);
    glScissor(0, h / 2, w / 2, h / 2);
    drawQuad(program, essl3_shaders::PositionAttrib(), 0.5);

    // Validate results
    EXPECT_PIXEL_NEAR(0, 0, 191, 127, 63, 255, 1);
    EXPECT_PIXEL_NEAR(w / 2 + 1, 0, 191, 127, 63, 255, 1);
    EXPECT_PIXEL_NEAR(0, h / 2 + 1, 191, 127, 63, 255, 1);
    EXPECT_PIXEL_COLOR_EQ(w / 2 + 1, h / 2 + 1, GLColor::black);

    // Do a big copy again, but this time the buffer is unused by the GPU
    glCopyBufferSubData(GL_UNIFORM_BUFFER, GL_UNIFORM_BUFFER, kUBOSize, 0, kUBOSize);
    glBindBufferRange(GL_UNIFORM_BUFFER, 0, buffer, 0, kUBOSize);
    glScissor(w / 2, h / 2, w / 2, h / 2);
    drawQuad(program, essl3_shaders::PositionAttrib(), 0.5);
    EXPECT_PIXEL_NEAR(w / 2 + 1, h / 2 + 1, 191, 127, 63, 255, 1);

    // Do a small copy again, but this time the buffer is unused by the GPU
    glCopyBufferSubData(GL_UNIFORM_BUFFER, GL_UNIFORM_BUFFER, kUBOSize + kCopySrcOffset,
                        kCopyDstOffset, kDataOffset);
    glBindBufferRange(GL_UNIFORM_BUFFER, 0, buffer, kCopyDstOffset - kCopySrcOffset, kUBOSize);
    glDisable(GL_SCISSOR_TEST);
    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(program, essl3_shaders::PositionAttrib(), 0.5);
    EXPECT_PIXEL_NEAR(0, 0, 191, 127, 63, 255, 1);

    ASSERT_GL_NO_ERROR();
}

// Test that checks buffer object state after calling glBufferStorageEXT
TEST_P(BufferStorageTestES3, BufferStorageGetParameter)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_buffer_storage"));

    GLint64 value = -1;
    GLint size    = 3;

    GLBuffer buffer;
    glBindBuffer(GL_COPY_READ_BUFFER, buffer);
    glBufferStorageEXT(GL_COPY_READ_BUFFER, size, NULL, GL_MAP_WRITE_BIT);
    ASSERT_GL_NO_ERROR();

    /* Check the value of GL_BUFFER_SIZE. */
    glGetBufferParameteri64v(GL_COPY_READ_BUFFER, GL_BUFFER_SIZE, &value);
    ASSERT_GL_NO_ERROR();
    ASSERT_EQ(size, static_cast<GLint>(value));

    /* Check the value of GL_BUFFER_USAGE. */
    value = -1;
    glGetBufferParameteri64v(GL_COPY_READ_BUFFER, GL_BUFFER_USAGE, &value);
    ASSERT_GL_NO_ERROR();
    ASSERT_EQ(GL_DYNAMIC_DRAW, value);

    /* Check the value of GL_BUFFER_IMMUTABLE_STORAGE_EXT. */
    value = -1;
    glGetBufferParameteri64v(GL_COPY_READ_BUFFER, GL_BUFFER_IMMUTABLE_STORAGE_EXT, &value);
    ASSERT_GL_NO_ERROR();
    ASSERT_EQ(GL_TRUE, value);

    /* Check the value of GL_BUFFER_STORAGE_FLAGS_EXT. */
    value = -1;
    glGetBufferParameteri64v(GL_COPY_READ_BUFFER, GL_BUFFER_STORAGE_FLAGS_EXT, &value);
    ASSERT_GL_NO_ERROR();
    ASSERT_EQ(GL_MAP_WRITE_BIT, value);

    /* Clean up. */
    glUnmapBuffer(GL_COPY_READ_BUFFER);
    glBindBuffer(GL_COPY_READ_BUFFER, 0);
}

// Tests that buffer updates take effect in the order in which they are issued: a draw issued
// before an update of its buffer reads the old data, and a draw issued after the update reads the
// new data, while none of them has been submitted yet.
class BufferUpdateOrderTest : public ANGLETest<>
{
  protected:
    static constexpr GLsizei kSize = 16;

    // Two triangles each, covering the left and the right half of the viewport.
    static constexpr std::array<GLfloat, 12> kLeftQuad = {-1, -1, 0, -1, 0, 1, -1, -1, 0, 1, -1, 1};
    static constexpr std::array<GLfloat, 12> kRightQuad = {0, -1, 1, -1, 1, 1, 0, -1, 1, 1, 0, 1};
    static constexpr std::array<GLfloat, 12> kEmptyQuad = {};
    static constexpr std::array<GLfloat, 24> kLeftRightQuads = {
        -1, -1, 0, -1, 0, 1, -1, -1, 0, 1, -1, 1, 0, -1, 1, -1, 1, 1, 0, -1, 1, 1, 0, 1};

    // Resources for a draw to another framebuffer.
    struct OtherFramebuffer
    {
        GLTexture texture;
        GLFramebuffer framebuffer;
        GLBuffer vertexBuffer;
    };

    BufferUpdateOrderTest()
    {
        setWindowWidth(kSize);
        setWindowHeight(kSize);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

    void testSetUp() override
    {
        mProgram = CompileProgram(essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
        ASSERT_NE(mProgram, 0u);
        mPositionLocation = glGetAttribLocation(mProgram, essl1_shaders::PositionAttrib());
        ASSERT_NE(mPositionLocation, -1);
        mColorLocation = glGetUniformLocation(mProgram, essl1_shaders::ColorUniform());
        ASSERT_NE(mColorLocation, -1);

        glUseProgram(mProgram);
        glViewport(0, 0, kSize, kSize);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ASSERT_GL_NO_ERROR();
    }

    void testTearDown() override { glDeleteProgram(mProgram); }

    void bindVertexBuffer(GLuint buffer, GLint positionLocation)
    {
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(positionLocation);
    }

    void bindVertexBuffer(GLuint buffer) { bindVertexBuffer(buffer, mPositionLocation); }

    void setColor(const GLColor &color)
    {
        glUniform4fv(mColorLocation, 1, color.toNormalizedVector().data());
    }

    // Draws into another framebuffer with another vertex buffer, then binds the default
    // framebuffer. The next draw to the default framebuffer is in a new render pass on the
    // backends that use render passes. Changes the program, the color and the vertex buffer.
    void drawToOtherFramebuffer(OtherFramebuffer *other)
    {
        glBindTexture(GL_TEXTURE_2D, other->texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kSize, kSize, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     nullptr);
        glBindFramebuffer(GL_FRAMEBUFFER, other->framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, other->texture,
                               0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

        glBindBuffer(GL_ARRAY_BUFFER, other->vertexBuffer);
        glBufferData(GL_ARRAY_BUFFER, sizeof(kLeftQuad), kLeftQuad.data(), GL_STATIC_DRAW);
        glUseProgram(mProgram);
        bindVertexBuffer(other->vertexBuffer);
        setColor(GLColor::green);
        glDrawArrays(GL_TRIANGLES, 0, 6);

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void expectHalves(const GLColor &left, const GLColor &right)
    {
        EXPECT_PIXEL_RECT_EQ(0, 0, kSize / 2, kSize, left);
        EXPECT_PIXEL_RECT_EQ(kSize / 2, 0, kSize / 2, kSize, right);
    }

    void testVertexBufferSubDataBetweenDraws(bool inOtherRenderPass);
    void testIndexBufferSubDataBetweenDraws(bool inOtherRenderPass);
    enum class DataSize
    {
        Same,
        Other,
    };
    void testVertexBufferDataBetweenDraws(bool inOtherRenderPass,
                                          DataSize dataSize,
                                          bool respecifyAttribute);
    void testIndexBufferDataBetweenDraws(bool inOtherRenderPass, DataSize dataSize);
    enum class UnalignedUpdate
    {
        BetweenDraws,
        BetweenDrawsInOtherRenderPass,
        AfterFinish,
        TwoUpdatesBetweenDraws,
    };
    void testIndexBufferUnalignedSubData(UnalignedUpdate update);
    void testIndexBufferUnalignedSubDataThreeDraws(size_t bufferSize);
    void testVertexBufferUsedInSharedContextBetweenDrawAndSubData(bool onOtherThread);

    GLuint mProgram         = 0;
    GLint mPositionLocation = -1;
    GLint mColorLocation    = -1;
};

void BufferUpdateOrderTest::testVertexBufferSubDataBetweenDraws(bool inOtherRenderPass)
{
    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kLeftQuad), kLeftQuad.data(), GL_DYNAMIC_DRAW);
    bindVertexBuffer(vertexBuffer);
    setColor(GLColor::blue);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    OtherFramebuffer other;
    if (inOtherRenderPass)
    {
        drawToOtherFramebuffer(&other);
        bindVertexBuffer(vertexBuffer);
    }

    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(kRightQuad), kRightQuad.data());
    setColor(GLColor::red);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    ASSERT_GL_NO_ERROR();

    expectHalves(GLColor::blue, GLColor::red);
}

void BufferUpdateOrderTest::testIndexBufferSubDataBetweenDraws(bool inOtherRenderPass)
{
    // The left half is vertices 0, 1, 2, 3, the right half is vertices 1, 4, 5, 2.
    constexpr std::array<GLfloat, 12> kVertices     = {-1, -1, 0, -1, 0, 1, -1, 1, 1, -1, 1, 1};
    constexpr std::array<GLushort, 6> kLeftIndices  = {0, 1, 2, 0, 2, 3};
    constexpr std::array<GLushort, 6> kRightIndices = {1, 4, 5, 1, 5, 2};

    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kVertices), kVertices.data(), GL_STATIC_DRAW);
    bindVertexBuffer(vertexBuffer);

    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kLeftIndices), kLeftIndices.data(),
                 GL_DYNAMIC_DRAW);
    setColor(GLColor::blue);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);

    OtherFramebuffer other;
    if (inOtherRenderPass)
    {
        drawToOtherFramebuffer(&other);
        bindVertexBuffer(vertexBuffer);
    }

    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, sizeof(kRightIndices), kRightIndices.data());
    setColor(GLColor::red);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();

    expectHalves(GLColor::blue, GLColor::red);
}

// Vertices for index buffer tests whose left and right halves have the same first and fourth
// index: the left half is {1, 0, 3, 1, 3, 2} and the right half is {1, 4, 5, 1, 5, 2}, so that
// changing the left half to the right half updates the indices 1 to 5, at byte offset 2 with size
// 10, neither of which is a multiple of 4.
constexpr std::array<GLfloat, 12> kUnalignedUpdateVertices         = {-1, -1, 0, -1, 0, 1,
                                                                      -1, 1,  1, -1, 1, 1};
constexpr std::array<GLushort, 6> kUnalignedUpdateLeftIndices      = {1, 0, 3, 1, 3, 2};
constexpr std::array<GLushort, 5> kUnalignedUpdateRightIndices1To5 = {4, 5, 1, 5, 2};

// Draws the left half with an index buffer, then updates the indices to the right half with
// glBufferSubData at an offset and with a size that are not multiples of 4, and draws the right
// half.
void BufferUpdateOrderTest::testIndexBufferUnalignedSubData(UnalignedUpdate update)
{
    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kUnalignedUpdateVertices), kUnalignedUpdateVertices.data(),
                 GL_STATIC_DRAW);
    bindVertexBuffer(vertexBuffer);

    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kUnalignedUpdateLeftIndices),
                 kUnalignedUpdateLeftIndices.data(), GL_DYNAMIC_DRAW);
    setColor(GLColor::blue);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);

    OtherFramebuffer other;
    if (update == UnalignedUpdate::BetweenDrawsInOtherRenderPass)
    {
        drawToOtherFramebuffer(&other);
        bindVertexBuffer(vertexBuffer);
    }
    else if (update == UnalignedUpdate::AfterFinish)
    {
        glFinish();
    }

    if (update == UnalignedUpdate::TwoUpdatesBetweenDraws)
    {
        // Indices 1 and 2 at offset 2 with size 4, then indices 3 to 5 at offset 6 with size 6.
        glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 2, 2 * sizeof(GLushort),
                        kUnalignedUpdateRightIndices1To5.data());
        glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 6, 3 * sizeof(GLushort),
                        &kUnalignedUpdateRightIndices1To5[2]);
    }
    else
    {
        glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 2, sizeof(kUnalignedUpdateRightIndices1To5),
                        kUnalignedUpdateRightIndices1To5.data());
    }
    setColor(GLColor::red);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();

    expectHalves(GLColor::blue, GLColor::red);
}

// Draws the left half, the right half and the left half again with an index buffer of bufferSize
// bytes, with glBufferSubData of the indices at an offset and with a size that are not multiples
// of 4 between the draws.
void BufferUpdateOrderTest::testIndexBufferUnalignedSubDataThreeDraws(size_t bufferSize)
{
    constexpr std::array<GLushort, 5> kLeftIndices1To5 = {0, 3, 1, 3, 2};

    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kUnalignedUpdateVertices), kUnalignedUpdateVertices.data(),
                 GL_STATIC_DRAW);
    bindVertexBuffer(vertexBuffer);

    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, bufferSize, nullptr, GL_DYNAMIC_DRAW);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, sizeof(kUnalignedUpdateLeftIndices),
                    kUnalignedUpdateLeftIndices.data());
    setColor(GLColor::blue);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);

    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 2, sizeof(kUnalignedUpdateRightIndices1To5),
                    kUnalignedUpdateRightIndices1To5.data());
    setColor(GLColor::green);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);

    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 2, sizeof(kLeftIndices1To5), kLeftIndices1To5.data());
    setColor(GLColor::red);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();

    expectHalves(GLColor::red, GLColor::green);
}

// Draws the left half with a vertex buffer, then specifies the data of the buffer again with
// glBufferData and draws the right half with it. With DataSize::Other, the new data is larger: the
// right half followed by the left half. With respecifyAttribute, the vertex attribute is specified
// again after glBufferData.
void BufferUpdateOrderTest::testVertexBufferDataBetweenDraws(bool inOtherRenderPass,
                                                             DataSize dataSize,
                                                             bool respecifyAttribute)
{
    constexpr std::array<GLfloat, 24> kRightLeftQuads = {0,  -1, 1, -1, 1, 1, 0,  -1, 1, 1, 0,  1,
                                                         -1, -1, 0, -1, 0, 1, -1, -1, 0, 1, -1, 1};

    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kLeftQuad), kLeftQuad.data(), GL_DYNAMIC_DRAW);
    bindVertexBuffer(vertexBuffer);
    setColor(GLColor::blue);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    OtherFramebuffer other;
    if (inOtherRenderPass)
    {
        drawToOtherFramebuffer(&other);
        glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    }

    if (dataSize == DataSize::Same)
    {
        glBufferData(GL_ARRAY_BUFFER, sizeof(kRightQuad), kRightQuad.data(), GL_DYNAMIC_DRAW);
    }
    else
    {
        glBufferData(GL_ARRAY_BUFFER, sizeof(kRightLeftQuads), kRightLeftQuads.data(),
                     GL_DYNAMIC_DRAW);
    }
    if (respecifyAttribute || inOtherRenderPass)
    {
        bindVertexBuffer(vertexBuffer);
    }
    setColor(GLColor::red);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    ASSERT_GL_NO_ERROR();

    expectHalves(GLColor::blue, GLColor::red);
}

// Draws the left half with an index buffer, then specifies the data of the index buffer again with
// glBufferData and draws the right half with it. With DataSize::Other, the new data is larger: the
// right half followed by the left half.
void BufferUpdateOrderTest::testIndexBufferDataBetweenDraws(bool inOtherRenderPass,
                                                            DataSize dataSize)
{
    // The left half is vertices 0, 1, 2, 3, the right half is vertices 1, 4, 5, 2.
    constexpr std::array<GLfloat, 12> kVertices     = {-1, -1, 0, -1, 0, 1, -1, 1, 1, -1, 1, 1};
    constexpr std::array<GLushort, 6> kLeftIndices  = {0, 1, 2, 0, 2, 3};
    constexpr std::array<GLushort, 6> kRightIndices = {1, 4, 5, 1, 5, 2};
    constexpr std::array<GLushort, 12> kRightLeftIndices = {1, 4, 5, 1, 5, 2, 0, 1, 2, 0, 2, 3};

    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kVertices), kVertices.data(), GL_STATIC_DRAW);
    bindVertexBuffer(vertexBuffer);

    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kLeftIndices), kLeftIndices.data(),
                 GL_DYNAMIC_DRAW);
    setColor(GLColor::blue);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);

    OtherFramebuffer other;
    if (inOtherRenderPass)
    {
        drawToOtherFramebuffer(&other);
        bindVertexBuffer(vertexBuffer);
    }

    if (dataSize == DataSize::Same)
    {
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kRightIndices), kRightIndices.data(),
                     GL_DYNAMIC_DRAW);
    }
    else
    {
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kRightLeftIndices), kRightLeftIndices.data(),
                     GL_DYNAMIC_DRAW);
    }
    setColor(GLColor::red);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();

    expectHalves(GLColor::blue, GLColor::red);
}

// Draws with a vertex buffer, then draws with the same buffer in a context that shares it, then
// updates the buffer with glBufferSubData and draws again in the first context. The draw in the
// shared context is on this thread, between eglMakeCurrent calls, or on another thread to a pbuffer
// while the first context stays current on this thread.
void BufferUpdateOrderTest::testVertexBufferUsedInSharedContextBetweenDrawAndSubData(
    bool onOtherThread)
{
    EGLWindow *window  = getEGLWindow();
    EGLDisplay display = window->getDisplay();
    EGLSurface surface = window->getSurface();
    EGLContext context = window->getContext();

    EGLSurface sharedSurface = surface;
    if (onOtherThread)
    {
        EGLint pbufferAttributes[] = {EGL_WIDTH, kSize, EGL_HEIGHT, kSize, EGL_NONE};
        sharedSurface = eglCreatePbufferSurface(display, window->getConfig(), pbufferAttributes);
        ASSERT_EGL_SUCCESS();
        ASSERT_NE(sharedSurface, EGL_NO_SURFACE);
    }
    EGLContext sharedContext = window->createContext(context, nullptr);
    ASSERT_EGL_SUCCESS();
    ASSERT_NE(sharedContext, EGL_NO_CONTEXT);

    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kLeftQuad), kLeftQuad.data(), GL_DYNAMIC_DRAW);
    bindVertexBuffer(vertexBuffer);
    setColor(GLColor::blue);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    ASSERT_GL_NO_ERROR();

    // Draws to a framebuffer of the shared context, so that the draw does not change the default
    // framebuffer of the first context.
    auto drawInSharedContext = [&]() {
        EXPECT_EGL_TRUE(eglMakeCurrent(display, sharedSurface, sharedSurface, sharedContext));
        GLTexture texture;
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kSize, kSize, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     nullptr);
        GLFramebuffer framebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        EXPECT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        glUseProgram(mProgram);
        glViewport(0, 0, kSize, kSize);
        bindVertexBuffer(vertexBuffer);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        EXPECT_GL_NO_ERROR();
    };
    if (onOtherThread)
    {
        std::thread thread([&]() {
            drawInSharedContext();
            EXPECT_EGL_TRUE(
                eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
        });
        thread.join();
    }
    else
    {
        drawInSharedContext();
        ASSERT_EGL_TRUE(eglMakeCurrent(display, surface, surface, context));
    }

    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(kRightQuad), kRightQuad.data());
    setColor(GLColor::red);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    ASSERT_GL_NO_ERROR();

    expectHalves(GLColor::blue, GLColor::red);

    EXPECT_EGL_TRUE(eglDestroyContext(display, sharedContext));
    if (onOtherThread)
    {
        EXPECT_EGL_TRUE(eglDestroySurface(display, sharedSurface));
    }
}

// Tests glBufferSubData of a vertex buffer between two draws to the same framebuffer.
TEST_P(BufferUpdateOrderTest, VertexBufferSubDataBetweenDraws)
{
    testVertexBufferSubDataBetweenDraws(false);
}

// Tests glBufferSubData of a vertex buffer between two draws to the same framebuffer, with a draw
// to another framebuffer before the update.
TEST_P(BufferUpdateOrderTest, VertexBufferSubDataBetweenDrawsInOtherRenderPass)
{
    testVertexBufferSubDataBetweenDraws(true);
}

// Tests glBufferSubData of a part of a vertex buffer between two draws. The rest of the buffer
// keeps its data.
TEST_P(BufferUpdateOrderTest, VertexBufferPartialSubDataBetweenDraws)
{
    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kLeftRightQuads), kLeftRightQuads.data(), GL_DYNAMIC_DRAW);
    bindVertexBuffer(vertexBuffer);
    setColor(GLColor::blue);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // Replace the left quad with an empty one, then draw both quads.
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(kEmptyQuad), kEmptyQuad.data());
    setColor(GLColor::red);
    glDrawArrays(GL_TRIANGLES, 0, 12);
    ASSERT_GL_NO_ERROR();

    expectHalves(GLColor::blue, GLColor::red);
}

// Tests two glBufferSubData calls of a vertex buffer between two draws. The second draw reads the
// data of the second update.
TEST_P(BufferUpdateOrderTest, VertexBufferSubDataTwiceBetweenDraws)
{
    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kLeftQuad), kLeftQuad.data(), GL_DYNAMIC_DRAW);
    bindVertexBuffer(vertexBuffer);
    setColor(GLColor::blue);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(kEmptyQuad), kEmptyQuad.data());
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(kRightQuad), kRightQuad.data());
    setColor(GLColor::red);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    ASSERT_GL_NO_ERROR();

    expectHalves(GLColor::blue, GLColor::red);
}

// Tests glBufferSubData of an index buffer between two draws to the same framebuffer.
TEST_P(BufferUpdateOrderTest, IndexBufferSubDataBetweenDraws)
{
    testIndexBufferSubDataBetweenDraws(false);
}

// Tests glBufferSubData of an index buffer between two draws to the same framebuffer, with a draw
// to another framebuffer before the update.
TEST_P(BufferUpdateOrderTest, IndexBufferSubDataBetweenDrawsInOtherRenderPass)
{
    testIndexBufferSubDataBetweenDraws(true);
}

// Tests glBufferSubData of an index buffer at an offset and with a size that are not multiples of
// 4 between two draws to the same framebuffer.
TEST_P(BufferUpdateOrderTest, IndexBufferUnalignedSubDataBetweenDraws)
{
    testIndexBufferUnalignedSubData(UnalignedUpdate::BetweenDraws);
}

// Tests glBufferSubData of an index buffer at an offset and with a size that are not multiples of
// 4 between two draws to the same framebuffer, with a draw to another framebuffer before the
// update.
TEST_P(BufferUpdateOrderTest, IndexBufferUnalignedSubDataBetweenDrawsInOtherRenderPass)
{
    testIndexBufferUnalignedSubData(UnalignedUpdate::BetweenDrawsInOtherRenderPass);
}

// Tests glBufferSubData of an index buffer at an offset and with a size that are not multiples of
// 4 after glFinish, when no command that is not submitted uses the buffer.
TEST_P(BufferUpdateOrderTest, IndexBufferUnalignedSubDataAfterFinish)
{
    testIndexBufferUnalignedSubData(UnalignedUpdate::AfterFinish);
}

// Tests two glBufferSubData calls of an index buffer at offsets and with sizes that are not
// multiples of 4 between two draws to the same framebuffer.
TEST_P(BufferUpdateOrderTest, IndexBufferTwoUnalignedSubDataBetweenDraws)
{
    testIndexBufferUnalignedSubData(UnalignedUpdate::TwoUpdatesBetweenDraws);
}

// Tests glBufferSubData at offsets and with sizes that are not multiples of 4 of an index buffer
// specified with glBufferData without data.
TEST_P(BufferUpdateOrderTest, IndexBufferUnalignedSubDataAfterDataWithoutData)
{
    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kUnalignedUpdateVertices), kUnalignedUpdateVertices.data(),
                 GL_STATIC_DRAW);
    bindVertexBuffer(vertexBuffer);

    // Index 0 at offset 0 with size 2, then indices 1 to 5 at offset 2 with size 10.
    constexpr GLushort kIndex0 = 1;
    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kUnalignedUpdateLeftIndices), nullptr,
                 GL_DYNAMIC_DRAW);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, sizeof(kIndex0), &kIndex0);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 2, sizeof(kUnalignedUpdateRightIndices1To5),
                    kUnalignedUpdateRightIndices1To5.data());
    setColor(GLColor::red);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();

    expectHalves(GLColor::black, GLColor::red);
}

// Tests glBufferSubData of an index buffer at an offset and with a size that are not multiples of
// 4 between three draws to the same framebuffer.
TEST_P(BufferUpdateOrderTest, IndexBufferUnalignedSubDataThreeDraws)
{
    testIndexBufferUnalignedSubDataThreeDraws(sizeof(kUnalignedUpdateLeftIndices));
}

// Tests glBufferSubData of a large index buffer at an offset and with a size that are not
// multiples of 4 between three draws to the same framebuffer.
TEST_P(BufferUpdateOrderTest, IndexBufferUnalignedSubDataThreeDrawsInLargeBuffer)
{
    testIndexBufferUnalignedSubDataThreeDraws(128 * 1024);
}

// Tests glBufferSubData of an index buffer at an offset and with a size that are not multiples of
// 4 after glBufferData specified the buffer again, with draws before and after it.
TEST_P(BufferUpdateOrderTest, IndexBufferUnalignedSubDataAfterBufferData)
{
    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kUnalignedUpdateVertices), kUnalignedUpdateVertices.data(),
                 GL_STATIC_DRAW);
    bindVertexBuffer(vertexBuffer);

    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kUnalignedUpdateLeftIndices),
                 kUnalignedUpdateLeftIndices.data(), GL_DYNAMIC_DRAW);
    setColor(GLColor::blue);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 2, sizeof(kUnalignedUpdateRightIndices1To5),
                    kUnalignedUpdateRightIndices1To5.data());
    setColor(GLColor::green);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);

    // All indices 0: nothing is drawn.
    constexpr std::array<GLushort, 6> kZeroIndices = {};
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kZeroIndices), kZeroIndices.data(),
                 GL_DYNAMIC_DRAW);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);

    // Indices 1 and 2 at offset 2 with size 4. The indices are then {0, 4, 5, 0, 0, 0}: the
    // triangle (-1, -1), (1, -1), (1, 1), which also covers the bottom of the left half. Indices 0
    // and 3 from the contents before glBufferData would draw (0, -1), (1, -1), (1, 1) instead.
    constexpr std::array<GLushort, 2> kIndices1To2 = {4, 5};
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 2, sizeof(kIndices1To2), kIndices1To2.data());
    setColor(GLColor::red);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_COLOR_EQ(kSize / 4, 1, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(kSize / 4, kSize - 2, GLColor::blue);
}

// Tests glBufferData of a vertex buffer, with data of the same size, between two draws to the same
// framebuffer.
TEST_P(BufferUpdateOrderTest, VertexBufferDataBetweenDraws)
{
    testVertexBufferDataBetweenDraws(false, DataSize::Same, false);
}

// Tests glBufferData of a vertex buffer, with data of the same size, between two draws to the same
// framebuffer, with the vertex attribute specified again after glBufferData.
TEST_P(BufferUpdateOrderTest, VertexBufferDataBetweenDrawsRespecifyAttribute)
{
    testVertexBufferDataBetweenDraws(false, DataSize::Same, true);
}

// Tests glBufferData of a vertex buffer, with data of another size, between two draws to the same
// framebuffer.
TEST_P(BufferUpdateOrderTest, VertexBufferDataOtherSizeBetweenDraws)
{
    testVertexBufferDataBetweenDraws(false, DataSize::Other, false);
}

// Tests glBufferData of a vertex buffer, with data of another size, between two draws to the same
// framebuffer, with the vertex attribute specified again after glBufferData.
TEST_P(BufferUpdateOrderTest, VertexBufferDataOtherSizeBetweenDrawsRespecifyAttribute)
{
    testVertexBufferDataBetweenDraws(false, DataSize::Other, true);
}

// Tests glBufferData of a vertex buffer, with data of the same size, between two draws to the same
// framebuffer, with a draw to another framebuffer before the update.
TEST_P(BufferUpdateOrderTest, VertexBufferDataBetweenDrawsInOtherRenderPass)
{
    testVertexBufferDataBetweenDraws(true, DataSize::Same, true);
}

// Tests glBufferData of a vertex buffer, with data of another size, between two draws to the same
// framebuffer, with a draw to another framebuffer before the update.
TEST_P(BufferUpdateOrderTest, VertexBufferDataOtherSizeBetweenDrawsInOtherRenderPass)
{
    testVertexBufferDataBetweenDraws(true, DataSize::Other, true);
}

// Tests glBufferData of an index buffer, with data of the same size, between two draws to the same
// framebuffer.
TEST_P(BufferUpdateOrderTest, IndexBufferDataBetweenDraws)
{
    testIndexBufferDataBetweenDraws(false, DataSize::Same);
}

// Tests glBufferData of an index buffer, with data of another size, between two draws to the same
// framebuffer.
TEST_P(BufferUpdateOrderTest, IndexBufferDataOtherSizeBetweenDraws)
{
    testIndexBufferDataBetweenDraws(false, DataSize::Other);
}

// Tests glBufferData of an index buffer, with data of the same size, between two draws to the same
// framebuffer, with a draw to another framebuffer before the update.
TEST_P(BufferUpdateOrderTest, IndexBufferDataBetweenDrawsInOtherRenderPass)
{
    testIndexBufferDataBetweenDraws(true, DataSize::Same);
}

// Tests glBufferData of an index buffer, with data of another size, between two draws to the same
// framebuffer, with a draw to another framebuffer before the update.
TEST_P(BufferUpdateOrderTest, IndexBufferDataOtherSizeBetweenDrawsInOtherRenderPass)
{
    testIndexBufferDataBetweenDraws(true, DataSize::Other);
}

// Tests glBufferSubData of a vertex buffer between two draws, with a draw that uses the buffer in a
// shared context, made current on the same thread, between the first draw and the update.
TEST_P(BufferUpdateOrderTest, VertexBufferUsedInSharedContextBetweenDrawAndSubData)
{
    testVertexBufferUsedInSharedContextBetweenDrawAndSubData(false);
}

// Tests glBufferSubData of a vertex buffer between two draws, with a draw that uses the buffer in a
// shared context, current on another thread, between the first draw and the update.
TEST_P(BufferUpdateOrderTest, VertexBufferUsedInSharedContextOnOtherThreadBetweenDrawAndSubData)
{
    testVertexBufferUsedInSharedContextBetweenDrawAndSubData(true);
}

class BufferUpdateOrderTestES3 : public BufferUpdateOrderTest
{
  protected:
    static constexpr char kUniformBlockFS[] = R"(#version 300 es
precision mediump float;
uniform Block
{
    vec4 color;
};
out vec4 fragColor;
void main()
{
    fragColor = color;
})";

    // Uses |program|, a program of kUniformBlockFS whose block is at the uniform buffer binding 0,
    // with a vertex buffer of the left and the right quads.
    void setUpUniformBlockProgram(GLuint program, GLuint vertexBuffer)
    {
        glUseProgram(program);
        GLint positionLocation = glGetAttribLocation(program, essl3_shaders::PositionAttrib());
        ASSERT_NE(positionLocation, -1);
        GLuint blockIndex = glGetUniformBlockIndex(program, "Block");
        ASSERT_NE(blockIndex, GL_INVALID_INDEX);
        glUniformBlockBinding(program, blockIndex, 0);

        glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
        glBufferData(GL_ARRAY_BUFFER, sizeof(kLeftRightQuads), kLeftRightQuads.data(),
                     GL_STATIC_DRAW);
        bindVertexBuffer(vertexBuffer, positionLocation);
    }

    // Draws the left half with the color of a uniform buffer of blue at the binding 0, runs
    // |update| with the uniform buffer, and draws the right half, which expects |rightColor|.
    void testUniformBufferUpdateBetweenDraws(
        const std::function<void(GLuint program, GLuint buffer)> &update,
        const GLColor &rightColor)
    {
        ANGLE_GL_PROGRAM(program, essl3_shaders::vs::Simple(), kUniformBlockFS);
        GLBuffer vertexBuffer;
        setUpUniformBlockProgram(program, vertexBuffer);

        const angle::Vector4 kBlue = GLColor::blue.toNormalizedVector();
        GLBuffer uniformBuffer;
        glBindBuffer(GL_UNIFORM_BUFFER, uniformBuffer);
        glBufferData(GL_UNIFORM_BUFFER, sizeof(kBlue), kBlue.data(), GL_DYNAMIC_DRAW);
        glBindBufferBase(GL_UNIFORM_BUFFER, 0, uniformBuffer);
        glDrawArrays(GL_TRIANGLES, 0, 6);

        update(program, uniformBuffer);
        glDrawArrays(GL_TRIANGLES, 6, 6);
        ASSERT_GL_NO_ERROR();

        expectHalves(GLColor::blue, rightColor);
    }
};

// Tests glBufferSubData of a uniform buffer between two draws to the same framebuffer.
TEST_P(BufferUpdateOrderTestES3, UniformBufferSubDataBetweenDraws)
{
    testUniformBufferUpdateBetweenDraws(
        [](GLuint, GLuint) {
            const angle::Vector4 kRed = GLColor::red.toNormalizedVector();
            glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(kRed), kRed.data());
        },
        GLColor::red);
}

// Tests a glBufferSubData of a uniform buffer whose offset and size are not multiples of 4 between
// two draws. It writes the green component of the color.
TEST_P(BufferUpdateOrderTestES3, UniformBufferUnalignedSubDataBetweenDraws)
{
    testUniformBufferUpdateBetweenDraws(
        [](GLuint, GLuint) {
            const GLfloat kOne = 1.0f;
            const std::array<GLubyte, sizeof(kOne)> bytes =
                std::bit_cast<std::array<GLubyte, sizeof(kOne)>>(kOne);
            glBufferSubData(GL_UNIFORM_BUFFER, sizeof(GLfloat), 1, bytes.data());
            glBufferSubData(GL_UNIFORM_BUFFER, sizeof(GLfloat) + 1, 3, bytes.data() + 1);
        },
        GLColor::cyan);
}

// Tests glBufferData of the same size of a uniform buffer between two draws to the same
// framebuffer.
TEST_P(BufferUpdateOrderTestES3, UniformBufferDataBetweenDraws)
{
    testUniformBufferUpdateBetweenDraws(
        [](GLuint, GLuint) {
            const angle::Vector4 kRed = GLColor::red.toNormalizedVector();
            glBufferData(GL_UNIFORM_BUFFER, sizeof(kRed), kRed.data(), GL_DYNAMIC_DRAW);
        },
        GLColor::red);
}

// Tests glBufferData of another size of a uniform buffer between two draws to the same framebuffer.
TEST_P(BufferUpdateOrderTestES3, UniformBufferDataOtherSizeBetweenDraws)
{
    testUniformBufferUpdateBetweenDraws(
        [](GLuint, GLuint) {
            std::array<angle::Vector4, 64> colors;
            colors.fill(GLColor::green.toNormalizedVector());
            colors[0] = GLColor::red.toNormalizedVector();
            glBufferData(GL_UNIFORM_BUFFER, sizeof(colors), colors.data(), GL_DYNAMIC_DRAW);
        },
        GLColor::red);
}

// Tests glBufferData of a uniform buffer between two draws, with a draw to another framebuffer in
// between, which is in another render pass on the backends that use render passes.
TEST_P(BufferUpdateOrderTestES3, UniformBufferDataBetweenDrawsInOtherRenderPass)
{
    OtherFramebuffer other;
    GLBuffer vertexBuffer;
    testUniformBufferUpdateBetweenDraws(
        [&](GLuint program, GLuint) {
            drawToOtherFramebuffer(&other);
            setUpUniformBlockProgram(program, vertexBuffer);
            const angle::Vector4 kRed = GLColor::red.toNormalizedVector();
            glBufferData(GL_UNIFORM_BUFFER, sizeof(kRed), kRed.data(), GL_DYNAMIC_DRAW);
        },
        GLColor::red);
}

// Tests binding another uniform buffer to the binding of the block between two draws.
TEST_P(BufferUpdateOrderTestES3, UniformBufferBindingChangeBetweenDraws)
{
    GLBuffer redBuffer;
    testUniformBufferUpdateBetweenDraws(
        [&](GLuint, GLuint) {
            const angle::Vector4 kRed = GLColor::red.toNormalizedVector();
            glBindBuffer(GL_UNIFORM_BUFFER, redBuffer);
            glBufferData(GL_UNIFORM_BUFFER, sizeof(kRed), kRed.data(), GL_DYNAMIC_DRAW);
            glBindBufferBase(GL_UNIFORM_BUFFER, 0, redBuffer);
        },
        GLColor::red);
}

// Tests binding another range of the uniform buffer to the binding of the block between two draws.
TEST_P(BufferUpdateOrderTestES3, UniformBufferRangeChangeBetweenDraws)
{
    testUniformBufferUpdateBetweenDraws(
        [](GLuint, GLuint buffer) {
            GLint alignment = 0;
            glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &alignment);
            ASSERT_GT(alignment, 0);
            std::vector<angle::Vector4> colors(
                2 * std::max<size_t>(1, alignment / sizeof(angle::Vector4)),
                GLColor::green.toNormalizedVector());
            const size_t redIndex = alignment / sizeof(angle::Vector4);
            colors[redIndex]      = GLColor::red.toNormalizedVector();
            glBufferData(GL_UNIFORM_BUFFER, colors.size() * sizeof(angle::Vector4), colors.data(),
                         GL_DYNAMIC_DRAW);
            glBindBufferRange(GL_UNIFORM_BUFFER, 0, buffer, alignment, sizeof(angle::Vector4));
        },
        GLColor::red);
}

// Tests changing the uniform buffer binding of the block between two draws.
TEST_P(BufferUpdateOrderTestES3, UniformBlockBindingChangeBetweenDraws)
{
    GLBuffer redBuffer;
    testUniformBufferUpdateBetweenDraws(
        [&](GLuint program, GLuint) {
            const angle::Vector4 kRed = GLColor::red.toNormalizedVector();
            glBindBuffer(GL_UNIFORM_BUFFER, redBuffer);
            glBufferData(GL_UNIFORM_BUFFER, sizeof(kRed), kRed.data(), GL_DYNAMIC_DRAW);
            glBindBufferBase(GL_UNIFORM_BUFFER, 1, redBuffer);
            glUniformBlockBinding(program, glGetUniformBlockIndex(program, "Block"), 1);
        },
        GLColor::red);
}

// Tests glCopyBufferSubData to a vertex buffer between two draws to the same framebuffer.
TEST_P(BufferUpdateOrderTestES3, CopyBufferSubDataBetweenDraws)
{
    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kLeftQuad), kLeftQuad.data(), GL_DYNAMIC_DRAW);
    bindVertexBuffer(vertexBuffer);
    setColor(GLColor::blue);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    GLBuffer sourceBuffer;
    glBindBuffer(GL_COPY_READ_BUFFER, sourceBuffer);
    glBufferData(GL_COPY_READ_BUFFER, sizeof(kRightQuad), kRightQuad.data(), GL_STATIC_DRAW);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_ARRAY_BUFFER, 0, 0, sizeof(kRightQuad));
    setColor(GLColor::red);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    ASSERT_GL_NO_ERROR();

    expectHalves(GLColor::blue, GLColor::red);
}

// Tests glBufferSubData of the source of a glCopyBufferSubData after the copy. The copy reads the
// data from before the update.
TEST_P(BufferUpdateOrderTestES3, CopyBufferSubDataThenBufferSubDataOfSource)
{
    GLBuffer sourceBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, sourceBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kRightQuad), kRightQuad.data(), GL_DYNAMIC_DRAW);

    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kEmptyQuad), kEmptyQuad.data(), GL_DYNAMIC_DRAW);
    bindVertexBuffer(vertexBuffer);
    setColor(GLColor::blue);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glBindBuffer(GL_COPY_READ_BUFFER, sourceBuffer);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_ARRAY_BUFFER, 0, 0, sizeof(kRightQuad));
    glBufferSubData(GL_COPY_READ_BUFFER, 0, sizeof(kLeftQuad), kLeftQuad.data());
    setColor(GLColor::red);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    bindVertexBuffer(sourceBuffer);
    setColor(GLColor::green);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    ASSERT_GL_NO_ERROR();

    expectHalves(GLColor::green, GLColor::red);
}

class BufferDataTest1gbLimit : public BufferDataTest
{};

// Allocating >1gb should generate an INVALID_OPERATION when LimitMaxBufferSizeTo1gb is enabled.
TEST_P(BufferDataTest1gbLimit, ErrorGeneratedOnLargeAllocation)
{
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    EXPECT_GL_NO_ERROR();

    // First make sure a small allocation works
    glBufferData(GL_ARRAY_BUFFER, (1 << 10) + 1, nullptr, GL_STATIC_DRAW);
    EXPECT_GL_NO_ERROR();

    // >1gb should fail.
    glBufferData(GL_ARRAY_BUFFER, (1 << 30) + 1, nullptr, GL_STATIC_DRAW);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // glCopyBufferSubData can't be tested because a source buffer > 1gb cannot be created.

    if (EnsureGLExtensionEnabled("GL_EXT_buffer_storage"))
    {
        glBufferStorageEXT(GL_ARRAY_BUFFER, (1 << 30) + 1, nullptr, 0);
        EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    }
}

ANGLE_INSTANTIATE_TEST_ES2(BufferDataTest);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(BufferSubDataTest);
ANGLE_INSTANTIATE_TEST_COMBINE_1(BufferSubDataTest,
                                 BufferSubDataTestPrint,
                                 testing::Bool(),
                                 ANGLE_ALL_TEST_PLATFORMS_ES3,
                                 ES3_VULKAN().enable(Feature::PreferCPUForBufferSubData));

// Test reading back ranges of a buffer with glMapBufferRange(GL_MAP_READ_BIT), at offsets and sizes
// that are not multiples of 4, after the buffer is used by a draw and written by glBufferSubData.
TEST_P(BufferDataTestES3, MapBufferRangeRead)
{
    const std::vector<uint8_t> data = MakePattern(64, 1);
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, data.size(), data.data(), GL_STATIC_DRAW);
    EXPECT_EQ(data, ReadBufferRange(GL_ARRAY_BUFFER, 0, 64));

    // A draw that reads the buffer.
    glUseProgram(mProgram);
    glVertexAttribPointer(mAttribLocation, 1, GL_UNSIGNED_BYTE, GL_FALSE, 4, nullptr);
    glEnableVertexAttribArray(mAttribLocation);
    drawQuad(mProgram, "position", 0.5f);
    glDisableVertexAttribArray(mAttribLocation);
    // drawQuad() can change the binding of GL_ARRAY_BUFFER.
    glBindBuffer(GL_ARRAY_BUFFER, buffer);

    const std::vector<uint8_t> range = ReadBufferRange(GL_ARRAY_BUFFER, 3, 9);
    EXPECT_EQ(std::vector<uint8_t>(data.begin() + 3, data.begin() + 12), range);

    const std::vector<uint8_t> update = {200, 201, 202};
    glBufferSubData(GL_ARRAY_BUFFER, 5, update.size(), update.data());
    std::vector<uint8_t> expected = data;
    std::copy(update.begin(), update.end(), expected.begin() + 5);
    EXPECT_EQ(expected, ReadBufferRange(GL_ARRAY_BUFFER, 0, 64));
    EXPECT_EQ(std::vector<uint8_t>(expected.begin() + 1, expected.begin() + 8),
              ReadBufferRange(GL_ARRAY_BUFFER, 1, 7));
    ASSERT_GL_NO_ERROR();
}

// Test that the bytes of a range mapped for writing that the application doesn't write, and those
// outside of the range, keep their contents (the OpenGL ES 3.0 specification, section 2.10.3).
TEST_P(BufferDataTestES3, MapBufferRangeWritePreservesContents)
{
    const std::vector<uint8_t> data = MakePattern(32, 10);
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, data.size(), data.data(), GL_DYNAMIC_DRAW);

    for (GLbitfield access : {GL_MAP_WRITE_BIT, GL_MAP_WRITE_BIT | GL_MAP_READ_BIT})
    {
        uint8_t *mapped = static_cast<uint8_t *>(glMapBufferRange(GL_ARRAY_BUFFER, 5, 11, access));
        ASSERT_NE(nullptr, mapped);
        if (access & GL_MAP_READ_BIT)
        {
            EXPECT_EQ(data[5], mapped[0]);
            EXPECT_EQ(data[15], mapped[10]);
        }
        mapped[0]  = 100;
        mapped[3]  = 103;
        mapped[10] = 110;
        EXPECT_GL_TRUE(glUnmapBuffer(GL_ARRAY_BUFFER));

        std::vector<uint8_t> expected = data;
        expected[5]                   = 100;
        expected[8]                   = 103;
        expected[15]                  = 110;
        EXPECT_EQ(expected, ReadBufferRange(GL_ARRAY_BUFFER, 0, 32)) << "access " << access;
        glBufferSubData(GL_ARRAY_BUFFER, 0, data.size(), data.data());
    }
    ASSERT_GL_NO_ERROR();
}

// Test mapping with GL_MAP_INVALIDATE_RANGE_BIT and GL_MAP_INVALIDATE_BUFFER_BIT, which write the
// whole range, and keep the contents outside of the range for GL_MAP_INVALIDATE_RANGE_BIT.
TEST_P(BufferDataTestES3, MapBufferRangeInvalidate)
{
    const std::vector<uint8_t> data = MakePattern(40, 50);
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, data.size(), data.data(), GL_DYNAMIC_DRAW);

    uint8_t *mapped = static_cast<uint8_t *>(
        glMapBufferRange(GL_ARRAY_BUFFER, 6, 10, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT));
    ASSERT_NE(nullptr, mapped);
    memset(mapped, 7, 10);
    EXPECT_GL_TRUE(glUnmapBuffer(GL_ARRAY_BUFFER));
    std::vector<uint8_t> expected = data;
    std::fill(expected.begin() + 6, expected.begin() + 16, 7);
    EXPECT_EQ(expected, ReadBufferRange(GL_ARRAY_BUFFER, 0, 40));

    // The contents outside of the range are undefined after GL_MAP_INVALIDATE_BUFFER_BIT.
    mapped = static_cast<uint8_t *>(
        glMapBufferRange(GL_ARRAY_BUFFER, 20, 13, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT));
    ASSERT_NE(nullptr, mapped);
    memset(mapped, 9, 13);
    EXPECT_GL_TRUE(glUnmapBuffer(GL_ARRAY_BUFFER));
    EXPECT_EQ(std::vector<uint8_t>(13, 9), ReadBufferRange(GL_ARRAY_BUFFER, 20, 13));
    ASSERT_GL_NO_ERROR();
}

// Test that the flushed ranges of a mapping with GL_MAP_FLUSH_EXPLICIT_BIT are written, and that
// the bytes that are not modified keep their contents.
TEST_P(BufferDataTestES3, MapBufferRangeFlushExplicit)
{
    const std::vector<uint8_t> data = MakePattern(24, 30);
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, data.size(), data.data(), GL_DYNAMIC_DRAW);

    uint8_t *mapped = static_cast<uint8_t *>(
        glMapBufferRange(GL_ARRAY_BUFFER, 2, 20, GL_MAP_WRITE_BIT | GL_MAP_FLUSH_EXPLICIT_BIT));
    ASSERT_NE(nullptr, mapped);
    mapped[1] = 201;
    mapped[2] = 202;
    mapped[9] = 209;
    glFlushMappedBufferRange(GL_ARRAY_BUFFER, 1, 2);
    glFlushMappedBufferRange(GL_ARRAY_BUFFER, 9, 1);
    EXPECT_GL_TRUE(glUnmapBuffer(GL_ARRAY_BUFFER));
    ASSERT_GL_NO_ERROR();

    std::vector<uint8_t> expected = data;
    expected[3]                   = 201;
    expected[4]                   = 202;
    expected[11]                  = 209;
    EXPECT_EQ(expected, ReadBufferRange(GL_ARRAY_BUFFER, 0, 24));
}

// Test that a draw before a mapping with GL_MAP_UNSYNCHRONIZED_BIT reads the earlier contents, and
// a draw after reads the contents that the mapping writes.
TEST_P(BufferDataTestES3, MapBufferRangeWriteBetweenDraws)
{
    constexpr char kVS[] = R"(#version 300 es
in vec4 position;
in vec4 color;
out vec4 vColor;
void main()
{
    gl_Position = position;
    vColor = color;
})";
    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
in vec4 vColor;
out vec4 color;
void main()
{
    color = vColor;
})";
    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);
    const GLint colorLoc = glGetAttribLocation(program, "color");
    ASSERT_NE(-1, colorLoc);

    const std::array<GLColor, 6> red = {GLColor::red, GLColor::red, GLColor::red,
                                        GLColor::red, GLColor::red, GLColor::red};
    GLBuffer colorBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, colorBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(red), red.data(), GL_DYNAMIC_DRAW);
    glVertexAttribPointer(colorLoc, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);
    glEnableVertexAttribArray(colorLoc);

    const int w = getWindowWidth();
    const int h = getWindowHeight();
    for (GLbitfield extraAccess :
         {0u, static_cast<GLbitfield>(GL_MAP_UNSYNCHRONIZED_BIT | GL_MAP_INVALIDATE_RANGE_BIT)})
    {
        glClearColor(0, 0, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_SCISSOR_TEST);
        glScissor(0, 0, w / 2, h);
        drawQuad(program, "position", 0.5f);

        // drawQuad() can change the binding of GL_ARRAY_BUFFER.
        glBindBuffer(GL_ARRAY_BUFFER, colorBuffer);
        void *mapped =
            glMapBufferRange(GL_ARRAY_BUFFER, 0, sizeof(red), GL_MAP_WRITE_BIT | extraAccess);
        ASSERT_NE(nullptr, mapped);
        const std::array<GLColor, 6> green = {GLColor::green, GLColor::green, GLColor::green,
                                              GLColor::green, GLColor::green, GLColor::green};
        memcpy(mapped, green.data(), sizeof(green));
        EXPECT_GL_TRUE(glUnmapBuffer(GL_ARRAY_BUFFER));

        glScissor(w / 2, 0, w - w / 2, h);
        drawQuad(program, "position", 0.5f);
        glDisable(GL_SCISSOR_TEST);
        ASSERT_GL_NO_ERROR();
        // With GL_MAP_UNSYNCHRONIZED_BIT, the earlier draw that uses the buffer may read the new
        // contents.
        if (extraAccess == 0)
        {
            EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
        }
        EXPECT_PIXEL_COLOR_EQ(w - 1, h - 1, GLColor::green);

        glBindBuffer(GL_ARRAY_BUFFER, colorBuffer);
        glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(red), red.data());
    }
}

// Test writing the indices of a draw with a mapping of the element array buffer, and mapping a
// buffer that is larger than 64 KB while a draw uses it.
TEST_P(BufferDataTestES3, MapBufferRangeIndicesAndLargeBuffer)
{
    ANGLE_GL_PROGRAM(program, essl3_shaders::vs::Simple(), essl3_shaders::fs::Green());
    glUseProgram(program);
    const GLint positionLoc = glGetAttribLocation(program, essl3_shaders::PositionAttrib());

    // The positions of a quad at the end of a large buffer.
    constexpr size_t kLargeSize       = 256 * 1024;
    const std::array<GLfloat, 8> quad = {-1, -1, 1, -1, -1, 1, 1, 1};
    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, kLargeSize, nullptr, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(positionLoc, 2, GL_FLOAT, GL_FALSE, 0,
                          reinterpret_cast<const void *>(kLargeSize - sizeof(quad)));
    glEnableVertexAttribArray(positionLoc);
    void *mapped = glMapBufferRange(GL_ARRAY_BUFFER, kLargeSize - sizeof(quad), sizeof(quad),
                                    GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT);
    ASSERT_NE(nullptr, mapped);
    memcpy(mapped, quad.data(), sizeof(quad));
    EXPECT_GL_TRUE(glUnmapBuffer(GL_ARRAY_BUFFER));

    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, 6 * sizeof(GLushort), nullptr, GL_DYNAMIC_DRAW);
    GLushort *indices = static_cast<GLushort *>(
        glMapBufferRange(GL_ELEMENT_ARRAY_BUFFER, 0, 6 * sizeof(GLushort), GL_MAP_WRITE_BIT));
    ASSERT_NE(nullptr, indices);
    const std::array<GLushort, 6> kIndices = {0, 1, 2, 2, 1, 3};
    memcpy(indices, kIndices.data(), sizeof(kIndices));
    EXPECT_GL_TRUE(glUnmapBuffer(GL_ELEMENT_ARRAY_BUFFER));

    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);

    // Map the large buffer again while the draw uses it, and draw with the new positions.
    const std::array<GLfloat, 8> leftQuad = {-1, -1, 0, -1, -1, 1, 0, 1};
    mapped = glMapBufferRange(GL_ARRAY_BUFFER, kLargeSize - sizeof(quad), sizeof(quad),
                              GL_MAP_WRITE_BIT);
    ASSERT_NE(nullptr, mapped);
    memcpy(mapped, leftQuad.data(), sizeof(leftQuad));
    EXPECT_GL_TRUE(glUnmapBuffer(GL_ARRAY_BUFFER));
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() - 1, 0, GLColor::blue);
}

// Test that a draw before a mapping that writes a range at an offset and of a size that are not
// multiples of 4 reads the earlier contents, that a draw after reads the written contents, and that
// the bytes around the range keep their contents, with and without an unaligned glBufferSubData
// before the mapping, with the invalidation of the range and with explicit flushes, for a small
// buffer and for one larger than 64 KB. An unaligned glBufferSubData after the mapping keeps the
// written contents.
TEST_P(BufferDataTestES3, MapBufferRangeUnalignedWriteBetweenDraws)
{
    constexpr char kVS[] = R"(#version 300 es
in vec4 position;
in vec4 color;
out vec4 vColor;
void main()
{
    gl_Position = position;
    vColor = color;
})";
    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
in vec4 vColor;
out vec4 color;
void main()
{
    color = vColor;
})";
    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);
    const GLint colorLoc = glGetAttribLocation(program, "color");
    ASSERT_NE(-1, colorLoc);

    std::array<GLColor, 6> black;
    black.fill(GLColor::black);
    std::array<GLColor, 6> green;
    green.fill(GLColor::green);
    const uint8_t *greenBytes = reinterpret_cast<const uint8_t *>(green.data());
    const std::vector<uint8_t> greenData(greenBytes, greenBytes + sizeof(green));
    // The first and the last two bytes of the colors are the same in black and in green, so the
    // mapping writes the bytes 1 to 21 only.
    constexpr GLintptr kMapOffset   = 1;
    constexpr GLsizeiptr kMapLength = 21;

    const int w = getWindowWidth();
    const int h = getWindowHeight();
    for (size_t bufferSize : {sizeof(black), static_cast<size_t>(128 * 1024)})
    {
        for (bool unalignedWriteFirst : {false, true})
        {
            for (GLbitfield access :
                 {static_cast<GLbitfield>(GL_MAP_WRITE_BIT),
                  static_cast<GLbitfield>(GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT),
                  static_cast<GLbitfield>(GL_MAP_WRITE_BIT | GL_MAP_FLUSH_EXPLICIT_BIT)})
            {
                SCOPED_TRACE(testing::Message()
                             << "bufferSize " << bufferSize << " unalignedWriteFirst "
                             << unalignedWriteFirst << " access " << access);
                GLBuffer colorBuffer;
                glBindBuffer(GL_ARRAY_BUFFER, colorBuffer);
                glBufferData(GL_ARRAY_BUFFER, bufferSize, nullptr, GL_DYNAMIC_DRAW);
                glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(black), black.data());
                if (unalignedWriteFirst)
                {
                    // The green and blue channels of the first color are zero already.
                    const std::array<uint8_t, 2> zeros = {0, 0};
                    glBufferSubData(GL_ARRAY_BUFFER, 1, zeros.size(), zeros.data());
                }
                glVertexAttribPointer(colorLoc, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);
                glEnableVertexAttribArray(colorLoc);

                glClearColor(0, 0, 1, 1);
                glClear(GL_COLOR_BUFFER_BIT);
                glEnable(GL_SCISSOR_TEST);
                glScissor(0, 0, w / 2, h);
                drawQuad(program, "position", 0.5f);

                // drawQuad() can change the binding of GL_ARRAY_BUFFER.
                glBindBuffer(GL_ARRAY_BUFFER, colorBuffer);
                uint8_t *mapped = static_cast<uint8_t *>(
                    glMapBufferRange(GL_ARRAY_BUFFER, kMapOffset, kMapLength, access));
                ASSERT_NE(nullptr, mapped);
                memcpy(mapped, greenBytes + kMapOffset, kMapLength);
                if (access & GL_MAP_FLUSH_EXPLICIT_BIT)
                {
                    glFlushMappedBufferRange(GL_ARRAY_BUFFER, 0, kMapLength);
                }
                EXPECT_GL_TRUE(glUnmapBuffer(GL_ARRAY_BUFFER));

                glScissor(w / 2, 0, w - w / 2, h);
                drawQuad(program, "position", 0.5f);
                glDisable(GL_SCISSOR_TEST);
                ASSERT_GL_NO_ERROR();
                EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::black);
                EXPECT_PIXEL_COLOR_EQ(w - 1, h - 1, GLColor::green);

                glBindBuffer(GL_ARRAY_BUFFER, colorBuffer);
                EXPECT_EQ(greenData, ReadBufferRange(GL_ARRAY_BUFFER, 0, sizeof(green)));
                if (bufferSize > sizeof(green))
                {
                    EXPECT_EQ(std::vector<uint8_t>(8, 0),
                              ReadBufferRange(GL_ARRAY_BUFFER, sizeof(green), 8));
                }

                // An unaligned write of the green channel of the last color, which is 255 already.
                const uint8_t greenChannel = 255;
                glBufferSubData(GL_ARRAY_BUFFER, sizeof(green) - 3, 1, &greenChannel);
                EXPECT_EQ(greenData, ReadBufferRange(GL_ARRAY_BUFFER, 0, sizeof(green)));
                glClear(GL_COLOR_BUFFER_BIT);
                drawQuad(program, "position", 0.5f);
                ASSERT_GL_NO_ERROR();
                EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
                EXPECT_PIXEL_COLOR_EQ(w - 1, h - 1, GLColor::green);
                glDisableVertexAttribArray(colorLoc);
            }
        }
    }
}

// Test unaligned writes with glBufferSubData after a mapping of a range for reading, for writing at
// an offset and of a size that are multiples of 4, and that are not, and after mappings of the
// whole buffer, for reading, for writing with GL_MAP_INVALIDATE_BUFFER_BIT, and for both. The
// writes keep the contents that the mapping leaves in the bytes around them, as the contents of
// the buffer read with a mapping and copied to another buffer with glCopyBufferSubData show.
TEST_P(BufferDataTestES3, MapBufferRangeThenUnalignedBufferSubData)
{
    const std::vector<uint8_t> data = MakePattern(32, 1);
    struct Mapping
    {
        GLintptr offset;
        GLsizeiptr length;
        GLbitfield access;
    };
    for (const Mapping &mapping : {Mapping{3, 10, GL_MAP_READ_BIT}, Mapping{4, 8, GL_MAP_WRITE_BIT},
                                   Mapping{5, 9, GL_MAP_WRITE_BIT}, Mapping{0, 32, GL_MAP_READ_BIT},
                                   Mapping{0, 32, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT},
                                   Mapping{0, 32, GL_MAP_READ_BIT | GL_MAP_WRITE_BIT}})
    {
        SCOPED_TRACE(testing::Message() << "offset " << mapping.offset << " length "
                                        << mapping.length << " access " << mapping.access);
        GLBuffer buffer;
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glBufferData(GL_ARRAY_BUFFER, data.size(), data.data(), GL_DYNAMIC_DRAW);
        std::vector<uint8_t> expected = data;

        uint8_t *mapped = static_cast<uint8_t *>(
            glMapBufferRange(GL_ARRAY_BUFFER, mapping.offset, mapping.length, mapping.access));
        ASSERT_NE(nullptr, mapped);
        if (mapping.access & GL_MAP_READ_BIT)
        {
            EXPECT_EQ(std::vector<uint8_t>(data.begin() + mapping.offset,
                                           data.begin() + mapping.offset + mapping.length),
                      std::vector<uint8_t>(mapped, mapped + mapping.length));
        }
        if (mapping.access & GL_MAP_WRITE_BIT)
        {
            memset(mapped, 200, mapping.length);
            std::fill(expected.begin() + mapping.offset,
                      expected.begin() + mapping.offset + mapping.length, 200);
        }
        EXPECT_GL_TRUE(glUnmapBuffer(GL_ARRAY_BUFFER));

        const std::vector<uint8_t> update = {100, 101, 102, 103, 104, 105};
        glBufferSubData(GL_ARRAY_BUFFER, 2, 3, update.data());
        std::copy(update.begin(), update.begin() + 3, expected.begin() + 2);
        glBufferSubData(GL_ARRAY_BUFFER, 13, 6, update.data());
        std::copy(update.begin(), update.end(), expected.begin() + 13);
        ASSERT_GL_NO_ERROR();
        EXPECT_EQ(expected, ReadBufferRange(GL_ARRAY_BUFFER, 0, 32));

        GLBuffer copy;
        glBindBuffer(GL_COPY_WRITE_BUFFER, copy);
        glBufferData(GL_COPY_WRITE_BUFFER, data.size(), nullptr, GL_DYNAMIC_DRAW);
        glCopyBufferSubData(GL_ARRAY_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 32);
        ASSERT_GL_NO_ERROR();
        EXPECT_EQ(expected, ReadBufferRange(GL_COPY_WRITE_BUFFER, 0, 32));
    }
}

// Test the errors of glMapBufferRange and of the use of a mapped buffer.
TEST_P(BufferDataTestES3, MapBufferRangeErrors)
{
    const std::vector<uint8_t> data = MakePattern(16, 0);
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, data.size(), data.data(), GL_DYNAMIC_DRAW);

    // GL_MAP_READ_BIT with an invalidation or GL_MAP_UNSYNCHRONIZED_BIT.
    EXPECT_EQ(nullptr, glMapBufferRange(GL_ARRAY_BUFFER, 0, 4,
                                        GL_MAP_READ_BIT | GL_MAP_INVALIDATE_RANGE_BIT));
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    EXPECT_EQ(nullptr,
              glMapBufferRange(GL_ARRAY_BUFFER, 0, 4, GL_MAP_READ_BIT | GL_MAP_UNSYNCHRONIZED_BIT));
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    // GL_MAP_FLUSH_EXPLICIT_BIT without GL_MAP_WRITE_BIT.
    EXPECT_EQ(nullptr,
              glMapBufferRange(GL_ARRAY_BUFFER, 0, 4, GL_MAP_READ_BIT | GL_MAP_FLUSH_EXPLICIT_BIT));
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    // A range outside of the buffer, and a range of zero bytes.
    EXPECT_EQ(nullptr, glMapBufferRange(GL_ARRAY_BUFFER, 8, 9, GL_MAP_READ_BIT));
    EXPECT_GL_ERROR(GL_INVALID_VALUE);
    EXPECT_EQ(nullptr, glMapBufferRange(GL_ARRAY_BUFFER, 0, 0, GL_MAP_READ_BIT));
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // Mapping a mapped buffer, and drawing with it.
    ASSERT_NE(nullptr, glMapBufferRange(GL_ARRAY_BUFFER, 0, 16, GL_MAP_WRITE_BIT));
    EXPECT_EQ(nullptr, glMapBufferRange(GL_ARRAY_BUFFER, 0, 4, GL_MAP_READ_BIT));
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    glUseProgram(mProgram);
    glVertexAttribPointer(mAttribLocation, 1, GL_UNSIGNED_BYTE, GL_FALSE, 4, nullptr);
    glEnableVertexAttribArray(mAttribLocation);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    glDisableVertexAttribArray(mAttribLocation);
    EXPECT_GL_TRUE(glUnmapBuffer(GL_ARRAY_BUFFER));
    EXPECT_GL_FALSE(glUnmapBuffer(GL_ARRAY_BUFFER));
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // The failed mappings didn't change the contents.
    EXPECT_EQ(data, ReadBufferRange(GL_ARRAY_BUFFER, 0, 16));
}

// Test glCopyBufferSubData between buffers at offsets and sizes that are not multiples of 4, and
// that are.
TEST_P(BufferDataTestES3, CopyBufferSubDataOffsets)
{
    const std::vector<uint8_t> srcData = MakePattern(32, 100);
    const std::vector<uint8_t> dstData = MakePattern(32, 1);
    struct Copy
    {
        GLintptr srcOffset;
        GLintptr dstOffset;
        GLsizeiptr size;
    };
    for (const Copy &copy : {Copy{0, 0, 32}, Copy{4, 8, 16}, Copy{1, 3, 7}, Copy{2, 2, 5},
                             Copy{4, 1, 4}, Copy{31, 0, 1}, Copy{0, 0, 0}})
    {
        GLBuffer src;
        GLBuffer dst;
        glBindBuffer(GL_COPY_READ_BUFFER, src);
        glBufferData(GL_COPY_READ_BUFFER, srcData.size(), srcData.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_COPY_WRITE_BUFFER, dst);
        glBufferData(GL_COPY_WRITE_BUFFER, dstData.size(), dstData.data(), GL_STATIC_DRAW);
        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, copy.srcOffset,
                            copy.dstOffset, copy.size);
        ASSERT_GL_NO_ERROR();

        std::vector<uint8_t> expected = dstData;
        std::copy(srcData.begin() + copy.srcOffset, srcData.begin() + copy.srcOffset + copy.size,
                  expected.begin() + copy.dstOffset);
        EXPECT_EQ(expected, ReadBufferRange(GL_COPY_WRITE_BUFFER, 0, 32))
            << copy.srcOffset << " " << copy.dstOffset << " " << copy.size;
        EXPECT_EQ(srcData, ReadBufferRange(GL_COPY_READ_BUFFER, 0, 32));
    }
}

// Test glCopyBufferSubData within a buffer, between ranges that don't overlap, and the error of
// the ranges that overlap (the OpenGL ES 3.0 specification, section 2.10.5).
TEST_P(BufferDataTestES3, CopyBufferSubDataSameBuffer)
{
    const std::vector<uint8_t> data = MakePattern(48, 1);
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBindBuffer(GL_COPY_READ_BUFFER, buffer);
    for (bool aligned : {true, false})
    {
        glBufferData(GL_ARRAY_BUFFER, data.size(), data.data(), GL_STATIC_DRAW);
        const GLintptr srcOffset = aligned ? 0 : 1;
        const GLintptr dstOffset = aligned ? 24 : 21;
        const GLsizeiptr size    = aligned ? 16 : 19;
        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_ARRAY_BUFFER, srcOffset, dstOffset, size);
        ASSERT_GL_NO_ERROR();
        std::vector<uint8_t> expected = data;
        std::copy(data.begin() + srcOffset, data.begin() + srcOffset + size,
                  expected.begin() + dstOffset);
        EXPECT_EQ(expected, ReadBufferRange(GL_ARRAY_BUFFER, 0, 48)) << "aligned " << aligned;

        // Overlapping ranges.
        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_ARRAY_BUFFER, 0, 8, 12);
        EXPECT_GL_ERROR(GL_INVALID_VALUE);
        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_ARRAY_BUFFER, 5, 5, 1);
        EXPECT_GL_ERROR(GL_INVALID_VALUE);
        EXPECT_EQ(expected, ReadBufferRange(GL_ARRAY_BUFFER, 0, 48)) << "aligned " << aligned;
    }
}

// Test that a draw before glCopyBufferSubData reads the earlier contents of the destination, and
// a draw after reads the copied contents, for a destination that glBufferData specifies without
// data, and for one that an unaligned glBufferSubData writes after the copy.
TEST_P(BufferDataTestES3, CopyBufferSubDataBetweenDraws)
{
    constexpr char kVS[] = R"(#version 300 es
in vec4 position;
in vec4 color;
out vec4 vColor;
void main()
{
    gl_Position = position;
    vColor = color;
})";
    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
in vec4 vColor;
out vec4 color;
void main()
{
    color = vColor;
})";
    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);
    const GLint colorLoc = glGetAttribLocation(program, "color");
    ASSERT_NE(-1, colorLoc);

    const std::vector<GLColor> red(6, GLColor::red);
    const std::vector<GLColor> green(6, GLColor::green);
    GLBuffer greenBuffer;
    glBindBuffer(GL_COPY_READ_BUFFER, greenBuffer);
    glBufferData(GL_COPY_READ_BUFFER, green.size() * sizeof(GLColor), green.data(), GL_STATIC_DRAW);

    const int w = getWindowWidth();
    const int h = getWindowHeight();
    for (bool withoutData : {false, true})
    {
        GLBuffer colorBuffer;
        glBindBuffer(GL_ARRAY_BUFFER, colorBuffer);
        glBufferData(GL_ARRAY_BUFFER, red.size() * sizeof(GLColor),
                     withoutData ? nullptr : red.data(), GL_DYNAMIC_DRAW);
        if (withoutData)
        {
            glBufferSubData(GL_ARRAY_BUFFER, 0, red.size() * sizeof(GLColor), red.data());
        }
        glVertexAttribPointer(colorLoc, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);
        glEnableVertexAttribArray(colorLoc);

        glClearColor(0, 0, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_SCISSOR_TEST);
        glScissor(0, 0, w / 2, h);
        drawQuad(program, "position", 0.5f);
        // drawQuad() can change the binding of GL_ARRAY_BUFFER.
        glBindBuffer(GL_ARRAY_BUFFER, colorBuffer);
        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_ARRAY_BUFFER, 0, 0,
                            green.size() * sizeof(GLColor));
        glScissor(w / 2, 0, w - w / 2, h);
        drawQuad(program, "position", 0.5f);
        glDisable(GL_SCISSOR_TEST);
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
        EXPECT_PIXEL_COLOR_EQ(w - 1, h - 1, GLColor::green);

        // An unaligned write after the copy keeps the copied bytes around it.
        glBindBuffer(GL_ARRAY_BUFFER, colorBuffer);
        const uint8_t blue = 255;
        glBufferSubData(GL_ARRAY_BUFFER, 2, 1, &blue);
        std::vector<uint8_t> expected(green.size() * sizeof(GLColor));
        memcpy(expected.data(), green.data(), expected.size());
        expected[2] = blue;
        EXPECT_EQ(expected, ReadBufferRange(GL_ARRAY_BUFFER, 0, expected.size()));
    }
}

// Test the errors of glCopyBufferSubData with a mapped buffer and with ranges outside of the
// buffers.
TEST_P(BufferDataTestES3, CopyBufferSubDataErrors)
{
    const std::vector<uint8_t> data = MakePattern(16, 0);
    GLBuffer src;
    GLBuffer dst;
    glBindBuffer(GL_COPY_READ_BUFFER, src);
    glBufferData(GL_COPY_READ_BUFFER, data.size(), data.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_COPY_WRITE_BUFFER, dst);
    glBufferData(GL_COPY_WRITE_BUFFER, data.size(), nullptr, GL_STATIC_DRAW);

    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 8, 0, 9);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, -1, 4);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);

    ASSERT_NE(nullptr, glMapBufferRange(GL_COPY_READ_BUFFER, 0, 4, GL_MAP_READ_BIT));
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 4);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    EXPECT_GL_TRUE(glUnmapBuffer(GL_COPY_READ_BUFFER));

    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 16);
    ASSERT_GL_NO_ERROR();
    EXPECT_EQ(data, ReadBufferRange(GL_COPY_WRITE_BUFFER, 0, 16));
}

// Test that glCopyBufferSubData from a pixel unpack buffer copies the contents that the buffer has
// before the writes that follow the copy, and that these writes reach the buffer:
// glBufferSubData of two ranges, glBufferData, and glMapBufferRange with and without
// GL_MAP_INVALIDATE_RANGE_BIT.
TEST_P(BufferDataTestES3, CopyBufferSubDataThenWriteOfPixelUnpackSource)
{
    enum class Write
    {
        BufferSubData,
        BufferData,
        MapBufferRange,
        MapBufferRangeInvalidate,
    };
    const std::vector<uint8_t> data   = MakePattern(16, 1);
    const std::vector<uint8_t> update = MakePattern(16, 101);
    for (Write write : {Write::BufferSubData, Write::BufferData, Write::MapBufferRange,
                        Write::MapBufferRangeInvalidate})
    {
        SCOPED_TRACE(static_cast<int>(write));
        GLBuffer unpackBuffer;
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
        glBufferData(GL_PIXEL_UNPACK_BUFFER, data.size(), data.data(), GL_STATIC_DRAW);
        GLBuffer arrayBuffer;
        glBindBuffer(GL_ARRAY_BUFFER, arrayBuffer);
        glBufferData(GL_ARRAY_BUFFER, data.size(), nullptr, GL_STATIC_DRAW);
        glCopyBufferSubData(GL_PIXEL_UNPACK_BUFFER, GL_ARRAY_BUFFER, 0, 0, data.size());

        std::vector<uint8_t> expected = data;
        switch (write)
        {
            case Write::BufferSubData:
                glBufferSubData(GL_PIXEL_UNPACK_BUFFER, 0, 4, update.data());
                glBufferSubData(GL_PIXEL_UNPACK_BUFFER, 8, 4, update.data() + 8);
                std::copy(update.begin(), update.begin() + 4, expected.begin());
                std::copy(update.begin() + 8, update.begin() + 12, expected.begin() + 8);
                break;
            case Write::BufferData:
                glBufferData(GL_PIXEL_UNPACK_BUFFER, update.size(), update.data(), GL_STATIC_DRAW);
                expected = update;
                break;
            case Write::MapBufferRange:
            case Write::MapBufferRangeInvalidate:
            {
                const GLbitfield access =
                    GL_MAP_WRITE_BIT |
                    (write == Write::MapBufferRangeInvalidate ? GL_MAP_INVALIDATE_RANGE_BIT : 0);
                void *mapped = glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 4, 8, access);
                ASSERT_NE(nullptr, mapped);
                memcpy(mapped, update.data() + 4, 8);
                EXPECT_GL_TRUE(glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER));
                std::copy(update.begin() + 4, update.begin() + 12, expected.begin() + 4);
                break;
            }
        }
        ASSERT_GL_NO_ERROR();

        EXPECT_EQ(data, ReadBufferRange(GL_ARRAY_BUFFER, 0, data.size()));
        EXPECT_EQ(expected, ReadBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, data.size()));
        ASSERT_GL_NO_ERROR();
    }
}

// Test that glCopyBufferSubData from a pixel unpack buffer copies the contents that the buffer has
// before a later glCopyBufferSubData to it, and that the later copy reaches the buffer.
TEST_P(BufferDataTestES3, CopyBufferSubDataThenCopyToPixelUnpackSource)
{
    const std::vector<uint8_t> data   = MakePattern(16, 1);
    const std::vector<uint8_t> update = MakePattern(16, 101);
    GLBuffer unpackBuffer;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, data.size(), data.data(), GL_STATIC_DRAW);
    GLBuffer arrayBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, arrayBuffer);
    glBufferData(GL_ARRAY_BUFFER, data.size(), nullptr, GL_STATIC_DRAW);
    GLBuffer updateBuffer;
    glBindBuffer(GL_COPY_READ_BUFFER, updateBuffer);
    glBufferData(GL_COPY_READ_BUFFER, update.size(), update.data(), GL_STATIC_DRAW);

    glCopyBufferSubData(GL_PIXEL_UNPACK_BUFFER, GL_ARRAY_BUFFER, 0, 0, data.size());
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_PIXEL_UNPACK_BUFFER, 4, 4, 8);
    ASSERT_GL_NO_ERROR();

    std::vector<uint8_t> expected = data;
    std::copy(update.begin() + 4, update.begin() + 12, expected.begin() + 4);
    EXPECT_EQ(data, ReadBufferRange(GL_ARRAY_BUFFER, 0, data.size()));
    EXPECT_EQ(expected, ReadBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, data.size()));
    ASSERT_GL_NO_ERROR();
}

// Test that glBufferSubData of a pixel pack buffer after glCopyBufferSubData to it replaces the
// copied contents of the range that it writes.
TEST_P(BufferDataTestES3, CopyBufferSubDataThenBufferSubDataOfPixelPackDestination)
{
    const std::vector<uint8_t> data   = MakePattern(16, 1);
    const std::vector<uint8_t> copied = MakePattern(16, 51);
    const std::vector<uint8_t> update = MakePattern(8, 101);
    GLBuffer packBuffer;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, packBuffer);
    glBufferData(GL_PIXEL_PACK_BUFFER, data.size(), data.data(), GL_STATIC_READ);
    GLBuffer sourceBuffer;
    glBindBuffer(GL_COPY_READ_BUFFER, sourceBuffer);
    glBufferData(GL_COPY_READ_BUFFER, copied.size(), copied.data(), GL_STATIC_DRAW);

    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_PIXEL_PACK_BUFFER, 0, 0, copied.size());
    glBufferSubData(GL_PIXEL_PACK_BUFFER, 4, update.size(), update.data());
    ASSERT_GL_NO_ERROR();

    std::vector<uint8_t> expected = copied;
    std::copy(update.begin(), update.end(), expected.begin() + 4);
    EXPECT_EQ(expected, ReadBufferRange(GL_PIXEL_PACK_BUFFER, 0, data.size()));
    ASSERT_GL_NO_ERROR();
}

// Test that a buffer whose data store glBufferData specifies on GL_COPY_READ_BUFFER or
// GL_COPY_WRITE_BUFFER can be used as a uniform buffer.
TEST_P(BufferDataTestES3, BufferDataOnCopyTargetThenUniformBuffer)
{
    constexpr char kFS[] = R"(#version 300 es
precision highp float;
uniform Block { vec4 color; } block;
out vec4 color;
void main()
{
    color = block.color;
})";
    ANGLE_GL_PROGRAM(blockProgram, essl3_shaders::vs::Simple(), kFS);
    const GLuint blockIndex = glGetUniformBlockIndex(blockProgram, "Block");
    ASSERT_NE(GL_INVALID_INDEX, blockIndex);
    glUniformBlockBinding(blockProgram, blockIndex, 0);

    const std::array<GLfloat, 4> green = {0, 1, 0, 1};
    for (GLenum target : {GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER})
    {
        SCOPED_TRACE(target);
        GLBuffer buffer;
        glBindBuffer(target, buffer);
        glBufferData(target, sizeof(green), green.data(), GL_STATIC_DRAW);
        glBindBufferBase(GL_UNIFORM_BUFFER, 0, buffer);

        glClearColor(1, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        drawQuad(blockProgram, essl3_shaders::PositionAttrib(), 0.5f);
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
    }
}

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(BufferDataTestES3);
ANGLE_INSTANTIATE_TEST_ES3_AND(BufferDataTestES3,
                               ES3_VULKAN().enable(Feature::PreferCPUForBufferSubData),
                               ES3_METAL().enable(Feature::ForceBufferGPUStorage));

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(BufferStorageTestES3);
ANGLE_INSTANTIATE_TEST_ES3_AND(BufferStorageTestES3,
                               ES3_VULKAN().enable(Feature::AllocateNonZeroMemory));

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(IndexedBufferCopyTest);
ANGLE_INSTANTIATE_TEST_ES3(IndexedBufferCopyTest);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(BufferStorageTestES3Threaded);
ANGLE_INSTANTIATE_TEST_ES3(BufferStorageTestES3Threaded);

ANGLE_INSTANTIATE_TEST_ES2_AND_ES3(BufferUpdateOrderTest);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(BufferUpdateOrderTestES3);
ANGLE_INSTANTIATE_TEST_ES3(BufferUpdateOrderTestES3);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(BufferDataTest1gbLimit);
ANGLE_INSTANTIATE_TEST(BufferDataTest1gbLimit,
                       ES2_OPENGL().enable(Feature::LimitMaxBufferSizeTo1gb),
                       ES3_OPENGL().enable(Feature::LimitMaxBufferSizeTo1gb));
#ifdef _WIN64

// Test a bug where an integer overflow bug could trigger a crash in D3D.
// The test uses 8 buffers with a size just under 0x2000000 to overflow max uint
// (with the internal D3D rounding to 16-byte values) and trigger the bug.
// Only handle this bug on 64-bit Windows for now. Harder to repro on 32-bit.
class BufferDataOverflowTest : public ANGLETest<>
{
  protected:
    BufferDataOverflowTest() {}
};

// See description above.
TEST_P(BufferDataOverflowTest, VertexBufferIntegerOverflow)
{
    // These values are special, to trigger the rounding bug.
    unsigned int numItems       = 0x7FFFFFE;
    constexpr GLsizei bufferCnt = 8;

    std::vector<GLBuffer> buffers(bufferCnt);

    std::stringstream vertexShaderStr;

    for (GLsizei bufferIndex = 0; bufferIndex < bufferCnt; ++bufferIndex)
    {
        vertexShaderStr << "attribute float attrib" << bufferIndex << ";\n";
    }

    vertexShaderStr << "attribute vec2 position;\n"
                       "varying float v_attrib;\n"
                       "void main() {\n"
                       "  gl_Position = vec4(position, 0, 1);\n"
                       "  v_attrib = 0.0;\n";

    for (GLsizei bufferIndex = 0; bufferIndex < bufferCnt; ++bufferIndex)
    {
        vertexShaderStr << "v_attrib += attrib" << bufferIndex << ";\n";
    }

    vertexShaderStr << "}";

    constexpr char kFS[] =
        "varying highp float v_attrib;\n"
        "void main() {\n"
        "  gl_FragColor = vec4(v_attrib, 0, 0, 1);\n"
        "}";

    ANGLE_GL_PROGRAM(program, vertexShaderStr.str().c_str(), kFS);
    glUseProgram(program);

    std::vector<GLfloat> data(numItems, 1.0f);

    for (GLsizei bufferIndex = 0; bufferIndex < bufferCnt; ++bufferIndex)
    {
        glBindBuffer(GL_ARRAY_BUFFER, buffers[bufferIndex]);
        glBufferData(GL_ARRAY_BUFFER, numItems * sizeof(float), &data[0], GL_DYNAMIC_DRAW);

        std::stringstream attribNameStr;
        attribNameStr << "attrib" << bufferIndex;

        GLint attribLocation = glGetAttribLocation(program, attribNameStr.str().c_str());
        ASSERT_NE(-1, attribLocation);

        glVertexAttribPointer(attribLocation, 1, GL_FLOAT, GL_FALSE, 4, nullptr);
        glEnableVertexAttribArray(attribLocation);
    }

    GLint positionLocation = glGetAttribLocation(program, "position");
    ASSERT_NE(-1, positionLocation);
    glDisableVertexAttribArray(positionLocation);
    glVertexAttrib2f(positionLocation, 1.0f, 1.0f);

    EXPECT_GL_NO_ERROR();
    glDrawArrays(GL_TRIANGLES, 0, numItems);
    EXPECT_GL_ERROR(GL_OUT_OF_MEMORY);

    // Test that a small draw still works.
    for (GLsizei bufferIndex = 0; bufferIndex < bufferCnt; ++bufferIndex)
    {
        std::stringstream attribNameStr;
        attribNameStr << "attrib" << bufferIndex;
        GLint attribLocation = glGetAttribLocation(program, attribNameStr.str().c_str());
        ASSERT_NE(-1, attribLocation);
        glDisableVertexAttribArray(attribLocation);
    }

    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_GL_ERROR(GL_NO_ERROR);
}

// Tests a D3D11 streaming vertex buffer out-of-bounds write vulnerability.
// It requires a buffer of at least 2GB to allow two sub-allocations
// to sum to > 4 GB, wrapping a 32-bit unsigned integer addition
// However, with current ANGLE impl, since we have a hard limit:
// kMaximumBufferSizeHardLimit = std::numeric_limits<UINT>::max() >> 1
// The first glDrawArrays will return GL_OUT_OF_MEMORY
// This test could be useful in case we increase kMaximumBufferSizeHardLimit
// in the future
TEST_P(BufferDataOverflowTest, StreamingBufferReservationWrap)
{
    ANGLE_SKIP_TEST_IF(!IsD3D11());

    constexpr char kVS[] = R"(#version 300 es
layout(location = 0) in vec4 attrib0;
layout(location = 1) in vec4 attrib1;
out vec4 v;
void main()
{
    v = attrib0 + attrib1;
    gl_Position = vec4(0, 0, 0, 1);
})";

    constexpr char kFS[] = R"(#version 300 es
precision highp float;
in vec4 v;
out vec4 color;
void main()
{
    color = v;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    // 4-byte packed input (GL_INT_2_10_10_10_REV) that converts to 16-byte
    // DXGI_FORMAT_R32G32B32A32_FLOAT on the D3D11 CPU conversion path
    // angle::FormatID::R10G10B10A2_SSCALED
    constexpr GLenum kAttribType = GL_INT_2_10_10_10_REV;
    constexpr GLsizei kSrcStride = 4;

    // Count for Draw 1 to allocate the ~2.235 GB buffer (DstStride = 16)
    constexpr GLsizei kGrowCount = 150000000;
    // Count for Draw 2 to set up a ~1.863 GB stale reservation
    constexpr GLsizei kPoisonCount = 125000000;
    // Count for Draw 3 (~95.367 MB) to trigger the out-of-bounds write
    constexpr GLsizei kSmallCount = 6250000;

    // Size of source buffer for 150M vertices (150M * 4 bytes = ~572.205 MB)
    constexpr GLsizeiptr kBigSrcBytes = static_cast<GLsizeiptr>(kGrowCount) * kSrcStride;
    // A small 16-byte source buffer
    constexpr GLsizeiptr kTinySrcBytes = 16;

    GLBuffer bigBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, bigBuffer);
    glBufferData(GL_ARRAY_BUFFER, kBigSrcBytes, nullptr, GL_DYNAMIC_DRAW);
    ANGLE_SKIP_TEST_IF(glGetError() == GL_OUT_OF_MEMORY);

    GLBuffer tinyBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, tinyBuffer);
    glBufferData(GL_ARRAY_BUFFER, kTinySrcBytes, nullptr, GL_DYNAMIC_DRAW);
    ASSERT_GL_NO_ERROR();

    glBindBuffer(GL_ARRAY_BUFFER, bigBuffer);
    glVertexAttribPointer(0, 4, kAttribType, GL_FALSE, kSrcStride, nullptr);
    glEnableVertexAttribArray(0);
    glDisableVertexAttribArray(1);

    // Grow the streaming buffer and advance its write position to the end
    // 150M vertices at 16 bytes allocates a ~2.235 GB backend buffer
    glDrawArrays(GL_POINTS, 0, kGrowCount);
    ANGLE_SKIP_TEST_IF(glGetError() == GL_OUT_OF_MEMORY);

    // Request a draw for 125M vertices.
    // - Attribute 0 requests ~1.863 GB. The addition mWritePosition (~2.235 GB) + size (~1.863 GB)
    //   wraps 32-bit uint to ~100.16 MB, bypassing buffer discard. mReservedSpace becomes ~1.863 GB
    // - Attribute 1 points to a tiny buffer, triggering GL_INVALID_OPERATION and aborting
    //   the draw early, which leaves mReservedSpace stale at ~1.863 GB
    glBindBuffer(GL_ARRAY_BUFFER, tinyBuffer);
    glVertexAttribPointer(1, 4, kAttribType, GL_FALSE, kSrcStride, nullptr);
    glEnableVertexAttribArray(1);

    glDrawArrays(GL_POINTS, 0, kPoisonCount);
    GLenum poisonError = glGetError();
    ANGLE_SKIP_TEST_IF(poisonError == GL_OUT_OF_MEMORY);
    EXPECT_EQ(static_cast<GLenum>(GL_INVALID_OPERATION), poisonError);

    // Issue a valid small draw (~95.367 MB).
    // The stale ~1.863 GB reservation is added to the ~95.367 MB, requesting ~1.956 GB
    // The addition mWritePosition (~2.235 GB) + size (~1.956 GB) wraps again to ~195.53 MB,
    // bypassing discard. The write occurs past the buffer end (offset ~2.235 GB)
    glDisableVertexAttribArray(1);
    glDrawArrays(GL_POINTS, 0, kSmallCount);
    EXPECT_GL_NO_ERROR();

    glDrawArrays(GL_POINTS, 0, 3);
    EXPECT_GL_NO_ERROR();
}

// Tests a security bug in our CopyBufferSubData validation (integer overflow).
TEST_P(BufferDataOverflowTest, CopySubDataValidation)
{
    GLBuffer readBuffer, writeBuffer;

    glBindBuffer(GL_COPY_READ_BUFFER, readBuffer);
    glBindBuffer(GL_COPY_WRITE_BUFFER, writeBuffer);

    constexpr int bufSize = 100;

    glBufferData(GL_COPY_READ_BUFFER, bufSize, nullptr, GL_STATIC_DRAW);
    glBufferData(GL_COPY_WRITE_BUFFER, bufSize, nullptr, GL_STATIC_DRAW);

    GLintptr big = std::numeric_limits<GLintptr>::max() - bufSize + 90;

    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, big, 0, 50);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);

    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, big, 50);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);
}

ANGLE_INSTANTIATE_TEST_ES3(BufferDataOverflowTest);

#endif  // _WIN64
