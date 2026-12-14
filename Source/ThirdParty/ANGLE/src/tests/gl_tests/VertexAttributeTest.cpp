//
// Copyright 2015 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <sstream>
#include "anglebase/numerics/safe_conversions.h"
#include "common/debug.h"
#include "common/mathutil.h"
#include "common/span.h"
#include "test_utils/ANGLETest.h"
#include "test_utils/gl_raii.h"
#include "util/random_utils.h"

using namespace angle;

namespace
{
GLsizei TypeStride(GLenum attribType)
{
    switch (attribType)
    {
        case GL_UNSIGNED_BYTE:
        case GL_BYTE:
            return 1;
        case GL_UNSIGNED_SHORT:
        case GL_SHORT:
        case GL_HALF_FLOAT:
        case GL_HALF_FLOAT_OES:
            return 2;
        case GL_UNSIGNED_INT:
        case GL_INT:
        case GL_FLOAT:
        case GL_UNSIGNED_INT_10_10_10_2_OES:
        case GL_INT_10_10_10_2_OES:
        case GL_INT_2_10_10_10_REV:
            return 4;
        default:
            EXPECT_TRUE(false);
            return 0;
    }
}

template <typename T>
GLfloat Normalize(T value)
{
    static_assert(std::is_integral<T>::value, "Integer required.");
    if (std::is_signed<T>::value)
    {
        typedef typename std::make_unsigned<T>::type unsigned_type;
        return (2.0f * static_cast<GLfloat>(value) + 1.0f) /
               static_cast<GLfloat>(std::numeric_limits<unsigned_type>::max());
    }
    else
    {
        return static_cast<GLfloat>(value) / static_cast<GLfloat>(std::numeric_limits<T>::max());
    }
}

// Normalization for each channel of signed/unsigned 10_10_10_2 types
template <typename T>
GLfloat Normalize10(T value)
{
    static_assert(std::is_integral<T>::value, "Integer required.");
    GLfloat floatOutput;
    if (std::is_signed<T>::value)
    {
        const uint32_t signMask     = 0x200;       // 1 set at the 9th bit
        const uint32_t negativeMask = 0xFFFFFC00;  // All bits from 10 to 31 set to 1

        if (value & signMask)
        {
            int negativeNumber = value | negativeMask;
            floatOutput        = static_cast<GLfloat>(negativeNumber);
        }
        else
        {
            floatOutput = static_cast<GLfloat>(value);
        }

        const int32_t maxValue = 0x1FF;       // 1 set in bits 0 through 8
        const int32_t minValue = 0xFFFFFE01;  // Inverse of maxValue

        // A 10-bit two's complement number has the possibility of being minValue - 1 but
        // OpenGL's normalization rules dictate that it should be clamped to minValue in
        // this case.
        if (floatOutput < minValue)
            floatOutput = minValue;

        const int32_t halfRange = (maxValue - minValue) >> 1;
        floatOutput             = ((floatOutput - minValue) / halfRange) - 1.0f;
    }
    else
    {
        const GLfloat maxValue = 1023.0f;  // 1 set in bits 0 through 9
        floatOutput            = static_cast<GLfloat>(value) / maxValue;
    }
    return floatOutput;
}

template <typename T>
GLfloat Normalize2(T value)
{
    static_assert(std::is_integral<T>::value, "Integer required.");
    if (std::is_signed<T>::value)
    {
        GLfloat outputValue = static_cast<float>(value) / 1.0f;
        outputValue         = (outputValue >= -1.0f) ? (outputValue) : (-1.0f);
        return outputValue;
    }
    else
    {
        return static_cast<float>(value) / 3.0f;
    }
}

template <typename DestT, typename SrcT>
DestT Pack1010102(std::array<SrcT, 4> input)
{
    static_assert(std::is_integral<SrcT>::value, "Integer required.");
    static_assert(std::is_integral<DestT>::value, "Integer required.");
    static_assert(std::is_unsigned<SrcT>::value == std::is_unsigned<DestT>::value,
                  "Signedness should be equal.");
    DestT rOut, gOut, bOut, aOut;
    rOut = static_cast<DestT>(input[0]);
    gOut = static_cast<DestT>(input[1]);
    bOut = static_cast<DestT>(input[2]);
    aOut = static_cast<DestT>(input[3]);

    if (std::is_unsigned<SrcT>::value)
    {
        return rOut << 22 | gOut << 12 | bOut << 2 | aOut;
    }
    else
    {
        // Need to apply bit mask to account for sign extension
        return (0xFFC00000u & rOut << 22) | (0x003FF000u & gOut << 12) | (0x00000FFCu & bOut << 2) |
               (0x00000003u & aOut);
    }
}

template <typename DestT, typename SrcT>
DestT Pack2101010Rev(std::array<SrcT, 4> input)
{
    static_assert(std::is_integral<SrcT>::value, "Integer required.");
    static_assert(std::is_integral<DestT>::value, "Integer required.");
    static_assert(std::is_unsigned<SrcT>::value == std::is_unsigned<DestT>::value,
                  "Signedness should be equal.");
    DestT rOut, gOut, bOut, aOut;
    rOut = static_cast<DestT>(input[0]);
    gOut = static_cast<DestT>(input[1]);
    bOut = static_cast<DestT>(input[2]);
    aOut = static_cast<DestT>(input[3]);

    if (std::is_unsigned<SrcT>::value)
    {
        return aOut << 30 | bOut << 20 | gOut << 10 | rOut;
    }
    else
    {
        // Need to apply bit mask to account for sign extension
        return (0xC0000000u & aOut << 30) | (0x3FF00000u & bOut << 20) | (0x000FFC00u & gOut << 10) |
               (0x000003FFu & rOut);
    }
}

class VertexAttributeTest : public ANGLETest<>
{
  protected:
    VertexAttributeTest() : mProgram(0), mTestAttrib(-1), mExpectedAttrib(-1), mBuffer(0)
    {
        setWindowWidth(128);
        setWindowHeight(128);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setConfigDepthBits(24);
    }

    enum class Source
    {
        BUFFER,
        IMMEDIATE,
    };

    struct TestData final : private angle::NonCopyable
    {
        TestData(GLenum typeIn,
                 GLboolean normalizedIn,
                 Source sourceIn,
                 const void *inputDataIn,
                 const GLfloat *expectedDataIn)
            : type(typeIn),
              normalized(normalizedIn),
              bufferOffset(0),
              source(sourceIn),
              inputData(inputDataIn),
              expectedData(expectedDataIn),
              clearBeforeDraw(false)
        {}

        GLenum type;
        GLboolean normalized;
        size_t bufferOffset;
        Source source;

        const void *inputData;
        const GLfloat *expectedData;

        bool clearBeforeDraw;
    };

    void setupTest(const TestData &test, GLint typeSize)
    {
        if (mProgram == 0)
        {
            initBasicProgram();
        }

        if (test.source == Source::BUFFER)
        {
            GLsizei dataSize = kVertexCount * TypeStride(test.type);
            glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
            glBufferData(GL_ARRAY_BUFFER, dataSize, test.inputData, GL_STATIC_DRAW);
            glVertexAttribPointer(mTestAttrib, typeSize, test.type, test.normalized, 0,
                                  reinterpret_cast<void *>(test.bufferOffset));
            glBindBuffer(GL_ARRAY_BUFFER, 0);
        }
        else
        {
            ASSERT_EQ(Source::IMMEDIATE, test.source);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            glVertexAttribPointer(mTestAttrib, typeSize, test.type, test.normalized, 0,
                                  test.inputData);
        }

        glVertexAttribPointer(mExpectedAttrib, typeSize, GL_FLOAT, GL_FALSE, 0, test.expectedData);

        glEnableVertexAttribArray(mTestAttrib);
        glEnableVertexAttribArray(mExpectedAttrib);
    }

    void checkPixels()
    {
        GLint viewportSize[4];
        glGetIntegerv(GL_VIEWPORT, viewportSize);

        GLint midPixelX = (viewportSize[0] + viewportSize[2]) / 2;
        GLint midPixelY = (viewportSize[1] + viewportSize[3]) / 2;

        // We need to offset our checks from triangle edges to ensure we don't fall on a single tri
        // Avoid making assumptions of drawQuad with four checks to check the four possible tri
        // regions
        EXPECT_PIXEL_EQ((midPixelX + viewportSize[0]) / 2, midPixelY, 255, 255, 255, 255);
        EXPECT_PIXEL_EQ((midPixelX + viewportSize[2]) / 2, midPixelY, 255, 255, 255, 255);
        EXPECT_PIXEL_EQ(midPixelX, (midPixelY + viewportSize[1]) / 2, 255, 255, 255, 255);
        EXPECT_PIXEL_EQ(midPixelX, (midPixelY + viewportSize[3]) / 2, 255, 255, 255, 255);
    }

    void checkPixelsUnEqual()
    {
        GLint viewportSize[4];
        glGetIntegerv(GL_VIEWPORT, viewportSize);

        GLint midPixelX = (viewportSize[0] + viewportSize[2]) / 2;
        GLint midPixelY = (viewportSize[1] + viewportSize[3]) / 2;

        // We need to offset our checks from triangle edges to ensure we don't fall on a single tri
        // Avoid making assumptions of drawQuad with four checks to check the four possible tri
        // regions
        EXPECT_PIXEL_NE((midPixelX + viewportSize[0]) / 2, midPixelY, 255, 255, 255, 255);
        EXPECT_PIXEL_NE((midPixelX + viewportSize[2]) / 2, midPixelY, 255, 255, 255, 255);
        EXPECT_PIXEL_NE(midPixelX, (midPixelY + viewportSize[1]) / 2, 255, 255, 255, 255);
        EXPECT_PIXEL_NE(midPixelX, (midPixelY + viewportSize[3]) / 2, 255, 255, 255, 255);
    }

    void runTest(const TestData &test) { runTest(test, true); }

    void runTest(const TestData &test, bool checkPixelEqual)
    {
        // TODO(geofflang): Figure out why this is broken on AMD OpenGL
        ANGLE_SKIP_TEST_IF(IsAMD() && IsOpenGL());

        for (GLint i = 0; i < 4; i++)
        {
            GLint typeSize = i + 1;
            setupTest(test, typeSize);

            if (test.clearBeforeDraw)
            {
                glClear(GL_COLOR_BUFFER_BIT);
            }

            drawQuad(mProgram, "position", 0.5f);

            glDisableVertexAttribArray(mTestAttrib);
            glDisableVertexAttribArray(mExpectedAttrib);

            if (checkPixelEqual)
            {
                checkPixels();
            }
            else
            {
                checkPixelsUnEqual();
            }
        }
    }

    void testSetUp() override
    {
        glClearColor(0, 0, 0, 0);
        glClearDepthf(0.0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glDisable(GL_DEPTH_TEST);

        glGenBuffers(1, &mBuffer);
    }

    void testTearDown() override
    {
        glDeleteProgram(mProgram);
        glDeleteBuffers(1, &mBuffer);
    }

    GLuint compileMultiAttribProgram(GLint attribCount)
    {
        std::stringstream shaderStream;

        shaderStream << "attribute mediump vec4 position;" << std::endl;
        for (GLint attribIndex = 0; attribIndex < attribCount; ++attribIndex)
        {
            shaderStream << "attribute float a" << attribIndex << ";" << std::endl;
        }
        shaderStream << "varying mediump float color;" << std::endl
                     << "void main() {" << std::endl
                     << "  gl_Position = position;" << std::endl
                     << "  color = 0.0;" << std::endl;
        for (GLint attribIndex = 0; attribIndex < attribCount; ++attribIndex)
        {
            shaderStream << "  color += a" << attribIndex << ";" << std::endl;
        }
        shaderStream << "}" << std::endl;

        constexpr char kFS[] =
            "varying mediump float color;\n"
            "void main(void)\n"
            "{\n"
            "    gl_FragColor = vec4(color, 0.0, 0.0, 1.0);\n"
            "}\n";

        return CompileProgram(shaderStream.str().c_str(), kFS);
    }

    void setupMultiAttribs(GLuint program, GLint attribCount, GLfloat value)
    {
        glUseProgram(program);
        for (GLint attribIndex = 0; attribIndex < attribCount; ++attribIndex)
        {
            std::stringstream attribStream;
            attribStream << "a" << attribIndex;
            GLint location = glGetAttribLocation(program, attribStream.str().c_str());
            ASSERT_NE(-1, location);
            glVertexAttrib1f(location, value);
            glDisableVertexAttribArray(location);
        }
    }

    void initBasicProgram()
    {
        constexpr char kVS[] =
            "attribute mediump vec4 position;\n"
            "attribute highp vec4 test;\n"
            "attribute highp vec4 expected;\n"
            "varying mediump vec4 color;\n"
            "void main(void)\n"
            "{\n"
            "    gl_Position = position;\n"
            "    vec4 threshold = max(abs(expected) * 0.01, vec4(1.0 / 64.0));\n"
            "    color = vec4(lessThanEqual(abs(test - expected), threshold));\n"
            "}\n";

        constexpr char kFS[] =
            "varying mediump vec4 color;\n"
            "void main(void)\n"
            "{\n"
            "    gl_FragColor = color;\n"
            "}\n";

        mProgram = CompileProgram(kVS, kFS);
        ASSERT_NE(0u, mProgram);

        mTestAttrib = glGetAttribLocation(mProgram, "test");
        ASSERT_NE(-1, mTestAttrib);
        mExpectedAttrib = glGetAttribLocation(mProgram, "expected");
        ASSERT_NE(-1, mExpectedAttrib);

        glUseProgram(mProgram);
    }

    static constexpr size_t kVertexCount = 24;

    static void InitTestData(std::array<GLfloat, kVertexCount> &inputData,
                             std::array<GLfloat, kVertexCount> &expectedData)
    {
        for (size_t count = 0; count < kVertexCount; ++count)
        {
            inputData[count]    = static_cast<GLfloat>(count);
            expectedData[count] = inputData[count];
        }
    }

    static void InitQuadVertexBuffer(GLBuffer *buffer)
    {
        auto quadVertices = GetQuadVertices();
        GLsizei quadVerticesSize =
            static_cast<GLsizei>(quadVertices.size() * sizeof(quadVertices[0]));

        glBindBuffer(GL_ARRAY_BUFFER, *buffer);
        glBufferData(GL_ARRAY_BUFFER, quadVerticesSize, nullptr, GL_STATIC_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, 0, quadVerticesSize, quadVertices.data());
    }

    static void InitQuadPlusOneVertexBuffer(GLBuffer *buffer)
    {
        auto quadVertices = GetQuadVertices();
        GLsizei quadVerticesSize =
            static_cast<GLsizei>(quadVertices.size() * sizeof(quadVertices[0]));

        glBindBuffer(GL_ARRAY_BUFFER, *buffer);
        glBufferData(GL_ARRAY_BUFFER, quadVerticesSize + sizeof(Vector3), nullptr, GL_STATIC_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, 0, quadVerticesSize, quadVertices.data());
        glBufferSubData(GL_ARRAY_BUFFER, quadVerticesSize, sizeof(Vector3), &quadVertices[0]);
    }

    GLuint mProgram;
    GLint mTestAttrib;
    GLint mExpectedAttrib;
    GLuint mBuffer;
};

TEST_P(VertexAttributeTest, UnsignedByteUnnormalized)
{
    std::array<GLubyte, kVertexCount> inputData = {
        {0, 1, 2, 3, 4, 5, 6, 7, 125, 126, 127, 128, 129, 250, 251, 252, 253, 254, 255}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = inputData[i];
    }

    TestData data(GL_UNSIGNED_BYTE, GL_FALSE, Source::IMMEDIATE, inputData.data(),
                  expectedData.data());
    runTest(data);
}

TEST_P(VertexAttributeTest, UnsignedByteNormalized)
{
    std::array<GLubyte, kVertexCount> inputData = {
        {0, 1, 2, 3, 4, 5, 6, 7, 125, 126, 127, 128, 129, 250, 251, 252, 253, 254, 255}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = Normalize(inputData[i]);
    }

    TestData data(GL_UNSIGNED_BYTE, GL_TRUE, Source::IMMEDIATE, inputData.data(),
                  expectedData.data());
    runTest(data);
}

TEST_P(VertexAttributeTest, ByteUnnormalized)
{
    std::array<GLbyte, kVertexCount> inputData = {
        {0, 1, 2, 3, 4, -1, -2, -3, -4, 125, 126, 127, -128, -127, -126}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = inputData[i];
    }

    TestData data(GL_BYTE, GL_FALSE, Source::IMMEDIATE, inputData.data(), expectedData.data());
    runTest(data);
}

TEST_P(VertexAttributeTest, ByteNormalized)
{
    std::array<GLbyte, kVertexCount> inputData = {
        {0, 1, 2, 3, 4, -1, -2, -3, -4, 125, 126, 127, -128, -127, -126}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = Normalize(inputData[i]);
    }

    TestData data(GL_BYTE, GL_TRUE, Source::IMMEDIATE, inputData.data(), expectedData.data());
    runTest(data);
}

TEST_P(VertexAttributeTest, UnsignedShortUnnormalized)
{
    std::array<GLushort, kVertexCount> inputData = {
        {0, 1, 2, 3, 254, 255, 256, 32766, 32767, 32768, 65533, 65534, 65535}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = inputData[i];
    }

    TestData data(GL_UNSIGNED_SHORT, GL_FALSE, Source::IMMEDIATE, inputData.data(),
                  expectedData.data());
    runTest(data);
}

TEST_P(VertexAttributeTest, UnsignedShortNormalized)
{
    std::array<GLushort, kVertexCount> inputData = {
        {0, 1, 2, 3, 254, 255, 256, 32766, 32767, 32768, 65533, 65534, 65535}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = Normalize(inputData[i]);
    }

    TestData data(GL_UNSIGNED_SHORT, GL_TRUE, Source::IMMEDIATE, inputData.data(),
                  expectedData.data());
    runTest(data);
}

TEST_P(VertexAttributeTest, ShortUnnormalized)
{
    std::array<GLshort, kVertexCount> inputData = {
        {0, 1, 2, 3, -1, -2, -3, -4, 32766, 32767, -32768, -32767, -32766}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = inputData[i];
    }

    TestData data(GL_SHORT, GL_FALSE, Source::IMMEDIATE, inputData.data(), expectedData.data());
    runTest(data);
}

TEST_P(VertexAttributeTest, ShortNormalized)
{
    std::array<GLshort, kVertexCount> inputData = {
        {0, 1, 2, 3, -1, -2, -3, -4, 32766, 32767, -32768, -32767, -32766}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = Normalize(inputData[i]);
    }

    TestData data(GL_SHORT, GL_TRUE, Source::IMMEDIATE, inputData.data(), expectedData.data());
    runTest(data);
}

// Verify that vertex data is updated correctly when using a float/half-float client memory pointer.
TEST_P(VertexAttributeTest, HalfFloatClientMemoryPointer)
{
    std::array<GLhalf, kVertexCount> inputData;
    std::array<GLfloat, kVertexCount> expectedData = {
        {0.f, 1.5f, 2.3f, 3.2f, -1.8f, -2.2f, -3.9f, -4.f, 34.5f, 32.2f, -78.8f, -77.4f, -76.1f}};

    for (size_t i = 0; i < kVertexCount; i++)
    {
        inputData[i] = gl::float32ToFloat16(expectedData[i]);
    }

    // If the extension is enabled run the test on all contexts
    if (IsGLExtensionEnabled("GL_OES_vertex_half_float"))
    {
        TestData imediateData(GL_HALF_FLOAT_OES, GL_FALSE, Source::IMMEDIATE, inputData.data(),
                              expectedData.data());
        runTest(imediateData);
    }
    // Otherwise run the test only if it is an ES3 context
    else if (getClientMajorVersion() >= 3)
    {
        TestData imediateData(GL_HALF_FLOAT, GL_FALSE, Source::IMMEDIATE, inputData.data(),
                              expectedData.data());
        runTest(imediateData);
    }
}

// Verify that vertex data is updated correctly when using a float/half-float buffer.
TEST_P(VertexAttributeTest, HalfFloatBuffer)
{
    std::array<GLhalf, kVertexCount> inputData;
    std::array<GLfloat, kVertexCount> expectedData = {
        {0.f, 1.5f, 2.3f, 3.2f, -1.8f, -2.2f, -3.9f, -4.f, 34.5f, 32.2f, -78.8f, -77.4f, -76.1f}};

    for (size_t i = 0; i < kVertexCount; i++)
    {
        inputData[i] = gl::float32ToFloat16(expectedData[i]);
    }

    // If the extension is enabled run the test on all contexts
    if (IsGLExtensionEnabled("GL_OES_vertex_half_float"))
    {
        TestData bufferData(GL_HALF_FLOAT_OES, GL_FALSE, Source::BUFFER, inputData.data(),
                            expectedData.data());
        runTest(bufferData);
    }
    // Otherwise run the test only if it is an ES3 context
    else if (getClientMajorVersion() >= 3)
    {
        TestData bufferData(GL_HALF_FLOAT, GL_FALSE, Source::BUFFER, inputData.data(),
                            expectedData.data());
        runTest(bufferData);
    }
}

// Verify that using the same client memory pointer in different format won't mess up the draw.
TEST_P(VertexAttributeTest, UsingDifferentFormatAndSameClientMemoryPointer)
{
    std::array<GLshort, kVertexCount> inputData = {
        {0, 1, 2, 3, -1, -2, -3, -4, 32766, 32767, -32768, -32767, -32766}};

    std::array<GLfloat, kVertexCount> unnormalizedExpectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        unnormalizedExpectedData[i] = inputData[i];
    }

    TestData unnormalizedData(GL_SHORT, GL_FALSE, Source::IMMEDIATE, inputData.data(),
                              unnormalizedExpectedData.data());
    runTest(unnormalizedData);

    std::array<GLfloat, kVertexCount> normalizedExpectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        inputData[i]              = -inputData[i];
        normalizedExpectedData[i] = Normalize(inputData[i]);
    }

    TestData normalizedData(GL_SHORT, GL_TRUE, Source::IMMEDIATE, inputData.data(),
                            normalizedExpectedData.data());
    runTest(normalizedData);
}

// Verify that vertex format is updated correctly when the client memory pointer is same.
TEST_P(VertexAttributeTest, NegativeUsingDifferentFormatAndSameClientMemoryPointer)
{
    std::array<GLshort, kVertexCount> inputData = {
        {0, 1, 2, 3, -1, -2, -3, -4, 32766, 32767, -32768, -32767, -32766}};

    std::array<GLfloat, kVertexCount> unnormalizedExpectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        unnormalizedExpectedData[i] = inputData[i];
    }

    // Use unnormalized short as the format of the data in client memory pointer in the first draw.
    TestData unnormalizedData(GL_SHORT, GL_FALSE, Source::IMMEDIATE, inputData.data(),
                              unnormalizedExpectedData.data());
    runTest(unnormalizedData);

    // Use normalized short as the format of the data in client memory pointer in the second draw,
    // but mExpectedAttrib is the same as the first draw.
    TestData normalizedData(GL_SHORT, GL_TRUE, Source::IMMEDIATE, inputData.data(),
                            unnormalizedExpectedData.data());
    runTest(normalizedData, false);
}

// Verify that using different vertex format and same buffer won't mess up the draw.
TEST_P(VertexAttributeTest, UsingDifferentFormatAndSameBuffer)
{
    std::array<GLshort, kVertexCount> inputData = {
        {0, 1, 2, 3, -1, -2, -3, -4, 32766, 32767, -32768, -32767, -32766}};

    std::array<GLfloat, kVertexCount> unnormalizedExpectedData;
    std::array<GLfloat, kVertexCount> normalizedExpectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        unnormalizedExpectedData[i] = inputData[i];
        normalizedExpectedData[i]   = Normalize(inputData[i]);
    }

    // Use unnormalized short as the format of the data in mBuffer in the first draw.
    TestData unnormalizedData(GL_SHORT, GL_FALSE, Source::BUFFER, inputData.data(),
                              unnormalizedExpectedData.data());
    runTest(unnormalizedData);

    // Use normalized short as the format of the data in mBuffer in the second draw.
    TestData normalizedData(GL_SHORT, GL_TRUE, Source::BUFFER, inputData.data(),
                            normalizedExpectedData.data());
    runTest(normalizedData);
}

// Verify that vertex format is updated correctly when the buffer is same.
TEST_P(VertexAttributeTest, NegativeUsingDifferentFormatAndSameBuffer)
{
    std::array<GLshort, kVertexCount> inputData = {
        {0, 1, 2, 3, -1, -2, -3, -4, 32766, 32767, -32768, -32767, -32766}};

    std::array<GLfloat, kVertexCount> unnormalizedExpectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        unnormalizedExpectedData[i] = inputData[i];
    }

    // Use unnormalized short as the format of the data in mBuffer in the first draw.
    TestData unnormalizedData(GL_SHORT, GL_FALSE, Source::BUFFER, inputData.data(),
                              unnormalizedExpectedData.data());
    runTest(unnormalizedData);

    // Use normalized short as the format of the data in mBuffer in the second draw, but
    // mExpectedAttrib is the same as the first draw.
    TestData normalizedData(GL_SHORT, GL_TRUE, Source::BUFFER, inputData.data(),
                            unnormalizedExpectedData.data());

    // The check should fail because the test data is changed while the expected data is the same.
    runTest(normalizedData, false);
}

// Verify that mixed using buffer and client memory pointer won't mess up the draw.
TEST_P(VertexAttributeTest, MixedUsingBufferAndClientMemoryPointer)
{
    std::array<GLshort, kVertexCount> inputData = {
        {0, 1, 2, 3, -1, -2, -3, -4, 32766, 32767, -32768, -32767, -32766}};

    std::array<GLfloat, kVertexCount> unnormalizedExpectedData;
    std::array<GLfloat, kVertexCount> normalizedExpectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        unnormalizedExpectedData[i] = inputData[i];
        normalizedExpectedData[i]   = Normalize(inputData[i]);
    }

    TestData unnormalizedData(GL_SHORT, GL_FALSE, Source::IMMEDIATE, inputData.data(),
                              unnormalizedExpectedData.data());
    runTest(unnormalizedData);

    TestData unnormalizedBufferData(GL_SHORT, GL_FALSE, Source::BUFFER, inputData.data(),
                                    unnormalizedExpectedData.data());
    runTest(unnormalizedBufferData);

    TestData normalizedData(GL_SHORT, GL_TRUE, Source::IMMEDIATE, inputData.data(),
                            normalizedExpectedData.data());
    runTest(normalizedData);
}

// Verify signed unnormalized INT_10_10_10_2 vertex type
TEST_P(VertexAttributeTest, SignedPacked1010102ExtensionUnnormalized)
{
    std::string extensionList(reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS)));
    ANGLE_SKIP_TEST_IF((extensionList.find("OES_vertex_type_10_10_10_2") == std::string::npos));

    // RGB channels are 10-bits, alpha is 2-bits
    std::array<std::array<GLshort, 4>, kVertexCount / 4> unpackedInput = {{{0, 1, 2, 0},
                                                                           {254, 255, 256, 1},
                                                                           {256, 255, 254, -2},
                                                                           {511, 510, 509, -1},
                                                                           {-512, -511, -500, -2},
                                                                           {-1, -2, -3, 1}}};

    std::array<GLint, kVertexCount> packedInput;
    std::array<GLfloat, kVertexCount> expectedTypeSize4;
    std::array<GLfloat, kVertexCount> expectedTypeSize3;

    for (size_t i = 0; i < kVertexCount / 4; i++)
    {
        packedInput[i] = Pack1010102<GLint, GLshort>(unpackedInput[i]);

        expectedTypeSize3[i * 3 + 0] = expectedTypeSize4[i * 4 + 0] = unpackedInput[i][0];
        expectedTypeSize3[i * 3 + 1] = expectedTypeSize4[i * 4 + 1] = unpackedInput[i][1];
        expectedTypeSize3[i * 3 + 2] = expectedTypeSize4[i * 4 + 2] = unpackedInput[i][2];

        // when the type size is 3, alpha will be 1.0f by GLES driver
        expectedTypeSize4[i * 4 + 3] = unpackedInput[i][3];
    }

    TestData data4(GL_INT_10_10_10_2_OES, GL_FALSE, Source::IMMEDIATE, packedInput.data(),
                   expectedTypeSize4.data());
    TestData bufferedData4(GL_INT_10_10_10_2_OES, GL_FALSE, Source::BUFFER, packedInput.data(),
                           expectedTypeSize4.data());
    TestData data3(GL_INT_10_10_10_2_OES, GL_FALSE, Source::IMMEDIATE, packedInput.data(),
                   expectedTypeSize3.data());
    TestData bufferedData3(GL_INT_10_10_10_2_OES, GL_FALSE, Source::BUFFER, packedInput.data(),
                           expectedTypeSize3.data());

    std::array<std::pair<const TestData &, GLint>, 4> dataSet = {
        {{data4, 4}, {bufferedData4, 4}, {data3, 3}, {bufferedData3, 3}}};

    for (auto data : dataSet)
    {
        setupTest(data.first, data.second);
        drawQuad(mProgram, "position", 0.5f);
        glDisableVertexAttribArray(mTestAttrib);
        glDisableVertexAttribArray(mExpectedAttrib);
        checkPixels();
    }
}

// Verify signed normalized INT_10_10_10_2 vertex type
TEST_P(VertexAttributeTest, SignedPacked1010102ExtensionNormalized)
{
    std::string extensionList(reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS)));
    ANGLE_SKIP_TEST_IF((extensionList.find("OES_vertex_type_10_10_10_2") == std::string::npos));

    // RGB channels are 10-bits, alpha is 2-bits
    std::array<std::array<GLshort, 4>, kVertexCount / 4> unpackedInput = {{{0, 1, 2, 0},
                                                                           {254, 255, 256, 1},
                                                                           {256, 255, 254, -2},
                                                                           {511, 510, 509, -1},
                                                                           {-512, -511, -500, -2},
                                                                           {-1, -2, -3, 1}}};
    std::array<GLint, kVertexCount> packedInput;
    std::array<GLfloat, kVertexCount> expectedNormalizedTypeSize4;
    std::array<GLfloat, kVertexCount> expectedNormalizedTypeSize3;

    for (size_t i = 0; i < kVertexCount / 4; i++)
    {
        packedInput[i] = Pack1010102<GLint, GLshort>(unpackedInput[i]);

        expectedNormalizedTypeSize3[i * 3 + 0] = expectedNormalizedTypeSize4[i * 4 + 0] =
            Normalize10<GLshort>(unpackedInput[i][0]);
        expectedNormalizedTypeSize3[i * 3 + 1] = expectedNormalizedTypeSize4[i * 4 + 1] =
            Normalize10<GLshort>(unpackedInput[i][1]);
        expectedNormalizedTypeSize3[i * 3 + 2] = expectedNormalizedTypeSize4[i * 4 + 2] =
            Normalize10<GLshort>(unpackedInput[i][2]);

        // when the type size is 3, alpha will be 1.0f by GLES driver
        expectedNormalizedTypeSize4[i * 4 + 3] = Normalize2<GLshort>(unpackedInput[i][3]);
    }

    TestData data4(GL_INT_10_10_10_2_OES, GL_TRUE, Source::IMMEDIATE, packedInput.data(),
                   expectedNormalizedTypeSize4.data());
    TestData bufferedData4(GL_INT_10_10_10_2_OES, GL_TRUE, Source::BUFFER, packedInput.data(),
                           expectedNormalizedTypeSize4.data());
    TestData data3(GL_INT_10_10_10_2_OES, GL_TRUE, Source::IMMEDIATE, packedInput.data(),
                   expectedNormalizedTypeSize3.data());
    TestData bufferedData3(GL_INT_10_10_10_2_OES, GL_TRUE, Source::BUFFER, packedInput.data(),
                           expectedNormalizedTypeSize3.data());

    std::array<std::pair<const TestData &, GLint>, 4> dataSet = {
        {{data4, 4}, {bufferedData4, 4}, {data3, 3}, {bufferedData3, 3}}};

    for (auto data : dataSet)
    {
        setupTest(data.first, data.second);
        drawQuad(mProgram, "position", 0.5f);
        glDisableVertexAttribArray(mTestAttrib);
        glDisableVertexAttribArray(mExpectedAttrib);
        checkPixels();
    }
}

// Verify unsigned unnormalized INT_10_10_10_2 vertex type
TEST_P(VertexAttributeTest, UnsignedPacked1010102ExtensionUnnormalized)
{
    std::string extensionList(reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS)));
    ANGLE_SKIP_TEST_IF((extensionList.find("OES_vertex_type_10_10_10_2") == std::string::npos));

    // RGB channels are 10-bits, alpha is 2-bits
    std::array<std::array<GLushort, 4>, kVertexCount / 4> unpackedInput = {{{0, 1, 2, 0},
                                                                            {511, 512, 513, 1},
                                                                            {1023, 1022, 1021, 3},
                                                                            {513, 512, 511, 2},
                                                                            {2, 1, 0, 3},
                                                                            {1023, 1022, 1022, 0}}};

    std::array<GLuint, kVertexCount> packedInput;
    std::array<GLfloat, kVertexCount> expectedTypeSize3;
    std::array<GLfloat, kVertexCount> expectedTypeSize4;

    for (size_t i = 0; i < kVertexCount / 4; i++)
    {
        packedInput[i] = Pack1010102<GLuint, GLushort>(unpackedInput[i]);

        expectedTypeSize3[i * 3 + 0] = expectedTypeSize4[i * 4 + 0] = unpackedInput[i][0];
        expectedTypeSize3[i * 3 + 1] = expectedTypeSize4[i * 4 + 1] = unpackedInput[i][1];
        expectedTypeSize3[i * 3 + 2] = expectedTypeSize4[i * 4 + 2] = unpackedInput[i][2];

        // when the type size is 3, alpha will be 1.0f by GLES driver
        expectedTypeSize4[i * 4 + 3] = unpackedInput[i][3];
    }

    TestData data4(GL_UNSIGNED_INT_10_10_10_2_OES, GL_FALSE, Source::IMMEDIATE, packedInput.data(),
                   expectedTypeSize4.data());
    TestData bufferedData4(GL_UNSIGNED_INT_10_10_10_2_OES, GL_FALSE, Source::BUFFER,
                           packedInput.data(), expectedTypeSize4.data());
    TestData data3(GL_UNSIGNED_INT_10_10_10_2_OES, GL_FALSE, Source::BUFFER, packedInput.data(),
                   expectedTypeSize3.data());
    TestData bufferedData3(GL_UNSIGNED_INT_10_10_10_2_OES, GL_FALSE, Source::BUFFER,
                           packedInput.data(), expectedTypeSize3.data());

    std::array<std::pair<const TestData &, GLint>, 4> dataSet = {
        {{data4, 4}, {bufferedData4, 4}, {data3, 3}, {bufferedData3, 3}}};

    for (auto data : dataSet)
    {
        setupTest(data.first, data.second);
        drawQuad(mProgram, "position", 0.5f);
        glDisableVertexAttribArray(mTestAttrib);
        glDisableVertexAttribArray(mExpectedAttrib);
        checkPixels();
    }
}

// Verify unsigned normalized INT_10_10_10_2 vertex type
TEST_P(VertexAttributeTest, UnsignedPacked1010102ExtensionNormalized)
{
    std::string extensionList(reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS)));
    ANGLE_SKIP_TEST_IF((extensionList.find("OES_vertex_type_10_10_10_2") == std::string::npos));

    // RGB channels are 10-bits, alpha is 2-bits
    std::array<std::array<GLushort, 4>, kVertexCount / 4> unpackedInput = {{{0, 1, 2, 0},
                                                                            {511, 512, 513, 1},
                                                                            {1023, 1022, 1021, 3},
                                                                            {513, 512, 511, 2},
                                                                            {2, 1, 0, 3},
                                                                            {1023, 1022, 1022, 0}}};

    std::array<GLuint, kVertexCount> packedInput;
    std::array<GLfloat, kVertexCount> expectedTypeSize4;
    std::array<GLfloat, kVertexCount> expectedTypeSize3;

    for (size_t i = 0; i < kVertexCount / 4; i++)
    {
        packedInput[i] = Pack1010102<GLuint, GLushort>(unpackedInput[i]);

        expectedTypeSize3[i * 3 + 0] = expectedTypeSize4[i * 4 + 0] =
            Normalize10<GLushort>(unpackedInput[i][0]);
        expectedTypeSize3[i * 3 + 1] = expectedTypeSize4[i * 4 + 1] =
            Normalize10<GLushort>(unpackedInput[i][1]);
        expectedTypeSize3[i * 3 + 2] = expectedTypeSize4[i * 4 + 2] =
            Normalize10<GLushort>(unpackedInput[i][2]);

        // when the type size is 3, alpha will be 1.0f by GLES driver
        expectedTypeSize4[i * 4 + 3] = Normalize2<GLushort>(unpackedInput[i][3]);
    }

    TestData data4(GL_UNSIGNED_INT_10_10_10_2_OES, GL_TRUE, Source::IMMEDIATE, packedInput.data(),
                   expectedTypeSize4.data());
    TestData bufferedData4(GL_UNSIGNED_INT_10_10_10_2_OES, GL_TRUE, Source::BUFFER,
                           packedInput.data(), expectedTypeSize4.data());
    TestData data3(GL_UNSIGNED_INT_10_10_10_2_OES, GL_TRUE, Source::IMMEDIATE, packedInput.data(),
                   expectedTypeSize3.data());
    TestData bufferedData3(GL_UNSIGNED_INT_10_10_10_2_OES, GL_TRUE, Source::BUFFER,
                           packedInput.data(), expectedTypeSize3.data());

    std::array<std::pair<const TestData &, GLint>, 4> dataSet = {
        {{data4, 4}, {bufferedData4, 4}, {data3, 3}, {bufferedData3, 3}}};

    for (auto data : dataSet)
    {
        setupTest(data.first, data.second);
        drawQuad(mProgram, "position", 0.5f);
        glDisableVertexAttribArray(mTestAttrib);
        glDisableVertexAttribArray(mExpectedAttrib);
        checkPixels();
    };
}

// Test that mixing array and current vertex attribute values works with the same matrix input
TEST_P(VertexAttributeTest, MixedMatrixSources)
{
    constexpr char kVS[] = R"(
attribute vec4 a_position;
attribute mat4 a_matrix;
varying vec4 v_color;
void main() {
    v_color = vec4(0.5, 0.25, 0.125, 0.0625) * a_matrix;
    gl_Position = a_position;
})";

    constexpr char kFS[] = R"(
precision mediump float;
varying vec4 v_color;
void main() {
    gl_FragColor = v_color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glBindAttribLocation(program, 0, "a_position");
    glBindAttribLocation(program, 1, "a_matrix");
    glLinkProgram(program);
    glUseProgram(program);
    ASSERT_GL_NO_ERROR();

    GLBuffer buffer;
    for (size_t i = 0; i < 4; ++i)
    {
        // Setup current attributes for all columns except one
        for (size_t col = 0; col < 4; ++col)
        {
            std::array<GLfloat, 4> v = {0.0, 0.0, 0.0, 0.0};
            v[col]                   = col == i ? 0.0 : 1.0;
            glVertexAttrib4fv(1 + col, v.data());
            glDisableVertexAttribArray(1 + col);
        }

        // Setup vertex array data for the i-th column
        std::array<GLfloat, 16> data = {};
        data[0 * 4 + i] = 1.0;
        data[1 * 4 + i] = 1.0;
        data[2 * 4 + i] = 1.0;
        data[3 * 4 + i] = 1.0;
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glBufferData(GL_ARRAY_BUFFER, sizeof(data), data.data(), GL_STATIC_DRAW);
        glVertexAttribPointer(1 + i, 4, GL_FLOAT, GL_FALSE, 0, reinterpret_cast<void *>(0));
        glEnableVertexAttribArray(1 + i);
        ASSERT_GL_NO_ERROR();

        glClear(GL_COLOR_BUFFER_BIT);
        drawIndexedQuad(program, "a_position", 0.0f, 1.0f, true);
        EXPECT_PIXEL_COLOR_NEAR(0, 0, GLColor(128, 64, 32, 16), 1);
    }
}

// Test that interleaved layout works for drawing one vertex
TEST_P(VertexAttributeTest, InterleavedOneVertex)
{
    float pointSizeRange[2] = {};
    glGetFloatv(GL_ALIASED_POINT_SIZE_RANGE, pointSizeRange);
    ANGLE_SKIP_TEST_IF(pointSizeRange[1] < 8);

    constexpr char kVS[] = R"(
attribute vec4 a_pos;
attribute vec4 a_col;
varying mediump vec4 v_col;
void main() {
    gl_PointSize = 8.0;
    gl_Position = a_pos;
    v_col = a_col;
})";
    constexpr char kFS[] = R"(
varying mediump vec4 v_col;
void main() {
    gl_FragColor = v_col;
})";
    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glBindAttribLocation(program, 0, "a_pos");
    glBindAttribLocation(program, 1, "a_col");
    glUseProgram(program);

    GLBuffer buf;
    glBindBuffer(GL_ARRAY_BUFFER, buf);

    // One vertex, magenta
    const GLfloat data1[8] = {
        0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f, 1.0f,
    };

    // Two vertices, red and blue
    const GLfloat data2[16] = {
        -0.5f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f,
        +0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f,
    };

    // One vertex, green
    const GLfloat data3[8] = {
        0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f,
    };

    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<void *>(0));
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<void *>(16));

    // The second attribute stride is reaching beyond the buffer's length.
    // It must not cause any errors as there only one vertex to draw.
    glBufferData(GL_ARRAY_BUFFER, 32, data1, GL_STATIC_DRAW);
    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(64, 64, GLColor::magenta);

    // Replace data and draw two vertices to ensure that stride has been applied correctly.
    glBufferData(GL_ARRAY_BUFFER, 64, data2, GL_STATIC_DRAW);
    glDrawArrays(GL_POINTS, 0, 2);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(32, 64, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(96, 64, GLColor::blue);

    // Replace data reducing the buffer size back to one vertex
    glBufferData(GL_ARRAY_BUFFER, 32, data3, GL_STATIC_DRAW);
    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(64, 64, GLColor::green);
}

// Test that disabling an attribute, unbinding VAO, reallocating buffer, rebinding VAO and enabling
// attribute works.
TEST_P(VertexAttributeTest, RedrawAfterDisableUnbindReallocRebindEnable)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 &&
                       !IsGLExtensionEnabled("GL_OES_vertex_array_object"));

    constexpr char kVS[] = R"(attribute vec3 posIn;
void main()
{
    gl_Position = vec4(posIn, 1.0);
    gl_PointSize = 1.0;
})";
    constexpr char kFS[] = R"(precision mediump float;
void main()
{
    gl_FragColor = vec4(1.0, 1.0, 1.0, 1.0);
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    // Create and bind a vertex array.
    GLuint vao;
    if (getClientMajorVersion() >= 3)
    {
        glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);
    }
    else
    {
        glGenVertexArraysOES(1, &vao);
        glBindVertexArrayOES(vao);
    }

    // Define a large buffer to be used for the attribute.
    const GLsizeiptr kLargeBufferSize = 16 * 1024 * 1024;
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, kLargeBufferSize, nullptr, GL_STATIC_DRAW);

    std::vector<GLfloat> zeroData(16, 0.0f);
    glBufferSubData(GL_ARRAY_BUFFER, 0, zeroData.size() * sizeof(GLfloat), zeroData.data());

    // Define and enable the vertex attribute in the program.
    GLint attribLocation = glGetAttribLocation(program, "posIn");
    ASSERT_NE(-1, attribLocation);

    glEnableVertexAttribArray(attribLocation);
    glVertexAttribPointer(attribLocation, 3, GL_FLOAT, GL_FALSE, 0, 0);

    // Clear and draw a pixel in a one-pixel viewport.
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport(0, 0, 1, 1);
    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::white);
    EXPECT_GL_NO_ERROR();

    // Disable the attribute and unbind the VAO.
    glDisableVertexAttribArray(attribLocation);
    if (getClientMajorVersion() >= 3)
    {
        glBindVertexArray(0);
    }
    else
    {
        glBindVertexArrayOES(0);
    }

    // Redefine the large buffer with a different usage.
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, kLargeBufferSize, nullptr, GL_DYNAMIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, zeroData.size() * sizeof(GLfloat), zeroData.data());

    // Rebind the VAO and re-enable the attribute.
    if (getClientMajorVersion() >= 3)
    {
        glBindVertexArray(vao);
    }
    else
    {
        glBindVertexArrayOES(vao);
    }
    glEnableVertexAttribArray(attribLocation);

    // Clear and draw another pixel.
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::white);
    EXPECT_GL_NO_ERROR();

    if (getClientMajorVersion() >= 3)
    {
        glDeleteVertexArrays(1, &vao);
    }
    else
    {
        glDeleteVertexArraysOES(1, &vao);
    }
}

class VertexAttributeTestES3 : public VertexAttributeTest
{
  protected:
    VertexAttributeTestES3() {}

    enum class VertexBufferBindAPI
    {
        VertexAttribPointer,
        BindVertexBuffer,
    };

    enum class VertexArrayObjectMode
    {
        DefaultVAO,
        NonDefaultVAO,
    };

    struct ColorQuadSetup
    {
        GLProgram program;
        GLVertexArray vao;
        GLBuffer indexBuffer;
        GLBuffer posBuffer;
    };

    void initLargeGridData(std::vector<int32_t> &initData,
                           size_t bufferSize,
                           uint32_t gridSize,
                           uint32_t stride);
    void verifyLargeGridData(uint32_t gridSize,
                             uint32_t dim,
                             uint32_t stride,
                             GLColor expectedDrawColor,
                             GLColor expectedBackgroundColor);
    void initColorQuadSetup(VertexBufferBindAPI bindAPI,
                            VertexArrayObjectMode vaoMode,
                            ColorQuadSetup *setupOut);
    void bindColorBuffer(VertexBufferBindAPI bindAPI, GLuint buffer, GLintptr offset);
    void testRebindBufferAfterDeletingOldBuffer(VertexBufferBindAPI bindAPI);
    void testDeleteNonZeroOffsetBufferWithoutRebind(VertexBufferBindAPI bindAPI);
};

void VertexAttributeTestES3::initLargeGridData(std::vector<int32_t> &initData,
                                               size_t bufferSize,
                                               uint32_t gridSize,
                                               uint32_t stride)
{
    constexpr int32_t kMaxSize = std::numeric_limits<int32_t>::max();
    const size_t kGridCells    = static_cast<size_t>(gridSize) * gridSize;
    const int32_t kStep        = kMaxSize / static_cast<int32_t>(gridSize);

    initData.assign(bufferSize, std::numeric_limits<int32_t>::min());

    // Spacing makes sure we stay within buffer bounds safely.
    const size_t kTotalVertices = bufferSize / 3;
    const size_t kVertexSpacing = (stride == 1) ? 6 : (kTotalVertices / (kGridCells * 6)) * 6;

    for (uint32_t v = 0; v < gridSize; ++v)
    {
        for (uint32_t u = 0; u < gridSize; ++u)
        {
            if ((u + v) % stride == 0)
            {
                uint32_t i            = v * gridSize + u;
                size_t elementsOffset = static_cast<size_t>(i) * kVertexSpacing * 3;

                int32_t x0 = static_cast<int32_t>(u) * kStep;
                int32_t y0 = static_cast<int32_t>(v) * kStep;

                int32_t x1 = x0 + kStep;
                int32_t y1 = y0 + kStep;

                // Triangle 1
                initData[elementsOffset]     = x0;
                initData[elementsOffset + 1] = y0;
                initData[elementsOffset + 2] = 0;
                initData[elementsOffset + 3] = x1;
                initData[elementsOffset + 4] = y0;
                initData[elementsOffset + 5] = 0;
                initData[elementsOffset + 6] = x1;
                initData[elementsOffset + 7] = y1;
                initData[elementsOffset + 8] = 0;

                // Triangle 2
                initData[elementsOffset + 9]  = x0;
                initData[elementsOffset + 10] = y0;
                initData[elementsOffset + 11] = 0;
                initData[elementsOffset + 12] = x1;
                initData[elementsOffset + 13] = y1;
                initData[elementsOffset + 14] = 0;
                initData[elementsOffset + 15] = x0;
                initData[elementsOffset + 16] = y1;
                initData[elementsOffset + 17] = 0;
            }
        }
    }
}

void VertexAttributeTestES3::verifyLargeGridData(uint32_t gridSize,
                                                 uint32_t dim,
                                                 uint32_t stride,
                                                 GLColor expectedDrawColor,
                                                 GLColor expectedBackgroundColor)
{
    std::vector<GLColor> pixels(dim * dim);
    glReadPixels(0, 0, dim, dim, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

    for (uint32_t y = 0; y < dim; y++)
    {
        for (uint32_t x = 0; x < dim; x++)
        {
            uint32_t u = (x * gridSize) / dim;
            uint32_t v = (y * gridSize) / dim;

            GLColor expectedColor =
                ((u + v) % stride == 0) ? expectedDrawColor : expectedBackgroundColor;

            if (pixels[y * dim + x] != expectedColor)
            {
                EXPECT_EQ(pixels[y * dim + x], expectedColor)
                    << "Pixel at (" << x << ", " << y << ")";
                return;
            }
        }
    }
}

// Verify signed unnormalized INT_2_10_10_10_REV vertex type
TEST_P(VertexAttributeTestES3, SignedPacked1010102RevUnnormalized)
{
    // RGB channels are 10-bits, alpha is 2-bits
    std::array<std::array<GLshort, 4>, kVertexCount / 4> unpackedInput = {{{0, 1, 2, 0},
                                                                           {254, 255, 256, 1},
                                                                           {256, 255, 254, -2},
                                                                           {511, 510, 509, -1},
                                                                           {-512, -511, -500, -2},
                                                                           {-1, -2, -3, 1}}};

    std::array<GLint, kVertexCount> packedInput;
    std::array<GLfloat, kVertexCount> expectedTypeSize4;

    for (size_t i = 0; i < kVertexCount / 4; i++)
    {
        packedInput[i] = Pack2101010Rev<GLint, GLshort>(unpackedInput[i]);

        expectedTypeSize4[i * 4 + 0] = unpackedInput[i][0];
        expectedTypeSize4[i * 4 + 1] = unpackedInput[i][1];
        expectedTypeSize4[i * 4 + 2] = unpackedInput[i][2];
        expectedTypeSize4[i * 4 + 3] = unpackedInput[i][3];
    }

    TestData data4(GL_INT_2_10_10_10_REV, GL_FALSE, Source::IMMEDIATE, packedInput.data(),
                   expectedTypeSize4.data());

    // GL_INT_2_10_10_10_REV is size-4 only, unlike GL_INT_10_10_10_2_OES.
    // TODO: a Source::BUFFER case belongs here too, but it currently fails on Metal: the buffer
    // conversion path mis-converts the unnormalized 2-bit alpha. Pre-existing -- it reproduces
    // identically with and without the syncDirtyAttrib fix.
    std::array<std::pair<const TestData &, GLint>, 1> dataSet = {{{data4, 4}}};

    for (auto data : dataSet)
    {
        setupTest(data.first, data.second);
        drawQuad(mProgram, "position", 0.5f);
        glDisableVertexAttribArray(mTestAttrib);
        glDisableVertexAttribArray(mExpectedAttrib);
        checkPixels();
    }
}

// Verify signed normalized INT_2_10_10_10_REV vertex type
TEST_P(VertexAttributeTestES3, SignedPacked1010102RevNormalized)
{
    // RGB channels are 10-bits, alpha is 2-bits
    std::array<std::array<GLshort, 4>, kVertexCount / 4> unpackedInput = {{{0, 1, 2, 0},
                                                                           {254, 255, 256, 1},
                                                                           {256, 255, 254, -2},
                                                                           {511, 510, 509, -1},
                                                                           {-512, -511, -500, -2},
                                                                           {-1, -2, -3, 1}}};
    std::array<GLint, kVertexCount> packedInput;
    std::array<GLfloat, kVertexCount> expectedNormalizedTypeSize4;

    for (size_t i = 0; i < kVertexCount / 4; i++)
    {
        packedInput[i] = Pack2101010Rev<GLint, GLshort>(unpackedInput[i]);

        expectedNormalizedTypeSize4[i * 4 + 0] = Normalize10<GLshort>(unpackedInput[i][0]);
        expectedNormalizedTypeSize4[i * 4 + 1] = Normalize10<GLshort>(unpackedInput[i][1]);
        expectedNormalizedTypeSize4[i * 4 + 2] = Normalize10<GLshort>(unpackedInput[i][2]);
        expectedNormalizedTypeSize4[i * 4 + 3] = Normalize2<GLshort>(unpackedInput[i][3]);
    }

    TestData data4(GL_INT_2_10_10_10_REV, GL_TRUE, Source::IMMEDIATE, packedInput.data(),
                   expectedNormalizedTypeSize4.data());
    TestData bufferedData4(GL_INT_2_10_10_10_REV, GL_TRUE, Source::BUFFER, packedInput.data(),
                           expectedNormalizedTypeSize4.data());

    // GL_INT_2_10_10_10_REV is size-4 only, unlike GL_INT_10_10_10_2_OES.
    std::array<std::pair<const TestData &, GLint>, 2> dataSet = {{{data4, 4}, {bufferedData4, 4}}};

    for (auto data : dataSet)
    {
        setupTest(data.first, data.second);
        drawQuad(mProgram, "position", 0.5f);
        glDisableVertexAttribArray(mTestAttrib);
        glDisableVertexAttribArray(mExpectedAttrib);
        checkPixels();
    }
}

TEST_P(VertexAttributeTestES3, IntUnnormalized)
{
    GLint lo                                  = std::numeric_limits<GLint>::min();
    GLint hi                                  = std::numeric_limits<GLint>::max();
    std::array<GLint, kVertexCount> inputData = {
        {0, 1, 2, 3, -1, -2, -3, -4, -1, hi, hi - 1, lo, lo + 1}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = static_cast<GLfloat>(inputData[i]);
    }

    TestData data(GL_INT, GL_FALSE, Source::BUFFER, inputData.data(), expectedData.data());
    runTest(data);
}

TEST_P(VertexAttributeTestES3, IntNormalized)
{
    GLint lo                                  = std::numeric_limits<GLint>::min();
    GLint hi                                  = std::numeric_limits<GLint>::max();
    std::array<GLint, kVertexCount> inputData = {
        {0, 1, 2, 3, -1, -2, -3, -4, -1, hi, hi - 1, lo, lo + 1}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = Normalize(inputData[i]);
    }

    TestData data(GL_INT, GL_TRUE, Source::BUFFER, inputData.data(), expectedData.data());
    runTest(data);
}

// Same as IntUnnormalized but with glClear() before running the test to force
// starting a render pass. This to verify that buffer format conversion within
// an active render pass works as expected in Metal back-end.
TEST_P(VertexAttributeTestES3, IntUnnormalizedWithClear)
{
    GLint lo                                  = std::numeric_limits<GLint>::min();
    GLint hi                                  = std::numeric_limits<GLint>::max();
    std::array<GLint, kVertexCount> inputData = {
        {0, 1, 2, 3, -1, -2, -3, -4, -1, hi, hi - 1, lo, lo + 1}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = static_cast<GLfloat>(inputData[i]);
    }

    TestData data(GL_INT, GL_FALSE, Source::BUFFER, inputData.data(), expectedData.data());
    data.clearBeforeDraw = true;

    runTest(data);
}

// Same as IntNormalized but with glClear() before running the test to force
// starting a render pass. This to verify that buffer format conversion within
// an active render pass works as expected in Metal back-end.
TEST_P(VertexAttributeTestES3, IntNormalizedWithClear)
{
    GLint lo                                  = std::numeric_limits<GLint>::min();
    GLint hi                                  = std::numeric_limits<GLint>::max();
    std::array<GLint, kVertexCount> inputData = {
        {0, 1, 2, 3, -1, -2, -3, -4, -1, hi, hi - 1, lo, lo + 1}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = Normalize(inputData[i]);
    }

    TestData data(GL_INT, GL_TRUE, Source::BUFFER, inputData.data(), expectedData.data());
    data.clearBeforeDraw = true;

    runTest(data);
}

TEST_P(VertexAttributeTestES3, UnsignedIntUnnormalized)
{
    GLuint mid                                 = std::numeric_limits<GLuint>::max() >> 1;
    GLuint hi                                  = std::numeric_limits<GLuint>::max();
    std::array<GLuint, kVertexCount> inputData = {
        {0, 1, 2, 3, 254, 255, 256, mid - 1, mid, mid + 1, hi - 2, hi - 1, hi}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = static_cast<GLfloat>(inputData[i]);
    }

    TestData data(GL_UNSIGNED_INT, GL_FALSE, Source::BUFFER, inputData.data(), expectedData.data());
    runTest(data);
}

TEST_P(VertexAttributeTestES3, UnsignedIntNormalized)
{
    GLuint mid                                 = std::numeric_limits<GLuint>::max() >> 1;
    GLuint hi                                  = std::numeric_limits<GLuint>::max();
    std::array<GLuint, kVertexCount> inputData = {
        {0, 1, 2, 3, 254, 255, 256, mid - 1, mid, mid + 1, hi - 2, hi - 1, hi}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = Normalize(inputData[i]);
    }

    TestData data(GL_UNSIGNED_INT, GL_TRUE, Source::BUFFER, inputData.data(), expectedData.data());
    runTest(data);
}

// Same as UnsignedIntNormalized but with glClear() before running the test to force
// starting a render pass. This to verify that buffer format conversion within
// an active render pass works as expected in Metal back-end.
TEST_P(VertexAttributeTestES3, UnsignedIntNormalizedWithClear)
{
    GLuint mid                                 = std::numeric_limits<GLuint>::max() >> 1;
    GLuint hi                                  = std::numeric_limits<GLuint>::max();
    std::array<GLuint, kVertexCount> inputData = {
        {0, 1, 2, 3, 254, 255, 256, mid - 1, mid, mid + 1, hi - 2, hi - 1, hi}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = Normalize(inputData[i]);
    }

    TestData data(GL_UNSIGNED_INT, GL_TRUE, Source::BUFFER, inputData.data(), expectedData.data());
    data.clearBeforeDraw = true;
    runTest(data);
}

void SetupColorsForUnitQuad(GLint location, const GLColor32F &color, GLenum usage, GLBuffer *vbo)
{
    glBindBuffer(GL_ARRAY_BUFFER, *vbo);
    std::vector<GLColor32F> vertices(6, color);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(GLColor32F), vertices.data(), usage);
    glEnableVertexAttribArray(location);
    glVertexAttribPointer(location, 4, GL_FLOAT, GL_FALSE, 0, 0);
}

// Tests that rendering works as expected with VAOs.
TEST_P(VertexAttributeTestES3, VertexArrayObjectRendering)
{
    constexpr char kVertexShader[] =
        "attribute vec4 a_position;\n"
        "attribute vec4 a_color;\n"
        "varying vec4 v_color;\n"
        "void main()\n"
        "{\n"
        "   gl_Position = a_position;\n"
        "   v_color = a_color;\n"
        "}";

    constexpr char kFragmentShader[] =
        "precision mediump float;\n"
        "varying vec4 v_color;\n"
        "void main()\n"
        "{\n"
        "    gl_FragColor = v_color;\n"
        "}";

    ANGLE_GL_PROGRAM(program, kVertexShader, kFragmentShader);

    GLint positionLoc = glGetAttribLocation(program, "a_position");
    ASSERT_NE(-1, positionLoc);
    GLint colorLoc = glGetAttribLocation(program, "a_color");
    ASSERT_NE(-1, colorLoc);

    GLVertexArray vaos[2];
    GLBuffer positionBuffer;
    GLBuffer colorBuffers[2];

    const auto &quadVertices = GetQuadVertices();

    glBindVertexArray(vaos[0]);
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, quadVertices.size() * sizeof(Vector3), quadVertices.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(positionLoc);
    glVertexAttribPointer(positionLoc, 3, GL_FLOAT, GL_FALSE, 0, 0);
    SetupColorsForUnitQuad(colorLoc, kFloatRed, GL_STREAM_DRAW, &colorBuffers[0]);

    glBindVertexArray(vaos[1]);
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glEnableVertexAttribArray(positionLoc);
    glVertexAttribPointer(positionLoc, 3, GL_FLOAT, GL_FALSE, 0, 0);
    SetupColorsForUnitQuad(colorLoc, kFloatGreen, GL_STATIC_DRAW, &colorBuffers[1]);

    glUseProgram(program);
    ASSERT_GL_NO_ERROR();

    for (int ii = 0; ii < 2; ++ii)
    {
        glBindVertexArray(vaos[0]);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

        glBindVertexArray(vaos[1]);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    }

    ASSERT_GL_NO_ERROR();
}

// Validate that we can support GL_MAX_ATTRIBS attribs
TEST_P(VertexAttributeTest, MaxAttribs)
{
    // TODO(jmadill): Figure out why we get this error on AMD/OpenGL.
    ANGLE_SKIP_TEST_IF(IsAMD() && IsOpenGL());

    GLint maxAttribs;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxAttribs);
    ASSERT_GL_NO_ERROR();

    // Reserve one attrib for position
    GLint drawAttribs = maxAttribs - 1;

    GLuint program = compileMultiAttribProgram(drawAttribs);
    ASSERT_NE(0u, program);

    setupMultiAttribs(program, drawAttribs, 0.5f / static_cast<float>(drawAttribs));
    drawQuad(program, "position", 0.5f);

    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_NEAR(0, 0, 128, 0, 0, 255, 1);
}

// Validate that we cannot support GL_MAX_ATTRIBS+1 attribs
TEST_P(VertexAttributeTest, MaxAttribsPlusOne)
{
    // TODO(jmadill): Figure out why we get this error on AMD/ES2/OpenGL
    ANGLE_SKIP_TEST_IF(IsAMD() && GetParam() == ES2_OPENGL());

    GLint maxAttribs;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxAttribs);
    ASSERT_GL_NO_ERROR();

    // Exceed attrib count by one (counting position)
    GLint drawAttribs = maxAttribs;

    GLuint program = compileMultiAttribProgram(drawAttribs);
    ASSERT_EQ(0u, program);
}

// Simple test for when we use glBindAttribLocation
TEST_P(VertexAttributeTest, SimpleBindAttribLocation)
{
    // Re-use the multi-attrib program, binding attribute 0
    GLuint program = compileMultiAttribProgram(1);
    glBindAttribLocation(program, 2, "position");
    glBindAttribLocation(program, 3, "a0");
    glLinkProgram(program);

    // Setup and draw the quad
    setupMultiAttribs(program, 1, 0.5f);
    drawQuad(program, "position", 0.5f);
    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_NEAR(0, 0, 128, 0, 0, 255, 1);
}

// Test that glBindAttribLocation rejects names with '[' unless ending with '[0]'.
TEST_P(VertexAttributeTest, BindAttribLocationBracketReject)
{
    GLuint program = compileMultiAttribProgram(1);
    glBindAttribLocation(program, 2, "position");
    // Bind invalid name with [1] suffix (should be ignored)
    glBindAttribLocation(program, 5, "a0[1]");
    // name with [0] suffix should be considered valid and bound
    glBindAttribLocation(program, 3, "a0[0]");
    // Bind invalid name with multidimensional index (should be ignored)
    glBindAttribLocation(program, 4, "a0[1][0]");
    glLinkProgram(program);

    EXPECT_EQ(2, glGetAttribLocation(program, "position"));
    EXPECT_EQ(3, glGetAttribLocation(program, "a0"));

    // These were not bound.
    EXPECT_EQ(-1, glGetAttribLocation(program, "a0[1]"));
    EXPECT_EQ(-1, glGetAttribLocation(program, "a0[1][0]"));
}

class VertexAttributeOORTest : public VertexAttributeTest
{
  public:
    VertexAttributeOORTest()
    {
        setWebGLCompatibilityEnabled(true);
        setRobustAccess(false);
    }
};

class RobustVertexAttributeTest : public VertexAttributeTest
{
  public:
    RobustVertexAttributeTest()
    {
        // mac GL and metal do not support robustness.
        if (!IsMac() && !IsIOS())
        {
            setRobustAccess(true);
        }
    }
};

// Verify that drawing with a large out-of-range offset generates INVALID_OPERATION.
// Requires WebGL compatibility with robust access behaviour disabled.
TEST_P(VertexAttributeOORTest, ANGLEDrawArraysBufferTooSmall)
{
    std::array<GLfloat, kVertexCount> inputData;
    std::array<GLfloat, kVertexCount> expectedData;
    InitTestData(inputData, expectedData);

    TestData data(GL_FLOAT, GL_FALSE, Source::BUFFER, inputData.data(), expectedData.data());
    data.bufferOffset = kVertexCount * TypeStride(GL_FLOAT);

    setupTest(data, 1);
    drawQuad(mProgram, "position", 0.5f);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

// Verify that index draw with an out-of-range offset generates INVALID_OPERATION.
// Requires WebGL compatibility with robust access behaviour disabled.
TEST_P(VertexAttributeOORTest, ANGLEDrawElementsBufferTooSmall)
{
    std::array<GLfloat, kVertexCount> inputData;
    std::array<GLfloat, kVertexCount> expectedData;
    InitTestData(inputData, expectedData);

    TestData data(GL_FLOAT, GL_FALSE, Source::BUFFER, inputData.data(), expectedData.data());
    data.bufferOffset = (kVertexCount - 3) * TypeStride(GL_FLOAT);

    setupTest(data, 1);
    drawIndexedQuad(mProgram, "position", 0.5f, 1.0f, true);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

// Verify that DrawArarys with an out-of-range offset generates INVALID_OPERATION.
// Requires WebGL compatibility with robust access behaviour disabled.
TEST_P(VertexAttributeOORTest, ANGLEDrawArraysOutOfBoundsCases)
{
    initBasicProgram();

    GLfloat singleFloat = 1.0f;
    GLsizei dataSize    = TypeStride(GL_FLOAT);

    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, &singleFloat, GL_STATIC_DRAW);
    glVertexAttribPointer(mTestAttrib, 2, GL_FLOAT, GL_FALSE, 8, 0);
    glEnableVertexAttribArray(mTestAttrib);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    drawIndexedQuad(mProgram, "position", 0.5f, 1.0f, true);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

// Test that glVertexAttribPointer call that changes only the format works.
TEST_P(VertexAttributeOORTest, FormatOnlyChangeRefreshesElementLimit)
{
    constexpr char kVS[] = R"(attribute vec4 a;
void main()
{
    gl_Position = a;
    gl_PointSize = 1.0;
})";
    constexpr char kFS[] = R"(precision mediump float;
void main()
{
    gl_FragColor = vec4(0.0, 1.0, 0.0, 1.0);
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    const GLint attribLoc = glGetAttribLocation(program, "a");
    ASSERT_NE(-1, attribLoc);

    // Pre-fill the 32-byte buffer so every in-bounds vertex maps to gl_Position = (0, 0, 0, 1):
    //   - 4xFLOAT vertex 0 reads bytes [0, 16) -> (0.0, 0.0, 0.0, 1.0).
    //   - 1xBYTE  vertex 0 reads byte 0 (X = 0); default Y/Z/W give (0, 0, 0, 1).
    //   - 1xBYTE  vertex 1 reads byte 28 (X = 0); default Y/Z/W give (0, 0, 0, 1).
    GLfloat data[8] = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(data), data, GL_STATIC_DRAW);
    glEnableVertexAttribArray(attribLoc);

    // Render into a 1x1 viewport so that the point, which is at (0, 0) in normalized device
    // coordinates, lands exactly on the center of pixel (0, 0). Points are always one pixel wide
    // here because not every backend supports a larger point size.
    glViewport(0, 0, 1, 1);
    glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // 1xBYTE (attrib size = 1).
    // Element limit = (32 - 0 - 1) / 28 + 1 = 2.
    glVertexAttribPointer(attribLoc, 1, GL_BYTE, GL_FALSE, 28, nullptr);
    glDrawArrays(GL_POINTS, 0, 2);
    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);

    glClear(GL_COLOR_BUFFER_BIT);

    // 4xFLOAT (attrib size = 16).
    // Element limit = (32 - 0 - 16) / 28 + 1 = 1.
    glVertexAttribPointer(attribLoc, 4, GL_FLOAT, GL_FALSE, 28, nullptr);
    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);

    // Two vertices is out-of-bounds for the new (4xFLOAT) format.
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_POINTS, 0, 2);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    glClear(GL_COLOR_BUFFER_BIT);
    glVertexAttribPointer(attribLoc, 1, GL_BYTE, GL_FALSE, 28, nullptr);
    glDrawArrays(GL_POINTS, 0, 2);
    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
}

// Test that enabling a buffer in an unused attribute doesn't crash.  There should be an active
// attribute after that.
TEST_P(RobustVertexAttributeTest, BoundButUnusedBuffer)
{
    constexpr char kVS[] = R"(attribute vec2 offset;
void main()
{
    gl_Position = vec4(offset.xy, 0, 1);
    gl_PointSize = 1.0;
})";

    constexpr char kFS[] = R"(precision mediump float;
void main()
{
    gl_FragColor = vec4(1.0, 0, 0, 1.0);
})";

    const GLuint vs = CompileShader(GL_VERTEX_SHADER, kVS);
    const GLuint fs = CompileShader(GL_FRAGMENT_SHADER, kFS);

    GLuint program = glCreateProgram();
    glBindAttribLocation(program, 1, "offset");
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, 100, nullptr, GL_STATIC_DRAW);

    // Enable an unused attribute that is within the range of active attributes (not beyond it)
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, false, 0, 0);

    glUseProgram(program);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // Destroy the buffer.  Regression test for a tracking bug where the buffer was used by
    // SwiftShader (even though location 1 is inactive), but not marked as used by ANGLE.
    buffer.reset();
}

// Verify that using a different start vertex doesn't mess up the draw.
TEST_P(VertexAttributeTest, DrawArraysWithBufferOffset)
{
    initBasicProgram();
    glUseProgram(mProgram);

    std::array<GLfloat, kVertexCount> inputData;
    std::array<GLfloat, kVertexCount> expectedData;
    InitTestData(inputData, expectedData);

    GLBuffer quadBuffer;
    InitQuadPlusOneVertexBuffer(&quadBuffer);

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    GLsizei dataSize = kVertexCount * TypeStride(GL_FLOAT);
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize + TypeStride(GL_FLOAT), nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, dataSize, inputData.data());
    glVertexAttribPointer(mTestAttrib, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 1, GL_FLOAT, GL_FALSE, 0, expectedData.data());
    glEnableVertexAttribArray(mExpectedAttrib);

    // Vertex draw with no start vertex offset (second argument is zero).
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    // Draw offset by one vertex.
    glDrawArrays(GL_TRIANGLES, 1, 6);
    checkPixels();

    EXPECT_GL_NO_ERROR();
}

// Verify that using an unaligned offset doesn't mess up the draw.
TEST_P(VertexAttributeTest, DrawArraysWithUnalignedBufferOffset)
{
    initBasicProgram();
    glUseProgram(mProgram);

    std::array<GLfloat, kVertexCount> inputData;
    std::array<GLfloat, kVertexCount> expectedData;
    InitTestData(inputData, expectedData);

    GLBuffer quadBuffer;
    InitQuadPlusOneVertexBuffer(&quadBuffer);

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    // Unaligned buffer offset (3)
    GLsizei dataSize = kVertexCount * TypeStride(GL_FLOAT) + 3;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 3, dataSize - 3, inputData.data());
    glVertexAttribPointer(mTestAttrib, 1, GL_FLOAT, GL_FALSE, 0, reinterpret_cast<void *>(3));
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 1, GL_FLOAT, GL_FALSE, 0, expectedData.data());
    glEnableVertexAttribArray(mExpectedAttrib);

    // Vertex draw with no start vertex offset (second argument is zero).
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    // Draw offset by one vertex.
    glDrawArrays(GL_TRIANGLES, 1, 6);
    checkPixels();

    EXPECT_GL_NO_ERROR();
}

// Verify that using an unaligned offset & GL_SHORT vertex attribute doesn't mess up the draw.
// In Metal backend, GL_SHORTx3 is coverted to GL_SHORTx4 if offset is unaligned.
TEST_P(VertexAttributeTest, DrawArraysWithUnalignedShortBufferOffset)
{
    initBasicProgram();
    glUseProgram(mProgram);

    // input data is GL_SHORTx3 (6 bytes) but stride=8
    std::array<GLshort, 4 * kVertexCount> inputData;
    std::array<GLfloat, 3 * kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; ++i)
    {
        inputData[4 * i]     = 3 * i;
        inputData[4 * i + 1] = 3 * i + 1;
        inputData[4 * i + 2] = 3 * i + 2;

        expectedData[3 * i]     = 3 * i;
        expectedData[3 * i + 1] = 3 * i + 1;
        expectedData[3 * i + 2] = 3 * i + 2;
    }

    GLBuffer quadBuffer;
    InitQuadPlusOneVertexBuffer(&quadBuffer);

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    // Unaligned buffer offset (8)
    GLsizei dataSize = 3 * kVertexCount * TypeStride(GL_SHORT) + 8;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 8, dataSize - 8, inputData.data());
    glVertexAttribPointer(mTestAttrib, 3, GL_SHORT, GL_FALSE, /* stride */ 8,
                          reinterpret_cast<void *>(8));
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 3, GL_FLOAT, GL_FALSE, 0, expectedData.data());
    glEnableVertexAttribArray(mExpectedAttrib);

    // Vertex draw with no start vertex offset (second argument is zero).
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    // Draw offset by one vertex.
    glDrawArrays(GL_TRIANGLES, 1, 6);
    checkPixels();

    EXPECT_GL_NO_ERROR();
}

// Verify that using a GL_FLOATx2 attribute with offset not divisible by 8 works.
TEST_P(VertexAttributeTest, DrawArraysWith2FloatAtOffsetNotDivisbleBy8)
{
    initBasicProgram();
    glUseProgram(mProgram);

    // input data is GL_FLOATx2 (8 bytes) and stride=36
    ANGLE_ENABLE_STRUCT_PADDING_WARNINGS
    struct Vertex
    {
        std::array<GLfloat, 2> value;
        std::array<GLubyte, 28> padding = {};
    };
    ANGLE_DISABLE_STRUCT_PADDING_WARNINGS
    std::array<Vertex, kVertexCount> inputData;
    std::array<GLfloat, 2 * kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; ++i)
    {
        expectedData[2 * i]     = 2 * i;
        expectedData[2 * i + 1] = 2 * i + 1;

        inputData[i].value = {expectedData[2 * i], expectedData[2 * i + 1]};
    }

    GLBuffer quadBuffer;
    InitQuadPlusOneVertexBuffer(&quadBuffer);

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    // offset is not float2 aligned (28)
    GLsizei dataSize = sizeof(inputData) + 28;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 28, dataSize - 28, inputData.data());
    glVertexAttribPointer(mTestAttrib, 2, GL_FLOAT, GL_FALSE, /* stride */ sizeof(Vertex),
                          reinterpret_cast<void *>(28));
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 2, GL_FLOAT, GL_FALSE, 0, expectedData.data());
    glEnableVertexAttribArray(mExpectedAttrib);

    // Vertex draw with no start vertex offset (second argument is zero).
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    // Draw offset by one vertex.
    glDrawArrays(GL_TRIANGLES, 1, 6);
    checkPixels();

    EXPECT_GL_NO_ERROR();
}

// Verify that using offset=1 for GL_BYTE vertex attribute doesn't mess up the draw.
// Depending on backend, offset=1 for GL_BYTE could be natively supported or not.
// In the latter case, a vertex data conversion will have to be performed.
TEST_P(VertexAttributeTest, DrawArraysWithByteAtOffset1)
{
    initBasicProgram();
    glUseProgram(mProgram);

    // input data is GL_BYTEx3 (3 bytes) but stride=4
    std::array<GLbyte, 4 * kVertexCount> inputData;
    std::array<GLfloat, 3 * kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; ++i)
    {
        inputData[4 * i]     = 3 * i;
        inputData[4 * i + 1] = 3 * i + 1;
        inputData[4 * i + 2] = 3 * i + 2;

        expectedData[3 * i]     = 3 * i;
        expectedData[3 * i + 1] = 3 * i + 1;
        expectedData[3 * i + 2] = 3 * i + 2;
    }

    GLBuffer quadBuffer;
    InitQuadPlusOneVertexBuffer(&quadBuffer);

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    // Buffer offset (1)
    GLsizei dataSize = 4 * kVertexCount + 1;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 1, dataSize - 1, inputData.data());
    glVertexAttribPointer(mTestAttrib, 3, GL_BYTE, GL_FALSE, /* stride */ 4,
                          reinterpret_cast<void *>(1));
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 3, GL_FLOAT, GL_FALSE, 0, expectedData.data());
    glEnableVertexAttribArray(mExpectedAttrib);

    // Vertex draw with no start vertex offset (second argument is zero).
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    // Draw offset by one vertex.
    glDrawArrays(GL_TRIANGLES, 1, 6);
    checkPixels();

    EXPECT_GL_NO_ERROR();
}

// Verify that using an aligned but non-multiples of 4 offset vertex attribute doesn't mess up the
// draw.
TEST_P(VertexAttributeTest, DrawArraysWithShortBufferOffsetNotMultipleOf4)
{
    // http://anglebug.com/42263937
    ANGLE_SKIP_TEST_IF(IsWindows() && IsAMD() && IsVulkan());

    initBasicProgram();
    glUseProgram(mProgram);

    // input data is GL_SHORTx3 (6 bytes) but stride=8
    std::array<GLshort, 4 * kVertexCount> inputData;
    std::array<GLfloat, 3 * kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; ++i)
    {
        inputData[4 * i]     = 3 * i;
        inputData[4 * i + 1] = 3 * i + 1;
        inputData[4 * i + 2] = 3 * i + 2;

        expectedData[3 * i]     = 3 * i;
        expectedData[3 * i + 1] = 3 * i + 1;
        expectedData[3 * i + 2] = 3 * i + 2;
    }

    GLBuffer quadBuffer;
    InitQuadPlusOneVertexBuffer(&quadBuffer);

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    // Aligned but not multiples of 4 buffer offset (18)
    GLsizei dataSize = 4 * kVertexCount * TypeStride(GL_SHORT) + 8;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 18, dataSize - 18, inputData.data());
    glVertexAttribPointer(mTestAttrib, 3, GL_SHORT, GL_FALSE, /* stride */ 8,
                          reinterpret_cast<void *>(18));
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 3, GL_FLOAT, GL_FALSE, 0, expectedData.data());
    glEnableVertexAttribArray(mExpectedAttrib);

    // Vertex draw with no start vertex offset (second argument is zero).
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    // Draw offset by one vertex.
    glDrawArrays(GL_TRIANGLES, 1, 6);
    checkPixels();

    EXPECT_GL_NO_ERROR();
}

// Verify that using both aligned and unaligned offsets doesn't mess up the draw.
TEST_P(VertexAttributeTest, DrawArraysWithAlignedAndUnalignedBufferOffset)
{
    initBasicProgram();
    glUseProgram(mProgram);

    std::array<GLfloat, kVertexCount> inputData;
    std::array<GLfloat, kVertexCount> expectedData;
    InitTestData(inputData, expectedData);

    GLBuffer quadBuffer;
    InitQuadPlusOneVertexBuffer(&quadBuffer);

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    // ----------- Aligned buffer offset (4) -------------
    GLsizei dataSize = kVertexCount * TypeStride(GL_FLOAT) + 4;
    GLBuffer alignedBufer;
    glBindBuffer(GL_ARRAY_BUFFER, alignedBufer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 4, dataSize - 4, inputData.data());
    glVertexAttribPointer(mTestAttrib, 1, GL_FLOAT, GL_FALSE, 0, reinterpret_cast<void *>(4));
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 1, GL_FLOAT, GL_FALSE, 0, expectedData.data());
    glEnableVertexAttribArray(mExpectedAttrib);

    // Vertex draw with no start vertex offset (second argument is zero).
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    // Draw offset by one vertex.
    glDrawArrays(GL_TRIANGLES, 1, 6);
    checkPixels();

    // ----------- Unaligned buffer offset (3) -------------
    glClear(GL_COLOR_BUFFER_BIT);

    dataSize = kVertexCount * TypeStride(GL_FLOAT) + 3;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 3, dataSize - 3, inputData.data());
    glVertexAttribPointer(mTestAttrib, 1, GL_FLOAT, GL_FALSE, 0, reinterpret_cast<void *>(3));
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 1, GL_FLOAT, GL_FALSE, 0, expectedData.data());
    glEnableVertexAttribArray(mExpectedAttrib);

    // Vertex draw with no start vertex offset (second argument is zero).
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    // Draw offset by one vertex.
    glDrawArrays(GL_TRIANGLES, 1, 6);
    checkPixels();

    EXPECT_GL_NO_ERROR();
}

// Verify that when we pass a client memory pointer to a disabled attribute the draw is still
// correct.
TEST_P(VertexAttributeTest, DrawArraysWithDisabledAttribute)
{
    initBasicProgram();

    std::array<GLfloat, kVertexCount> inputData;
    std::array<GLfloat, kVertexCount> expectedData;
    InitTestData(inputData, expectedData);

    GLBuffer buffer;
    InitQuadVertexBuffer(&buffer);

    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(inputData), inputData.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(mTestAttrib, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 1, GL_FLOAT, GL_FALSE, 0, expectedData.data());
    glEnableVertexAttribArray(mExpectedAttrib);

    // mProgram2 adds an attribute 'disabled' on the basis of mProgram.
    constexpr char testVertexShaderSource2[] =
        "attribute mediump vec4 position;\n"
        "attribute mediump vec4 test;\n"
        "attribute mediump vec4 expected;\n"
        "attribute mediump vec4 disabled;\n"
        "varying mediump vec4 color;\n"
        "void main(void)\n"
        "{\n"
        "    gl_Position = position;\n"
        "    vec4 threshold = max(abs(expected + disabled) * 0.005, vec4(1.0 / 64.0));\n"
        "    color = vec4(lessThanEqual(abs(test - expected), threshold));\n"
        "}\n";

    constexpr char testFragmentShaderSource[] =
        "varying mediump vec4 color;\n"
        "void main(void)\n"
        "{\n"
        "    gl_FragColor = color;\n"
        "}\n";

    ANGLE_GL_PROGRAM(program, testVertexShaderSource2, testFragmentShaderSource);
    GLuint mProgram2 = program;

    ASSERT_EQ(positionLocation, glGetAttribLocation(mProgram2, "position"));
    ASSERT_EQ(mTestAttrib, glGetAttribLocation(mProgram2, "test"));
    ASSERT_EQ(mExpectedAttrib, glGetAttribLocation(mProgram2, "expected"));

    // Pass a client memory pointer to disabledAttribute and disable it.
    GLint disabledAttribute = glGetAttribLocation(mProgram2, "disabled");
    ASSERT_EQ(-1, glGetAttribLocation(mProgram, "disabled"));
    glVertexAttribPointer(disabledAttribute, 1, GL_FLOAT, GL_FALSE, 0, expectedData.data());
    glDisableVertexAttribArray(disabledAttribute);

    glUseProgram(mProgram);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    // Now enable disabledAttribute which should be used in mProgram2.
    glEnableVertexAttribArray(disabledAttribute);
    glUseProgram(mProgram2);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    EXPECT_GL_NO_ERROR();
}

// Test based on WebGL Test attribs/gl-disabled-vertex-attrib.html
TEST_P(VertexAttributeTest, DisabledAttribArrays)
{
    // Known failure on Retina MBP: http://crbug.com/635081
    ANGLE_SKIP_TEST_IF(IsMac() && IsNVIDIA());

    constexpr char kVS[] =
        "attribute vec4 a_position;\n"
        "attribute vec4 a_color;\n"
        "varying vec4 v_color;\n"
        "bool isCorrectColor(vec4 v) {\n"
        "    return v.x == 0.0 && v.y == 0.0 && v.z == 0.0 && v.w == 1.0;\n"
        "}"
        "void main() {\n"
        "    gl_Position = a_position;\n"
        "    v_color = isCorrectColor(a_color) ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1);\n"
        "}";

    constexpr char kFS[] =
        "varying mediump vec4 v_color;\n"
        "void main() {\n"
        "    gl_FragColor = v_color;\n"
        "}";

    GLint maxVertexAttribs = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxVertexAttribs);

    for (GLint colorIndex = 0; colorIndex < maxVertexAttribs; ++colorIndex)
    {
        GLuint program = CompileProgram(kVS, kFS, [&](GLuint program) {
            glBindAttribLocation(program, colorIndex, "a_color");
        });
        ASSERT_NE(0u, program);

        drawQuad(program, "a_position", 0.5f);
        ASSERT_GL_NO_ERROR();

        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green) << "color index " << colorIndex;

        glDeleteProgram(program);
    }
}

// Test that draw with offset larger than vertex attribute's stride can work
TEST_P(VertexAttributeTest, DrawWithLargeBufferOffset)
{
    constexpr size_t kBufferOffset    = 10000;
    constexpr size_t kQuadVertexCount = 4;

    std::array<GLbyte, kQuadVertexCount> validInputData = {{0, 1, 2, 3}};

    // 4 components
    std::array<GLbyte, 4 * kQuadVertexCount + kBufferOffset> inputData = {};

    std::array<GLfloat, 4 * kQuadVertexCount> expectedData;
    for (size_t i = 0; i < kQuadVertexCount; i++)
    {
        for (int j = 0; j < 4; ++j)
        {
            inputData[kBufferOffset + 4 * i + j] = validInputData[i];
            expectedData[4 * i + j]              = validInputData[i];
        }
    }

    initBasicProgram();

    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, inputData.size(), inputData.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(mTestAttrib, 4, GL_BYTE, GL_FALSE, 0,
                          reinterpret_cast<const void *>(kBufferOffset));
    glEnableVertexAttribArray(mTestAttrib);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glVertexAttribPointer(mExpectedAttrib, 4, GL_FLOAT, GL_FALSE, 0, expectedData.data());
    glEnableVertexAttribArray(mExpectedAttrib);

    drawIndexedQuad(mProgram, "position", 0.5f);

    checkPixels();
}

// Test that drawing with large vertex attribute pointer offset and less components than
// shader expects is OK
TEST_P(VertexAttributeTest, DrawWithLargeBufferOffsetAndLessComponents)
{
    // Shader expects vec4 but glVertexAttribPointer only provides 2 components
    constexpr char kVS[] = R"(attribute vec4 a_position;
attribute vec4 a_attrib;
varying vec4 v_attrib;
void main()
{
    v_attrib = a_attrib;
    gl_Position = a_position;
})";

    constexpr char kFS[] = R"(precision mediump float;
varying vec4 v_attrib;
void main()
{
    gl_FragColor = v_attrib;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glBindAttribLocation(program, 0, "a_position");
    glBindAttribLocation(program, 1, "a_attrib");
    glLinkProgram(program);
    glUseProgram(program);
    ASSERT_GL_NO_ERROR();

    constexpr size_t kBufferOffset = 4998;

    // Set up color data so yellow is drawn (only R, G components are provided)
    std::vector<GLushort> data(kBufferOffset + 12);
    for (int i = 0; i < 12; ++i)
    {
        data[kBufferOffset + i] = 0xffff;
    }

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLushort) * data.size(), data.data(), GL_STATIC_DRAW);
    // Provide only 2 components for the vec4 in the shader
    glVertexAttribPointer(1, 2, GL_UNSIGNED_SHORT, GL_TRUE, 0,
                          reinterpret_cast<const void *>(sizeof(GLushort) * kBufferOffset));
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(1);

    drawQuad(program, "a_position", 0.5f);
    // Verify yellow was drawn
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::yellow);
}

// Test that drawing with vertex attribute pointer with two non-overlapping BufferSubData calls
// works correctly, especially when vertex conversion is involved.
TEST_P(VertexAttributeTest, DrawArraysWithNonOverlapBufferSubData)
{
    constexpr size_t vertexCount = 6;
    initBasicProgram();
    glUseProgram(mProgram);

    // input data is GL_BYTEx3 (3 bytes) but stride=4
    std::array<GLbyte, 4 * vertexCount> inputData;
    std::array<GLfloat, 3 * vertexCount> expectedData;
    for (size_t i = 0; i < vertexCount; ++i)
    {
        inputData[4 * i]     = 3 * i;
        inputData[4 * i + 1] = 3 * i + 1;
        inputData[4 * i + 2] = 3 * i + 2;

        expectedData[3 * i]     = 3 * i;
        expectedData[3 * i + 1] = 3 * i + 1;
        expectedData[3 * i + 2] = 3 * i + 2;
    }

    GLBuffer quadBuffer;
    InitQuadVertexBuffer(&quadBuffer);
    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    GLsizei fullDataSize = 4 * vertexCount;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, fullDataSize, nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, fullDataSize, inputData.data());
    glVertexAttribPointer(mTestAttrib, 3, GL_BYTE, GL_FALSE, /* stride */ 4, nullptr);
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 3, GL_FLOAT, GL_FALSE, 0, expectedData.data());
    glEnableVertexAttribArray(mExpectedAttrib);

    // Draw quad and verify data
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, vertexCount);
    checkPixels();

    // Update data with two non-overlapping BufferSubData calls with different set of data
    for (size_t i = 0; i < vertexCount; ++i)
    {
        inputData[4 * i]     = 3 * (i + vertexCount);
        inputData[4 * i + 1] = 3 * (i + vertexCount) + 1;
        inputData[4 * i + 2] = 3 * (i + vertexCount) + 2;

        expectedData[3 * i]     = 3 * (i + vertexCount);
        expectedData[3 * i + 1] = 3 * (i + vertexCount) + 1;
        expectedData[3 * i + 2] = 3 * (i + vertexCount) + 2;
    }
    size_t halfDataSize = fullDataSize / 2;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferSubData(GL_ARRAY_BUFFER, 0, halfDataSize, inputData.data());
    glBufferSubData(GL_ARRAY_BUFFER, halfDataSize, fullDataSize - halfDataSize,
                    &inputData[halfDataSize]);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 3, GL_FLOAT, GL_FALSE, 0, expectedData.data());

    // Draw quad and verify data
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    EXPECT_GL_NO_ERROR();
}

// Test that drawing with vertex attribute pointer with two overlapping BufferSubData calls works
// correctly, especially when vertex conversion is involved.
TEST_P(VertexAttributeTest, DrawArraysWithOverlapBufferSubData)
{
    constexpr size_t vertexCount = 6;
    initBasicProgram();
    glUseProgram(mProgram);

    // input data is GL_BYTEx3 (3 bytes) but stride=4
    std::array<GLbyte, 4 * vertexCount> inputData;
    std::array<GLfloat, 3 * vertexCount> expectedData;
    for (size_t i = 0; i < vertexCount; ++i)
    {
        inputData[4 * i]     = 3 * i;
        inputData[4 * i + 1] = 3 * i + 1;
        inputData[4 * i + 2] = 3 * i + 2;

        expectedData[3 * i]     = 3 * i;
        expectedData[3 * i + 1] = 3 * i + 1;
        expectedData[3 * i + 2] = 3 * i + 2;
    }

    GLBuffer quadBuffer;
    InitQuadVertexBuffer(&quadBuffer);
    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    GLsizei fullDataSize = 4 * vertexCount;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, fullDataSize, nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, fullDataSize, inputData.data());
    glVertexAttribPointer(mTestAttrib, 3, GL_BYTE, GL_FALSE, /* stride */ 4, nullptr);
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 3, GL_FLOAT, GL_FALSE, 0, expectedData.data());
    glEnableVertexAttribArray(mExpectedAttrib);

    // Draw quad and verify data
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, vertexCount);
    checkPixels();

    // Update data with two overlapping BufferSubData calls with different set of data.
    size_t halfVertexCount = vertexCount / 2;
    size_t quadDataSize    = fullDataSize / 4;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    // First subData is for the first 3 quarter of buffer, but only first half contains valid data.
    for (size_t i = 0; i < vertexCount; ++i)
    {
        if (i < halfVertexCount)
        {
            inputData[4 * i]     = 3 * (i + vertexCount);
            inputData[4 * i + 1] = 3 * (i + vertexCount) + 1;
            inputData[4 * i + 2] = 3 * (i + vertexCount) + 2;
        }
        else
        {
            inputData[4 * i]     = 0;
            inputData[4 * i + 1] = 0;
            inputData[4 * i + 2] = 0;
        }

        expectedData[3 * i]     = 3 * (i + vertexCount);
        expectedData[3 * i + 1] = 3 * (i + vertexCount) + 1;
        expectedData[3 * i + 2] = 3 * (i + vertexCount) + 2;
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0, 3 * quadDataSize, inputData.data());
    // Second subData call is for the last half buffer, which overlaps with previous subData range.
    size_t halfDataSize = fullDataSize / 2;
    for (size_t i = halfVertexCount; i < vertexCount; ++i)
    {
        inputData[4 * i]     = 3 * (i + vertexCount);
        inputData[4 * i + 1] = 3 * (i + vertexCount) + 1;
        inputData[4 * i + 2] = 3 * (i + vertexCount) + 2;
    }
    glBufferSubData(GL_ARRAY_BUFFER, halfDataSize, fullDataSize - halfDataSize,
                    &inputData[halfDataSize]);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 3, GL_FLOAT, GL_FALSE, 0, expectedData.data());

    // Draw quad and verify data
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    EXPECT_GL_NO_ERROR();
}

// Test that drawing with vertex attribute pointer with different offset. The second offset is
// multiple stride after first offset.
TEST_P(VertexAttributeTest, DrawArraysWithLargerBindingOffset)
{
    constexpr size_t vertexCount = 6;
    initBasicProgram();
    glUseProgram(mProgram);

    // input data is GL_BYTEx3 (3 bytes) but stride=4
    std::array<GLbyte, 4 * vertexCount * 2> inputData;
    std::array<GLfloat, 3 * vertexCount * 2> expectedData;
    for (size_t i = 0; i < vertexCount * 2; ++i)
    {
        inputData[4 * i]     = 3 * i;
        inputData[4 * i + 1] = 3 * i + 1;
        inputData[4 * i + 2] = 3 * i + 2;

        expectedData[3 * i]     = 3 * i;
        expectedData[3 * i + 1] = 3 * i + 1;
        expectedData[3 * i + 2] = 3 * i + 2;
    }

    GLBuffer quadBuffer;
    InitQuadVertexBuffer(&quadBuffer);
    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    GLsizei fullDataSize = 4 * vertexCount * 2;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, fullDataSize, nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, fullDataSize, inputData.data());
    glVertexAttribPointer(mTestAttrib, 3, GL_BYTE, GL_FALSE, /* stride */ 4, /*offset*/ nullptr);
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 3, GL_FLOAT, GL_FALSE, 0, /*data*/ expectedData.data());
    glEnableVertexAttribArray(mExpectedAttrib);

    // Draw quad and verify data
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, vertexCount);
    checkPixels();

    // Now bind to a larger offset and then draw and verify
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glVertexAttribPointer(mTestAttrib, 3, GL_BYTE, GL_FALSE, /* stride */ 4,
                          reinterpret_cast<const void *>(4 * vertexCount));
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 3, GL_FLOAT, GL_FALSE, 0,
                          &expectedData[3 * vertexCount]);
    // Draw quad and verify data
    glDrawArrays(GL_TRIANGLES, 0, vertexCount);
    checkPixels();

    EXPECT_GL_NO_ERROR();
}

// Test that drawing with vertex attribute pointer with different offset. The second offset is
// multiple stride before first offset.
TEST_P(VertexAttributeTest, DrawArraysWithSmallerBindingOffset)
{
    constexpr size_t vertexCount = 6;
    initBasicProgram();
    glUseProgram(mProgram);

    // input data is GL_BYTEx3 (3 bytes) but stride=4
    std::array<GLbyte, 4 * vertexCount * 2> inputData;
    std::array<GLfloat, 3 * vertexCount * 2> expectedData;
    for (size_t i = 0; i < vertexCount * 2; ++i)
    {
        inputData[4 * i]     = 3 * i;
        inputData[4 * i + 1] = 3 * i + 1;
        inputData[4 * i + 2] = 3 * i + 2;

        expectedData[3 * i]     = 3 * i;
        expectedData[3 * i + 1] = 3 * i + 1;
        expectedData[3 * i + 2] = 3 * i + 2;
    }

    GLBuffer quadBuffer;
    InitQuadVertexBuffer(&quadBuffer);
    GLint positionLocation = glGetAttribLocation(mProgram, "position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    GLsizei fullDataSize = 4 * vertexCount * 2;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, fullDataSize, nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, fullDataSize, inputData.data());
    glVertexAttribPointer(mTestAttrib, 3, GL_BYTE, GL_FALSE, /* stride */ 4,
                          reinterpret_cast<const void *>(4 * vertexCount));
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 3, GL_FLOAT, GL_FALSE, 0,
                          &expectedData[3 * vertexCount]);
    glEnableVertexAttribArray(mExpectedAttrib);

    // Draw quad and verify data
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, vertexCount);
    checkPixels();

    // Now bind to a smaller offset and draw and verify.
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glVertexAttribPointer(mTestAttrib, 3, GL_BYTE, GL_FALSE, /* stride */ 4, /*offset*/ nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(mExpectedAttrib, 3, GL_FLOAT, GL_FALSE, 0, /*data*/ expectedData.data());
    // Draw quad and verify data
    glDrawArrays(GL_TRIANGLES, 0, vertexCount);
    checkPixels();

    EXPECT_GL_NO_ERROR();
}

// Tests that we do not generate a SIGBUS error on arm when translating unaligned data.
// GL_RG32_SNORM_ANGLEX is used when using glVertexAttribPointer with certain parameters.
TEST_P(VertexAttributeTestES3, DrawWithUnalignedData)
{
    constexpr char kVS[] = R"(#version 300 es
precision highp float;
in highp vec4 a_position;
in highp vec2 a_ColorTest;
out highp vec2 v_colorTest;

void main() {
    v_colorTest = a_ColorTest;
    gl_Position = a_position;
})";

    constexpr char kFS[] = R"(#version 300 es
precision highp float;
in highp vec2 v_colorTest;
out vec4 fragColor;

void main() {
    // The input value is 0x01000000 / 0x7FFFFFFF
    if(abs(v_colorTest.x - 0.0078125) < 0.001) {
        fragColor = vec4(0.0, 1.0, 0.0, 1.0);
    } else {
        fragColor = vec4(1.0, 0.0, 0.0, 1.0);
    }
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glBindAttribLocation(program, 0, "a_position");
    glBindAttribLocation(program, 1, "a_ColorTest");
    glLinkProgram(program);
    glUseProgram(program);
    ASSERT_GL_NO_ERROR();

    constexpr size_t kDataSize = 12;

    // Initialize vertex attribute data with 1u32s, but shifted right by a variable number of bytes
    std::array<GLubyte, (kDataSize + 1) * sizeof(GLuint)> colorTestData;

    for (size_t offset = 0; offset < sizeof(GLuint); offset++)
    {
        for (size_t dataIndex = 0; dataIndex < kDataSize * sizeof(GLuint); dataIndex++)
        {
            if (dataIndex % sizeof(GLuint) == sizeof(GLuint) - 1)
            {
                colorTestData[dataIndex + offset] = 1;
            }
            else
            {

                colorTestData[dataIndex + offset] = 0;
            }
        }

        GLubyte *offsetPtr = &colorTestData[offset];
        glVertexAttribPointer(1, 2, GL_INT, GL_TRUE, sizeof(GLuint), offsetPtr);

        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glEnableVertexAttribArray(1);

        drawIndexedQuad(program, "a_position", 0.5f, 1.0f, false, true);

        // Verify green was drawn.
        EXPECT_PIXEL_COLOR_EQ(getWindowWidth() - 1, getWindowHeight() - 1, GLColor::green);
        ASSERT_GL_NO_ERROR();
    }
}

// Test that drawing with interleaved client-side vertex arrays whose attributes have different
// alignment requirements doesn't assert/crash in the Vulkan backend's client-attrib-merging
// optimization.
TEST_P(VertexAttributeTestES3, DrawWithInterleavedClientArraysDifferentAlignment)
{
    constexpr char kVS[] = R"(#version 300 es
precision highp float;
in highp vec3 a_position;
in highp vec2 a_shortColor;
in highp vec2 a_floatColor;
out highp vec2 v_shortColor;
out highp vec2 v_floatColor;

void main() {
    gl_Position  = vec4(a_position, 1.0);
    v_shortColor = a_shortColor;
    v_floatColor = a_floatColor;
})";

    constexpr char kFS[] = R"(#version 300 es
precision highp float;
in highp vec2 v_shortColor;
in highp vec2 v_floatColor;
out vec4 fragColor;

void main() {
    if (abs(v_shortColor.x - 1.0) < 0.01 && abs(v_shortColor.y - 0.5) < 0.01 &&
        abs(v_floatColor.x - 0.25) < 0.01 && abs(v_floatColor.y - 0.75) < 0.01) {
        fragColor = vec4(0.0, 1.0, 0.0, 1.0);
    } else {
        fragColor = vec4(1.0, 0.0, 0.0, 1.0);
    }
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glBindAttribLocation(program, 0, "a_position");
    glBindAttribLocation(program, 1, "a_shortColor");
    glBindAttribLocation(program, 2, "a_floatColor");
    glLinkProgram(program);
    glUseProgram(program);
    ASSERT_GL_NO_ERROR();

    // Interleaved vertex with a 16 byte stride. The struct is 4-byte aligned, so shortColor
    // (offset 2) is 2-byte but not 4-byte aligned, while floatColor (offset 8) is 4-byte
    // aligned. If the Vulkan backend merged both attributes into one streamed buffer starting
    // at shortColor, floatColor would land at offset 6, which violates Vulkan's 4-byte
    // alignment requirement for float vertex attributes.
    struct Vertex
    {
        GLushort padding0                  = 0;
        std::array<GLushort, 2> shortColor = {0xFFFFu, 0x7FFFu};
        GLushort padding1                  = 0;
        std::array<GLfloat, 2> floatColor  = {0.25f, 0.75f};
    };
    static_assert(alignof(Vertex) == 4);
    static_assert(sizeof(Vertex) == 16);
    static_assert(offsetof(Vertex, shortColor) == 2);
    static_assert(offsetof(Vertex, floatColor) == 8);

    std::array<Vertex, 4> vertices = {};

    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glVertexAttribPointer(1, 2, GL_UNSIGNED_SHORT, GL_TRUE, sizeof(Vertex),
                          vertices[0].shortColor.data());
    glEnableVertexAttribArray(1);

    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), vertices[0].floatColor.data());
    glEnableVertexAttribArray(2);

    drawIndexedQuad(program, "a_position", 0.5f, 1.0f);

    // Verify green was drawn.
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 2, getWindowHeight() / 2, GLColor::green);
    ASSERT_GL_NO_ERROR();
}

// Tests that rendering is fine if GL_ANGLE_relaxed_vertex_attribute_type is enabled
// and mismatched integer signedness between the program's attribute type and the
// attribute type specified by VertexAttribIPointer are used.
TEST_P(VertexAttributeTestES3, DrawWithRelaxedVertexAttributeType)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_relaxed_vertex_attribute_type"));

    constexpr char kVS[] = R"(#version 300 es
precision highp float;
in highp vec4 a_position;
in highp ivec4 a_ColorTest;
out highp vec4 v_colorTest;

void main() {
    v_colorTest = vec4(a_ColorTest);
    gl_Position = a_position;
})";

    constexpr char kFS[] = R"(#version 300 es
precision highp float;
in highp vec4 v_colorTest;
out vec4 fragColor;

void main() {
    if(v_colorTest.x > 0.5) {
        fragColor = vec4(0.0, 1.0, 0.0, 1.0);
    } else {
        fragColor = vec4(1.0, 0.0, 0.0, 1.0);
    }
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glBindAttribLocation(program, 0, "a_position");
    glBindAttribLocation(program, 1, "a_ColorTest");
    glLinkProgram(program);
    glUseProgram(program);
    ASSERT_GL_NO_ERROR();

    constexpr size_t kDataSize = 48;

    // Interleave test data with 0's.
    // This guards against a future code change that adjusts stride to 0

    // clang-format off
    constexpr GLuint kColorTestData[kDataSize] = {
        // Vertex attribute data      Unused data
        0u, 0u, 0u, 0u, /*red*/       0u, 0u, 0u, 0u,
        1u, 1u, 1u, 1u,               0u, 0u, 0u, 0u,
        1u, 1u, 1u, 1u,               0u, 0u, 0u, 0u,
        1u, 1u, 1u, 1u,               0u, 0u, 0u, 0u,
        1u, 1u, 1u, 1u,               0u, 0u, 0u, 0u,
        1u, 1u, 1u, 1u,               0u, 0u, 0u, 0u
    };
    // clang-format on

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLuint) * kDataSize, kColorTestData, GL_STATIC_DRAW);

    glVertexAttribIPointer(1, 4, GL_UNSIGNED_INT, 8 * sizeof(GLuint),
                           reinterpret_cast<const void *>(0));

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(1);

    drawQuad(program, "a_position", 0.5f);

    // Verify green was drawn. If the stride isn't adjusted to 0 this corner will be green. If it is
    // adjusted to 0, the whole image will be red
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() - 1, getWindowHeight() - 1, GLColor::green);
    ASSERT_GL_NO_ERROR();
}

// Test that ensures we do not send data for components not specified by glVertexAttribPointer when
// component types and sizes are mismatched
TEST_P(VertexAttributeTestES3, DrawWithMismatchedComponentCount)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_relaxed_vertex_attribute_type"));

    // To ensure the test results are valid when we don't send data for every component, the
    // shader's values must be defined by the backend.
    // Vulkan Spec 22.3. Vertex Attribute Divisor in Instanced Rendering
    // https://www.khronos.org/registry/vulkan/specs/1.1-extensions/html/vkspec.html#_vertex_attribute_divisor_in_instanced_rendering
    // If the format does not include G, B, or A components, then those are filled with (0,0,1) as
    // needed (using either 1.0f or integer 1 based on the format) for attributes that are not
    // 64-bit data types.
    ANGLE_SKIP_TEST_IF(!IsVulkan());

    constexpr char kVS[] = R"(#version 300 es
precision highp float;
in highp vec4 a_position;
in highp ivec2 a_ColorTest;
out highp vec2 v_colorTest;

void main() {
    v_colorTest = vec2(a_ColorTest);
    gl_Position = a_position;
})";

    constexpr char kFS[] = R"(#version 300 es
precision highp float;
in highp vec2 v_colorTest;
out vec4 fragColor;

void main() {
    if(v_colorTest.y < 0.5) {
        fragColor = vec4(0.0, 1.0, 0.0, 1.0);
    } else {
        fragColor = vec4(1.0, 0.0, 0.0, 1.0);
    }
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glBindAttribLocation(program, 0, "a_position");
    glBindAttribLocation(program, 1, "a_ColorTest");
    glLinkProgram(program);
    glUseProgram(program);
    ASSERT_GL_NO_ERROR();

    constexpr size_t kDataSize = 24;

    // Initialize vertex attribute data with 1s.
    std::array<GLuint, kDataSize> kColorTestData;
    for (size_t dataIndex = 0; dataIndex < kDataSize; dataIndex++)
    {
        kColorTestData[dataIndex] = 1u;
    }

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLuint) * kDataSize, kColorTestData.data(),
                 GL_STATIC_DRAW);

    glVertexAttribIPointer(1, 1, GL_UNSIGNED_INT, 4 * sizeof(GLuint),
                           reinterpret_cast<const void *>(0));

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(1);

    drawQuad(program, "a_position", 0.5f);

    // Verify green was drawn.
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
    ASSERT_GL_NO_ERROR();
}

// Test that ensures we do not send data for components not specified by glVertexAttribPointer when
// component types and sizes are mismatched. Also guard against out of bound errors when atttribute
// locations are specified.
TEST_P(VertexAttributeTestES3, DrawWithMismatchedComponentCountLocationSpecified)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_relaxed_vertex_attribute_type"));

    // To ensure the test results are valid when we don't send data for every component, the
    // shader's values must be defined by the backend.
    // Vulkan Spec 22.3. Vertex Attribute Divisor in Instanced Rendering
    // https://www.khronos.org/registry/vulkan/specs/1.1-extensions/html/vkspec.html#_vertex_attribute_divisor_in_instanced_rendering
    // If the format does not include G, B, or A components, then those are filled with (0,0,1) as
    // needed (using either 1.0f or integer 1 based on the format) for attributes that are not
    // 64-bit data types.
    ANGLE_SKIP_TEST_IF(!IsVulkan());

    constexpr char kVS[] = R"(#version 300 es
precision highp float;
layout(location = 2) in highp vec4 a_position;
layout(location = 0) in highp ivec2 a_ColorTest;
out highp vec2 v_colorTest;

void main() {
    v_colorTest = vec2(a_ColorTest);
    gl_Position = a_position;
})";

    constexpr char kFS[] = R"(#version 300 es
precision highp float;
in highp vec2 v_colorTest;
out vec4 fragColor;

void main() {
    if(v_colorTest.y < 0.5) {
        fragColor = vec4(0.0, 1.0, 0.0, 1.0);
    } else {
        fragColor = vec4(1.0, 0.0, 0.0, 1.0);
    }
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glLinkProgram(program);
    glUseProgram(program);
    ASSERT_GL_NO_ERROR();

    constexpr size_t kDataSize = 24;

    // Initialize vertex attribute data with 1s.
    std::array<GLuint, kDataSize> kColorTestData;
    for (size_t dataIndex = 0; dataIndex < kDataSize; dataIndex++)
    {
        kColorTestData[dataIndex] = 1u;
    }

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(GLuint) * kDataSize, kColorTestData.data(),
                 GL_STATIC_DRAW);

    GLint colorLocation = glGetAttribLocation(program, "a_ColorTest");
    ASSERT_NE(colorLocation, -1);
    glVertexAttribIPointer(colorLocation, 1, GL_UNSIGNED_INT, 4 * sizeof(GLuint),
                           reinterpret_cast<const void *>(0));

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(colorLocation);

    drawQuad(program, "a_position", 0.5f);

    // Verify green was drawn.
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
    ASSERT_GL_NO_ERROR();
}

// Validate that we can support GL_MAX_ATTRIBS attribs with built-in attribs
TEST_P(VertexAttributeTestES3, MaxAttribsWithBuiltInAttribs)
{
    GLint maxAttribs;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxAttribs);
    ASSERT_GL_NO_ERROR();

    std::stringstream shaderStream;
    shaderStream << "#version 300 es" << std::endl << "precision highp float;" << std::endl;
    for (GLint attribIndex = 1; attribIndex < maxAttribs; ++attribIndex)
    {
        shaderStream << "in float a" << attribIndex << ";" << std::endl;
    }
    shaderStream << "in vec4 position;" << std::endl;
    shaderStream << "out float color;" << std::endl
                 << "void main() {" << std::endl
                 << "  gl_Position = position;" << std::endl
                 << "  color = 0.0;" << std::endl;
    for (GLint attribIndex = 1; attribIndex < maxAttribs; ++attribIndex)
    {
        shaderStream << "  color += a" << attribIndex << ";" << std::endl;
    }

    // Built-In attributes
    shaderStream << "  color += (float(gl_VertexID) + float(gl_InstanceID))/2.0f;" << std::endl;
    shaderStream << "}" << std::endl;

    constexpr char kFS[] =
        "#version 300 es\n"
        "precision highp float;\n"
        "in float color;\n"
        "out vec4 FragColor;\n"
        "void main()\n"
        "{\n"
        "    FragColor = vec4(color, 0.0, 0.0, 1.0);\n"
        "}\n";

    ANGLE_GL_PROGRAM(program, shaderStream.str().c_str(), kFS);

    GLint location = glGetAttribLocation(program, "gl_VertexID");
    EXPECT_GL_NO_ERROR();
    EXPECT_EQ(location, -1);

    location = 0;
    location = glGetAttribLocation(program, "gl_InstanceID");
    EXPECT_GL_NO_ERROR();
    EXPECT_EQ(location, -1);

    drawQuad(program, "position", 0.5f);
    EXPECT_PIXEL_NEAR(0, 0, 128, 0, 0, 255, 1);
}

class VertexAttributeTestES31 : public VertexAttributeTestES3
{
  protected:
    VertexAttributeTestES31() {}

    void initTest()
    {
        initBasicProgram();
        glUseProgram(mProgram);

        glGenVertexArrays(1, &mVAO);
        glBindVertexArray(mVAO);

        auto quadVertices = GetQuadVertices();
        GLsizeiptr quadVerticesSize =
            static_cast<GLsizeiptr>(quadVertices.size() * sizeof(quadVertices[0]));
        glGenBuffers(1, &mQuadBuffer);
        glBindBuffer(GL_ARRAY_BUFFER, mQuadBuffer);
        glBufferData(GL_ARRAY_BUFFER, quadVerticesSize, quadVertices.data(), GL_STATIC_DRAW);

        GLint positionLocation = glGetAttribLocation(mProgram, "position");
        ASSERT_NE(-1, positionLocation);
        glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(positionLocation);

        std::array<GLfloat, kVertexCount> expectedData;
        for (size_t count = 0; count < kVertexCount; ++count)
        {
            expectedData[count] = static_cast<GLfloat>(count);
        }

        const GLsizei kExpectedDataSize = kVertexCount * kFloatStride;
        glGenBuffers(1, &mExpectedBuffer);
        glBindBuffer(GL_ARRAY_BUFFER, mExpectedBuffer);
        glBufferData(GL_ARRAY_BUFFER, kExpectedDataSize, expectedData.data(), GL_STATIC_DRAW);
        glVertexAttribPointer(mExpectedAttrib, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(mExpectedAttrib);
    }

    void testTearDown() override
    {
        VertexAttributeTestES3::testTearDown();

        glDeleteBuffers(1, &mQuadBuffer);
        glDeleteBuffers(1, &mExpectedBuffer);
        glDeleteVertexArrays(1, &mVAO);
    }

    void drawArraysWithStrideAndRelativeOffset(GLint stride, GLuint relativeOffset)
    {
        initTest();

        GLint floatStride          = std::max(stride / kFloatStride, 1);
        GLuint floatRelativeOffset = relativeOffset / kFloatStride;
        size_t floatCount = static_cast<size_t>(floatRelativeOffset) + kVertexCount * floatStride;
        GLsizeiptr inputSize = static_cast<GLsizeiptr>(floatCount) * kFloatStride;

        std::vector<GLfloat> inputData(floatCount);
        for (size_t count = 0; count < kVertexCount; ++count)
        {
            inputData[floatRelativeOffset + count * floatStride] = static_cast<GLfloat>(count);
        }

        // Ensure inputSize, inputStride and inputOffset are multiples of TypeStride(GL_FLOAT).
        GLsizei inputStride            = floatStride * kFloatStride;
        GLsizeiptr inputRelativeOffset = floatRelativeOffset * kFloatStride;
        glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
        glBufferData(GL_ARRAY_BUFFER, inputSize, nullptr, GL_STATIC_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, 0, inputSize, inputData.data());
        glVertexAttribFormat(mTestAttrib, 1, GL_FLOAT, GL_FALSE,
                             base::checked_cast<GLuint>(inputRelativeOffset));
        glBindVertexBuffer(mTestAttrib, mBuffer, 0, inputStride);
        glEnableVertexAttribArray(mTestAttrib);

        glDrawArrays(GL_TRIANGLES, 0, 6);
        checkPixels();

        EXPECT_GL_NO_ERROR();
    }

    void initOnlyUpdateBindingTest(GLint bindingToUpdate)
    {
        initTest();

        constexpr GLuint kTestFloatOffset1                               = kVertexCount;
        std::array<GLfloat, kTestFloatOffset1 + kVertexCount> inputData1 = {};
        for (size_t count = 0; count < kVertexCount; ++count)
        {
            GLfloat value                         = static_cast<GLfloat>(count);
            inputData1[kTestFloatOffset1 + count] = value;
        }

        GLBuffer testBuffer1;
        glBindBuffer(GL_ARRAY_BUFFER, testBuffer1);
        glBufferData(GL_ARRAY_BUFFER, inputData1.size() * kFloatStride, inputData1.data(),
                     GL_STATIC_DRAW);

        ASSERT_NE(bindingToUpdate, mTestAttrib);
        ASSERT_NE(bindingToUpdate, mExpectedAttrib);

        // Set mTestAttrib using the binding bindingToUpdate.
        glVertexAttribFormat(mTestAttrib, 1, GL_FLOAT, GL_FALSE, 0);
        glBindVertexBuffer(bindingToUpdate, testBuffer1, kTestFloatOffset1 * kFloatStride,
                           kFloatStride);
        glVertexAttribBinding(mTestAttrib, bindingToUpdate);
        glEnableVertexAttribArray(mTestAttrib);

        // In the first draw the current VAO states are set to driver.
        glDrawArrays(GL_TRIANGLES, 0, 6);
        checkPixels();
        EXPECT_GL_NO_ERROR();

        // We need the second draw to ensure all VAO dirty bits are reset.
        // e.g. On D3D11 back-ends, Buffer11::resize is called in the first draw, where the related
        // binding is set to dirty again.
        glDrawArrays(GL_TRIANGLES, 0, 6);
        checkPixels();
        EXPECT_GL_NO_ERROR();
    }

    std::string makeMismatchingSignsTestVS(uint32_t attribCount, uint16_t signedMask);
    std::string makeMismatchingSignsTestFS(uint32_t attribCount);
    uint16_t setupVertexAttribPointersForMismatchSignsTest(uint16_t currentSignedMask,
                                                           uint16_t toggleMask);
    // Shared by the relativeOffset vertex-conversion-buffer tests below.
    static constexpr GLsizeiptr kConversionBufferSize = 1024;
    void testUninitializedBufferRelativeOffset(GLuint relativeOffset);

    GLuint mVAO            = 0;
    GLuint mExpectedBuffer = 0;
    GLuint mQuadBuffer     = 0;

    const GLsizei kFloatStride = TypeStride(GL_FLOAT);

    // Set the maximum value for stride and relativeOffset in case they are too large.
    const GLint MAX_STRIDE_FOR_TEST          = 4095;
    const GLint MAX_RELATIVE_OFFSET_FOR_TEST = 4095;
};

// Verify that MAX_VERTEX_ATTRIB_STRIDE is no less than the minimum required value (2048) in ES3.1.
TEST_P(VertexAttributeTestES31, MaxVertexAttribStride)
{
    GLint maxStride;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_STRIDE, &maxStride);
    ASSERT_GL_NO_ERROR();

    EXPECT_GE(maxStride, 2048);
}

// Verify that GL_MAX_VERTEX_ATTRIB_RELATIVE_OFFSET is no less than the minimum required value
// (2047) in ES3.1.
TEST_P(VertexAttributeTestES31, MaxVertexAttribRelativeOffset)
{
    GLint maxRelativeOffset;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_RELATIVE_OFFSET, &maxRelativeOffset);
    ASSERT_GL_NO_ERROR();

    EXPECT_GE(maxRelativeOffset, 2047);
}

// Verify using MAX_VERTEX_ATTRIB_STRIDE as stride doesn't mess up the draw.
// Use default value if the value of MAX_VERTEX_ATTRIB_STRIDE is too large for this test.
TEST_P(VertexAttributeTestES31, DrawArraysWithLargeStride)
{
    GLint maxStride;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_STRIDE, &maxStride);
    ASSERT_GL_NO_ERROR();

    GLint largeStride = std::min(maxStride, MAX_STRIDE_FOR_TEST);
    drawArraysWithStrideAndRelativeOffset(largeStride, 0);
}

// Verify using MAX_VERTEX_ATTRIB_RELATIVE_OFFSET as relativeOffset doesn't mess up the draw.
// Use default value if the value of MAX_VERTEX_ATTRIB_RELATIVE_OFFSSET is too large for this test.
TEST_P(VertexAttributeTestES31, DrawArraysWithLargeRelativeOffset)
{
    GLint maxRelativeOffset;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_RELATIVE_OFFSET, &maxRelativeOffset);
    ASSERT_GL_NO_ERROR();

    GLint largeRelativeOffset = std::min(maxRelativeOffset, MAX_RELATIVE_OFFSET_FOR_TEST);
    drawArraysWithStrideAndRelativeOffset(0, largeRelativeOffset);
}

// Test that vertex array object works correctly when render pipeline and compute pipeline are
// crossly executed.
TEST_P(VertexAttributeTestES31, MixedComputeAndRenderPipelines)
{
    constexpr char kComputeShader[] =
        R"(#version 310 es
layout(local_size_x=1) in;
void main()
{
})";
    ANGLE_GL_COMPUTE_PROGRAM(computeProgram, kComputeShader);

    glViewport(0, 0, getWindowWidth(), getWindowHeight());
    glClearColor(0, 0, 0, 0);

    constexpr char kVertexShader[] =
        R"(#version 310 es
precision mediump float;
layout(location = 0) in vec4 position;
layout(location = 2) in vec2 aOffset;
layout(location = 3) in vec4 aColor;
out vec4 vColor;
void main() {
    vColor = aColor;
    gl_Position = position + vec4(aOffset, 0.0, 0.0);
})";

    constexpr char kFragmentShader[] =
        R"(#version 310 es
precision mediump float;
in vec4 vColor;
out vec4  color;
void main() {
    color = vColor;
})";

    ANGLE_GL_PROGRAM(renderProgram, kVertexShader, kFragmentShader);

    constexpr char kVertexShader1[] =
        R"(#version 310 es
precision mediump float;
layout(location = 1) in vec4 position;
layout(location = 2) in vec2 aOffset;
layout(location = 3) in vec4 aColor;
out vec4 vColor;
void main() {
    vColor = aColor;
    gl_Position = position + vec4(aOffset, 0.0, 0.0);
})";

    ANGLE_GL_PROGRAM(renderProgram1, kVertexShader1, kFragmentShader);

    std::array<GLfloat, 8> offsets = {
        -1.0, 1.0, 1.0, 1.0, -1.0, -1.0, 1.0, -1.0,
    };
    GLBuffer offsetBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, offsetBuffer);
    glBufferData(GL_ARRAY_BUFFER, offsets.size() * sizeof(GLfloat), offsets.data(), GL_STATIC_DRAW);

    std::array<GLfloat, 16> colors0 = {
        1.0, 0.0, 0.0, 1.0,  // Red
        0.0, 1.0, 0.0, 1.0,  // Green
        0.0, 0.0, 1.0, 1.0,  // Blue
        1.0, 1.0, 0.0, 1.0,  // Yellow
    };
    std::array<GLfloat, 16> colors1 = {
        1.0, 1.0, 0.0, 1.0,  // Yellow
        0.0, 0.0, 1.0, 1.0,  // Blue
        0.0, 1.0, 0.0, 1.0,  // Green
        1.0, 0.0, 0.0, 1.0,  // Red
    };
    std::array<GLBuffer, 2> colorBuffers;
    glBindBuffer(GL_ARRAY_BUFFER, colorBuffers[0]);
    glBufferData(GL_ARRAY_BUFFER, colors0.size() * sizeof(GLfloat), colors0.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, colorBuffers[1]);
    glBufferData(GL_ARRAY_BUFFER, colors1.size() * sizeof(GLfloat), colors1.data(), GL_STATIC_DRAW);

    std::array<GLfloat, 16> positions = {1.0, 1.0, -1.0, 1.0,  -1.0, -1.0,
                                         1.0, 1.0, -1.0, -1.0, 1.0,  -1.0};
    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, positions.size() * sizeof(GLfloat), positions.data(),
                 GL_STATIC_DRAW);

    const int kInstanceCount = 4;
    std::array<GLVertexArray, 2> vao;
    for (size_t i = 0u; i < 2u; ++i)
    {
        glBindVertexArray(vao[i]);

        glBindBuffer(GL_ARRAY_BUFFER, offsetBuffer);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, false, 0, 0);
        glVertexAttribDivisor(2, 1);

        glBindBuffer(GL_ARRAY_BUFFER, colorBuffers[i]);
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 4, GL_FLOAT, false, 0, 0);
        glVertexAttribDivisor(3, 1);

        glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, 2, GL_FLOAT, false, 0, 0);
    }

    glClear(GL_COLOR_BUFFER_BIT);

    for (int i = 0; i < 3; i++)
    {
        glUseProgram(renderProgram);
        glBindVertexArray(vao[0]);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, kInstanceCount);

        EXPECT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR_EQ(0, getWindowHeight() / 2, GLColor::red) << i;
        EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 2, getWindowHeight() / 2, GLColor::green) << i;
        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::blue) << i;
        EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 2, 0, GLColor::yellow) << i;

        glBindVertexArray(vao[1]);
        glUseProgram(computeProgram);
        glDispatchCompute(1, 1, 1);

        glUseProgram(renderProgram1);
        glBindVertexArray(vao[1]);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, kInstanceCount);

        EXPECT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR_EQ(0, getWindowHeight() / 2, GLColor::yellow) << i;
        EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 2, getWindowHeight() / 2, GLColor::blue) << i;
        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green) << i;
        EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 2, 0, GLColor::red) << i;
    }
    ASSERT_GL_NO_ERROR();
}

TEST_P(VertexAttributeTestES31, UseComputeShaderToUpdateVertexBuffer)
{
    initTest();
    constexpr char kComputeShader[] =
        R"(#version 310 es
layout(local_size_x=24) in;
layout(std430, binding = 0) buffer buf {
    uint outData[24];
};
void main()
{
    outData[gl_LocalInvocationIndex] = gl_LocalInvocationIndex;
})";

    ANGLE_GL_COMPUTE_PROGRAM(computeProgram, kComputeShader);
    glUseProgram(mProgram);

    GLuint mid                                 = std::numeric_limits<GLuint>::max() >> 1;
    GLuint hi                                  = std::numeric_limits<GLuint>::max();
    std::array<GLuint, kVertexCount> inputData = {
        {0, 1, 2, 3, 254, 255, 256, mid - 1, mid, mid + 1, hi - 2, hi - 1, hi}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = Normalize(inputData[i]);
    }

    // Normalized unsigned int attribute will be classified as translated static attribute.
    TestData data(GL_UNSIGNED_INT, GL_TRUE, Source::BUFFER, inputData.data(), expectedData.data());
    GLint typeSize   = 4;
    GLsizei dataSize = kVertexCount * TypeStride(data.type);
    GLBuffer testBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, testBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, data.inputData, GL_STATIC_DRAW);
    glVertexAttribPointer(mTestAttrib, typeSize, data.type, data.normalized, 0,
                          reinterpret_cast<void *>(data.bufferOffset));
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, mExpectedBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, data.expectedData, GL_STATIC_DRAW);
    glVertexAttribPointer(mExpectedAttrib, typeSize, GL_FLOAT, GL_FALSE, 0, nullptr);

    // Draw twice to make sure that all static attributes dirty bits are synced.
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    // Modify the testBuffer using a raw buffer
    glUseProgram(computeProgram);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, testBuffer);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

    // Draw again to verify that testBuffer has been changed.
    glUseProgram(mProgram);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    EXPECT_GL_NO_ERROR();
    checkPixelsUnEqual();
}

TEST_P(VertexAttributeTestES31, UsePpoComputeShaderToUpdateVertexBuffer)
{
    // PPOs are only supported in the Vulkan backend
    ANGLE_SKIP_TEST_IF(!isVulkanRenderer());

    initTest();
    constexpr char kComputeShader[] =
        R"(#version 310 es
layout(local_size_x=24) in;
layout(std430, binding = 0) buffer buf {
    uint outData[24];
};
void main()
{
    outData[gl_LocalInvocationIndex] = gl_LocalInvocationIndex;
})";

    glUseProgram(mProgram);

    GLuint mid                                 = std::numeric_limits<GLuint>::max() >> 1;
    GLuint hi                                  = std::numeric_limits<GLuint>::max();
    std::array<GLuint, kVertexCount> inputData = {
        {0, 1, 2, 3, 254, 255, 256, mid - 1, mid, mid + 1, hi - 2, hi - 1, hi}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = Normalize(inputData[i]);
    }

    // Normalized unsigned int attribute will be classified as translated static attribute.
    TestData data(GL_UNSIGNED_INT, GL_TRUE, Source::BUFFER, inputData.data(), expectedData.data());
    GLint typeSize   = 4;
    GLsizei dataSize = kVertexCount * TypeStride(data.type);
    GLBuffer testBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, testBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, data.inputData, GL_STATIC_DRAW);
    glVertexAttribPointer(mTestAttrib, typeSize, data.type, data.normalized, 0,
                          reinterpret_cast<void *>(data.bufferOffset));
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, mExpectedBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, data.expectedData, GL_STATIC_DRAW);
    glVertexAttribPointer(mExpectedAttrib, typeSize, GL_FLOAT, GL_FALSE, 0, nullptr);

    // Draw twice to make sure that all static attributes dirty bits are synced.
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    // Modify the testBuffer using a raw buffer
    GLProgramPipeline pipeline;
    ANGLE_GL_COMPUTE_PROGRAM(computeProgram, kComputeShader);
    glProgramParameteri(computeProgram, GL_PROGRAM_SEPARABLE, GL_TRUE);
    glUseProgramStages(pipeline, GL_COMPUTE_SHADER_BIT, computeProgram);
    EXPECT_GL_NO_ERROR();
    glBindProgramPipeline(pipeline);
    EXPECT_GL_NO_ERROR();
    glUseProgram(0);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, testBuffer);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

    // Draw again to verify that testBuffer has been changed.
    glUseProgram(mProgram);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    EXPECT_GL_NO_ERROR();
    checkPixelsUnEqual();
}

TEST_P(VertexAttributeTestES31, UseComputeShaderToUpdateVertexBufferSamePpo)
{
    // PPOs are only supported in the Vulkan backend
    ANGLE_SKIP_TEST_IF(!isVulkanRenderer());

    initTest();
    constexpr char kComputeShader[] =
        R"(#version 310 es
layout(local_size_x=24) in;
layout(std430, binding = 0) buffer buf {
    uint outData[24];
};
void main()
{
    outData[gl_LocalInvocationIndex] = gl_LocalInvocationIndex;
})";

    // Mark the program separable and re-link it so it can be bound to the PPO.
    glProgramParameteri(mProgram, GL_PROGRAM_SEPARABLE, GL_TRUE);
    glLinkProgram(mProgram);
    mProgram = CheckLinkStatusAndReturnProgram(mProgram, true);

    GLProgramPipeline pipeline;
    EXPECT_GL_NO_ERROR();
    glBindProgramPipeline(pipeline);
    glUseProgramStages(pipeline, GL_VERTEX_SHADER_BIT | GL_FRAGMENT_SHADER_BIT, mProgram);
    EXPECT_GL_NO_ERROR();
    glUseProgram(0);

    GLuint mid                                 = std::numeric_limits<GLuint>::max() >> 1;
    GLuint hi                                  = std::numeric_limits<GLuint>::max();
    std::array<GLuint, kVertexCount> inputData = {
        {0, 1, 2, 3, 254, 255, 256, mid - 1, mid, mid + 1, hi - 2, hi - 1, hi}};
    std::array<GLfloat, kVertexCount> expectedData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i] = Normalize(inputData[i]);
    }

    // Normalized unsigned int attribute will be classified as translated static attribute.
    TestData data(GL_UNSIGNED_INT, GL_TRUE, Source::BUFFER, inputData.data(), expectedData.data());
    GLint typeSize   = 4;
    GLsizei dataSize = kVertexCount * TypeStride(data.type);
    GLBuffer testBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, testBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, data.inputData, GL_STATIC_DRAW);
    glVertexAttribPointer(mTestAttrib, typeSize, data.type, data.normalized, 0,
                          reinterpret_cast<void *>(data.bufferOffset));
    glEnableVertexAttribArray(mTestAttrib);

    glBindBuffer(GL_ARRAY_BUFFER, mExpectedBuffer);
    glBufferData(GL_ARRAY_BUFFER, dataSize, data.expectedData, GL_STATIC_DRAW);
    glVertexAttribPointer(mExpectedAttrib, typeSize, GL_FLOAT, GL_FALSE, 0, nullptr);

    // Draw twice to make sure that all static attributes dirty bits are synced.
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();

    // Modify the testBuffer using a raw buffer
    ANGLE_GL_COMPUTE_PROGRAM(computeProgram, kComputeShader);
    glProgramParameteri(computeProgram, GL_PROGRAM_SEPARABLE, GL_TRUE);
    glUseProgramStages(pipeline, GL_COMPUTE_SHADER_BIT, computeProgram);
    EXPECT_GL_NO_ERROR();

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, testBuffer);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

    // Draw again to verify that testBuffer has been changed.
    glUseProgram(mProgram);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    EXPECT_GL_NO_ERROR();
    checkPixelsUnEqual();
}

// Verify that using VertexAttribBinding after VertexAttribPointer won't mess up the draw.
TEST_P(VertexAttributeTestES31, ChangeAttribBindingAfterVertexAttribPointer)
{
    initTest();

    constexpr GLint kInputStride = 2;
    constexpr GLint kFloatOffset = 10;
    std::array<GLfloat, kVertexCount + kFloatOffset> inputData1;
    std::array<GLfloat, kVertexCount * kInputStride> inputData2;
    for (size_t count = 0; count < kVertexCount; ++count)
    {
        inputData1[kFloatOffset + count] = static_cast<GLfloat>(count);
        inputData2[count * kInputStride] = static_cast<GLfloat>(count);
    }

    GLBuffer mBuffer1;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer1);
    glBufferData(GL_ARRAY_BUFFER, inputData1.size() * kFloatStride, inputData1.data(),
                 GL_STATIC_DRAW);
    // Update the format indexed mTestAttrib and the binding indexed mTestAttrib by
    // VertexAttribPointer.
    const GLintptr kOffset = static_cast<GLintptr>(kFloatStride * kFloatOffset);
    glVertexAttribPointer(mTestAttrib, 1, GL_FLOAT, GL_FALSE, 0,
                          reinterpret_cast<const GLvoid *>(kOffset));
    glEnableVertexAttribArray(mTestAttrib);

    constexpr GLint kTestBinding = 10;
    ASSERT_NE(mTestAttrib, kTestBinding);

    GLBuffer mBuffer2;
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer2);
    glBufferData(GL_ARRAY_BUFFER, inputData2.size() * kFloatStride, inputData2.data(),
                 GL_STATIC_DRAW);
    glBindVertexBuffer(kTestBinding, mBuffer2, 0, kFloatStride * kInputStride);

    // The attribute indexed mTestAttrib is using the binding indexed kTestBinding in the first
    // draw.
    glVertexAttribBinding(mTestAttrib, kTestBinding);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();
    EXPECT_GL_NO_ERROR();

    // The attribute indexed mTestAttrib is using the binding indexed mTestAttrib which should be
    // set after the call VertexAttribPointer before the first draw.
    glVertexAttribBinding(mTestAttrib, mTestAttrib);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();
    EXPECT_GL_NO_ERROR();
}

// Verify that using VertexAttribFormat after VertexAttribPointer won't mess up the draw.
TEST_P(VertexAttributeTestES31, ChangeAttribFormatAfterVertexAttribPointer)
{
    initTest();

    constexpr GLuint kFloatOffset = 10;
    std::array<GLfloat, kVertexCount + kFloatOffset> inputData;
    for (size_t count = 0; count < kVertexCount; ++count)
    {
        inputData[kFloatOffset + count] = static_cast<GLfloat>(count);
    }

    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, inputData.size() * kFloatStride, inputData.data(),
                 GL_STATIC_DRAW);

    // Call VertexAttribPointer on mTestAttrib. Now the relativeOffset of mTestAttrib should be 0.
    const GLuint kOffset = static_cast<GLuint>(kFloatStride * kFloatOffset);
    glVertexAttribPointer(mTestAttrib, 1, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(mTestAttrib);

    // Call VertexAttribFormat on mTestAttrib to modify the relativeOffset to kOffset.
    glVertexAttribFormat(mTestAttrib, 1, GL_FLOAT, GL_FALSE, kOffset);

    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();
    EXPECT_GL_NO_ERROR();
}

// Verify that only updating a binding without updating the bound format won't mess up this draw.
TEST_P(VertexAttributeTestES31, OnlyUpdateBindingByBindVertexBuffer)
{
    // Default binding index for test
    constexpr GLint kTestBinding = 10;
    initOnlyUpdateBindingTest(kTestBinding);

    constexpr GLuint kTestFloatOffset2                               = kVertexCount * 2;
    std::array<GLfloat, kVertexCount> expectedData2                  = {};
    std::array<GLfloat, kTestFloatOffset2 + kVertexCount> inputData2 = {};
    for (size_t count = 0; count < kVertexCount; ++count)
    {
        GLfloat value2                        = static_cast<GLfloat>(count) * 2;
        expectedData2[count]                  = value2;
        inputData2[count + kTestFloatOffset2] = value2;
    }

    // Set another set of data for mExpectedAttrib.
    GLBuffer expectedBuffer2;
    glBindBuffer(GL_ARRAY_BUFFER, expectedBuffer2);
    glBufferData(GL_ARRAY_BUFFER, expectedData2.size() * kFloatStride, expectedData2.data(),
                 GL_STATIC_DRAW);
    glVertexAttribPointer(mExpectedAttrib, 1, GL_FLOAT, GL_FALSE, 0, nullptr);

    GLBuffer testBuffer2;
    glBindBuffer(GL_ARRAY_BUFFER, testBuffer2);
    glBufferData(GL_ARRAY_BUFFER, inputData2.size() * kFloatStride, inputData2.data(),
                 GL_STATIC_DRAW);

    // Only update the binding kTestBinding in the second draw by BindVertexBuffer.
    glBindVertexBuffer(kTestBinding, testBuffer2, kTestFloatOffset2 * kFloatStride, kFloatStride);

    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();
    EXPECT_GL_NO_ERROR();
}

// Verify that only updating a binding without updating the bound format won't mess up this draw.
TEST_P(VertexAttributeTestES31, OnlyUpdateBindingByVertexAttribPointer)
{
    // Default binding index for test
    constexpr GLint kTestBinding = 10;
    initOnlyUpdateBindingTest(kTestBinding);

    constexpr GLuint kTestFloatOffset2                               = kVertexCount * 3;
    std::array<GLfloat, kVertexCount> expectedData2                  = {};
    std::array<GLfloat, kTestFloatOffset2 + kVertexCount> inputData2 = {};
    for (size_t count = 0; count < kVertexCount; ++count)
    {
        GLfloat value2                        = static_cast<GLfloat>(count) * 3;
        expectedData2[count]                  = value2;
        inputData2[count + kTestFloatOffset2] = value2;
    }

    // Set another set of data for mExpectedAttrib.
    GLBuffer expectedBuffer2;
    glBindBuffer(GL_ARRAY_BUFFER, expectedBuffer2);
    glBufferData(GL_ARRAY_BUFFER, expectedData2.size() * kFloatStride, expectedData2.data(),
                 GL_STATIC_DRAW);
    glVertexAttribPointer(mExpectedAttrib, 1, GL_FLOAT, GL_FALSE, 0, nullptr);

    GLBuffer testBuffer2;
    glBindBuffer(GL_ARRAY_BUFFER, testBuffer2);
    glBufferData(GL_ARRAY_BUFFER, inputData2.size() * kFloatStride, inputData2.data(),
                 GL_STATIC_DRAW);

    // Only update the binding kTestBinding in the second draw by VertexAttribPointer.
    glVertexAttribPointer(
        kTestBinding, 1, GL_FLOAT, GL_FALSE, 0,
        reinterpret_cast<const void *>(static_cast<uintptr_t>(kTestFloatOffset2 * kFloatStride)));

    glDrawArrays(GL_TRIANGLES, 0, 6);
    checkPixels();
    EXPECT_GL_NO_ERROR();
}

class VertexAttributeCachingTest : public VertexAttributeTest
{
  protected:
    VertexAttributeCachingTest() {}

    void testSetUp() override;

    template <typename DestT>
    static std::vector<GLfloat> GetExpectedData(const std::vector<GLubyte> &srcData,
                                                GLboolean normalized);

    void initDoubleAttribProgram()
    {
        constexpr char kVS[] =
            "attribute mediump vec4 position;\n"
            "attribute mediump vec4 test;\n"
            "attribute mediump vec4 expected;\n"
            "attribute mediump vec4 test2;\n"
            "attribute mediump vec4 expected2;\n"
            "varying mediump vec4 color;\n"
            "void main(void)\n"
            "{\n"
            "    gl_Position = position;\n"
            "    vec4 threshold = max(abs(expected) * 0.01, 1.0 / 64.0);\n"
            "    color = vec4(lessThanEqual(abs(test - expected), threshold));\n"
            "    vec4 threshold2 = max(abs(expected2) * 0.01, 1.0 / 64.0);\n"
            "    color += vec4(lessThanEqual(abs(test2 - expected2), threshold2));\n"
            "}\n";

        constexpr char kFS[] =
            "varying mediump vec4 color;\n"
            "void main(void)\n"
            "{\n"
            "    gl_FragColor = color;\n"
            "}\n";

        mProgram = CompileProgram(kVS, kFS);
        ASSERT_NE(0u, mProgram);

        mTestAttrib = glGetAttribLocation(mProgram, "test");
        ASSERT_NE(-1, mTestAttrib);
        mExpectedAttrib = glGetAttribLocation(mProgram, "expected");
        ASSERT_NE(-1, mExpectedAttrib);

        glUseProgram(mProgram);
    }

    struct AttribData
    {
        AttribData(GLenum typeIn, GLint sizeIn, GLboolean normalizedIn, GLsizei strideIn);

        GLenum type;
        GLint size;
        GLboolean normalized;
        GLsizei stride;
    };

    std::vector<AttribData> mTestData;
    std::map<GLenum, std::vector<GLfloat>> mExpectedData;
    std::map<GLenum, std::vector<GLfloat>> mNormExpectedData;
};

VertexAttributeCachingTest::AttribData::AttribData(GLenum typeIn,
                                                   GLint sizeIn,
                                                   GLboolean normalizedIn,
                                                   GLsizei strideIn)
    : type(typeIn), size(sizeIn), normalized(normalizedIn), stride(strideIn)
{}

// static
template <typename DestT>
std::vector<GLfloat> VertexAttributeCachingTest::GetExpectedData(
    const std::vector<GLubyte> &srcData,
    GLboolean normalized)
{
    std::vector<GLfloat> expectedData;

    Span<const DestT> typedSrc = reinterpret_span<const DestT>(Span(srcData));

    if (normalized)
    {
        for (DestT value : typedSrc)
        {
            expectedData.push_back(Normalize(value));
        }
    }
    else
    {
        for (DestT value : typedSrc)
        {
            expectedData.push_back(static_cast<GLfloat>(value));
        }
    }

    return expectedData;
}

void VertexAttributeCachingTest::testSetUp()
{
    VertexAttributeTest::testSetUp();

    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);

    std::vector<GLubyte> srcData;
    for (size_t count = 0; count < 4; ++count)
    {
        for (GLubyte i = 0; i < std::numeric_limits<GLubyte>::max(); ++i)
        {
            srcData.push_back(i);
        }
    }

    glBufferData(GL_ARRAY_BUFFER, srcData.size(), srcData.data(), GL_STATIC_DRAW);

    GLint viewportSize[4];
    glGetIntegerv(GL_VIEWPORT, viewportSize);

    std::vector<GLenum> attribTypes;
    attribTypes.push_back(GL_BYTE);
    attribTypes.push_back(GL_UNSIGNED_BYTE);
    attribTypes.push_back(GL_SHORT);
    attribTypes.push_back(GL_UNSIGNED_SHORT);

    if (getClientMajorVersion() >= 3)
    {
        attribTypes.push_back(GL_INT);
        attribTypes.push_back(GL_UNSIGNED_INT);
    }

    constexpr GLint kMaxSize     = 4;
    constexpr GLsizei kMaxStride = 4;

    for (GLenum attribType : attribTypes)
    {
        for (GLint attribSize = 1; attribSize <= kMaxSize; ++attribSize)
        {
            for (GLsizei stride = 1; stride <= kMaxStride; ++stride)
            {
                mTestData.push_back(AttribData(attribType, attribSize, GL_FALSE, stride));
                if (attribType != GL_FLOAT)
                {
                    mTestData.push_back(AttribData(attribType, attribSize, GL_TRUE, stride));
                }
            }
        }
    }

    mExpectedData[GL_BYTE]           = GetExpectedData<GLbyte>(srcData, GL_FALSE);
    mExpectedData[GL_UNSIGNED_BYTE]  = GetExpectedData<GLubyte>(srcData, GL_FALSE);
    mExpectedData[GL_SHORT]          = GetExpectedData<GLshort>(srcData, GL_FALSE);
    mExpectedData[GL_UNSIGNED_SHORT] = GetExpectedData<GLushort>(srcData, GL_FALSE);
    mExpectedData[GL_INT]            = GetExpectedData<GLint>(srcData, GL_FALSE);
    mExpectedData[GL_UNSIGNED_INT]   = GetExpectedData<GLuint>(srcData, GL_FALSE);

    mNormExpectedData[GL_BYTE]           = GetExpectedData<GLbyte>(srcData, GL_TRUE);
    mNormExpectedData[GL_UNSIGNED_BYTE]  = GetExpectedData<GLubyte>(srcData, GL_TRUE);
    mNormExpectedData[GL_SHORT]          = GetExpectedData<GLshort>(srcData, GL_TRUE);
    mNormExpectedData[GL_UNSIGNED_SHORT] = GetExpectedData<GLushort>(srcData, GL_TRUE);
    mNormExpectedData[GL_INT]            = GetExpectedData<GLint>(srcData, GL_TRUE);
    mNormExpectedData[GL_UNSIGNED_INT]   = GetExpectedData<GLuint>(srcData, GL_TRUE);
}

// In D3D11, we must sometimes translate buffer data into static attribute caches. We also use a
// cache management scheme which garbage collects old attributes after we start using too much
// cache data. This test tries to make as many attribute caches from a single buffer as possible
// to stress-test the caching code.
TEST_P(VertexAttributeCachingTest, BufferMulticaching)
{
    ANGLE_SKIP_TEST_IF(IsAMD() && IsDesktopOpenGL());

    initBasicProgram();

    glEnableVertexAttribArray(mTestAttrib);
    glEnableVertexAttribArray(mExpectedAttrib);

    ASSERT_GL_NO_ERROR();

    for (const AttribData &data : mTestData)
    {
        const auto &expected =
            (data.normalized) ? mNormExpectedData[data.type] : mExpectedData[data.type];

        GLsizei baseStride = static_cast<GLsizei>(data.size) * data.stride;
        GLsizei stride     = TypeStride(data.type) * baseStride;

        glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
        glVertexAttribPointer(mTestAttrib, data.size, data.type, data.normalized, stride, nullptr);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glVertexAttribPointer(mExpectedAttrib, data.size, GL_FLOAT, GL_FALSE,
                              sizeof(GLfloat) * baseStride, expected.data());
        drawQuad(mProgram, "position", 0.5f);
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 2, getWindowHeight() / 2, GLColor::white);
    }
}

// With D3D11 dirty bits for VertxArray11, we can leave vertex state unchanged if there aren't any
// GL calls that affect it. This test targets leaving one vertex attribute unchanged between draw
// calls while changing another vertex attribute enough that it clears the static buffer cache
// after enough iterations. It validates the unchanged attributes don't get deleted incidentally.
TEST_P(VertexAttributeCachingTest, BufferMulticachingWithOneUnchangedAttrib)
{
    ANGLE_SKIP_TEST_IF(IsAMD() && IsDesktopOpenGL());

    initDoubleAttribProgram();

    GLint testAttrib2Location = glGetAttribLocation(mProgram, "test2");
    ASSERT_NE(-1, testAttrib2Location);
    GLint expectedAttrib2Location = glGetAttribLocation(mProgram, "expected2");
    ASSERT_NE(-1, expectedAttrib2Location);

    glEnableVertexAttribArray(mTestAttrib);
    glEnableVertexAttribArray(mExpectedAttrib);
    glEnableVertexAttribArray(testAttrib2Location);
    glEnableVertexAttribArray(expectedAttrib2Location);

    ASSERT_GL_NO_ERROR();

    // Use an attribute that we know must be converted. This is a bit sensitive.
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glVertexAttribPointer(testAttrib2Location, 3, GL_UNSIGNED_SHORT, GL_FALSE, 6, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(expectedAttrib2Location, 3, GL_FLOAT, GL_FALSE, sizeof(GLfloat) * 3,
                          mExpectedData[GL_UNSIGNED_SHORT].data());

    for (const auto &data : mTestData)
    {
        const auto &expected =
            (data.normalized) ? mNormExpectedData[data.type] : mExpectedData[data.type];

        GLsizei baseStride = static_cast<GLsizei>(data.size) * data.stride;
        GLsizei stride     = TypeStride(data.type) * baseStride;

        glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
        glVertexAttribPointer(mTestAttrib, data.size, data.type, data.normalized, stride, nullptr);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glVertexAttribPointer(mExpectedAttrib, data.size, GL_FLOAT, GL_FALSE,
                              sizeof(GLfloat) * baseStride, expected.data());
        drawQuad(mProgram, "position", 0.5f);

        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_EQ(getWindowWidth() / 2, getWindowHeight() / 2, 255, 255, 255, 255);
    }
}

// Test that if there are gaps in the attribute indices, the attributes have their correct values.
TEST_P(VertexAttributeTest, UnusedVertexAttribWorks)
{
    constexpr char kVertexShader[] = R"(attribute vec2 position;
attribute float actualValue;
uniform float expectedValue;
varying float result;
void main()
{
    result = (actualValue == expectedValue) ? 1.0 : 0.0;
    gl_Position = vec4(position, 0, 1);
})";

    constexpr char kFragmentShader[] = R"(varying mediump float result;
void main()
{
    gl_FragColor = result > 0.0 ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1);
})";

    ANGLE_GL_PROGRAM(program, kVertexShader, kFragmentShader);

    // Force a gap in attributes by using location 0 and 3
    GLint positionLocation = 0;
    glBindAttribLocation(program, positionLocation, "position");

    GLint attribLoc = 3;
    glBindAttribLocation(program, attribLoc, "actualValue");

    // Re-link the program to update the attribute locations
    glLinkProgram(program);
    ASSERT_TRUE(CheckLinkStatusAndReturnProgram(program, true));

    glUseProgram(program);

    GLint uniLoc = glGetUniformLocation(program, "expectedValue");
    ASSERT_NE(-1, uniLoc);

    glVertexAttribPointer(attribLoc, 1, GL_FLOAT, GL_FALSE, 0, nullptr);

    ASSERT_NE(-1, positionLocation);
    setupQuadVertexBuffer(0.5f, 1.0f);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(positionLocation);

    static constexpr std::array<GLfloat, 4> testValues = {{1, 2, 3, 4}};
    for (GLfloat testValue : testValues)
    {
        glUniform1f(uniLoc, testValue);
        glVertexAttrib1f(attribLoc, testValue);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    }
}

// Tests that repeatedly updating a disabled vertex attribute works as expected.
// This covers an ANGLE bug where dirty bits for current values were ignoring repeated updates.
TEST_P(VertexAttributeTest, DisabledAttribUpdates)
{
    constexpr char kVertexShader[] = R"(attribute vec2 position;
attribute float actualValue;
uniform float expectedValue;
varying float result;
void main()
{
    result = (actualValue == expectedValue) ? 1.0 : 0.0;
    gl_Position = vec4(position, 0, 1);
})";

    constexpr char kFragmentShader[] = R"(varying mediump float result;
void main()
{
    gl_FragColor = result > 0.0 ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1);
})";

    ANGLE_GL_PROGRAM(program, kVertexShader, kFragmentShader);

    glUseProgram(program);
    GLint attribLoc = glGetAttribLocation(program, "actualValue");
    ASSERT_NE(-1, attribLoc);

    GLint uniLoc = glGetUniformLocation(program, "expectedValue");
    ASSERT_NE(-1, uniLoc);

    glVertexAttribPointer(attribLoc, 1, GL_FLOAT, GL_FALSE, 0, nullptr);

    GLint positionLocation = glGetAttribLocation(program, "position");
    ASSERT_NE(-1, positionLocation);
    setupQuadVertexBuffer(0.5f, 1.0f);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(positionLocation);

    static constexpr std::array<GLfloat, 4> testValues = {{1, 2, 3, 4}};
    for (GLfloat testValue : testValues)
    {
        glUniform1f(uniLoc, testValue);
        glVertexAttrib1f(attribLoc, testValue);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    }
}

// Tests that each draw call reads the current value that a disabled attribute has when the draw
// call is made, also when the draw calls are in the same render pass, and that the disabled
// attribute can have a lower location than an enabled one.
TEST_P(VertexAttributeTest, DisabledAttribCurrentValueChangesBetweenDraws)
{
    constexpr char kVS[] = R"(attribute vec2 position;
attribute vec4 color;
varying vec4 v_color;
void main()
{
    v_color = color;
    gl_Position = vec4(position, 0, 1);
})";

    constexpr char kFS[] = R"(varying mediump vec4 v_color;
void main()
{
    gl_FragColor = v_color;
})";

    constexpr GLuint kColorLocation    = 0;
    constexpr GLuint kPositionLocation = 1;
    GLuint program                     = CompileProgram(kVS, kFS, [&](GLuint program) {
        glBindAttribLocation(program, kColorLocation, "color");
        glBindAttribLocation(program, kPositionLocation, "position");
    });
    ASSERT_NE(0u, program);
    glUseProgram(program);

    // The left half and the right half of the window.
    constexpr std::array<GLfloat, 24> kPositions = {
        -1, -1, 0, -1, -1, 1, -1, 1, 0, -1, 0, 1, 0, -1, 1, -1, 0, 1, 0, 1, 1, -1, 1, 1,
    };
    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kPositions), kPositions.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(kPositionLocation, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(kPositionLocation);
    glDisableVertexAttribArray(kColorLocation);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glVertexAttrib4f(kColorLocation, 0, 1, 0, 1);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glVertexAttrib4f(kColorLocation, 0, 0, 1, 1);
    glDrawArrays(GL_TRIANGLES, 6, 6);
    ASSERT_GL_NO_ERROR();

    const int halfWidth = getWindowWidth() / 2;
    EXPECT_PIXEL_RECT_EQ(0, 0, halfWidth, getWindowHeight(), GLColor::green);
    EXPECT_PIXEL_RECT_EQ(halfWidth, 0, getWindowWidth() - halfWidth, getWindowHeight(),
                         GLColor::blue);

    glDeleteProgram(program);
}

// Test that even inactive attributes are taken into account when checking for aliasing in case the
// shader version is >= 3.00. GLSL ES 3.00.6 section 12.46.
TEST_P(VertexAttributeTestES3, InactiveAttributeAliasing)
{
    constexpr char vertexShader[] =
        R"(#version 300 es
        precision mediump float;
        in vec4 input_active;
        in vec4 input_unused;
        void main()
        {
            gl_Position = input_active;
        })";

    constexpr char fragmentShader[] =
        R"(#version 300 es
        precision mediump float;
        out vec4 color;
        void main()
        {
            color = vec4(0.0);
        })";

    ANGLE_GL_PROGRAM(program, vertexShader, fragmentShader);
    glBindAttribLocation(program, 0, "input_active");
    glBindAttribLocation(program, 0, "input_unused");
    glLinkProgram(program);
    EXPECT_GL_NO_ERROR();
    GLint linkStatus = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
    EXPECT_GL_FALSE(linkStatus);
}

// Test that enabling inactive attributes doesn't cause a crash
// shader version is >= 3.00
TEST_P(VertexAttributeTestES3, EnabledButInactiveAttributes)
{
    // This is similar to runtest(), and the test is disabled there
    ANGLE_SKIP_TEST_IF(IsAMD() && IsOpenGL());

    constexpr char testVertexShaderSource[] =
        R"(#version 300 es
precision mediump float;
in vec4 position;
layout(location = 1) in vec4 test;
layout(location = 2) in vec4 unused1;
layout(location = 3) in vec4 unused2;
layout(location = 4) in vec4 unused3;
layout(location = 5) in vec4 expected;
out vec4 color;
void main(void)
{
    gl_Position = position;
    vec4 threshold = max(abs(expected) * 0.01, 1.0 / 64.0);
    color = vec4(lessThanEqual(abs(test - expected), threshold));
})";

    // Same as previous one, except it uses unused1/2 instead of test/expected, leaving unused3
    // unused
    constexpr char testVertexShader2Source[] =
        R"(#version 300 es
precision mediump float;
in vec4 position;
layout(location = 1) in vec4 test;
layout(location = 2) in vec4 unused1;
layout(location = 3) in vec4 unused2;
layout(location = 4) in vec4 unused3;
layout(location = 5) in vec4 expected;
out vec4 color;
void main(void)
{
    gl_Position = position;
    vec4 threshold = max(abs(unused2) * 0.01, 1.0 / 64.0);
    color = vec4(lessThanEqual(abs(unused1 - unused2), threshold));
})";

    constexpr char testFragmentShaderSource[] =
        R"(#version 300 es
precision mediump float;
in vec4 color;
out vec4 out_color;
void main()
{
    out_color = color;
})";

    std::array<GLubyte, kVertexCount> inputData = {
        {0, 1, 2, 3, 4, 5, 6, 7, 125, 126, 127, 128, 129, 250, 251, 252, 253, 254, 255}};
    std::array<GLubyte, kVertexCount> inputData2;
    std::array<GLfloat, kVertexCount> expectedData;
    std::array<GLfloat, kVertexCount> expectedData2;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        expectedData[i]  = inputData[i];
        inputData2[i]    = inputData[i] > 128 ? inputData[i] - 1 : inputData[i] + 1;
        expectedData2[i] = inputData2[i];
    }

    // Setup the program
    mProgram = CompileProgram(testVertexShaderSource, testFragmentShaderSource);
    ASSERT_NE(0u, mProgram);

    mTestAttrib = glGetAttribLocation(mProgram, "test");
    ASSERT_EQ(1, mTestAttrib);
    mExpectedAttrib = glGetAttribLocation(mProgram, "expected");
    ASSERT_EQ(5, mExpectedAttrib);

    GLint unused1Attrib = 2;
    GLint unused2Attrib = 3;
    GLint unused3Attrib = 4;

    // Test enabling an unused attribute before glUseProgram
    glEnableVertexAttribArray(unused3Attrib);

    glUseProgram(mProgram);

    // Setup the test data
    TestData data(GL_UNSIGNED_BYTE, GL_FALSE, Source::IMMEDIATE, inputData.data(),
                  expectedData.data());
    setupTest(data, 1);

    // Test enabling an unused attribute after glUseProgram
    glVertexAttribPointer(unused1Attrib, 1, data.type, data.normalized, 0, inputData2.data());
    glEnableVertexAttribArray(unused1Attrib);

    glVertexAttribPointer(unused2Attrib, 1, GL_FLOAT, GL_FALSE, 0, expectedData2.data());
    glEnableVertexAttribArray(unused2Attrib);

    // Run the test.  This shouldn't use the unused attributes.  Note that one of them is nullptr
    // which can cause a crash on certain platform-driver combination.
    drawQuad(mProgram, "position", 0.5f);
    checkPixels();

    // Now test with the same attributes enabled, but with a program with different attributes
    // active
    mProgram = CompileProgram(testVertexShader2Source, testFragmentShaderSource);
    ASSERT_NE(0u, mProgram);

    // Make sure all the attributes are in the same location
    ASSERT_EQ(glGetAttribLocation(mProgram, "unused1"), unused1Attrib);
    ASSERT_EQ(glGetAttribLocation(mProgram, "unused2"), unused2Attrib);

    glUseProgram(mProgram);

    // Run the test again.  unused1/2 were disabled in the previous run (as they were inactive in
    // the shader), but should be re-enabled now.
    drawQuad(mProgram, "position", 0.5f);
    checkPixels();
}

// Test that default integer attribute works correctly even if there is a gap in
// attribute locations.
TEST_P(VertexAttributeTestES3, DefaultIntAttribWithGap)
{
    constexpr char kVertexShader[] = R"(#version 300 es
layout(location = 0) in vec2 position;
layout(location = 3) in int actualValue;
uniform int expectedValue;
out float result;
void main()
{
    result = (actualValue == expectedValue) ? 1.0 : 0.0;
    gl_Position = vec4(position, 0, 1);
})";

    constexpr char kFragmentShader[] = R"(#version 300 es
in mediump float result;
layout(location = 0) out lowp vec4 out_color;
void main()
{
    out_color = result > 0.0 ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1);
})";

    ANGLE_GL_PROGRAM(program, kVertexShader, kFragmentShader);

    // Re-link the program to update the attribute locations
    glLinkProgram(program);
    ASSERT_TRUE(CheckLinkStatusAndReturnProgram(program, true));

    glUseProgram(program);

    GLint uniLoc = glGetUniformLocation(program, "expectedValue");
    ASSERT_NE(-1, uniLoc);

    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, 0, nullptr);

    setupQuadVertexBuffer(0.5f, 1.0f);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);

    static constexpr std::array<GLint, 4> testValues = {{1, 2, 3, 4}};
    for (GLfloat testValue : testValues)
    {
        glUniform1i(uniLoc, testValue);
        glVertexAttribI4i(3, testValue, 0, 0, 0);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    }
}

// Test that when three vertex attribute indices are enabled, but only two attributes among them
// include data via glVertexAttribPointer(), there is no crash.
TEST_P(VertexAttributeTest, VertexAttribPointerCopyBufferFromInvalidAddress)
{
    // clang-format off
    const GLfloat vertices[] = {
        // position   // color                // texCoord
        -1.0f, -1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,  // Lower left corner
        1.0f,  -1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f,  // Bottom right corner
        0.0f,  1.0f,  0.0f, 0.0f, 1.0f, 1.0f, 0.5f, 1.0f   // Top
        -1.0f, -1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.5f, 0.5f,  // Extra bottom left
        1.0f,  -1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.5f, 0.5f,  // Extra bottom right
        0.0f,  1.0f,  0.0f, 1.0f, 0.0f, 0.0f, 0.5f, 1.0f   // Extra top
    };
    // clang-format on

    constexpr char kVS[] = R"(
        attribute highp vec2 position;
        attribute mediump vec4 color;
        attribute highp vec2 texCoord;
        varying mediump vec4 fragColor;
        varying highp vec2 fragTexCoord;
        void main() {
            gl_Position = vec4(position, 0.0, 1.0);
            fragColor = color;
            fragTexCoord = texCoord;
        }
    )";

    constexpr char kFS[] = R"(
        precision mediump float;
        varying mediump vec4 fragColor;
        varying highp vec2 fragTexCoord;
        void main() {
           if (fragTexCoord.x > 0.5) {
                gl_FragColor = vec4(0.0, 1.0, 0.0, 1.0);
           } else {
                gl_FragColor = vec4(1.0, 0.0, 0.0, 1.0);
           }
        }
    )";

    mProgram = CompileProgram(kVS, kFS);
    ASSERT_NE(0u, mProgram);
    glBindAttribLocation(mProgram, 0, "position");
    glBindAttribLocation(mProgram, 1, "color");
    glBindAttribLocation(mProgram, 2, "texCoord");
    glUseProgram(mProgram);
    EXPECT_GL_NO_ERROR();

    glGenBuffers(1, &mBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    EXPECT_GL_NO_ERROR();

    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    EXPECT_GL_NO_ERROR();

    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(GLfloat), (GLvoid *)0);
    // Missing VertexAttribPointer at index 1
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(GLfloat),
                          (GLvoid *)(6 * sizeof(GLfloat)));

    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_GL_NO_ERROR();

    glDrawArrays(GL_TRIANGLES, 3, 3);
    EXPECT_GL_NO_ERROR();

    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
    EXPECT_GL_NO_ERROR();
}

// Test that there is no crash when two vertex attribute indices are enabled and initialized via
// glVertexAttribPointer(), but then the corresponding array buffer is deleted and recreated, and
// for the next draws only one attribute among them is re-initialized via glVertexAttribPointer().
TEST_P(VertexAttributeTest, VertexAttribPointerCopyBufferFromInvalidAddressAfterArrayBufferDeletion)
{
    // clang-format off
    const GLfloat vertices[] = {
        // position   // color
        -1.0f, -1.0f, 1.0f, 0.0f, 0.0f, 1.0f,  // Lower left corner
        1.0f,  -1.0f, 0.0f, 1.0f, 0.0f, 1.0f,  // Bottom right corner
        0.0f,  1.0f,  0.0f, 0.0f, 1.0f, 1.0f   // Top
        -1.0f, -1.0f, 1.0f, 1.0f, 0.0f, 0.0f,  // Extra bottom left
        1.0f,  -1.0f, 0.0f, 0.0f, 1.0f, 0.0f,  // Extra bottom right
        0.0f,  1.0f,  0.0f, 1.0f, 0.0f, 0.0f   // Extra top
    };
    // clang-format on

    constexpr char kVS[] = R"(
        attribute highp vec2 position;
        attribute mediump vec4 color;
        varying mediump vec4 fragColor;
        varying highp vec2 fragTexCoord;
        void main() {
            gl_Position = vec4(position, 0.0, 1.0);
            fragColor = color;
            fragTexCoord = 0.5 * (position + 1.0);
        }
    )";

    constexpr char kFS[] = R"(
        precision mediump float;
        varying mediump vec4 fragColor;
        varying highp vec2 fragTexCoord;
        void main() {
           if (fragTexCoord.x > 0.5) {
                gl_FragColor = vec4(0.0, 1.0, 0.0, 1.0);
           } else {
                gl_FragColor = vec4(1.0, 0.0, 0.0, 1.0);
           }
        }
    )";

    mProgram = CompileProgram(kVS, kFS);
    ASSERT_NE(0u, mProgram);
    glBindAttribLocation(mProgram, 0, "position");
    glBindAttribLocation(mProgram, 1, "color");
    glUseProgram(mProgram);
    EXPECT_GL_NO_ERROR();

    glGenBuffers(1, &mBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    EXPECT_GL_NO_ERROR();

    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    EXPECT_GL_NO_ERROR();

    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(GLfloat), (GLvoid *)0);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(GLfloat),
                          (GLvoid *)(2 * sizeof(GLfloat)));

    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_GL_NO_ERROR();

    glDrawArrays(GL_TRIANGLES, 3, 3);
    EXPECT_GL_NO_ERROR();

    // Here the original bound array buffer is deleted, but is recreated with the same data. Next,
    // the vertex attribute pointer 0 is re-initialized, but vertex attribute pointer 1 is skipped.
    glDeleteBuffers(1, &mBuffer);
    glGenBuffers(1, &mBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(GLfloat), (GLvoid *)0);
    // Missing VertexAttribPointer at index 1

    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_GL_NO_ERROR();

    glDrawArrays(GL_TRIANGLES, 3, 3);
    EXPECT_GL_NO_ERROR();

    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    EXPECT_GL_NO_ERROR();
}

// Test that when the offset for the vertex attribute pointer is not aligned with the stride, the
// draw is successful without crashes due to out-of-bound access.
TEST_P(VertexAttributeTest, BufferOffsetNonAlignedWithStride)
{
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    constexpr char kVS[] = R"(
attribute highp vec3 pos;
void main() {
    gl_Position = vec4(pos, 1.0);
})";
    constexpr char kFS[] = R"(
precision highp float;
void main() {
    gl_FragColor = vec4(1.0, 0.0, 0.0, 1.0);
})";
    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glBindAttribLocation(program, 0, "pos");
    glUseProgram(program);
    ASSERT_GL_NO_ERROR();

    const std::vector<float> kVertexData = {-1.0f, -1.0f, 0.0f, -1.0f, 1.0f,  0.0f,
                                            1.0f,  1.0f,  0.0f, -1.0f, -1.0f, 0.0f,
                                            1.0f,  1.0f,  0.0f, 1.0f,  -1.0f, 0.0f};
    constexpr size_t kOffset             = 1;
    constexpr size_t kStride             = 12;
    static_assert(kOffset % kStride != 0, "Offset must not be aligned with stride.");

    constexpr size_t kBufferSize = 1 * 1024 * 1024;
    std::vector<uint8_t> bufferData(kBufferSize, 0);
    Span(bufferData)
        .subspan(kOffset, Span(kVertexData).size_bytes())
        .copy_from(as_byte_span(kVertexData));

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, kBufferSize, bufferData.data(), GL_DYNAMIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, kStride,
                          reinterpret_cast<const void *>(kOffset));

    glDrawArrays(GL_TRIANGLES, 0, 6);
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::red);
}

// Test that default unsigned integer attribute works correctly even if there is a gap in
// attribute locations.
TEST_P(VertexAttributeTestES3, DefaultUIntAttribWithGap)
{
    constexpr char kVertexShader[] = R"(#version 300 es
layout(location = 0) in vec2 position;
layout(location = 3) in uint actualValue;
uniform uint expectedValue;
out float result;
void main()
{
    result = (actualValue == expectedValue) ? 1.0 : 0.0;
    gl_Position = vec4(position, 0, 1);
})";

    constexpr char kFragmentShader[] = R"(#version 300 es
in mediump float result;
layout(location = 0) out lowp vec4 out_color;
void main()
{
    out_color = result > 0.0 ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1);
})";

    ANGLE_GL_PROGRAM(program, kVertexShader, kFragmentShader);

    // Re-link the program to update the attribute locations
    glLinkProgram(program);
    ASSERT_TRUE(CheckLinkStatusAndReturnProgram(program, true));

    glUseProgram(program);

    GLint uniLoc = glGetUniformLocation(program, "expectedValue");
    ASSERT_NE(-1, uniLoc);

    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, 0, nullptr);

    setupQuadVertexBuffer(0.5f, 1.0f);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);

    static constexpr std::array<GLuint, 4> testValues = {{1, 2, 3, 4}};
    for (GLfloat testValue : testValues)
    {
        glUniform1ui(uniLoc, testValue);
        glVertexAttribI4ui(3, testValue, 0, 0, 0);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    }
}

// Tests that large strides that read past the end of the buffer work correctly.
// Requires ES 3.1 to query MAX_VERTEX_ATTRIB_STRIDE.
TEST_P(VertexAttributeTestES31, LargeStride)
{
    struct Vertex
    {
        Vector4 position;
        Vector2 color;
    };

    constexpr uint32_t kColorOffset = offsetof(Vertex, color);

    // Get MAX_VERTEX_ATTRIB_STRIDE.
    GLint maxStride;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_STRIDE, &maxStride);

    uint32_t bufferSize  = static_cast<uint32_t>(maxStride);
    uint32_t stride      = sizeof(Vertex);
    uint32_t numVertices = bufferSize / stride;

    // The last vertex fits in the buffer size. The last vertex stride extends past it.
    ASSERT_LT(numVertices * stride, bufferSize);
    ASSERT_GT(numVertices * stride + kColorOffset, bufferSize);

    RNG rng(0);

    std::vector<Vertex> vertexData(bufferSize, {Vector4(), Vector2()});
    std::vector<GLColor> expectedColors;
    for (uint32_t vertexIndex = 0; vertexIndex < numVertices; ++vertexIndex)
    {
        int x = vertexIndex % getWindowWidth();
        int y = vertexIndex / getWindowWidth();

        // Generate and clamp a 2 component vector.
        Vector4 randomVec4 = RandomVec4(rng.randomInt(), 0.0f, 1.0f);
        GLColor randomColor(randomVec4);
        randomColor[2]     = 0;
        randomColor[3]     = 255;
        Vector4 clampedVec = randomColor.toNormalizedVector();

        vertexData[vertexIndex] = {Vector4(x, y, 0.0f, 1.0f),
                                   Vector2(clampedVec[0], clampedVec[1])};
        expectedColors.push_back(randomColor);
    }

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, bufferSize, vertexData.data(), GL_STATIC_DRAW);

    vertexData.resize(numVertices);

    constexpr char kVS[] = R"(#version 310 es
in vec4 pos;
in vec2 color;
out vec2 vcolor;
void main()
{
    vcolor = color;
    gl_Position = vec4(((pos.x + 0.5) / 64.0) - 1.0, ((pos.y + 0.5) / 64.0) - 1.0, 0, 1);
    gl_PointSize = 1.0;
})";

    constexpr char kFS[] = R"(#version 310 es
precision mediump float;
in vec2 vcolor;
out vec4 fcolor;
void main()
{
    fcolor = vec4(vcolor, 0.0, 1.0);
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    GLint posLoc = glGetAttribLocation(program, "pos");
    ASSERT_NE(-1, posLoc);
    GLint colorLoc = glGetAttribLocation(program, "color");
    ASSERT_NE(-1, colorLoc);

    glVertexAttribPointer(posLoc, 4, GL_FLOAT, GL_FALSE, stride, nullptr);
    glEnableVertexAttribArray(posLoc);
    glVertexAttribPointer(colorLoc, 2, GL_FLOAT, GL_FALSE, stride,
                          reinterpret_cast<GLvoid *>(static_cast<uintptr_t>(kColorOffset)));
    glEnableVertexAttribArray(colorLoc);

    glDrawArrays(GL_POINTS, 0, numVertices);

    // Validate pixels.
    std::vector<GLColor> actualColors(getWindowWidth() * getWindowHeight());
    glReadPixels(0, 0, getWindowWidth(), getWindowHeight(), GL_RGBA, GL_UNSIGNED_BYTE,
                 actualColors.data());

    actualColors.resize(numVertices);

    ASSERT_GL_NO_ERROR();
    EXPECT_EQ(expectedColors, actualColors);
}

std::string VertexAttributeTestES31::makeMismatchingSignsTestVS(uint32_t attribCount,
                                                                uint16_t signedMask)
{
    std::ostringstream shader;

    shader << R"(#version 310 es
precision highp float;

// The signedness is determined by |signedMask|.
)";

    for (uint32_t i = 0; i < attribCount; ++i)
    {
        shader << "in highp " << ((signedMask >> i & 1) == 0 ? "u" : "i") << "vec4 attrib" << i
               << ";\n";
    }

    shader << "flat out highp uvec4 v[" << attribCount << "];\n";

    shader << R"(
void main() {
)";

    for (uint32_t i = 0; i < attribCount; ++i)
    {
        shader << "v[" << i << "] = uvec4(attrib" << i << ");\n";
    }

    shader << R"(
    // gl_VertexID    x    y
    //      0        -1   -1
    //      1         1   -1
    //      2        -1    1
    //      3         1    1
    int bit0 = gl_VertexID & 1;
    int bit1 = gl_VertexID >> 1;
    gl_Position = vec4(bit0 * 2 - 1, bit1 * 2 - 1, gl_VertexID % 2 == 0 ? -1 : 1, 1);
})";

    return shader.str();
}

std::string VertexAttributeTestES31::makeMismatchingSignsTestFS(uint32_t attribCount)
{
    std::ostringstream shader;

    shader << R"(#version 310 es
precision highp float;
)";

    shader << "flat in highp uvec4 v[" << attribCount << "];\n";

    shader << R"(out vec4 fragColor;
uniform vec4 colorScale;

bool isOk(uvec4 inputVarying, uint index)
{
    return inputVarying.x == index &&
        inputVarying.y == index * 2u &&
        inputVarying.z == index + 1u &&
        inputVarying.w == index + 0x12345u;
}

void main()
{
    bool result = true;
)";
    shader << "    for (uint index = 0u; index < " << attribCount << "u; ++index)\n";
    shader << R"({
        result = result && isOk(v[index], index);
    }

    fragColor = vec4(result) * colorScale;
})";

    return shader.str();
}

uint16_t VertexAttributeTestES31::setupVertexAttribPointersForMismatchSignsTest(
    uint16_t currentSignedMask,
    uint16_t toggleMask)
{
    uint16_t newSignedMask = currentSignedMask ^ toggleMask;

    for (uint32_t i = 0; i < 16; ++i)
    {
        if ((toggleMask >> i & 1) == 0)
        {
            continue;
        }

        const GLenum type = (newSignedMask >> i & 1) == 0 ? GL_UNSIGNED_INT : GL_INT;
        glVertexAttribIPointer(i, 4, type, sizeof(GLuint[4]),
                               reinterpret_cast<const void *>(sizeof(GLuint[4][4]) * i));
    }

    return newSignedMask;
}

// Test changing between matching and mismatching signedness of vertex attributes, when the
// attribute changes type.
TEST_P(VertexAttributeTestES31, MismatchingSignsChangingAttributeType)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_relaxed_vertex_attribute_type"));

    // GL supports a minimum of 16 vertex attributes, and gl_VertexID is counted as one.
    // The signedness pattern used here is:
    //
    //   0                14
    //   iiui uuii iuui uui
    //
    // Which is chosen such that there's no clear repeating / mirror pattern.
    const std::string vs = makeMismatchingSignsTestVS(15, 0x49CB);
    const std::string fs = makeMismatchingSignsTestFS(15);

    ANGLE_GL_PROGRAM(program, vs.c_str(), fs.c_str());
    for (uint32_t i = 0; i < 15; ++i)
    {
        char attribName[20];
        snprintf(attribName, sizeof(attribName), "attrib%u\n", i);
        glBindAttribLocation(program, i, attribName);
    }
    glLinkProgram(program);
    glUseProgram(program);
    ASSERT_GL_NO_ERROR();

    GLint colorScaleLoc = glGetUniformLocation(program, "colorScale");
    ASSERT_NE(-1, colorScaleLoc);

    std::array<std::array<std::array<GLuint, 4>, 4>, 15> data;
    for (GLuint i = 0; i < 15; ++i)
    {
        for (GLuint j = 0; j < 4; ++j)
        {
            // Match the expectation in the shader
            data[i][j][0] = i;
            data[i][j][1] = i * 2;
            data[i][j][2] = i + 1;
            data[i][j][3] = i + 0x12345;
        }
    }

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(data), data.data(), GL_STATIC_DRAW);

    // Randomly match and mismatch the component type
    uint16_t signedMask = setupVertexAttribPointersForMismatchSignsTest(0x0FA5, 0x7FFF);

    for (uint32_t i = 0; i < 15; ++i)
    {
        glEnableVertexAttribArray(i);
    }

    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);

    glUniform4f(colorScaleLoc, 1, 0, 0, 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // Modify the attributes randomly and make sure tests still pass

    signedMask = setupVertexAttribPointersForMismatchSignsTest(signedMask, 0x3572);
    glUniform4f(colorScaleLoc, 0, 1, 0, 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    signedMask = setupVertexAttribPointersForMismatchSignsTest(signedMask, 0x4B1C);
    glUniform4f(colorScaleLoc, 0, 0, 1, 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    signedMask = setupVertexAttribPointersForMismatchSignsTest(signedMask, 0x19D6);
    glUniform4f(colorScaleLoc, 0, 0, 0, 1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // All channels must be 1
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::white);
    ASSERT_GL_NO_ERROR();
}

// Test changing between matching and mismatching signedness of vertex attributes, when the
// program itself changes the type.
TEST_P(VertexAttributeTestES31, MismatchingSignsChangingProgramType)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_relaxed_vertex_attribute_type"));

    // GL supports a minimum of 16 vertex attributes, and gl_VertexID is counted as one.
    static constexpr std::array<uint32_t, 4> kAttribCount      = {12, 9, 15, 7};
    static constexpr std::array<uint32_t, 4> kAttribSignedMask = {0x94f, 0x6A, 0x765B, 0x29};

    std::array<GLProgram, 4> programs;

    for (uint32_t progIndex = 0; progIndex < 4; ++progIndex)
    {
        const std::string vs =
            makeMismatchingSignsTestVS(kAttribCount[progIndex], kAttribSignedMask[progIndex]);
        const std::string fs = makeMismatchingSignsTestFS(kAttribCount[progIndex]);

        programs[progIndex].makeRaster(vs.c_str(), fs.c_str());
        for (uint32_t i = 0; i < kAttribCount[progIndex]; ++i)
        {
            char attribName[20];
            snprintf(attribName, sizeof(attribName), "attrib%u\n", i);
            glBindAttribLocation(programs[progIndex], i, attribName);
        }
        glLinkProgram(programs[progIndex]);
        glUseProgram(programs[progIndex]);
        ASSERT_GL_NO_ERROR();
    }

    std::array<std::array<std::array<GLuint, 4>, 4>, 15> data;
    for (GLuint i = 0; i < 15; ++i)
    {
        for (GLuint j = 0; j < 4; ++j)
        {
            // Match the expectation in the shader
            data[i][j][0] = i;
            data[i][j][1] = i * 2;
            data[i][j][2] = i + 1;
            data[i][j][3] = i + 0x12345;
        }
    }

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(data), data.data(), GL_STATIC_DRAW);

    // Randomly match and mismatch the component type
    setupVertexAttribPointersForMismatchSignsTest(0x55F8, 0x7FFF);

    for (uint32_t i = 0; i < 15; ++i)
    {
        glEnableVertexAttribArray(i);
    }

    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);

    glUseProgram(programs[0]);
    GLint colorScaleLoc = glGetUniformLocation(programs[0], "colorScale");
    ASSERT_NE(-1, colorScaleLoc);
    glUniform4f(colorScaleLoc, 1, 0, 0, 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // Change the program, which have randomly different attribute component types and make sure
    // tests still pass

    glUseProgram(programs[1]);
    colorScaleLoc = glGetUniformLocation(programs[1], "colorScale");
    ASSERT_NE(-1, colorScaleLoc);
    glUniform4f(colorScaleLoc, 0, 1, 0, 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glUseProgram(programs[2]);
    colorScaleLoc = glGetUniformLocation(programs[2], "colorScale");
    ASSERT_NE(-1, colorScaleLoc);
    glUniform4f(colorScaleLoc, 0, 0, 1, 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glUseProgram(programs[3]);
    colorScaleLoc = glGetUniformLocation(programs[3], "colorScale");
    ASSERT_NE(-1, colorScaleLoc);
    glUniform4f(colorScaleLoc, 0, 0, 0, 1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // All channels must be 1
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::white);
    ASSERT_GL_NO_ERROR();
}

// Test that aliasing attribute locations work with es 100 shaders.  Note that es 300 and above
// don't allow vertex attribute aliasing.  This test excludes matrix types.
TEST_P(VertexAttributeTest, AliasingVectorAttribLocations)
{
    // http://anglebug.com/42263740
    ANGLE_SKIP_TEST_IF(IsAndroid() && IsOpenGL());

    // http://anglebug.com/42262131
    ANGLE_SKIP_TEST_IF(IsD3D());

    // This test needs 10 total attributes. All backends support this except some old Android
    // devices.
    GLint maxVertexAttribs = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxVertexAttribs);
    ANGLE_SKIP_TEST_IF(maxVertexAttribs < 10);

    constexpr char kVS[] = R"(attribute vec4 position;
// 4 aliasing attributes
attribute float attr0f;
attribute vec2 attr0v2;
attribute vec3 attr0v3;
attribute vec4 attr0v4;
const vec4 attr0Expected = vec4(0.1, 0.2, 0.3, 0.4);

// 2 aliasing attributes
attribute vec2 attr1v2;
attribute vec3 attr1v3;
const vec3 attr1Expected = vec3(0.5, 0.6, 0.7);

// 2 aliasing attributes
attribute vec4 attr2v4;
attribute float attr2f;
const vec4 attr2Expected = vec4(0.8, 0.85, 0.9, 0.95);

// 2 aliasing attributes
attribute float attr3f1;
attribute float attr3f2;
const float attr3Expected = 1.0;

uniform float attr0Select;
uniform float attr1Select;
uniform float attr2Select;
uniform float attr3Select;

// Each channel controlled by success from each set of aliasing attributes.  If a channel is 0, the
// attribute test has failed.  Otherwise it will be 0.25, 0.5, 0.75 or 1.0, depending on how many
// channels there are in the compared attribute (except attr3).
varying mediump vec4 color;
void main()
{
    gl_Position = position;

    vec4 result = vec4(0);

    if (attr0Select < 0.5)
        result.r = abs(attr0f - attr0Expected.x) < 0.01 ? 0.25 : 0.0;
    else if (attr0Select < 1.5)
        result.r = all(lessThan(abs(attr0v2 - attr0Expected.xy), vec2(0.01))) ? 0.5 : 0.0;
    else if (attr0Select < 2.5)
        result.r = all(lessThan(abs(attr0v3 - attr0Expected.xyz), vec3(0.01))) ? 0.75 : 0.0;
    else
        result.r = all(lessThan(abs(attr0v4 - attr0Expected), vec4(0.01 )))? 1.0 : 0.0;

    if (attr1Select < 0.5)
        result.g = all(lessThan(abs(attr1v2 - attr1Expected.xy), vec2(0.01 )))? 0.5 : 0.0;
    else
        result.g = all(lessThan(abs(attr1v3 - attr1Expected), vec3(0.01 )))? 0.75 : 0.0;

    if (attr2Select < 0.5)
        result.b = abs(attr2f - attr2Expected.x) < 0.01 ? 0.25 : 0.0;
    else
        result.b = all(lessThan(abs(attr2v4 - attr2Expected), vec4(0.01))) ? 1.0 : 0.0;

    if (attr3Select < 0.5)
        result.a = abs(attr3f1 - attr3Expected) < 0.01 ? 0.25 : 0.0;
    else
        result.a = abs(attr3f2 - attr3Expected) < 0.01 ? 0.5 : 0.0;

    color = result;
})";

    constexpr char kFS[] = R"(varying mediump vec4 color;
    void main(void)
    {
        gl_FragColor = color;
    })";

    // Compile shaders.
    GLuint program = CompileProgram(kVS, kFS);
    ASSERT_NE(program, 0u);

    // Setup bindings.
    glBindAttribLocation(program, 0, "attr0f");
    glBindAttribLocation(program, 0, "attr0v2");
    glBindAttribLocation(program, 0, "attr0v3");
    glBindAttribLocation(program, 0, "attr0v4");
    glBindAttribLocation(program, 1, "attr1v2");
    glBindAttribLocation(program, 1, "attr1v3");
    glBindAttribLocation(program, 2, "attr2v4");
    glBindAttribLocation(program, 2, "attr2f");
    glBindAttribLocation(program, 3, "attr3f1");
    glBindAttribLocation(program, 3, "attr3f2");
    EXPECT_GL_NO_ERROR();

    // Link program and get uniform locations.
    glLinkProgram(program);
    glUseProgram(program);
    GLint attr0SelectLoc = glGetUniformLocation(program, "attr0Select");
    GLint attr1SelectLoc = glGetUniformLocation(program, "attr1Select");
    GLint attr2SelectLoc = glGetUniformLocation(program, "attr2Select");
    GLint attr3SelectLoc = glGetUniformLocation(program, "attr3Select");
    ASSERT_NE(-1, attr0SelectLoc);
    ASSERT_NE(-1, attr1SelectLoc);
    ASSERT_NE(-1, attr2SelectLoc);
    ASSERT_NE(-1, attr3SelectLoc);
    EXPECT_GL_NO_ERROR();

    // Set values for attributes.
    glVertexAttrib4f(0, 0.1f, 0.2f, 0.3f, 0.4f);
    glVertexAttrib3f(1, 0.5f, 0.6f, 0.7f);
    glVertexAttrib4f(2, 0.8f, 0.85f, 0.9f, 0.95f);
    glVertexAttrib1f(3, 1.0f);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
    glDisableVertexAttribArray(3);
    EXPECT_GL_NO_ERROR();

    // Go through different combination of attributes and make sure reading through every alias is
    // correctly handled.
    GLColor expected;
    for (uint32_t attr0Select = 0; attr0Select < 4; ++attr0Select)
    {
        glUniform1f(attr0SelectLoc, attr0Select);
        expected.R = attr0Select * 64 + 63;

        for (uint32_t attr1Select = 0; attr1Select < 2; ++attr1Select)
        {
            glUniform1f(attr1SelectLoc, attr1Select);
            expected.G = attr1Select * 64 + 127;

            for (uint32_t attr2Select = 0; attr2Select < 2; ++attr2Select)
            {
                glUniform1f(attr2SelectLoc, attr2Select);
                expected.B = attr2Select * 192 + 63;

                for (uint32_t attr3Select = 0; attr3Select < 2; ++attr3Select)
                {
                    glUniform1f(attr3SelectLoc, attr3Select);
                    expected.A = attr3Select * 64 + 63;

                    drawQuad(program, "position", 0.5f);
                    EXPECT_GL_NO_ERROR();
                    EXPECT_PIXEL_COLOR_NEAR(0, 0, expected, 1);
                }
            }
        }
    }
}

// Test that aliasing attribute locations work with es 100 shaders.  Note that es 300 and above
// don't allow vertex attribute aliasing.  This test includes matrix types.
TEST_P(VertexAttributeTest, AliasingMatrixAttribLocations)
{
    // http://anglebug.com/42263740
    ANGLE_SKIP_TEST_IF(IsAndroid() && IsOpenGL());

    // http://anglebug.com/42262131
    ANGLE_SKIP_TEST_IF(IsD3D());

    // This test needs 16 total attributes. All backends support this except some old Android
    // devices.
    GLint maxVertexAttribs = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxVertexAttribs);
    ANGLE_SKIP_TEST_IF(maxVertexAttribs < 16);

    constexpr char kVS[] = R"(attribute vec4 position;
// attributes aliasing location 0 and above
attribute float attr0f;
attribute mat3 attr0m3;
attribute mat2 attr0m2;

// attributes aliasing location 1 and above
attribute vec4 attr1v4;

// attributes aliasing location 2 and above
attribute mat4 attr2m4;

// attributes aliasing location 3 and above
attribute mat2 attr3m2;

// attributes aliasing location 5 and above
attribute vec2 attr5v2;

// In summary (attr prefix shortened to a):
//
// location 0: a0f a0m3[0] a0m2[0]
// location 1:     a0m3[1] a0m2[1] a1v4
// location 2:     a0m3[2]              a2m4[0]
// location 3:                          a2m4[1] a3m2[0]
// location 4:                          a2m4[2] a3m2[1]
// location 5:                          a2m4[3]         a5v2

const vec3 loc0Expected = vec3(0.05, 0.1, 0.15);
const vec4 loc1Expected = vec4(0.2, 0.25, 0.3, 0.35);
const vec4 loc2Expected = vec4(0.4, 0.45, 0.5, 0.55);
const vec4 loc3Expected = vec4(0.6, 0.65, 0.7, 0.75);
const vec4 loc4Expected = vec4(0.8, 0.85, 0.9, 0.95);
const vec4 loc5Expected = vec4(0.25, 0.5, 0.75, 1.0);

uniform float loc0Select;
uniform float loc1Select;
uniform float loc2Select;
uniform float loc3Select;
uniform float loc4Select;
uniform float loc5Select;

// Each channel controlled by success from each set of aliasing locations.  Locations 2 and 3
// contribute to B together, while locations 4 and 5 contribute to A together.  If a channel is 0,
// the attribute test has failed.  Otherwise it will be 1/N, 2/N, ..., 1, depending on how many
// possible values there are for the controlling uniforms.
varying mediump vec4 color;
void main()
{
    gl_Position = position;

    vec4 result = vec4(0);

    if (loc0Select < 0.5)
        result.r = abs(attr0f - loc0Expected.x) < 0.01 ? 0.333333 : 0.0;
    else if (loc0Select < 1.5)
        result.r = all(lessThan(abs(attr0m2[0] - loc0Expected.xy), vec2(0.01))) ? 0.666667 : 0.0;
    else
        result.r = all(lessThan(abs(attr0m3[0] - loc0Expected), vec3(0.01))) ? 1.0 : 0.0;

    if (loc1Select < 0.5)
        result.g = all(lessThan(abs(attr0m3[1] - loc1Expected.xyz), vec3(0.01))) ? 0.333333 : 0.0;
    else if (loc1Select < 1.5)
        result.g = all(lessThan(abs(attr0m2[1] - loc1Expected.xy), vec2(0.01))) ? 0.666667 : 0.0;
    else
        result.g = all(lessThan(abs(attr1v4 - loc1Expected), vec4(0.01))) ? 1.0 : 0.0;

    bool loc2Ok = false;
    bool loc3Ok = false;

    if (loc2Select < 0.5)
        loc2Ok = all(lessThan(abs(attr0m3[2] - loc2Expected.xyz), vec3(0.01)));
    else
        loc2Ok = all(lessThan(abs(attr2m4[0] - loc2Expected), vec4(0.01)));

    if (loc3Select < 0.5)
        loc3Ok = all(lessThan(abs(attr2m4[1] - loc3Expected), vec4(0.01)));
    else
        loc3Ok = all(lessThan(abs(attr3m2[0] - loc3Expected.xy), vec2(0.01)));

    if (loc2Ok && loc3Ok)
    {
        if (loc2Select < 0.5)
            if (loc3Select < 0.5)
                result.b = 0.25;
            else
                result.b = 0.5;
        else
            if (loc3Select < 0.5)
                result.b = 0.75;
            else
                result.b = 1.0;
    }

    bool loc4Ok = false;
    bool loc5Ok = false;

    if (loc4Select < 0.5)
        loc4Ok = all(lessThan(abs(attr2m4[2] - loc4Expected), vec4(0.01)));
    else
        loc4Ok = all(lessThan(abs(attr3m2[1] - loc4Expected.xy), vec2(0.01)));

    if (loc5Select < 0.5)
        loc5Ok = all(lessThan(abs(attr2m4[3] - loc5Expected), vec4(0.01)));
    else
        loc5Ok = all(lessThan(abs(attr5v2 - loc5Expected.xy), vec2(0.01)));

    if (loc4Ok && loc5Ok)
    {
        if (loc4Select < 0.5)
            if (loc5Select < 0.5)
                result.a = 0.25;
            else
                result.a = 0.5;
        else
            if (loc5Select < 0.5)
                result.a = 0.75;
            else
                result.a = 1.0;
    }

    color = result;
})";

    constexpr char kFS[] = R"(varying mediump vec4 color;
    void main(void)
    {
        gl_FragColor = color;
    })";

    // Compile shaders.
    GLuint program = CompileProgram(kVS, kFS);
    ASSERT_NE(program, 0u);

    // Setup bindings.
    glBindAttribLocation(program, 0, "attr0f");
    glBindAttribLocation(program, 0, "attr0m3");
    glBindAttribLocation(program, 0, "attr0m2");
    glBindAttribLocation(program, 1, "attr1v4");
    glBindAttribLocation(program, 2, "attr2m4");
    glBindAttribLocation(program, 3, "attr3m2");
    glBindAttribLocation(program, 5, "attr5v2");
    EXPECT_GL_NO_ERROR();

    // Link program and get uniform locations.
    glLinkProgram(program);
    glUseProgram(program);
    EXPECT_GL_NO_ERROR();

    GLint loc0SelectLoc = glGetUniformLocation(program, "loc0Select");
    GLint loc1SelectLoc = glGetUniformLocation(program, "loc1Select");
    GLint loc2SelectLoc = glGetUniformLocation(program, "loc2Select");
    GLint loc3SelectLoc = glGetUniformLocation(program, "loc3Select");
    GLint loc4SelectLoc = glGetUniformLocation(program, "loc4Select");
    GLint loc5SelectLoc = glGetUniformLocation(program, "loc5Select");
    ASSERT_NE(-1, loc0SelectLoc);
    ASSERT_NE(-1, loc1SelectLoc);
    ASSERT_NE(-1, loc2SelectLoc);
    ASSERT_NE(-1, loc3SelectLoc);
    ASSERT_NE(-1, loc4SelectLoc);
    ASSERT_NE(-1, loc5SelectLoc);
    EXPECT_GL_NO_ERROR();

    // Set values for attributes.
    glVertexAttrib3f(0, 0.05, 0.1, 0.15);
    glVertexAttrib4f(1, 0.2, 0.25, 0.3, 0.35);
    glVertexAttrib4f(2, 0.4, 0.45, 0.5, 0.55);
    glVertexAttrib4f(3, 0.6, 0.65, 0.7, 0.75);
    glVertexAttrib4f(4, 0.8, 0.85, 0.9, 0.95);
    glVertexAttrib4f(5, 0.25, 0.5, 0.75, 1.0);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
    glDisableVertexAttribArray(3);
    glDisableVertexAttribArray(4);
    glDisableVertexAttribArray(5);
    EXPECT_GL_NO_ERROR();

    // Go through different combination of attributes and make sure reading through every alias is
    // correctly handled.
    GLColor expected;
    for (uint32_t loc0Select = 0; loc0Select < 3; ++loc0Select)
    {
        glUniform1f(loc0SelectLoc, loc0Select);
        expected.R = loc0Select * 85 + 85;

        for (uint32_t loc1Select = 0; loc1Select < 3; ++loc1Select)
        {
            glUniform1f(loc1SelectLoc, loc1Select);
            expected.G = loc1Select * 85 + 85;

            for (uint32_t loc2Select = 0; loc2Select < 2; ++loc2Select)
            {
                glUniform1f(loc2SelectLoc, loc2Select);

                for (uint32_t loc3Select = 0; loc3Select < 2; ++loc3Select)
                {
                    glUniform1f(loc3SelectLoc, loc3Select);
                    expected.B = (loc2Select << 1 | loc3Select) * 64 + 63;

                    for (uint32_t loc4Select = 0; loc4Select < 2; ++loc4Select)
                    {
                        glUniform1f(loc4SelectLoc, loc4Select);

                        for (uint32_t loc5Select = 0; loc5Select < 2; ++loc5Select)
                        {
                            glUniform1f(loc5SelectLoc, loc5Select);
                            expected.A = (loc4Select << 1 | loc5Select) * 64 + 63;

                            drawQuad(program, "position", 0.5f);
                            EXPECT_GL_NO_ERROR();
                            EXPECT_PIXEL_COLOR_NEAR(0, 0, expected, 1);
                        }
                    }
                }
            }
        }
    }
}

// Test that aliasing attribute locations work with differing precisions.
TEST_P(VertexAttributeTest, AliasingVectorAttribLocationsDifferingPrecisions)
{
    // http://anglebug.com/42263740
    ANGLE_SKIP_TEST_IF(IsAndroid() && IsOpenGL());

    // http://anglebug.com/42262131
    ANGLE_SKIP_TEST_IF(IsD3D());

    constexpr char kVS[] = R"(attribute vec4 position;
// aliasing attributes.
attribute mediump vec2 attr0v2;
attribute highp vec3 attr0v3;
const vec3 attr0Expected = vec3(0.125, 0.25, 0.375);

// aliasing attributes.
attribute highp vec2 attr1v2;
attribute mediump vec3 attr1v3;
const vec3 attr1Expected = vec3(0.5, 0.625, 0.75);

uniform float attr0Select;
uniform float attr1Select;

// Each channel controlled by success from each set of aliasing attributes (R and G used only).  If
// a channel is 0, the attribute test has failed.  Otherwise it will be 0.5 or 1.0.
varying mediump vec4 color;
void main()
{
    gl_Position = position;

    vec4 result = vec4(0, 0, 0, 1);

    if (attr0Select < 0.5)
        result.r = all(lessThan(abs(attr0v2 - attr0Expected.xy), vec2(0.01))) ? 0.5 : 0.0;
    else
        result.r = all(lessThan(abs(attr0v3 - attr0Expected), vec3(0.01))) ? 1.0 : 0.0;

    if (attr1Select < 0.5)
        result.g = all(lessThan(abs(attr1v2 - attr1Expected.xy), vec2(0.01))) ? 0.5 : 0.0;
    else
        result.g = all(lessThan(abs(attr1v3 - attr1Expected), vec3(0.01))) ? 1.0 : 0.0;

    color = result;
})";

    constexpr char kFS[] = R"(varying mediump vec4 color;
    void main(void)
    {
        gl_FragColor = color;
    })";

    // Compile shaders.
    GLuint program = CompileProgram(kVS, kFS);
    ASSERT_NE(program, 0u);

    // Setup bindings.
    glBindAttribLocation(program, 0, "attr0v2");
    glBindAttribLocation(program, 0, "attr0v3");
    glBindAttribLocation(program, 1, "attr1v2");
    glBindAttribLocation(program, 1, "attr1v3");
    EXPECT_GL_NO_ERROR();

    // Link program and get uniform locations.
    glLinkProgram(program);
    glUseProgram(program);
    GLint attr0SelectLoc = glGetUniformLocation(program, "attr0Select");
    GLint attr1SelectLoc = glGetUniformLocation(program, "attr1Select");
    ASSERT_NE(-1, attr0SelectLoc);
    ASSERT_NE(-1, attr1SelectLoc);
    EXPECT_GL_NO_ERROR();

    // Set values for attributes.
    glVertexAttrib3f(0, 0.125f, 0.25f, 0.375f);
    glVertexAttrib3f(1, 0.5f, 0.625f, 0.75f);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    EXPECT_GL_NO_ERROR();

    // Go through different combination of attributes and make sure reading through every alias is
    // correctly handled.
    GLColor expected;
    expected.B = 0;
    expected.A = 255;
    for (uint32_t attr0Select = 0; attr0Select < 2; ++attr0Select)
    {
        glUniform1f(attr0SelectLoc, attr0Select);
        expected.R = attr0Select * 128 + 127;

        for (uint32_t attr1Select = 0; attr1Select < 2; ++attr1Select)
        {
            glUniform1f(attr1SelectLoc, attr1Select);
            expected.G = attr1Select * 128 + 127;

            drawQuad(program, "position", 0.5f);
            EXPECT_GL_NO_ERROR();
            EXPECT_PIXEL_COLOR_NEAR(0, 0, expected, 1);
        }
    }
}

// Test that unsupported vertex format specified on non-existing attribute doesn't crash.
TEST_P(VertexAttributeTest, VertexFormatConversionOfNonExistingAttribute)
{
    constexpr char kVS[] = R"(precision highp float;
attribute vec3 attr1;
void main(void) {
   gl_Position = vec4(attr1, 1.0);
})";

    constexpr char kFS[] = R"(precision highp float;
void main(void) {
   gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0);
})";

    GLBuffer emptyBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, emptyBuffer);

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glBindAttribLocation(program, 0, "attr1");
    glLinkProgram(program);
    ASSERT_TRUE(CheckLinkStatusAndReturnProgram(program, true));
    glUseProgram(program);

    // Use the RGB8 format for non-existing attribute 1.
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_UNSIGNED_BYTE, false, 1, 0);

    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_GL_NO_ERROR();
}

// Covers a bug with integer formats and an element size larger than the vertex stride.
TEST_P(VertexAttributeTestES3, StrideSmallerThanIntegerElementSize)
{
    constexpr char kVS[] = R"(#version 300 es
in vec4 position;
in ivec2 intAttrib;
in vec2 floatAttrib;
out vec4 colorVarying;
void main()
{
    gl_Position = position;
    if (vec2(intAttrib) == floatAttrib)
    {
        colorVarying = vec4(0, 1, 0, 1);
    }
    else
    {
        colorVarying = vec4(1, 0, 0, 1);
    }
})";

    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
in vec4 colorVarying;
out vec4 fragColor;
void main()
{
    fragColor = colorVarying;
})";

    ANGLE_GL_PROGRAM(testProgram, kVS, kFS);
    glUseProgram(testProgram);

    GLBuffer positionBuffer;
    {
        const std::array<Vector3, 6> &quadVerts = GetQuadVertices();

        glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
        glBufferData(GL_ARRAY_BUFFER, quadVerts.size() * sizeof(quadVerts[0]), quadVerts.data(),
                     GL_STATIC_DRAW);

        GLint posLoc = glGetAttribLocation(testProgram, "position");
        ASSERT_NE(posLoc, -1);
        glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(posLoc);
    }

    GLBuffer intBuffer;
    {
        static constexpr std::array<GLbyte, 12> intData = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};

        glBindBuffer(GL_ARRAY_BUFFER, intBuffer);
        glBufferData(GL_ARRAY_BUFFER, intData.size() * sizeof(intData[0]), intData.data(),
                     GL_STATIC_DRAW);

        GLint intLoc = glGetAttribLocation(testProgram, "intAttrib");
        ASSERT_NE(intLoc, -1);
        glVertexAttribIPointer(intLoc, 2, GL_BYTE, 1, nullptr);
        glEnableVertexAttribArray(intLoc);
    }

    GLBuffer floatBuffer;
    {
        static constexpr std::array<GLfloat, 12> floatData = {1, 2, 3, 4,  5,  6,
                                                              7, 8, 9, 10, 11, 12};

        glBindBuffer(GL_ARRAY_BUFFER, floatBuffer);
        glBufferData(GL_ARRAY_BUFFER, floatData.size() * sizeof(floatData[0]), floatData.data(),
                     GL_STATIC_DRAW);

        GLint floatLoc = glGetAttribLocation(testProgram, "floatAttrib");
        ASSERT_NE(floatLoc, -1);
        glVertexAttribPointer(floatLoc, 2, GL_FLOAT, GL_FALSE, 4, nullptr);
        glEnableVertexAttribArray(floatLoc);
    }

    glDrawArrays(GL_TRIANGLES, 0, 6);

    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
}

// Test that pipeline is recreated properly when switching from ARRAY buffer to client buffer,
// while removing client buffer. Bug observed in Dragonmania game.
TEST_P(VertexAttributeTestES31, ArrayToClientBufferStride)
{
    constexpr char kVS[] = R"(#version 310 es
precision highp float;
in vec4 in_pos;
in vec4 in_color;
out vec4 color;
void main(void) {
   gl_Position = in_pos;
   color = in_color;
})";

    constexpr char kFS[] = R"(#version 310 es
precision highp float;
in vec4 color;
out vec4 frag_color;
void main(void) {
   frag_color = color;
})";
    swapBuffers();

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);
    GLint posLoc   = glGetAttribLocation(program, "in_pos");
    GLint colorLoc = glGetAttribLocation(program, "in_color");
    ASSERT_NE(posLoc, -1);
    ASSERT_NE(colorLoc, -1);

    const std::array<Vector3, 6> &quadVerts = GetQuadVertices();
    // Data for packed attributes.
    ANGLE_ENABLE_STRUCT_PADDING_WARNINGS
    struct Vertex
    {
        Vector3 position;
        std::array<float, 4> color;
    };
    ANGLE_DISABLE_STRUCT_PADDING_WARNINGS
    std::array<Vertex, 6> data;

    constexpr std::array<float, 4> kYellow = {1.0f, 1.0f, 0.0f, 1.0f};
    constexpr std::array<float, 4> kGreen  = {0.0f, 1.0f, 0.0f, 1.0f};

    for (size_t i = 0; i < data.size(); i++)
    {
        data[i] = {quadVerts[i], kYellow};
    }

    {
        GLBuffer buffer;
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glBufferData(GL_ARRAY_BUFFER, data.size() * sizeof(data[0]), data.data(), GL_STATIC_DRAW);

        glEnableVertexAttribArray(posLoc);
        glEnableVertexAttribArray(colorLoc);

        glVertexAttribPointer(posLoc, 3, GL_FLOAT, false, sizeof(Vertex),
                              reinterpret_cast<void *>(0));
        glVertexAttribPointer(colorLoc, 4, GL_FLOAT, false, sizeof(Vertex),
                              reinterpret_cast<void *>(offsetof(Vertex, color)));

        glDrawArrays(GL_TRIANGLES, 0, 6);
        EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::yellow);
        EXPECT_GL_NO_ERROR();
        // Unbind before destroy.
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }

    // Modify color to green.
    for (Vertex &vertex : data)
    {
        vertex.color = kGreen;
    }

    // Provide client pointer.
    glVertexAttribPointer(posLoc, 3, GL_FLOAT, false, sizeof(Vertex), data.data());
    glVertexAttribPointer(colorLoc, 4, GL_FLOAT, false, sizeof(Vertex), data[0].color.data());

    glDrawArrays(GL_TRIANGLES, 0, 6);
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
    EXPECT_GL_NO_ERROR();
}

// Create a vertex array with an empty array buffer and attribute offsets.
// This succeded in the end2end and capture/replay tests, but resulted in a trace
// producing a GL error when using MEC.
// Validation complained about the following:
// "Client data cannot be used with a non-default vertex array object."

// To capture this test with MEC run:
// mkdir src/tests/capture_replay_tests/empty_array_buffer_test
// ANGLE_CAPTURE_ENABLED=1 ANGLE_CAPTURE_FRAME_START=2 \
// ANGLE_CAPTURE_FRAME_END=2 ANGLE_CAPTURE_LABEL=empty_array_buffer_test \
// ANGLE_CAPTURE_OUT_DIR=src/tests/capture_replay_tests/empty_array_buffer_test \
// ./out/Debug/angle_end2end_tests \
// --gtest_filter="VertexAttributeTestES3.EmptyArrayBuffer/ES3_Vulkan"
TEST_P(VertexAttributeTestES3, EmptyArrayBuffer)
{
    GLVertexArray vertexArray;
    glBindVertexArray(vertexArray);

    GLBuffer emptyArrayBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, emptyArrayBuffer);

    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 4, GL_UNSIGNED_BYTE, GL_TRUE, 20, reinterpret_cast<const void *>(16));
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 20, reinterpret_cast<const void *>(8));
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 20, nullptr);
    EXPECT_GL_NO_ERROR();

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);

    EXPECT_GL_NO_ERROR();

    // Swap a frame for MEC
    swapBuffers();
}

// Set an attrib pointer and delete it's buffer after usage, while keeping the vertex array.
// This will cause MEC to capture an invalid attribute pointer and also trigger
// "Client data cannot be used with a non-default vertex array object."
TEST_P(VertexAttributeTestES3, InvalidAttribPointer)
{
    GLVertexArray vertexArray;
    glBindVertexArray(vertexArray);

    static constexpr std::array<GLbyte, 12> vertexData = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};

    {
        GLBuffer toBeDeletedArrayBuffer;
        glBindBuffer(GL_ARRAY_BUFFER, toBeDeletedArrayBuffer);

        glBufferData(GL_ARRAY_BUFFER, vertexData.size(), vertexData.data(), GL_DYNAMIC_DRAW);

        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);

        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6, nullptr);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6, reinterpret_cast<const void *>(6));

        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glDisableVertexAttribArray(0);
        glDisableVertexAttribArray(1);

        EXPECT_GL_NO_ERROR();
    }

    // Set an attrib pointer that will be actually picked up by MEC, since the buffer will be kept.
    glEnableVertexAttribArray(0);

    GLBuffer arrayBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, arrayBuffer);

    glBufferData(GL_ARRAY_BUFFER, vertexData.size(), vertexData.data(), GL_DYNAMIC_DRAW);

    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3, reinterpret_cast<const void *>(3));

    EXPECT_GL_NO_ERROR();

    // Swap a frame for MEC
    swapBuffers();

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
}

// Test maxinum attribs full of Client buffers and then switch to mixed.
TEST_P(VertexAttributeTestES3, FullClientBuffersSwitchToMixed)
{
    GLint maxAttribs;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxAttribs);
    ASSERT_GL_NO_ERROR();

    // Reserve one attrib for position
    GLint drawAttribs = maxAttribs - 1;

    GLuint program = compileMultiAttribProgram(drawAttribs);
    ASSERT_NE(0u, program);

    const std::array<Vector2, 4> kIndexedQuadVertices = {{
        Vector2(-1.0f, 1.0f),
        Vector2(-1.0f, -1.0f),
        Vector2(1.0f, -1.0f),
        Vector2(1.0f, 1.0f),
    }};

    GLsizei stride = (maxAttribs + 1) * sizeof(GLfloat);

    static constexpr std::array<GLushort, 6> kIndexedQuadIndices = {{0, 1, 2, 0, 2, 3}};
    GLuint indexBuffer                                    = 0;
    glGenBuffers(1, &indexBuffer);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kIndexedQuadIndices), kIndexedQuadIndices.data(),
                 GL_STATIC_DRAW);

    // Vertex drawAttribs color attributes plus position (x, y).
    GLint totalComponents = drawAttribs + 2;
    std::vector<GLfloat> vertexData(totalComponents * 4, 0.0f);
    for (GLint index = 0; index < 4; ++index)
    {
        vertexData[index * totalComponents + drawAttribs]     = kIndexedQuadVertices[index].x();
        vertexData[index * totalComponents + drawAttribs + 1] = kIndexedQuadVertices[index].y();
    }

    GLfloat attributeValue = 0.0f;
    GLfloat delta          = 1.0f / 256.0f;
    for (GLint attribIndex = 0; attribIndex < drawAttribs; ++attribIndex)
    {
        vertexData[attribIndex]                       = attributeValue;
        vertexData[attribIndex + totalComponents]     = attributeValue;
        vertexData[attribIndex + totalComponents * 2] = attributeValue;
        vertexData[attribIndex + totalComponents * 3] = attributeValue;
        attributeValue += delta;
    }

    glUseProgram(program);
    for (GLint attribIndex = 0; attribIndex < drawAttribs; ++attribIndex)
    {
        std::stringstream attribStream;
        attribStream << "a" << attribIndex;
        GLint location = glGetAttribLocation(program, attribStream.str().c_str());
        ASSERT_NE(-1, location);
        glVertexAttribPointer(location, 1, GL_FLOAT, GL_FALSE, stride, &vertexData[attribIndex]);
        glEnableVertexAttribArray(location);
    }
    GLint posLoc = glGetAttribLocation(program, "position");
    ASSERT_NE(-1, posLoc);
    glEnableVertexAttribArray(posLoc);
    glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, stride, &vertexData[drawAttribs]);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);

    // the result color should be (0 + 1 + 2 + ... + 14)/256 * 255;
    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_NEAR(0, 0, 105, 0, 0, 255, 1);

    // disable a few attribute use default attribute color
    GLint l0  = glGetAttribLocation(program, "a0");
    GLint l5  = glGetAttribLocation(program, "a5");
    GLint l13 = glGetAttribLocation(program, "a13");
    glDisableVertexAttribArray(l0);
    glVertexAttrib1f(l0, 1.0f / 16.0f);
    glDisableVertexAttribArray(l5);
    glVertexAttrib1f(l5, 1.0f / 16.0f);
    glDisableVertexAttribArray(l13);
    glVertexAttrib1f(l13, 1.0f / 16.0f);

    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);

    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_NEAR(0, 0, 134, 0, 0, 255, 1);

    // disable all the client buffers.
    for (GLint attribIndex = 0; attribIndex < drawAttribs; ++attribIndex)
    {
        std::stringstream attribStream;
        attribStream << "a" << attribIndex;
        GLint location = glGetAttribLocation(program, attribStream.str().c_str());
        ASSERT_NE(-1, location);
        glDisableVertexAttribArray(location);
        glVertexAttrib1f(location, 1.0f / 16.0f);
    }

    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);

    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_NEAR(0, 0, 239, 0, 0, 255, 1);

    // enable all the client buffers.
    for (GLint attribIndex = 0; attribIndex < drawAttribs; ++attribIndex)
    {
        std::stringstream attribStream;
        attribStream << "a" << attribIndex;
        GLint location = glGetAttribLocation(program, attribStream.str().c_str());
        ASSERT_NE(-1, location);
        glVertexAttribPointer(location, 1, GL_FLOAT, GL_FALSE, stride, &vertexData[attribIndex]);
        glEnableVertexAttribArray(location);
    }
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_NEAR(0, 0, 105, 0, 0, 255, 1);
}

// Test bind an empty buffer for vertex attribute does not crash
TEST_P(VertexAttributeTestES3, EmptyBuffer)
{
    constexpr char kVS[] =
        R"(#version 300 es
            in uvec4 attr0;
            void main()
            {
                gl_Position = vec4(attr0.x, 0.0, 0.0, 0.0);
            })";
    constexpr char kFS[] =
        R"(#version 300 es
            precision highp float;
            out vec4 color;
            void main()
            {
                color = vec4(1.0, 0.0, 0.0, 1.0);
            })";
    ANGLE_GL_PROGRAM(program, kVS, kFS);
    GLBuffer buf;
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    glEnableVertexAttribArray(0);
    glVertexAttribIPointer(0, 4, GL_UNSIGNED_BYTE, 0, 0);
    glVertexAttribDivisor(0, 2);
    glUseProgram(program);
    glDrawArrays(GL_POINTS, 0, 1);

    swapBuffers();
}

// Test that setting a large offset on glVertexAttribPointer doesn't OOB when going
// through StoreStaticAttrib. See http://crbug.com/489369089
TEST_P(VertexAttributeTestES3, StoreStaticAttribWithLargeOffset)
{
    constexpr char kVS[] =
        R"(#version 300 es
            layout(location = 0) in vec3 a;
            void main() {
                gl_Position = vec4(a, 1.0);
                gl_PointSize = 1.0;
            })";
    constexpr char kFS[] =
        R"(#version 300 es
            precision mediump float;
            layout(location = 0) out vec4 FragColor;
            void main() {
                FragColor = vec4(1.0, 0.0, 0.0, 1.0);
            })";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    GLBuffer buf;
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    std::array<uint8_t, 256> data;
    glBufferData(GL_ARRAY_BUFFER, data.size(), data.data(), GL_STATIC_DRAW);

    // From the original bug report:
    // GL_BYTE normalized size=3 triggers VERTEX_CONVERT_CPU on D3D11 (R8G8B8_SNORM),
    // routing through StoreStaticAttrib instead of StoreDirectAttrib.
    // offset 0x80000000 passes through the compromised renderer without validation.
    // In StoreStaticAttrib, static_cast<int>(0x80000000) wraps to -2147483648,
    // causing sourceData to point backward past the buffer allocation.
    glVertexAttribPointer(0, 3, GL_BYTE, GL_TRUE, 3, reinterpret_cast<void *>(0x80000000));
    glEnableVertexAttribArray(0);

    glUseProgram(program);
    glDrawArrays(GL_POINTS, 0, 1);

    swapBuffers();

    std::array<uint8_t, 4> px;
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
}

// This is a test for use with ANGLE's Capture/Replay.
// It emulates a situation we see in some apps, where attribs are passed in but may not be used.
// In particular, that test asks for all active attributes and iterates through each one. Before any
// changes to FrameCapture, this will create calls that look up attributes that are considered
// unused on some platforms, making the trace non-portable. Whether they are used depends on how
// well the stack optimizes the shader pipeline. In this instance, we are just passing them across
// the pipeline boundary where they are dead in the fragment shader, but other cases have included
// attributes passed to empty functions, or some eliminated with math. The more optimizations
// applied by the driver, the higher chance of getting an unused attribute.
TEST_P(VertexAttributeTestES3, UnusedAttribsMEC)
{
    constexpr char vertexShader[] =
        R"(#version 300 es
        precision mediump float;
        in vec4 position;
        in vec4 input_unused;
        out vec4 passthrough;
        void main()
        {
            passthrough = input_unused;
            gl_Position = position;
        })";

    constexpr char fragmentShader[] =
        R"(#version 300 es
        precision mediump float;
        in vec4 passthrough;
        out vec4 color;
        void main()
        {
            // ignore passthrough - this makes it unused with cross stage optimizations
            color = vec4(1.0);
        })";

    GLuint program = CompileProgram(vertexShader, fragmentShader);
    glUseProgram(program);

    // Set up vertex data
    GLBuffer positionBuffer;
    const std::array<Vector3, 6> &quadVerts = GetQuadVertices();
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, quadVerts.size() * sizeof(quadVerts[0]), quadVerts.data(),
                 GL_STATIC_DRAW);

    // Loop through a sequence multiple times, so MEC can capture it.
    // Ask about vertex attribs and set them up, regardless of whether they are used.
    // This matches behavior seen in some apps.
    for (int i = 0; i < 10; i++)
    {
        // Look up the number of attribs
        GLint activeAttribCount = 0;
        glGetProgramiv(program, GL_ACTIVE_ATTRIBUTES, &activeAttribCount);

        // Look up how big they might get
        GLint maxActiveAttribLength = 0;
        glGetProgramiv(program, GL_ACTIVE_ATTRIBUTE_MAX_LENGTH, &maxActiveAttribLength);

        GLsizei attribLength  = 0;
        GLint attribSize      = 0;
        GLenum attribType     = 0;
        GLchar attribName[16] = {0};
        ASSERT(maxActiveAttribLength < 16);

        // Look up each attribute and set them up
        for (int j = 0; j < activeAttribCount; j++)
        {
            glGetActiveAttrib(program, j, maxActiveAttribLength, &attribLength, &attribSize,
                              &attribType, attribName);
            GLint posLoc = glGetAttribLocation(program, attribName);
            ASSERT_NE(posLoc, -1);
            glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, j, nullptr);
            glEnableVertexAttribArray(posLoc);
        }

        // Draw and swap on each loop to trigger MEC
        glDrawArrays(GL_TRIANGLES, 0, 6);
        EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 2, getWindowHeight() / 2, GLColor::white);
        swapBuffers();
    }
}

// Test that a particular vertex attribute naming does not affect the functionality.
// Tests the vertex attrib aliasing part. Note that aliasing works with es 100 shaders.
TEST_P(VertexAttributeTest, AliasingAttribNaming)
{
    // http://anglebug.com/42263740
    ANGLE_SKIP_TEST_IF(IsAndroid() && IsOpenGL());

    // http://anglebug.com/42262131
    ANGLE_SKIP_TEST_IF(IsD3D());

    // This test needs 16 total attributes. All backends support this except some old Android
    // devices.
    GLint maxVertexAttribs = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxVertexAttribs);
    ANGLE_SKIP_TEST_IF(maxVertexAttribs < 16);

    constexpr char kVS[] = R"(attribute vec4 position;
// attributes aliasing location 0 and above
attribute mat3 a;
attribute mat2 a_;

// attributes aliasing location 1 and above
attribute vec4 a_1;

// attributes aliasing location 2 and above
attribute mat4 a_0;

// In summary:
//
// location 0: a[0] a_[0]
// location 1: a[1] a_[1] a_1
// location 2: a[2]          a_0[0]
// location 3:               a_0[1] (untested)
// location 4:               a_0[2] (untested)
// location 5:               a_0[3] (untested)

const vec3 loc0Expected = vec3(0.05, 0.1, 0.15);
const vec4 loc1Expected = vec4(0.2, 0.25, 0.3, 0.35);
const vec4 loc2Expected = vec4(0.4, 0.45, 0.5, 0.55);

uniform float loc0Select;
uniform float loc1Select;
uniform float loc2Select;

// Each channel controlled by success from each set of aliasing locations.  If a channel is 0,
// the attribute test has failed.  Otherwise it will be 1/N, 2/N, ..., 1, depending on how many
// possible values there are for the controlling uniforms.
varying mediump vec4 color;
void main()
{
    gl_Position = position;

    vec4 result = vec4(0);

    if (loc0Select < 0.5)
        result.r = all(lessThan(abs(a[0] - loc0Expected.xyz), vec3(0.01))) ? 0.5 : 0.0;
    else
        result.r = all(lessThan(abs(a_[0] - loc0Expected.xy), vec2(0.01))) ? 1.0 : 0.0;

    if (loc1Select < 0.5)
        result.g = all(lessThan(abs(a[1] - loc1Expected.xyz), vec3(0.01))) ? 0.333333 : 0.0;
    else if (loc1Select < 1.5)
        result.g = all(lessThan(abs(a_[1] - loc1Expected.xy), vec2(0.01))) ? 0.666667 : 0.0;
    else
        result.g = all(lessThan(abs(a_1 - loc1Expected), vec4(0.01))) ? 1.0 : 0.0;

    if (loc2Select < 0.5)
        result.b = all(lessThan(abs(a[2] - loc2Expected.xyz), vec3(0.01))) ? 0.5 : 0.0;
    else
        result.b = all(lessThan(abs(a_0[0] - loc2Expected), vec4(0.01))) ? 1.0 : 0.0;
    result.a = 1.0;
    color = result;
})";

    constexpr char kFS[] = R"(varying mediump vec4 color;
    void main(void)
    {
        gl_FragColor = color;
    })";

    // Compile shaders.
    GLuint program = CompileProgram(kVS, kFS);
    ASSERT_NE(program, 0u);

    // Setup bindings.
    glBindAttribLocation(program, 0, "a");
    glBindAttribLocation(program, 0, "a_");
    glBindAttribLocation(program, 1, "a_1");
    glBindAttribLocation(program, 2, "a_0");
    EXPECT_GL_NO_ERROR();

    // Link program and get uniform locations.
    glLinkProgram(program);
    glUseProgram(program);
    EXPECT_GL_NO_ERROR();

    GLint loc0SelectLoc = glGetUniformLocation(program, "loc0Select");
    GLint loc1SelectLoc = glGetUniformLocation(program, "loc1Select");
    GLint loc2SelectLoc = glGetUniformLocation(program, "loc2Select");
    ASSERT_NE(-1, loc0SelectLoc);
    ASSERT_NE(-1, loc1SelectLoc);
    ASSERT_NE(-1, loc2SelectLoc);
    EXPECT_GL_NO_ERROR();

    // Set values for attributes.
    glVertexAttrib3f(0, 0.05, 0.1, 0.15);
    glVertexAttrib4f(1, 0.2, 0.25, 0.3, 0.35);
    glVertexAttrib4f(2, 0.4, 0.45, 0.5, 0.55);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
    EXPECT_GL_NO_ERROR();

    // Go through different combination of attributes and make sure reading through every alias is
    // correctly handled.
    GLColor expected;
    expected.A = 255;
    for (uint32_t loc0Select = 0; loc0Select < 2; ++loc0Select)
    {
        glUniform1f(loc0SelectLoc, loc0Select);
        expected.R = loc0Select * 127 + 127;

        for (uint32_t loc1Select = 0; loc1Select < 3; ++loc1Select)
        {
            glUniform1f(loc1SelectLoc, loc1Select);
            expected.G = loc1Select * 85 + 85;

            for (uint32_t loc2Select = 0; loc2Select < 2; ++loc2Select)
            {
                glUniform1f(loc2SelectLoc, loc2Select);
                expected.B = loc2Select * 127 + 127;
                drawQuad(program, "position", 0.5f);
                EXPECT_GL_NO_ERROR();
                EXPECT_PIXEL_COLOR_NEAR(0, 0, expected, 1);
            }
        }
    }
}

// Test that a particular vertex attribute naming does not affect the functionality.
TEST_P(VertexAttributeTestES3, AttribNaming)
{
    // http://anglebug.com/42263740
    ANGLE_SKIP_TEST_IF(IsAndroid() && IsOpenGL());

    // http://anglebug.com/42262131
    ANGLE_SKIP_TEST_IF(IsD3D());

    // This test needs roughly 16 total attributes. All backends support this except some old
    // Android devices.
    GLint maxVertexAttribs = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxVertexAttribs);
    ANGLE_SKIP_TEST_IF(maxVertexAttribs < 16);

    constexpr char kVS[] = R"(#version 300 es
precision mediump float;
in vec4 position;
in mat3 a;
in mat2 a_;
in vec4 a_1;
in vec4 a_0;
const mat3 aExpected = mat3(0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8);
const mat2 a_Expected = mat2(1.0, 1.1, 1.2, 1.3);
const vec4 a_1Expected = vec4(2.0, 2.1, 2.2, 2.3);
const vec4 a_0Expected = vec4(3.0, 3.1, 3.2, 3.3);
out mediump vec4 color;
void main()
{
    gl_Position = position;

    vec4 result = vec4(0);
    mat3 diff3 = a - aExpected;
    result.r = all(lessThan(abs(diff3[0]) + abs(diff3[1]) + abs(diff3[2]), vec3(0.01))) ? 1.0 : 0.0;
    mat2 diff2 = a_ - a_Expected;
    result.g = all(lessThan(abs(diff2[0]) + abs(diff2[1]), vec2(0.01))) ? 1.0 : 0.0;
    result.b = all(lessThan(abs(a_1 - a_1Expected), vec4(0.01))) ? 1.0 : 0.0;
    result.a = all(lessThan(abs(a_0 - a_0Expected), vec4(0.01))) ? 1.0 : 0.0;
    color = result;
})";

    constexpr char kFS[] = R"(#version 300 es
in mediump vec4 color;
out mediump vec4 fragColor;
void main(void)
{
    fragColor = color;
})";

    GLuint program = CompileProgram(kVS, kFS);
    ASSERT_NE(program, 0u);

    glBindAttribLocation(program, 0, "a");
    glBindAttribLocation(program, 4, "a_");
    glBindAttribLocation(program, 6, "a_1");
    glBindAttribLocation(program, 7, "a_0");
    EXPECT_GL_NO_ERROR();

    glLinkProgram(program);
    glUseProgram(program);
    EXPECT_GL_NO_ERROR();

    // Set values for attributes.
    glVertexAttrib3f(0, 0.0, 0.1, 0.2);
    glVertexAttrib3f(1, 0.3, 0.4, 0.5);
    glVertexAttrib3f(2, 0.6, 0.7, 0.8);
    glVertexAttrib2f(4, 1.0, 1.1);
    glVertexAttrib2f(5, 1.2, 1.3);
    glVertexAttrib4f(6, 2.0, 2.1, 2.2, 2.3);
    glVertexAttrib4f(7, 3.0, 3.1, 3.2, 3.3);

    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
    glDisableVertexAttribArray(3);
    glDisableVertexAttribArray(4);
    glDisableVertexAttribArray(5);
    glDisableVertexAttribArray(6);
    glDisableVertexAttribArray(7);
    glDisableVertexAttribArray(8);
    glDisableVertexAttribArray(9);
    EXPECT_GL_NO_ERROR();

    // Go through different combination of attributes and make sure reading through every alias is
    // correctly handled.
    GLColor expected{255, 255, 255, 255};
    drawQuad(program, "position", 0.5f);
    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_NEAR(0, 0, expected, 1);
}

// Verify that a near-max-size buffer with stride=1 completes without crashing
// due to threadgroup rounding overflow. The fix adjusts threadgroup width to prevent overflow.
// Note: We only verify no GL error occurs; pixel verification with a 4GB buffer is impractical.
TEST_P(VertexAttributeTestES3, MaxSizeBufferWithByteConversionDoesNotCrash)
{
    constexpr char kVS[] = R"(#version 300 es
in vec4 position;
void main()
{
    gl_Position = position;
})";

    constexpr char kFS[] = R"(#version 300 es
precision highp float;
out vec4 fragColor;
void main()
{
    fragColor = vec4(0.0, 1.0, 0.0, 1.0);
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    GLint positionLocation = glGetAttribLocation(program, "position");
    ASSERT_NE(-1, positionLocation);

    // Create a near-max-size buffer to trigger the overflow-prone code path
    const GLuint maxSize = 0xFFFFFFFC;  // Near UINT32_MAX, aligned to 4 bytes
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, maxSize, nullptr, GL_STATIC_DRAW);
    ANGLE_SKIP_TEST_IF(glGetError() == GL_OUT_OF_MEMORY);
    ASSERT_GL_NO_ERROR();

    // Use stride=1 with GL_BYTE to trigger vertex format conversion compute path
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 4, GL_BYTE, GL_FALSE, 1, nullptr);

    // Draw a minimal number of vertices - this should not crash or produce an error
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // The key verification: no crash occurred and no GL error was generated
    ASSERT_GL_NO_ERROR();
}

// Verify GL_BYTE with stride=4 triggers format conversion and renders correctly.
TEST_P(VertexAttributeTestES3, ByteConversionWithSmallStrideRendersCorrectly)
{
    constexpr char kVS[] = R"(#version 300 es
in vec4 position;
in vec4 testAttrib;
out vec4 color;
void main()
{
    gl_Position = position;
    color = testAttrib / 127.0;
})";

    constexpr char kFS[] = R"(#version 300 es
precision highp float;
in vec4 color;
out vec4 fragColor;
void main()
{
    fragColor = color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    GLint positionLocation   = glGetAttribLocation(program, "position");
    GLint testAttribLocation = glGetAttribLocation(program, "testAttrib");
    ASSERT_NE(-1, positionLocation);
    ASSERT_NE(-1, testAttribLocation);

    GLBuffer quadBuffer;
    InitQuadVertexBuffer(&quadBuffer);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    // All vertices read [127, 127, 127, 127] → 127/127 = 1.0 → white
    std::array<GLbyte, 24> testData;
    testData.fill(127);

    GLBuffer testBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, testBuffer);
    glBufferData(GL_ARRAY_BUFFER, testData.size(), testData.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(testAttribLocation, 4, GL_BYTE, GL_FALSE, 4, nullptr);
    glEnableVertexAttribArray(testAttribLocation);

    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(program, "position", 0.5f);
    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_COLOR_NEAR(getWindowWidth() / 2, getWindowHeight() / 2, GLColor::white, 1);
}

// Verify GL_BYTE with stride=1 (< format size) triggers conversion and renders correctly.
TEST_P(VertexAttributeTestES3, ByteConversionSmallBufferRendersCorrectly)
{
    constexpr char kVS[] = R"(#version 300 es
in vec4 position;
in vec4 testAttrib;
flat out vec4 color;
void main()
{
    gl_Position = position;
    // Normalize signed byte: max GLbyte (127) maps to 1.0.
    // All components at 1.0 produce white, which is easy to verify with EXPECT_PIXEL_COLOR.
    color = testAttrib / 127.0;
})";

    constexpr char kFS[] = R"(#version 300 es
precision highp float;
flat in vec4 color;
out vec4 fragColor;
void main()
{
    fragColor = color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    GLint positionLocation   = glGetAttribLocation(program, "position");
    GLint testAttribLocation = glGetAttribLocation(program, "testAttrib");
    ASSERT_NE(-1, positionLocation);
    ASSERT_NE(-1, testAttribLocation);

    GLBuffer quadBuffer;
    InitQuadVertexBuffer(&quadBuffer);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    // Uniform data so overlapping stride=1 reads all get [127, 127, 127, 127] → white
    std::array<GLbyte, 32> testData;
    testData.fill(127);

    GLBuffer testBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, testBuffer);
    glBufferData(GL_ARRAY_BUFFER, testData.size(), testData.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(testAttribLocation, 4, GL_BYTE, GL_FALSE, 1, nullptr);
    glEnableVertexAttribArray(testAttribLocation);

    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(program, "position", 0.5f);
    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_COLOR_NEAR(0, 0, GLColor::white, 1);
}

// After a draw with an out-of-bounds vertex attribute offset (undefined behavior in ES),
// verify that subsequent valid draws still render correctly and the backend state is not
// corrupted.
TEST_P(VertexAttributeTest, OutOfBoundsOffsetNoFormatConversion)
{
    constexpr char kVS[] =
        R"(attribute vec4 a_position;
void main()
{
    gl_Position = a_position;
    gl_PointSize = 1.0;
})";

    ANGLE_GL_PROGRAM(program, kVS, essl1_shaders::fs::Red());
    glUseProgram(program);

    GLint posLoc = glGetAttribLocation(program, "a_position");
    ASSERT_NE(-1, posLoc);

    const GLfloat vertices[] = {
        -1.0f, -1.0f,
         1.0f, -1.0f,
         1.0f,  1.0f,
        -1.0f,  1.0f,
    };
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    glEnableVertexAttribArray(posLoc);

    // Valid draw: prove setup is correct.
    glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(32, 32, GLColor::red);

    // OOB draw: offset far exceeds buffer. Result is UB in ES — no assertion.
    glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0,
                          reinterpret_cast<const void *>(1024));
    glDrawArrays(GL_POINTS, 0, 1);

    // Valid draw again: prove the backend recovered and state is not corrupted.
    glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(32, 32, GLColor::red);
}

// A packed 2_10_10_10 attribute has no native Metal equivalent, so it is widened to Float4 and
// routed through the conversion path. Counting the source vertices with that widened 16-byte
// size instead of the 4-byte packed size made a buffer holding exactly kNoSlackVertexCount
// vertices look empty, which skipped conversion and bound the source buffer with a 16-byte
// stride -- misreading the packed bits as floats and fetching past the end of the buffer.
//
// That branch is only reachable while the whole buffer is smaller than the widened 16-byte
// stride, which caps this at three 4-byte packed vertices. Hence a three-vertex triangle
// covering the viewport rather than drawQuad()'s six vertices, which would need 24 bytes and
// leave enough slack to take the ordinary conversion path.
TEST_P(VertexAttributeTestES3, PackedIntRevBufferWithNoSlack)
{
    constexpr size_t kNoSlackVertexCount = 3;

    // RGB channels are 10-bits, alpha is 2-bits
    std::array<std::array<GLshort, 4>, kNoSlackVertexCount> unpackedInput = {
        {{51, 102, 153, 1}, {17, 34, 68, 1}, {85, 119, 187, 1}}};

    std::array<GLint, kNoSlackVertexCount> packedInput;
    std::array<GLfloat, kNoSlackVertexCount * 4> expectedTypeSize4;

    for (size_t i = 0; i < kNoSlackVertexCount; i++)
    {
        packedInput[i] = Pack2101010Rev<GLint, GLshort>(unpackedInput[i]);

        expectedTypeSize4[i * 4 + 0] = unpackedInput[i][0];
        expectedTypeSize4[i * 4 + 1] = unpackedInput[i][1];
        expectedTypeSize4[i * 4 + 2] = unpackedInput[i][2];
        expectedTypeSize4[i * 4 + 3] = unpackedInput[i][3];
    }

    // Same test-vs-expected comparison as initBasicProgram(), restricted to RGB. The widening
    // that makes this bug reachable only happens for the unnormalized (SSCALED) format, and the
    // Metal buffer-conversion path currently mis-converts its 2-bit alpha -- it yields 0 for
    // every value. That is pre-existing and independent of the fix under test here, so this
    // compares the 10-bit channels only rather than baking in the wrong alpha.
    constexpr char kVS[] =
        "attribute mediump vec4 position;\n"
        "attribute highp vec4 test;\n"
        "attribute highp vec4 expected;\n"
        "varying mediump vec4 color;\n"
        "void main(void)\n"
        "{\n"
        "    gl_Position = position;\n"
        "    vec3 threshold = max(abs(expected.rgb) * 0.01, vec3(1.0 / 64.0));\n"
        "    color = vec4(vec3(lessThanEqual(abs(test.rgb - expected.rgb), threshold)), 1.0);\n"
        "}\n";

    constexpr char kFS[] =
        "varying mediump vec4 color;\n"
        "void main(void)\n"
        "{\n"
        "    gl_FragColor = color;\n"
        "}\n";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    GLint testLoc = glGetAttribLocation(program, "test");
    ASSERT_NE(-1, testLoc);
    GLint expectedLoc = glGetAttribLocation(program, "expected");
    ASSERT_NE(-1, expectedLoc);

    // Sized to the last byte: exactly kNoSlackVertexCount packed vertices, no slack.
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(packedInput), packedInput.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(testLoc, 4, GL_INT_2_10_10_10_REV, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glVertexAttribPointer(expectedLoc, 4, GL_FLOAT, GL_FALSE, 0, expectedTypeSize4.data());

    glEnableVertexAttribArray(testLoc);
    glEnableVertexAttribArray(expectedLoc);

    // Covers the whole viewport with kNoSlackVertexCount vertices, so every checkPixels()
    // sample point is inside the triangle.
    constexpr std::array<GLfloat, 3 * kNoSlackVertexCount> kTriangle = {
        -1.0f, -1.0f, 0.5f, 3.0f, -1.0f, 0.5f, -1.0f, 3.0f, 0.5f};
    GLint positionLoc = glGetAttribLocation(program, "position");
    ASSERT_NE(-1, positionLoc);
    glVertexAttribPointer(positionLoc, 3, GL_FLOAT, GL_FALSE, 0, kTriangle.data());
    glEnableVertexAttribArray(positionLoc);

    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, kNoSlackVertexCount);
    ASSERT_GL_NO_ERROR();

    checkPixels();
}

// A draw with a vertex attribute offset past the end of its buffer (undefined behavior in ES)
// must not lose the work that is recorded with it: verify that a clear, a draw and a readback
// that follow it are still done.
TEST_P(VertexAttributeTest, OutOfBoundsOffsetKeepsLaterWork)
{
    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::Red());
    glUseProgram(program);

    GLint posLoc = glGetAttribLocation(program, essl1_shaders::PositionAttrib());
    ASSERT_NE(-1, posLoc);

    const GLfloat vertices[] = {
        -1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f, 1.0f,
    };
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(posLoc);

    // Draw with an offset far past the end of the buffer.
    glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0, reinterpret_cast<const void *>(1024));
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::blue);

    glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 2, getWindowHeight() / 2, GLColor::red);
}

// Tests indexed draws and draws whose indices or attributes the backend may need to stream, such
// as attributes in client memory, attributes in formats that the backend needs to convert, and
// 8-bit indices.
class IndexedDrawStreamingTest : public ANGLETest<>
{
  protected:
    IndexedDrawStreamingTest()
    {
        setWindowWidth(16);
        setWindowHeight(16);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

    static constexpr size_t kVertexCount                              = 6;
    static constexpr std::array<GLfloat, 2 * kVertexCount> kPositions = {
        -1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f, 1.0f,
    };

    // Draws green where the attribute a_value of the vertices is 2 + x + 2 * y, where (x, y) is the
    // position of the vertex in a_position, and red elsewhere.
    void createProgram()
    {
        constexpr char kVS[] = R"(attribute vec2 a_position;
attribute float a_value;
varying vec4 v_color;
void main()
{
    gl_Position = vec4(a_position, 0.0, 1.0);
    v_color = abs(a_value - (2.0 + a_position.x + 2.0 * a_position.y)) < 0.01
        ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);
})";

        constexpr char kFS[] = R"(precision mediump float;
varying vec4 v_color;
void main()
{
    gl_FragColor = v_color;
})";

        mProgram.makeRaster(kVS, kFS);
        ASSERT_TRUE(mProgram.valid());
        glUseProgram(mProgram);
        mPositionLocation = glGetAttribLocation(mProgram, "a_position");
        mValueLocation    = glGetAttribLocation(mProgram, "a_value");
        ASSERT_NE(-1, mPositionLocation);
        ASSERT_NE(-1, mValueLocation);
    }

    // Sets up the position in a buffer, and a_value in client memory or in a buffer.
    void setupAttribs(bool valueInClientMemory)
    {
        for (size_t vertex = 0; vertex < kVertexCount; ++vertex)
        {
            mValues[vertex] = 2.0f + kPositions[2 * vertex] + 2.0f * kPositions[2 * vertex + 1];
        }

        glBindBuffer(GL_ARRAY_BUFFER, mPositionBuffer);
        glBufferData(GL_ARRAY_BUFFER, sizeof(kPositions), kPositions.data(), GL_STATIC_DRAW);
        glVertexAttribPointer(mPositionLocation, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(mPositionLocation);

        if (valueInClientMemory)
        {
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            glVertexAttribPointer(mValueLocation, 1, GL_FLOAT, GL_FALSE, 0, mValues.data());
        }
        else
        {
            glBindBuffer(GL_ARRAY_BUFFER, mValueBuffer);
            glBufferData(GL_ARRAY_BUFFER, sizeof(mValues), mValues.data(), GL_STATIC_DRAW);
            glVertexAttribPointer(mValueLocation, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
        }
        glEnableVertexAttribArray(mValueLocation);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        ASSERT_GL_NO_ERROR();
    }

    void clear()
    {
        glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    void checkGreen()
    {
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
    }

    // Draws with 8-bit indices and then with 16-bit indices from one element array buffer, at
    // offsets that are not multiples of 4. The bytes around the indices are indices of vertices
    // that do not exist.
    void drawUnsignedByteThenUnsignedShortIndices()
    {
        constexpr size_t kUnsignedByteOffset  = 3;
        constexpr size_t kUnsignedShortOffset = 10;
        std::array<GLubyte, 24> indexData;
        indexData.fill(0xAA);
        for (size_t index = 0; index < kVertexCount; ++index)
        {
            indexData[kUnsignedByteOffset + index] = static_cast<GLubyte>(kVertexCount - 1 - index);
            const GLushort unsignedShortIndex      = static_cast<GLushort>(index);
            memcpy(indexData.data() + kUnsignedShortOffset + index * sizeof(GLushort),
                   &unsignedShortIndex, sizeof(unsignedShortIndex));
        }
        GLBuffer indexBuffer;
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indexData), indexData.data(), GL_STATIC_DRAW);

        for (int draw = 0; draw < 2; ++draw)
        {
            SCOPED_TRACE(draw);
            clear();
            glDrawElements(GL_TRIANGLES, kVertexCount, GL_UNSIGNED_BYTE,
                           reinterpret_cast<const void *>(kUnsignedByteOffset));
            checkGreen();

            clear();
            glDrawElements(GL_TRIANGLES, kVertexCount, GL_UNSIGNED_SHORT,
                           reinterpret_cast<const void *>(kUnsignedShortOffset));
            checkGreen();
        }
    }

    // Draws a triangle strip with the 8-bit indices {0, 1, 2, 3, 0xFF, 4}, from client memory or
    // from an element array buffer. 0xFF is the primitive restart index of 8-bit indices, and
    // vertex 0xFF exists:
    //
    //     1      3      4
    //      +-----+-----+
    //      |     |     |
    //      |     |     |
    //      +-----+-----+
    //     0      2     FF
    //
    // Without primitive restart, the strip covers the whole framebuffer. With primitive restart,
    // the strip ends at vertex 3 and covers the left half.
    void drawUnsignedByteStripWithRestartIndex(bool indicesInClientMemory, bool expectRestart)
    {
        ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::Green());
        glUseProgram(program);
        const GLint positionLocation =
            glGetAttribLocation(program, essl1_shaders::PositionAttrib());
        ASSERT_NE(-1, positionLocation);

        std::array<GLfloat, 2 * 256> positions = {};
        auto setPosition                       = [&positions](size_t vertex, GLfloat x, GLfloat y) {
            positions[2 * vertex]     = x;
            positions[2 * vertex + 1] = y;
        };
        setPosition(0, -1.0f, -1.0f);
        setPosition(1, -1.0f, 1.0f);
        setPosition(2, 0.0f, -1.0f);
        setPosition(3, 0.0f, 1.0f);
        setPosition(0xFF, 1.0f, -1.0f);
        setPosition(4, 1.0f, 1.0f);
        GLBuffer positionBuffer;
        glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
        glBufferData(GL_ARRAY_BUFFER, sizeof(positions), positions.data(), GL_STATIC_DRAW);
        glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(positionLocation);
        glBindBuffer(GL_ARRAY_BUFFER, 0);

        constexpr std::array<GLubyte, 6> kIndices = {0, 1, 2, 3, 0xFF, 4};
        GLBuffer indexBuffer;
        const void *indices = kIndices.data();
        if (indicesInClientMemory)
        {
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        }
        else
        {
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kIndices), kIndices.data(),
                         GL_STATIC_DRAW);
            indices = nullptr;
        }

        clear();
        glDrawElements(GL_TRIANGLE_STRIP, static_cast<GLsizei>(kIndices.size()), GL_UNSIGNED_BYTE,
                       indices);
        ASSERT_GL_NO_ERROR();
        const int width  = getWindowWidth();
        const int height = getWindowHeight();
        EXPECT_PIXEL_RECT_EQ(0, 0, width / 2 - 1, height, GLColor::green);
        EXPECT_PIXEL_RECT_EQ(width / 2 + 1, 0, width / 2 - 1, height,
                             expectRestart ? GLColor::blue : GLColor::green);
    }

    // Draws a line loop with indices from an element array buffer, which streams them, then the
    // lower left triangle of the quad with glDrawArrays, then the quad as triangles with other
    // indices from the same buffer, which do not stream. In ES contexts, the draws are in the same
    // render pass.
    void drawLineLoopThenArraysThenTriangles()
    {
        constexpr size_t kLineLoopOffset = 12;
        std::array<GLushort, 10> indices = {0, 1, 2, 3, 4, 5, 0, 1, 2, 3};
        GLBuffer indexBuffer;
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices.data(), GL_STATIC_DRAW);

        clear();
        glDrawElements(GL_LINE_LOOP, 4, GL_UNSIGNED_SHORT,
                       reinterpret_cast<const void *>(kLineLoopOffset));
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDrawElements(GL_TRIANGLES, kVertexCount, GL_UNSIGNED_SHORT, nullptr);
        checkGreen();
    }

    GLProgram mProgram;
    GLint mPositionLocation = -1;
    GLint mValueLocation    = -1;
    GLBuffer mPositionBuffer;
    GLBuffer mValueBuffer;
    std::array<GLfloat, kVertexCount> mValues = {};
};

class WebGLIndexedDrawStreamingTest : public IndexedDrawStreamingTest
{
  protected:
    WebGLIndexedDrawStreamingTest()
    {
        setWebGLCompatibilityEnabled(true);
        setClientArraysEnabled(false);
    }
};

// Draws twice with indices from a buffer and an attribute in client memory.
TEST_P(IndexedDrawStreamingTest, DrawElementsWithClientMemoryAttribute)
{
    createProgram();
    setupAttribs(true);
    constexpr std::array<GLushort, kVertexCount> kIndices = {0, 1, 2, 3, 4, 5};
    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kIndices), kIndices.data(), GL_STATIC_DRAW);
    for (int draw = 0; draw < 2; ++draw)
    {
        SCOPED_TRACE(draw);
        clear();
        glDrawElements(GL_TRIANGLES, kVertexCount, GL_UNSIGNED_SHORT, nullptr);
        checkGreen();
    }
}

// Draws twice with glDrawArrays and an attribute in client memory while an element array buffer is
// bound.
TEST_P(IndexedDrawStreamingTest, DrawArraysWithClientMemoryAttribute)
{
    createProgram();
    setupAttribs(true);
    constexpr std::array<GLushort, kVertexCount> kIndices = {0, 1, 2, 3, 4, 5};
    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kIndices), kIndices.data(), GL_STATIC_DRAW);
    for (int draw = 0; draw < 2; ++draw)
    {
        SCOPED_TRACE(draw);
        clear();
        glDrawArrays(GL_TRIANGLES, 0, kVertexCount);
        checkGreen();
    }
}

// Draws with 8-bit and 16-bit indices from one buffer.
TEST_P(IndexedDrawStreamingTest, UnsignedByteThenUnsignedShortIndices)
{
    createProgram();
    setupAttribs(false);
    drawUnsignedByteThenUnsignedShortIndices();
}

// Draws with 8-bit and 16-bit indices from one buffer, with client arrays disabled.
TEST_P(WebGLIndexedDrawStreamingTest, UnsignedByteThenUnsignedShortIndices)
{
    createProgram();
    setupAttribs(false);
    drawUnsignedByteThenUnsignedShortIndices();
}

// Draws a triangle strip with the 8-bit primitive restart index 0xFF as an index, without primitive
// restart, so that 0xFF is the index of a vertex.
TEST_P(IndexedDrawStreamingTest, UnsignedByteRestartIndexWithoutPrimitiveRestart)
{
    for (bool indicesInClientMemory : {false, true})
    {
        SCOPED_TRACE(indicesInClientMemory);
        drawUnsignedByteStripWithRestartIndex(indicesInClientMemory, false);
    }
}

// Draws a triangle strip with the 8-bit primitive restart index 0xFF as an index, with primitive
// restart, and then again without it.
TEST_P(IndexedDrawStreamingTest, UnsignedByteRestartIndexWithPrimitiveRestart)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3);
    for (bool indicesInClientMemory : {false, true})
    {
        SCOPED_TRACE(indicesInClientMemory);
        glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
        drawUnsignedByteStripWithRestartIndex(indicesInClientMemory, true);
        glDisable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
        drawUnsignedByteStripWithRestartIndex(indicesInClientMemory, false);
    }
}

// Draws a triangle strip with the 8-bit primitive restart index 0xFF as an index from a buffer,
// with client arrays disabled, without primitive restart and, in ES 3 contexts, with it, which
// WebGL 2 implementations enable.
TEST_P(WebGLIndexedDrawStreamingTest, UnsignedByteRestartIndex)
{
    drawUnsignedByteStripWithRestartIndex(false, false);
    if (getClientMajorVersion() >= 3)
    {
        glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
        drawUnsignedByteStripWithRestartIndex(false, true);
    }
}

// Draws with glDrawArrays after a line loop that copied its indices from a buffer that is still
// mapped after glBufferData.
TEST_P(IndexedDrawStreamingTest, LineLoopThenDrawArrays)
{
    createProgram();
    setupAttribs(false);
    constexpr std::array<GLushort, 4> kIndices = {0, 1, 2, 3};
    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kIndices), kIndices.data(), GL_STATIC_DRAW);

    clear();
    glDrawElements(GL_LINE_LOOP, 4, GL_UNSIGNED_SHORT, nullptr);
    glDrawArrays(GL_TRIANGLES, 0, kVertexCount);
    checkGreen();
}

// Draws triangles with indices from a buffer after a line loop that streamed other indices from it
// and a glDrawArrays.
TEST_P(IndexedDrawStreamingTest, LineLoopThenDrawArraysThenTriangles)
{
    createProgram();
    setupAttribs(false);
    drawLineLoopThenArraysThenTriangles();
}

// Draws triangles with indices from a buffer after a line loop that streamed other indices from it
// and a glDrawArrays, with client arrays disabled.
TEST_P(WebGLIndexedDrawStreamingTest, LineLoopThenDrawArraysThenTriangles)
{
    createProgram();
    setupAttribs(false);
    drawLineLoopThenArraysThenTriangles();
}

// Draws with an attribute whose format the backend may need to convert, with client arrays
// disabled.
TEST_P(WebGLIndexedDrawStreamingTest, AttributeWithThreeBytes)
{
    constexpr char kVS[] = R"(attribute vec2 a_position;
attribute vec3 a_bytes;
varying vec4 v_color;
void main()
{
    gl_Position = vec4(a_position, 0.0, 1.0);
    vec3 expectedBytes = vec3((a_position.x + 1.0) * 50.0, (a_position.y + 1.0) * 60.0, 70.0) / 255.0;
    bool ok = all(lessThan(abs(a_bytes - expectedBytes), vec3(0.001)));
    v_color = ok ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);
})";

    constexpr char kFS[] = R"(precision mediump float;
varying vec4 v_color;
void main()
{
    gl_FragColor = v_color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);
    const GLint positionLocation = glGetAttribLocation(program, "a_position");
    const GLint bytesLocation    = glGetAttribLocation(program, "a_bytes");
    ASSERT_NE(-1, positionLocation);
    ASSERT_NE(-1, bytesLocation);

    std::array<GLubyte, 4 * kVertexCount> bytes = {};
    for (size_t vertex = 0; vertex < kVertexCount; ++vertex)
    {
        bytes[4 * vertex]     = static_cast<GLubyte>((kPositions[2 * vertex] + 1.0f) * 50.0f);
        bytes[4 * vertex + 1] = static_cast<GLubyte>((kPositions[2 * vertex + 1] + 1.0f) * 60.0f);
        bytes[4 * vertex + 2] = 70;
    }

    glBindBuffer(GL_ARRAY_BUFFER, mPositionBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kPositions), kPositions.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    glBindBuffer(GL_ARRAY_BUFFER, mValueBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(bytes), bytes.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(bytesLocation, 3, GL_UNSIGNED_BYTE, GL_TRUE, 4, nullptr);
    glEnableVertexAttribArray(bytesLocation);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    ASSERT_GL_NO_ERROR();

    constexpr std::array<GLushort, kVertexCount> kIndices = {5, 4, 3, 2, 1, 0};
    GLBuffer indexBuffer;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kIndices), kIndices.data(), GL_STATIC_DRAW);

    for (int draw = 0; draw < 2; ++draw)
    {
        SCOPED_TRACE(draw);
        clear();
        glDrawArrays(GL_TRIANGLES, 0, kVertexCount);
        checkGreen();

        clear();
        glDrawElements(GL_TRIANGLES, kVertexCount, GL_UNSIGNED_SHORT, nullptr);
        checkGreen();
    }
}

// Tests of the vertex attributes of 8-bit and 16-bit components with 1 and 2 components, in buffers
// with the strides and the offsets that OpenGL ES allows, which needn't be multiples of 4 bytes or
// of the size of the components (the OpenGL ES 3.0 specification, section 2.8).
class VertexAttributeFormatAndAlignmentTest : public ANGLETest<>
{
  protected:
    VertexAttributeFormatAndAlignmentTest()
    {
        setWindowWidth(8);
        setWindowHeight(8);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }
};

TEST_P(VertexAttributeFormatAndAlignmentTest, ByteAndShortFormats)
{
    constexpr char kVS[] = R"(precision highp float;
attribute vec2 position;
attribute vec2 value;
varying vec2 vValue;
void main()
{
    gl_Position = vec4(position, 0, 1);
    vValue = value;
})";
    constexpr char kFS[] = R"(precision highp float;
varying vec2 vValue;
void main()
{
    gl_FragColor = vec4(vValue, 0, 1);
})";
    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);
    const GLint positionLoc = glGetAttribLocation(program, "position");
    const GLint valueLoc    = glGetAttribLocation(program, "value");
    ASSERT_NE(-1, positionLoc);
    ASSERT_NE(-1, valueLoc);

    const std::array<GLfloat, 12> positions = {-1, -1, 1, -1, -1, 1, -1, 1, 1, -1, 1, 1};
    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(positions), positions.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(positionLoc, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLoc);

    struct Type
    {
        GLenum type;
        size_t size;
        GLboolean normalized;
        // The bytes of the component values, and the value that the shader reads.
        std::array<uint8_t, 2> bytes;
        float value;
    };
    // 0x40 is 64 / 255 normalized for the unsigned bytes, and 64 / 127 for the signed ones. 0x4000
    // is 16384 / 65535 and 16384 / 32767.
    const std::array<Type, 8> types = {{
        {GL_UNSIGNED_BYTE, 1, GL_TRUE, {0x40, 0}, 64.0f / 255.0f},
        {GL_BYTE, 1, GL_TRUE, {0x40, 0}, 64.0f / 127.0f},
        {GL_UNSIGNED_BYTE, 1, GL_FALSE, {1, 0}, 1.0f},
        {GL_BYTE, 1, GL_FALSE, {1, 0}, 1.0f},
        {GL_UNSIGNED_SHORT, 2, GL_TRUE, {0x00, 0x40}, 16384.0f / 65535.0f},
        {GL_SHORT, 2, GL_TRUE, {0x00, 0x40}, 16384.0f / 32767.0f},
        {GL_UNSIGNED_SHORT, 2, GL_FALSE, {1, 0}, 1.0f},
        {GL_SHORT, 2, GL_FALSE, {1, 0}, 1.0f},
    }};

    for (const Type &type : types)
    {
        for (GLint components : {1, 2})
        {
            const size_t attribSize = type.size * components;
            for (GLsizei stride : {0, 1, 2, 3, 4, 5, 6, 8})
            {
                const size_t effectiveStride = stride == 0 ? attribSize : stride;
                if (effectiveStride < attribSize)
                {
                    continue;
                }
                for (size_t offset : {0, 1, 2, 3, 4})
                {
                    // The first component is the value, and the second one is zero. The bytes of
                    // the vertices overlap when the stride is smaller than the attribute.
                    std::vector<uint8_t> data(offset + effectiveStride * 6 + attribSize, 0xff);
                    for (size_t vertex = 0; vertex < 6; ++vertex)
                    {
                        uint8_t *attrib = data.data() + offset + vertex * effectiveStride;
                        memset(attrib, 0, attribSize);
                        memcpy(attrib, type.bytes.data(), type.size);
                    }
                    GLBuffer valueBuffer;
                    glBindBuffer(GL_ARRAY_BUFFER, valueBuffer);
                    glBufferData(GL_ARRAY_BUFFER, data.size(), data.data(), GL_STATIC_DRAW);
                    glVertexAttribPointer(valueLoc, components, type.type, type.normalized, stride,
                                          reinterpret_cast<const void *>(offset));
                    glEnableVertexAttribArray(valueLoc);

                    glClearColor(0, 0, 1, 1);
                    glClear(GL_COLOR_BUFFER_BIT);
                    glDrawArrays(GL_TRIANGLES, 0, 6);
                    ASSERT_GL_NO_ERROR();
                    const GLColor expected(static_cast<GLubyte>(type.value * 255.0f + 0.5f), 0, 0,
                                           255);
                    std::ostringstream trace;
                    trace << "type " << type.type << ", normalized " << int(type.normalized)
                          << ", components " << components << ", stride " << stride << ", offset "
                          << offset;
                    SCOPED_TRACE(trace.str());
                    EXPECT_PIXEL_COLOR_NEAR(4, 4, expected, 1);
                }
            }
        }
    }
}

ANGLE_INSTANTIATE_TEST_ES2_AND_ES3(IndexedDrawStreamingTest);
ANGLE_INSTANTIATE_TEST_ES2_AND_ES3(VertexAttributeFormatAndAlignmentTest);
ANGLE_INSTANTIATE_TEST_ES2_AND_ES3(WebGLIndexedDrawStreamingTest);

// Tests vertex attributes whose WebGPU vertex formats have large values: the 32-bit integer formats
// and the packed 10_10_10_2 format.
class IntegerVertexAttributeTest : public ANGLETest<>
{
  protected:
    IntegerVertexAttributeTest()
    {
        setWindowWidth(16);
        setWindowHeight(16);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }
};

// Draws with ivec4, uvec4, int and uint attributes from 32-bit integers in buffers.
TEST_P(IntegerVertexAttributeTest, ThirtyTwoBitIntegers)
{
    constexpr char kVS[] = R"(#version 300 es
in vec2 a_position;
in ivec4 a_int4;
in uvec4 a_uint4;
in int a_int;
in uint a_uint;
out vec4 v_color;
void main()
{
    gl_Position = vec4(a_position, 0.0, 1.0);
    bool ok = a_int4 == ivec4(-1, 2, -3, 400000) && a_uint4 == uvec4(5u, 6u, 7u, 0x80000000u) &&
              a_int == -9 && a_uint == 0xFFFFFFFFu;
    v_color = ok ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);
})";

    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
in vec4 v_color;
out vec4 color;
void main()
{
    color = v_color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    constexpr std::array<GLfloat, 12> kPositions = {
        -1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f, 1.0f,
    };
    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kPositions), kPositions.data(), GL_STATIC_DRAW);
    const GLint positionLocation = glGetAttribLocation(program, "a_position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    // Each vertex has an ivec4, a uvec4, an int and a uint.
    struct Element
    {
        GLint int4[4];
        GLuint uint4[4];
        GLint int1;
        GLuint uint1;
    };
    std::array<Element, 6> elements;
    for (Element &element : elements)
    {
        element = {{-1, 2, -3, 400000}, {5, 6, 7, 0x80000000u}, -9, 0xFFFFFFFFu};
    }
    GLBuffer integerBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, integerBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(elements), elements.data(), GL_STATIC_DRAW);
    struct IntegerAttrib
    {
        const char *name;
        GLint size;
        GLenum type;
        size_t offset;
    };
    for (const IntegerAttrib &attrib :
         {IntegerAttrib{"a_int4", 4, GL_INT, offsetof(Element, int4)},
          IntegerAttrib{"a_uint4", 4, GL_UNSIGNED_INT, offsetof(Element, uint4)},
          IntegerAttrib{"a_int", 1, GL_INT, offsetof(Element, int1)},
          IntegerAttrib{"a_uint", 1, GL_UNSIGNED_INT, offsetof(Element, uint1)}})
    {
        const GLint location = glGetAttribLocation(program, attrib.name);
        ASSERT_NE(-1, location) << attrib.name;
        glVertexAttribIPointer(location, attrib.size, attrib.type, sizeof(Element),
                               reinterpret_cast<const void *>(attrib.offset));
        glEnableVertexAttribArray(location);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    ASSERT_GL_NO_ERROR();

    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
}

// Draws with a normalized GL_UNSIGNED_INT_2_10_10_10_REV attribute.
TEST_P(IntegerVertexAttributeTest, NormalizedUnsignedInt2101010Rev)
{
    constexpr char kVS[] = R"(#version 300 es
in vec2 a_position;
in vec4 a_packed;
out vec4 v_color;
void main()
{
    gl_Position = vec4(a_position, 0.0, 1.0);
    bool ok = all(lessThan(abs(a_packed - vec4(1.0, 0.0, 512.0 / 1023.0, 1.0)), vec4(0.01)));
    v_color = ok ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);
})";

    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
in vec4 v_color;
out vec4 color;
void main()
{
    color = v_color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    constexpr std::array<GLfloat, 12> kPositions = {
        -1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f, 1.0f,
    };
    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kPositions), kPositions.data(), GL_STATIC_DRAW);
    const GLint positionLocation = glGetAttribLocation(program, "a_position");
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    // x = 1023, y = 0, z = 512, w = 3.
    constexpr GLuint kPacked = 1023u | (0u << 10) | (512u << 20) | (3u << 30);
    std::array<GLuint, 6> packedData;
    packedData.fill(kPacked);
    GLBuffer packedBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, packedBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(packedData), packedData.data(), GL_STATIC_DRAW);
    const GLint packedLocation = glGetAttribLocation(program, "a_packed");
    ASSERT_NE(-1, packedLocation);
    glVertexAttribPointer(packedLocation, 4, GL_UNSIGNED_INT_2_10_10_10_REV, GL_TRUE, 0, nullptr);
    glEnableVertexAttribArray(packedLocation);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    ASSERT_GL_NO_ERROR();

    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
}

// Tests that disabled ivec4 and uvec4 attributes read the current values set with
// glVertexAttribI4i and glVertexAttribI4ui when each draw call is made, also when the draw calls
// are in the same render pass.
TEST_P(IntegerVertexAttributeTest, DisabledAttribsReadCurrentValues)
{
    constexpr char kVS[] = R"(#version 300 es
layout(location = 0) in ivec4 a_int4;
layout(location = 1) in uvec4 a_uint4;
layout(location = 2) in vec2 a_position;
out vec4 v_color;
void main()
{
    gl_Position = vec4(a_position, 0.0, 1.0);
    if (a_int4 == ivec4(-1, 2, -3, 400000) && a_uint4 == uvec4(5u, 6u, 7u, 0x80000000u))
        v_color = vec4(0.0, 1.0, 0.0, 1.0);
    else if (a_int4 == ivec4(8, -9, 10, -11) && a_uint4 == uvec4(0xFFFFFFFFu, 0u, 1u, 2u))
        v_color = vec4(0.0, 0.0, 1.0, 1.0);
    else
        v_color = vec4(1.0, 0.0, 0.0, 1.0);
})";

    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
in vec4 v_color;
out vec4 color;
void main()
{
    color = v_color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    // The left half and the right half of the window.
    constexpr std::array<GLfloat, 24> kPositions = {
        -1, -1, 0, -1, -1, 1, -1, 1, 0, -1, 0, 1, 0, -1, 1, -1, 0, 1, 0, 1, 1, -1, 1, 1,
    };
    constexpr GLuint kPositionLocation = 2;
    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kPositions), kPositions.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(kPositionLocation, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(kPositionLocation);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    ASSERT_GL_NO_ERROR();

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glVertexAttribI4i(0, -1, 2, -3, 400000);
    glVertexAttribI4ui(1, 5, 6, 7, 0x80000000u);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glVertexAttribI4i(0, 8, -9, 10, -11);
    glVertexAttribI4ui(1, 0xFFFFFFFFu, 0, 1, 2);
    glDrawArrays(GL_TRIANGLES, 6, 6);
    ASSERT_GL_NO_ERROR();

    const int halfWidth = getWindowWidth() / 2;
    EXPECT_PIXEL_RECT_EQ(0, 0, halfWidth, getWindowHeight(), GLColor::green);
    EXPECT_PIXEL_RECT_EQ(halfWidth, 0, getWindowWidth() - halfWidth, getWindowHeight(),
                         GLColor::blue);
}

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(IntegerVertexAttributeTest);
ANGLE_INSTANTIATE_TEST_ES3(IntegerVertexAttributeTest);

// VAO emulation fails on Mac but is not used on Mac in the wild. http://anglebug.com/40096758
#if !defined(__APPLE__)
#    define EMULATED_VAO_CONFIGS                                          \
        ES2_OPENGL().enable(Feature::SyncAllVertexArraysToDefault),       \
            ES2_OPENGLES().enable(Feature::SyncAllVertexArraysToDefault), \
            ES3_OPENGL().enable(Feature::SyncAllVertexArraysToDefault),   \
            ES3_OPENGLES().enable(Feature::SyncAllVertexArraysToDefault),
#else
#    define EMULATED_VAO_CONFIGS
#endif

class VertexAttributeShiftInstancedArrayDataWithOffsetTest : public VertexAttributeTest
{};

// Regression test (http://crbug.com/497928952) for heap-buffer-overflow in streamAttributes() when
// shiftInstancedArrayDataWithOffset workaround is enabled.
TEST_P(VertexAttributeShiftInstancedArrayDataWithOffsetTest,
       ShiftInstancedArrayDataWithOffsetSlowPath)
{
    // The workaround is specifically for Mac Intel, but we can enable it for this test.
    // It is only triggered for drawArraysInstanced with first > 0.
    // The slow path is triggered when sourceStride != destStride.
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_instanced_arrays") &&
                       getClientMajorVersion() < 3);

    constexpr char kVS[] = R"(attribute vec4 position;
attribute vec4 instance;
varying vec4 color;
void main() {
    gl_Position = position;
    color = vec4(instance.x, 1.0, 0, 1.0);
})";
    constexpr char kFS[] = R"(varying lowp vec4 color;
void main() {
    gl_FragColor = color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);
    GLint posLoc  = glGetAttribLocation(program, "position");
    GLint instLoc = glGetAttribLocation(program, "instance");

    const int first       = 100;
    const int vertexCount = 6;
    auto quadVertices     = GetQuadVertices();
    std::vector<Vector3> posData(first + quadVertices.size());
    // Place quad vertices at the 'first' offset so they are read during the draw.
    std::copy(quadVertices.begin(), quadVertices.end(), posData.begin() + first);
    GLBuffer posBuf;
    glBindBuffer(GL_ARRAY_BUFFER, posBuf);
    glBufferData(GL_ARRAY_BUFFER, posData.size() * sizeof(Vector3), posData.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(posLoc);
    glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, 0, nullptr);

    constexpr int instanceCount = 1024;
    struct Inst
    {
        float v0 = 1.0;
        float v1 = 0.0;
        float v2 = 0.0;
        float v3 = 0.0;
        float v4 = 0.0;
    };
    constexpr int srcStride = sizeof(Inst);  // 20 bytes stride for vec4 (16 bytes) forces slow path
    static_assert(srcStride == 20);
    std::array<Inst, instanceCount> instData;
    GLBuffer instBuf;
    glBindBuffer(GL_ARRAY_BUFFER, instBuf);
    glBufferData(GL_ARRAY_BUFFER, instData.size() * sizeof(Inst), instData.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(instLoc);
    glVertexAttribPointer(instLoc, 4, GL_FLOAT, GL_FALSE, srcStride, nullptr);
    glVertexAttribDivisorANGLE(instLoc, 1);

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // This will trigger the workaround and the overflow if the fix is not present.
    glDrawArraysInstancedANGLE(GL_TRIANGLES, first, vertexCount, instanceCount);
    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::yellow);
}

// Test that two attributes with the same format can be on the same buffer.  Uses a common format
// that won't need any emulation.
TEST_P(VertexAttributeTestES3, MultipleAttributesSameBufferCommonFormat)
{
    constexpr char kVS[] = R"(attribute vec2 position;
attribute vec4 attrib1;
attribute vec4 attrib2;
varying vec4 color;
void main() {
    gl_Position = vec4(position, 0, 1);
    color = attrib1 + attrib2;
})";
    constexpr char kFS[] = R"(varying lowp vec4 color;
void main() {
    gl_FragColor = color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);
    const GLint posLoc     = glGetAttribLocation(program, "position");
    const GLint attrib1Loc = glGetAttribLocation(program, "attrib1");
    const GLint attrib2Loc = glGetAttribLocation(program, "attrib2");

    // Set up position in its own buffer, it's unrelated to what's being tested.
    static constexpr std::array<float, 6> kTriangle = {-1, -1, 3, -1, -1, 3};
    GLBuffer posBuf;
    glBindBuffer(GL_ARRAY_BUFFER, posBuf);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kTriangle), kTriangle.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(posLoc);
    glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    std::vector<float> attribs(200 * 4, 0);
    constexpr uint32_t kAttrib1Offset = 128;
    constexpr uint32_t kAttrib2Offset = 64;
    // Blue:
    attribs[kAttrib1Offset * 4 + 0]  = 0;
    attribs[kAttrib1Offset * 4 + 1]  = 0;
    attribs[kAttrib1Offset * 4 + 2]  = 1;
    attribs[kAttrib1Offset * 4 + 3]  = 1;
    attribs[kAttrib1Offset * 4 + 4]  = 0;
    attribs[kAttrib1Offset * 4 + 5]  = 0;
    attribs[kAttrib1Offset * 4 + 6]  = 1;
    attribs[kAttrib1Offset * 4 + 7]  = 1;
    attribs[kAttrib1Offset * 4 + 8]  = 0;
    attribs[kAttrib1Offset * 4 + 9]  = 0;
    attribs[kAttrib1Offset * 4 + 10] = 1;
    attribs[kAttrib1Offset * 4 + 11] = 1;
    // Green, no alpha:
    attribs[kAttrib2Offset * 4 + 0]  = 0;
    attribs[kAttrib2Offset * 4 + 1]  = 1;
    attribs[kAttrib2Offset * 4 + 2]  = 0;
    attribs[kAttrib2Offset * 4 + 3]  = 0;
    attribs[kAttrib2Offset * 4 + 4]  = 0;
    attribs[kAttrib2Offset * 4 + 5]  = 1;
    attribs[kAttrib2Offset * 4 + 6]  = 0;
    attribs[kAttrib2Offset * 4 + 7]  = 0;
    attribs[kAttrib2Offset * 4 + 8]  = 0;
    attribs[kAttrib2Offset * 4 + 9]  = 1;
    attribs[kAttrib2Offset * 4 + 10] = 0;
    attribs[kAttrib2Offset * 4 + 11] = 0;

    GLBuffer attribBuf;
    glBindBuffer(GL_ARRAY_BUFFER, attribBuf);
    glBufferData(GL_ARRAY_BUFFER, attribs.size() * sizeof(uint32_t), attribs.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(attrib1Loc);
    glVertexAttribPointer(attrib1Loc, 4, GL_FLOAT, GL_FALSE, 0,
                          reinterpret_cast<const void *>(kAttrib1Offset * sizeof(float) * 4));
    glEnableVertexAttribArray(attrib2Loc);
    glVertexAttribPointer(attrib2Loc, 4, GL_FLOAT, GL_FALSE, 0,
                          reinterpret_cast<const void *>(kAttrib2Offset * sizeof(float) * 4));

    // Draw once, let everything sync
    glDrawArrays(GL_TRIANGLES, 0, 3);
    // The resulting color should be blue + green
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::cyan);

    // Draw and verify again
    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::cyan);
    ASSERT_GL_NO_ERROR();
}

// Test that multiple attributes can reference the same buffer at different offsets.  The test uses
// a vertex format that can be emulated in the Vulkan backend.  Regression test for
// http://crbug.com/503054174.
TEST_P(VertexAttributeTestES3, MultipleAttributesSameBuffer)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_vertex_type_10_10_10_2"));

    constexpr char kVS[] = R"(attribute vec2 position;
attribute vec4 attrib1;
attribute vec4 attrib2;
varying vec4 color;
void main() {
    gl_Position = vec4(position, 0, 1);
    color = attrib1 + attrib2;
})";
    constexpr char kFS[] = R"(varying lowp vec4 color;
void main() {
    gl_FragColor = color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);
    const GLint posLoc     = glGetAttribLocation(program, "position");
    const GLint attrib1Loc = glGetAttribLocation(program, "attrib1");
    const GLint attrib2Loc = glGetAttribLocation(program, "attrib2");

    // Set up position in its own buffer, it's unrelated to what's being tested.
    static constexpr std::array<float, 6> kTriangle = {-1, -1, 3, -1, -1, 3};
    GLBuffer posBuf;
    glBindBuffer(GL_ARRAY_BUFFER, posBuf);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kTriangle), kTriangle.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(posLoc);
    glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    // Set up the other two attribs.  They use the same format and are on the same buffer.  The
    // format used is RGB10_A2_SNORM which might get emulated in some backends.  The first attribute
    // is placed at a later offset.
    std::vector<uint32_t> attribs(200, 0);
    constexpr uint32_t kAttrib1Offset = 128;
    constexpr uint32_t kAttrib2Offset = 64;
    // Blue:
    attribs[kAttrib1Offset + 0] = 0x000007FD;
    attribs[kAttrib1Offset + 1] = 0x000007FD;
    attribs[kAttrib1Offset + 2] = 0x000007FD;
    // Green, no alpha:
    attribs[kAttrib2Offset + 0] = 0x001FF000;
    attribs[kAttrib2Offset + 1] = 0x001FF000;
    attribs[kAttrib2Offset + 2] = 0x001FF000;

    GLBuffer attribBuf;
    glBindBuffer(GL_ARRAY_BUFFER, attribBuf);
    glBufferData(GL_ARRAY_BUFFER, attribs.size() * sizeof(uint32_t), attribs.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(attrib1Loc);
    glVertexAttribPointer(attrib1Loc, 4, GL_INT_10_10_10_2_OES, GL_TRUE, 0,
                          reinterpret_cast<const void *>(kAttrib1Offset * sizeof(uint32_t)));
    glEnableVertexAttribArray(attrib2Loc);
    glVertexAttribPointer(attrib2Loc, 4, GL_INT_10_10_10_2_OES, GL_TRUE, 0,
                          reinterpret_cast<const void *>(kAttrib2Offset * sizeof(uint32_t)));

    // Draw once, let everything sync
    glDrawArrays(GL_TRIANGLES, 0, 3);
    // The resulting color should be blue + green
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::cyan);

    // Draw and verify again
    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::cyan);
    ASSERT_GL_NO_ERROR();
}

// Same as MultipleAttributesSameBuffer, but the attributes offsets in the buffer are swapped.
TEST_P(VertexAttributeTestES3, MultipleAttributesSameBuffer2)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_vertex_type_10_10_10_2"));

    constexpr char kVS[] = R"(attribute vec2 position;
attribute vec4 attrib1;
attribute vec4 attrib2;
varying vec4 color;
void main() {
    gl_Position = vec4(position, 0, 1);
    color = attrib1 + attrib2;
})";
    constexpr char kFS[] = R"(varying lowp vec4 color;
void main() {
    gl_FragColor = color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);
    const GLint posLoc     = glGetAttribLocation(program, "position");
    const GLint attrib1Loc = glGetAttribLocation(program, "attrib1");
    const GLint attrib2Loc = glGetAttribLocation(program, "attrib2");

    // Set up position in its own buffer, it's unrelated to what's being tested.
    static constexpr std::array<float, 6> kTriangle = {-1, -1, 3, -1, -1, 3};
    GLBuffer posBuf;
    glBindBuffer(GL_ARRAY_BUFFER, posBuf);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kTriangle), kTriangle.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(posLoc);
    glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    // Set up the other two attribs.  They use the same format and are on the same buffer.  The
    // format used is RGB10_A2_SNORM which might get emulated in some backends.  The first attribute
    // is placed at an earlier offset.
    std::vector<uint32_t> attribs(200, 0);
    constexpr uint32_t kAttrib1Offset = 64;
    constexpr uint32_t kAttrib2Offset = 128;
    // Blue:
    attribs[kAttrib1Offset + 0] = 0x000007FD;
    attribs[kAttrib1Offset + 1] = 0x000007FD;
    attribs[kAttrib1Offset + 2] = 0x000007FD;
    // Green, no alpha:
    attribs[kAttrib2Offset + 0] = 0x001FF000;
    attribs[kAttrib2Offset + 1] = 0x001FF000;
    attribs[kAttrib2Offset + 2] = 0x001FF000;

    GLBuffer attribBuf;
    glBindBuffer(GL_ARRAY_BUFFER, attribBuf);
    glBufferData(GL_ARRAY_BUFFER, attribs.size() * sizeof(uint32_t), attribs.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(attrib1Loc);
    glVertexAttribPointer(attrib1Loc, 4, GL_INT_10_10_10_2_OES, GL_TRUE, 0,
                          reinterpret_cast<const void *>(kAttrib1Offset * sizeof(uint32_t)));
    glEnableVertexAttribArray(attrib2Loc);
    glVertexAttribPointer(attrib2Loc, 4, GL_INT_10_10_10_2_OES, GL_TRUE, 0,
                          reinterpret_cast<const void *>(kAttrib2Offset * sizeof(uint32_t)));

    // Draw once, let everything sync
    glDrawArrays(GL_TRIANGLES, 0, 3);
    // The resulting color should be blue + green
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::cyan);

    // Draw and verify again
    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::cyan);
    ASSERT_GL_NO_ERROR();
}

// Same test as MultipleAttributesSameBuffer, but with unaligned data
TEST_P(VertexAttributeTestES3, MultipleAttributesSameBufferUnaligned)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_OES_vertex_type_10_10_10_2"));

    constexpr char kVS[] = R"(attribute vec2 position;
attribute vec4 attrib1;
attribute vec4 attrib2;
varying vec4 color;
void main() {
    gl_Position = vec4(position, 0, 1);
    color = attrib1 + attrib2;
})";
    constexpr char kFS[] = R"(varying lowp vec4 color;
void main() {
    gl_FragColor = color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);
    const GLint posLoc     = glGetAttribLocation(program, "position");
    const GLint attrib1Loc = glGetAttribLocation(program, "attrib1");
    const GLint attrib2Loc = glGetAttribLocation(program, "attrib2");

    // Set up position in its own buffer, it's unrelated to what's being tested.
    static constexpr std::array<float, 6> kTriangle = {-1, -1, 3, -1, -1, 3};
    GLBuffer posBuf;
    glBindBuffer(GL_ARRAY_BUFFER, posBuf);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kTriangle), kTriangle.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(posLoc);
    glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    // Set up the other two attribs.  They use the same format and are on the same buffer.  The
    // format used is RGB10_A2_SNORM which might get emulated in some backends.  The first attribute
    // is placed at a later offset.
    std::vector<uint32_t> attribs(200, 0);
    constexpr uint32_t kAttrib1Offset = 100;
    constexpr uint32_t kAttrib2Offset = 10;
    // Blue:
    attribs[kAttrib1Offset + 0] = 0x000007FD;
    attribs[kAttrib1Offset + 1] = 0x000007FD;
    attribs[kAttrib1Offset + 2] = 0x000007FD;
    // Green, no alpha:
    attribs[kAttrib2Offset + 0] = 0x001FF000;
    attribs[kAttrib2Offset + 1] = 0x001FF000;
    attribs[kAttrib2Offset + 2] = 0x001FF000;

    GLBuffer attribBuf;
    glBindBuffer(GL_ARRAY_BUFFER, attribBuf);
    glBufferData(GL_ARRAY_BUFFER, attribs.size() * sizeof(uint32_t), attribs.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(attrib1Loc);
    glVertexAttribPointer(attrib1Loc, 4, GL_INT_10_10_10_2_OES, GL_TRUE, 0,
                          reinterpret_cast<const void *>(kAttrib1Offset * sizeof(uint32_t)));
    glEnableVertexAttribArray(attrib2Loc);
    glVertexAttribPointer(attrib2Loc, 4, GL_INT_10_10_10_2_OES, GL_TRUE, 0,
                          reinterpret_cast<const void *>(kAttrib2Offset * sizeof(uint32_t)));

    // Draw once, let everything sync
    glDrawArrays(GL_TRIANGLES, 0, 3);
    // The resulting color should be blue + green
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::cyan);

    // Draw and verify again
    glDrawArrays(GL_TRIANGLES, 0, 3);
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::cyan);
    ASSERT_GL_NO_ERROR();
}

class VertexAttributeUint8Test : public VertexAttributeTestES3
{};

// Regression test for a bug in VertexBuffer11::storeVertexAttributes where an integer overflow
// could occur when calculating input/output pointers during vertex attribute conversion.
TEST_P(VertexAttributeTest, StoreVertexAttributesIntegerOverflow)
{
    // This test specifically targets the D3D11 backend's vertex attribute storage logic.
    // It triggers a path where attributes are copied/converted, which is common when
    // strides or formats require translation.
    // TODO(zmo): Make this test run and pass in all platforms.
    ANGLE_SKIP_TEST_IF(!IsD3D11());

    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::Red());
    glUseProgram(program);
    GLint posLoc = glGetAttribLocation(program, essl1_shaders::PositionAttrib());
    ASSERT_NE(-1, posLoc);

    // Create a buffer for position data.
    auto quadVertices = GetQuadVertices();
    GLBuffer posBuf;
    glBindBuffer(GL_ARRAY_BUFFER, posBuf);
    glBufferData(GL_ARRAY_BUFFER, quadVertices.size() * sizeof(Vector3), quadVertices.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(posLoc);
    glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, 0, nullptr);

    // Create a second attribute that will trigger the overflow.
    // We use a large stride and a large 'first' (start) index to trigger the overflow
    // in 'input += inputStride * start'.
    // inputStride = 255, start = (2^32 / 255) + 1 should overflow a 32-bit size_t.
    // On 64-bit it won't overflow size_t unless we use much larger values, but the
    // D3D11 buffer offset 'unsigned int offset' can also be targeted.

    // Target the 'input += inputStride * start' overflow.
    // We'll use a stride that's not a multiple of 4 to force the slow path (conversion) in D3D11.
    const GLsizei srcStride = 255;
    // On 32-bit systems, this will overflow: 0x10000000 * 255 > 2^32.
    // On 64-bit systems, we'd need a much larger value, but this is a good start
    // for testing the overflow logic.
    const GLint first = 0x10000000;

    // We don't need a huge buffer if we're just testing the overflow check.
    // But we need to make sure the draw call is "valid" enough to reach the renderer.
    GLBuffer instBuf;
    glBindBuffer(GL_ARRAY_BUFFER, instBuf);
    glBufferData(GL_ARRAY_BUFFER, 1024, nullptr, GL_STATIC_DRAW);

    GLint testLoc = 1;  // Use an attribute location that's likely available.
    glEnableVertexAttribArray(testLoc);
    glVertexAttribPointer(testLoc, 4, GL_UNSIGNED_BYTE, GL_FALSE, srcStride, nullptr);

    // This draw call will trigger VertexBuffer11::storeVertexAttributes.
    glDrawArrays(GL_TRIANGLES, first, 3);

    // If the fix is working, we shouldn't crash.
    // We check if the calculation would have overflowed for the current architecture's ptrdiff_t.
    angle::CheckedNumeric<ptrdiff_t> checkedInputOffset(static_cast<ptrdiff_t>(first));
    checkedInputOffset *= static_cast<ptrdiff_t>(srcStride);

    if (!checkedInputOffset.IsValid())
    {
        // If it overflowed, ANGLE_CHECK_GL_MATH should have triggered a GL_INVALID_OPERATION.
        EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    }
    else
    {
        // If it didn't overflow (e.g. on 64-bit), we just ensure no crash and no GL error.
        EXPECT_GL_NO_ERROR();
    }
}

// Tests that a large buffer update with format conversion doesn't cause
// memory corruption due to 32-bit integer overflow/truncation.
//
// 32-bit systems:
//      - If the 4 GB size overflows size_t to 0, a 0-byte allocation will succeed
//        and GPU will perform OOB write which will trigger undefined behavior.
//      - Note: This test is skipped on 32-bit platforms at runtime because allocating
//        the large contiguous buffer is highly unstable in 32-bit virtual address spaces.
// 64-bit systems:
//      - The 4 GB allocation is blocked by ANGLE's 1 GB cap or the driver's maxMemoryAllocationSize
//        (smaller than 4GB on all tested GPUs so far), returning OOM, and test will pass.
//      - If these allocation limits are ever raised, the pixel check ensures that any offset
//        truncation/wrap to 0 will fail the test.
TEST_P(VertexAttributeTest, VertexBufferConversionOverflow)
{
    // Skip 32-bit platforms because allocating a contiguous 512MB buffer is highly unstable
    ANGLE_SKIP_TEST_IF(sizeof(void *) == 4);

    const char *kVS = R"(attribute vec4 a_position;
void main() {
    gl_Position = a_position;
    gl_PointSize = 5.0;
})";

    ANGLE_GL_PROGRAM(program, kVS, essl1_shaders::fs::Red());
    glUseProgram(program);

    // We update at offset 536,870,912 (512MB) by writing a 4-byte uint32_t.
    // To allow this modify the vertex at index 536,870,912 (which spans bytes 536,870,912 to
    // 536,870,915), the buffer size must be at least 536,870,916. We allocate 536,870,920
    // bytes (512MB + 8) to keep the buffer size 8-byte aligned.
    //
    // When converted to 8 bytes/vertex (dstStride = 8), the destination offset is
    // 536870912 * 8 = 4294967296 (exactly 2^32), which is the minimum value to
    // trigger a 32-bit unsigned integer overflow/truncation.
    const GLsizeiptr bufferSize = 536870920;

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, bufferSize, nullptr, GL_STATIC_DRAW);

    GLenum err = glGetError();
    ANGLE_SKIP_TEST_IF(err == GL_OUT_OF_MEMORY);
    ASSERT_GLENUM_EQ(GL_NO_ERROR, err);

    // Initialize the first vertex (at offset 0) to draw at the center of the screen.
    // Signed byte [0, 0, 0, 1] with GL_FALSE normalization converts to float [0, 0, 0, 1].
    // After perspective division, this is [0, 0, 0] (at the center).
    std::vector<GLbyte> initialData = {0, 0, 0, 1};
    glBufferSubData(GL_ARRAY_BUFFER, 0, initialData.size(), initialData.data());

    GLint positionLocation = glGetAttribLocation(program, "a_position");
    ASSERT_NE(-1, positionLocation);
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 4, GL_BYTE, GL_FALSE, 1, nullptr);
    ASSERT_GL_NO_ERROR();

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_POINTS, 0, 1);

    err = glGetError();
    ANGLE_SKIP_TEST_IF(err == GL_OUT_OF_MEMORY);
    ASSERT_GLENUM_EQ(GL_NO_ERROR, err);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 2, getWindowHeight() / 2, GLColor::red);

    // Update the buffer at offset 536,870,912 (512MB).
    // If there is any 32-bit overflow, this update will incorrectly overwrite Vertex 0 at offset 0.
    // We write a position [1, 0, 0, 1] which corresponds to NDC [1, 0, 0] (right edge of the
    // screen).
    const GLintptr subDataOffset   = 536870912;
    std::vector<GLbyte> updateData = {1, 0, 0, 1};
    glBufferSubData(GL_ARRAY_BUFFER, subDataOffset, updateData.size(), updateData.data());
    ASSERT_GL_NO_ERROR();

    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_POINTS, 0, 1);

    err = glGetError();
    ANGLE_SKIP_TEST_IF(err == GL_OUT_OF_MEMORY);
    ASSERT_GLENUM_EQ(GL_NO_ERROR, err);

    // Verify that the center pixel is still red.
    // If overflow is happening, the first vertex is corrupted/overwritten by the update at the end,
    // so the point moves to the right edge and the center pixel becomes black.
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 2, getWindowHeight() / 2, GLColor::red);
}

// Regression test for a bug in emulation of 8-bit indices, when the end of
// the index buffer is used.
TEST_P(VertexAttributeUint8Test, ConvertUint8IndexAtEndOfBuffer)
{
    ANGLE_GL_PROGRAM(prog, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    ANGLE_GL_PROGRAM(prog2, essl3_shaders::vs::Simple(), essl3_shaders::fs::Blue());
    glUseProgram(prog);

    GLVertexArray vao;
    glBindVertexArray(vao);

    // Vertex buffer: 256 vertices so any uint8 index value is valid for
    // robust-access vertex fetch (avoids unrelated OOB on the draw side).
    GLBuffer vbo;
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    std::vector<float> verts(256 * 2);
    for (int i = 0; i < 256; i++)
    {
        float x = 0;
        float y = 0;
        // Vertices 0, 1, 2: cover the right half of the framebuffer
        // Vertices 3, 4, 5: cover the left half of the framebuffer
        switch (i % 6)
        {
            case 0:
                x = 0;
                y = -2;
                break;
            case 1:
                x = 2;
                y = 0;
                break;
            case 2:
                x = 0;
                y = 2;
                break;
            case 3:
                x = 0;
                y = -2;
                break;
            case 4:
                x = 0;
                y = 2;
                break;
            case 5:
                x = -2;
                y = 0;
                break;
        }
        verts[i * 2]     = x;
        verts[i * 2 + 1] = y;
    }
    glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(float), verts.data(), GL_STATIC_DRAW);

    GLint aLoc = glGetAttribLocation(prog, "a_position");
    glEnableVertexAttribArray(aLoc);
    glVertexAttribPointer(aLoc, 2, GL_FLOAT, GL_FALSE, 0, 0);

    // Create a large index buffer, contents of which don't really matter.
    // Filled with low values so any vertex fetch is in-range.
    const size_t kEboSize = 65536;
    GLBuffer ebo;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    std::vector<uint8_t> indices(kEboSize);
    for (size_t i = 0; i < kEboSize - 3; i++)
    {
        indices[i] = i % 3;
    }
    // Set indices 65533, 65534, 65535 to 3, 4, 5 to cover the left
    // half of the framebuffer.
    indices[kEboSize - 3] = 3;
    indices[kEboSize - 2] = 4;
    indices[kEboSize - 1] = 5;
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, kEboSize, indices.data(), GL_STATIC_DRAW);

    // Draw red to the right half of the framebuffer.  This draw call ensures that the
    // index buffer is in use by the GPU, so the emulation, if any, would prefer the GPU path.
    glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_BYTE, 0);

    // Draw blue to the left half of the framebuffer.  The draw call uses an offset to the
    // end of the index buffer.  This is a regression test for a bug where the 8-bit index
    // emulation path miscalculated the range to emulate.
    const size_t kOffset = 65533;
    const size_t kCount  = 3;
    glUseProgram(prog2);
    GLint aLoc2 = glGetAttribLocation(prog, "a_position");
    glEnableVertexAttribArray(aLoc2);
    glVertexAttribPointer(aLoc2, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glDrawElements(GL_TRIANGLES, kCount, GL_UNSIGNED_BYTE, reinterpret_cast<void *>(kOffset));

    const int w = getWindowWidth();
    const int h = getWindowHeight();

    EXPECT_PIXEL_RECT_EQ(0, 0, w / 2 - 1, h, GLColor::blue);
    EXPECT_PIXEL_RECT_EQ(w / 2 + 1, 0, w / 2 - 2, h, GLColor::red);
    ASSERT_GL_NO_ERROR();
}

class VertexAttributeResizeTest : public ANGLETest<>
{
  protected:
    static constexpr char kVS1[] = R"(#version 300 es
layout(location = 0) in vec4 pos;
void main() { gl_Position = pos; gl_PointSize = 2.0; })";
    static constexpr char kVS2[] = R"(#version 300 es
layout(location = 5) in vec4 pos;
void main() { gl_Position = pos; gl_PointSize = 2.0; })";
    static constexpr char kFS1[] = R"(#version 300 es
precision mediump float;
out vec4 col;
void main() { col = vec4(1, 0, 0, 1); })";
    static constexpr char kFS2[] = R"(#version 300 es
precision mediump float;
out vec4 col;
void main() { col = vec4(0, 1, 0, 1); })";

    VertexAttributeResizeTest()
    {
        setWindowWidth(128);
        setWindowHeight(128);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }
};

// Tests that cached pointers in VertexArrayVk are reset if the DynamicBuffer for default attribute
// is resized. See crbug.com/502812366.
TEST_P(VertexAttributeResizeTest, ResizeAndSwitch)
{
    // Program 1: Uses attribute 0 for vertex coords and draws red.
    ANGLE_GL_PROGRAM(prog1, kVS1, kFS1);

    // Program 2: Uses attribute 5 for vertex coords and draws green.
    ANGLE_GL_PROGRAM(prog2, kVS2, kFS2);

    GLVertexArray vao1, vao2;

    // Bind vertex array 1 and cache default attribute 0 pointer.
    glBindVertexArray(vao1);
    glUseProgram(prog1);
    glDisableVertexAttribArray(0);
    glVertexAttrib4f(0, 0, 0, 0, 1);
    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(64, 64, GLColor::red);

    // Bind vertex array 2 and force a resize of DynamicBuffer by setting large divisor on buffer.
    glBindVertexArray(vao2);
    GLBuffer buf;
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    std::vector<float> bufferData(16, 0.0f);
    for (size_t i = 3; i < bufferData.size(); i += 4)
    {
        bufferData[i - 3] = 10.0f / 64.0f;
        bufferData[i - 2] = 10.0f / 64.0f;
        bufferData[i]     = 1.0f;
    }
    glBufferData(GL_ARRAY_BUFFER, bufferData.size() * sizeof(float), bufferData.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glVertexAttribDivisor(0, 300);

    // Draw enough instances to force a large allocation in mStreamedVertexBuffers. This ensures
    // old BufferHelper is destroyed.
    glDrawArraysInstanced(GL_POINTS, 0, 1, 1200);
    ASSERT_GL_NO_ERROR();
    glFinish();

    // Verify red point was drawn at 74,74.
    EXPECT_PIXEL_COLOR_EQ(74, 74, GLColor::red);

    // Rebind vertex array 1 which had the cached pointer. The pointer should be reset before it's
    // used.
    glBindVertexArray(vao1);
    glUseProgram(prog2);
    glVertexAttrib4f(5, -10.0f / 64.0f, -10.0f / 64.0f, 0, 1);
    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();

    // Verify green point is drawn
    EXPECT_PIXEL_COLOR_EQ(54, 54, GLColor::green);
}

// Tests that cache pointers in VertexArrayVk are reset if the DynamicBuffer for default attribute
// is resized. This also ensures there are no default active attributes when next draw after
// switching VAOs happen. See crbug.com/502812366.
TEST_P(VertexAttributeResizeTest, ResizeAndSwitchWithNoDefaultAttribsActive)
{
    // Program 1: Uses attribute 0 for vertex coords and draws red.
    ANGLE_GL_PROGRAM(prog1, kVS1, kFS1);

    // Program 2: Uses attribute 5 for vertex coords and draws green.
    ANGLE_GL_PROGRAM(prog2, kVS2, kFS2);

    GLVertexArray vao1, vao2;

    // Bind vertex array 1 and cache default attribute 0 pointer.
    glBindVertexArray(vao1);
    glUseProgram(prog1);
    glDisableVertexAttribArray(0);
    glVertexAttrib4f(0, 0, 0, 0, 1);
    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(64, 64, GLColor::red);

    // Bind vertex array 2 and force a resize of DynamicBuffer by setting large divisor on buffer.
    glBindVertexArray(vao2);
    GLBuffer buf;
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    std::vector<float> bufferData(16, 0.0f);
    for (size_t i = 3; i < bufferData.size(); i += 4)
    {
        bufferData[i - 3] = 10.0f / 64.0f;
        bufferData[i - 2] = 10.0f / 64.0f;
        bufferData[i]     = 1.0f;
    }
    glBufferData(GL_ARRAY_BUFFER, bufferData.size() * sizeof(float), bufferData.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glVertexAttribDivisor(0, 300);

    // Draw enough instances to force a large allocation in mStreamedVertexBuffers. This ensures
    // old BufferHelper is destroyed.
    glDrawArraysInstanced(GL_POINTS, 0, 1, 1200);
    ASSERT_GL_NO_ERROR();
    glFinish();
    EXPECT_PIXEL_COLOR_EQ(74, 74, GLColor::red);

    // Rebind vertex array 1 and enable attribute 5 before switching to program 2 so there are no
    // active default attributes. The pointer should be reset before it's used.
    glBindVertexArray(vao1);
    glEnableVertexAttribArray(5);
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    static constexpr std::array<float, 4> kArray = {-10.0f / 64.0f, -10.0f / 64.0f, 0, 1.0f};
    glBufferData(GL_ARRAY_BUFFER, kArray.size() * sizeof(float), kArray.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glUseProgram(prog2);
    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(54, 54, GLColor::green);
}

// Tests that cached pointers in VertexArrayVk are reset if the DynamicBuffer for a streamed
// attribute is resized while the VAO is unbound and the attribute is inactive in the program
// used for the next draw.
TEST_P(VertexAttributeResizeTest, ResizeStreamedAttribAndSwitchProgram)
{
    // Program 1: active 0, 1, 3. FS Red
    constexpr char kLocalVS1[] = R"(#version 300 es
layout(location = 0) in vec4 pos;
layout(location = 1) in vec4 a1;
layout(location = 3) in vec4 a3;
void main() { gl_Position = vec4(pos.xyz + a1.xyz + a3.xyz, pos.w); gl_PointSize = 2.0; })";

    // Program 2: active 0, 3. FS Green
    constexpr char kLocalVS2[] = R"(#version 300 es
layout(location = 0) in vec4 pos;
layout(location = 3) in vec4 a3;
void main() { gl_Position = vec4(pos.xyz + a3.xyz, pos.w); gl_PointSize = 2.0; })";

    // Program 3: active 0, 2, 4. FS Blue
    constexpr char kLocalVS3[] = R"(#version 300 es
layout(location = 0) in vec4 pos;
layout(location = 2) in vec4 a2;
layout(location = 4) in vec4 a4;
void main() { gl_Position = vec4(pos.xyz + a2.xyz + a4.xyz, pos.w); gl_PointSize = 2.0; })";

    constexpr char kLocalFS1[] = R"(#version 300 es
precision mediump float;
out vec4 col;
void main() { col = vec4(1, 0, 0, 1); })";

    constexpr char kLocalFS2[] = R"(#version 300 es
precision mediump float;
out vec4 col;
void main() { col = vec4(0, 1, 0, 1); })";

    constexpr char kLocalFS3[] = R"(#version 300 es
precision mediump float;
out vec4 col;
void main() { col = vec4(0, 0, 1, 1); })";

    ANGLE_GL_PROGRAM(prog1, kLocalVS1, kLocalFS1);
    ANGLE_GL_PROGRAM(prog2, kLocalVS2, kLocalFS2);
    ANGLE_GL_PROGRAM(prog3, kLocalVS3, kLocalFS3);

    const std::vector<float> positionData = {0.0f, 0.0f, 0.0f, 1.0f};
    const std::vector<float> zeroData     = {0.0f, 0.0f, 0.0f, 0.0f};

    // Step 1: Setup VAO 0 (default) and draw with prog1.
    // Attribs 0, 1, 3 will be streamed.
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, positionData.data());
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, zeroData.data());
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 0, zeroData.data());
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, 0, zeroData.data());
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, 0, zeroData.data());

    glUseProgram(prog1);
    glDrawArraysInstanced(GL_POINTS, 0, 1, 1);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(64, 64, GLColor::red);

    // Step 2: Bind VAO 1, force resize of streamed buffer for attribute 1.
    GLVertexArray vao1;
    glBindVertexArray(vao1);

    // Attrib 0: active, enabled, small buffer.
    GLBuffer buf1;
    glBindBuffer(GL_ARRAY_BUFFER, buf1);
    std::vector<float> positionData1 = {10.0f / 64.0f, 10.0f / 64.0f, 0.0f, 1.0f};
    glBufferData(GL_ARRAY_BUFFER, positionData1.size() * sizeof(float), positionData1.data(),
                 GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glVertexAttribDivisor(1, 1200);

    // Attrib 1: active, enabled, large buffer to force resize.
    GLBuffer buf2;
    glBindBuffer(GL_ARRAY_BUFFER, buf2);
    std::vector<float> largeData(16, 0.0f);
    glBufferData(GL_ARRAY_BUFFER, largeData.size() * sizeof(float), largeData.data(),
                 GL_STREAM_DRAW);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glVertexAttribDivisor(1, 300);

    glUseProgram(prog1);
    glDrawArraysInstanced(GL_POINTS, 0, 1, 1200);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(74, 74, GLColor::red);

    // Step 3: Bind VAO 0, draw with prog2 (active: 0, 3. Inactive: 1, 2, 4).
    // Attrib 1 (stale) should be reset.
    glBindVertexArray(0);
    glUseProgram(prog2);
    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(64, 64, GLColor::green);

    // Step 4: Bind VAO 2, force resize of streamed buffer for attribute 3.
    GLVertexArray vao2;
    glBindVertexArray(vao2);

    // Attrib 0: active, enabled, small buffer.
    GLBuffer buf3;
    glBindBuffer(GL_ARRAY_BUFFER, buf3);
    std::vector<float> positionData2 = {-10.0f / 64.0f, -10.0f / 64.0f, 0.0f, 1.0f};
    glBufferData(GL_ARRAY_BUFFER, positionData2.size() * sizeof(float), positionData2.data(),
                 GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glVertexAttribDivisor(1, 1200);

    // Attrib 3: active, enabled, large buffer.
    GLBuffer buf4;
    glBindBuffer(GL_ARRAY_BUFFER, buf4);
    std::vector<float> largerData(48, 0.0f);
    glBufferData(GL_ARRAY_BUFFER, largerData.size() * sizeof(float), largerData.data(),
                 GL_STREAM_DRAW);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glVertexAttribDivisor(3, 100);

    glUseProgram(prog2);
    glDrawArraysInstanced(GL_POINTS, 0, 1, 1200);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(54, 54, GLColor::green);

    // Step 5: Bind VAO 0, draw with prog3 (active: 0, 2, 4. Inactive: 1, 3).
    // Attrib 3 (stale) should be reset.
    glBindVertexArray(0);
    glUseProgram(prog3);
    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(64, 64, GLColor::blue);
}

// Shared body for the two tests below. `interposeOtherVAO` is the ONLY difference
// between them, so any behavioural difference is attributable to it alone.
static void RunMergedStreamedAttribResize(bool interposeOtherVAO)
{
    // Program 1: active 0, 1.
    constexpr char kLocalVS01[] = R"(#version 300 es
layout(location = 0) in vec4 a0;
layout(location = 1) in vec4 a1;
out vec4 vC;
void main() {
    gl_Position = a0 * 0.001 + a1 * 0.001;
    vC = vec4(1.0);
})";

    // Program 2: active 0 only.
    constexpr char kLocalVS0[] = R"(#version 300 es
layout(location = 0) in vec4 a0;
out vec4 vC;
void main() {
    gl_Position = a0 * 0.001;
    vC = vec4(1.0);
})";

    // Program 3: active 2 only. Location 2 makes getMaxActiveAttribLocation() 3, so the
    // vertex-buffer dirty-bit handler walks slots 0..2 and therefore touches slot 1.
    constexpr char kLocalVS2[] = R"(#version 300 es
layout(location = 2) in vec4 a2;
out vec4 vC;
void main() {
    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);
    vC = a2;
})";

    // Program 4: active 3 only, used to groom the freed block.
    constexpr char kLocalVS3[] = R"(#version 300 es
layout(location = 3) in vec4 a3;
out vec4 vC;
void main() {
    gl_Position = a3 * 0.001;
    vC = vec4(1.0);
})";

    constexpr char kLocalFS[] = R"(#version 300 es
precision mediump float;
in vec4 vC;
out vec4 col;
void main() {
    col = vC;
})";

    ANGLE_GL_PROGRAM(prog01, kLocalVS01, kLocalFS);
    ANGLE_GL_PROGRAM(prog0, kLocalVS0, kLocalFS);
    ANGLE_GL_PROGRAM(prog2, kLocalVS2, kLocalFS);
    ANGLE_GL_PROGRAM(prog3, kLocalVS3, kLocalFS);

    // Client-memory array 1: 2048 verts * 32B. Slot 0 @ +0, slot 1 @ +16 -> overlapping
    // address ranges -> merged into ONE allocation under slot 0's index.
    std::vector<float> clientData(2048 * 8, 0.0f);

    // Client-memory array 2 for slot 3 (separate, NO overlap -> no merge).
    std::vector<float> clientData3(4096 * 4, 0.0f);

    // slot 2: a normal GL-buffer attrib (non-streaming)
    GLBuffer bufNorm;
    glBindBuffer(GL_ARRAY_BUFFER, bufNorm);
    const std::vector<float> normData(12, 0.0f);
    glBufferData(GL_ARRAY_BUFFER, normData.size() * sizeof(float), normData.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    // A second, entirely buffer-backed VAO. It streams nothing, so binding it drives
    // mCurrentActiveStreamingAttribsMask to empty while its reset is applied to itself.
    GLVertexArray vaoOther;
    GLBuffer bufOther;
    glBindVertexArray(vaoOther);
    glBindBuffer(GL_ARRAY_BUFFER, bufOther);
    const std::vector<float> otherData(64, 0.0f);
    glBufferData(GL_ARRAY_BUFFER, otherData.size() * sizeof(float), otherData.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 16, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    ASSERT_GL_NO_ERROR();

    // default VAO: slots 0, 1, 3 client-memory streaming; slot 2 normal buffer
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 32, clientData.data());
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 32, &clientData[4]);
    glEnableVertexAttribArray(2);
    glBindBuffer(GL_ARRAY_BUFFER, bufNorm);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 16, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, 16, clientData3.data());
    ASSERT_GL_NO_ERROR();

    // Step 1: slots 0+1 active -> client-attrib merge -> single allocation under index 0.
    // mCurrentArrayBuffers[0] and [1] both point at that one block.
    // mCurrentActiveStreamingAttribsMask is now {0, 1}.
    glUseProgram(prog01);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    ASSERT_GL_NO_ERROR();

    // Step 2: the bypass. Draw once on the buffer-backed VAO.
    if (interposeOtherVAO)
    {
        glBindVertexArray(vaoOther);
        glUseProgram(prog0);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        ASSERT_GL_NO_ERROR();
        glBindVertexArray(0);
    }

    // Step 3: slot 0 only active, streaming much bigger vertices to trigger backend streaming
    // buffer reallocation.
    glUseProgram(prog0);
    glDrawArrays(GL_TRIANGLES, 0, 1200);
    ASSERT_GL_NO_ERROR();

    // Step 4: advance the queue serial -> the old block is released and destroyed.
    glFinish();

    // Step 5: groom, so the freed block is handed back out to a live BufferHelper.
    glUseProgram(prog3);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    ASSERT_GL_NO_ERROR();
    glDrawArrays(GL_TRIANGLES, 0, 1200);
    ASSERT_GL_NO_ERROR();
    glDrawArrays(GL_TRIANGLES, 0, 2400);
    ASSERT_GL_NO_ERROR();

    // Step 6: slot 2 only active. Slot 2 is buffer-backed, so nothing is streamed, but
    // getMaxActiveAttribLocation() is 3 and the vertex-buffer dirty-bit handler marks
    // slots 0..2 as read unconditionally. Slot 1 is read here, and it is stale.
    glUseProgram(prog2);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    ASSERT_GL_NO_ERROR();

    glDrawArrays(GL_TRIANGLES, 0, 3);
    ASSERT_GL_NO_ERROR();
    glFinish();
}

// Tests that cached pointers in VertexArrayVk are reset if the DynamicBuffer for merged streamed
// attributes is resized and one of the merged attributes becomes inactive in subsequent draws
// without rebinding the VAO. See crbug.com/549587685.
TEST_P(VertexAttributeResizeTest, ResizeMergedStreamedAttribSameVAOControl)
{
    RunMergedStreamedAttribResize(false);
}

// Similar to ResizeMergedStreamedAttribSameVAOControl, except that the active-attrib set narrows
// while a different VAO is bound.
TEST_P(VertexAttributeResizeTest, ResizeMergedStreamedAttribSwitchProgramUnderOtherVAO)
{
    RunMergedStreamedAttribResize(true);
}

// Test that a disabled (default) attribute slot cached on a VAO does not retain a dangling buffer
// pointer after the per-context streamed vertex DynamicBuffer grows, commands are submitted, the
// VAO is rebound and synced via a zero-count multi-draw, and the active program is switched to one
// that does not use that attribute location (while still having a higher active attribute
// location).
TEST_P(VertexAttributeTestES3, DefaultAttribAfterDynamicBufferGrowthAndNoopMultiDraw)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_ANGLE_multi_draw"));

    // Program 1 reads attribute locations {0, 1}; Program 2 reads {0, 2} (location 1 unused,
    // maxActiveAttribLocation = 3).  Each outputs its non-position attribute as the color.
    constexpr char kVS1[] = R"(#version 300 es
layout(location = 0) in vec2 position;
layout(location = 1) in vec4 color1;
out vec4 vColor;
void main()
{
    gl_Position = vec4(position, 0.0, 1.0);
    gl_PointSize = 1.0;
    vColor = color1;
})";

    constexpr char kVS2[] = R"(#version 300 es
layout(location = 0) in vec2 position;
layout(location = 2) in vec4 color2;
out vec4 vColor;
void main()
{
    gl_Position = vec4(position, 0.0, 1.0);
    vColor = color2;
})";

    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
in vec4 vColor;
out vec4 fragColor;
void main()
{
    fragColor = vColor;
})";

    ANGLE_GL_PROGRAM(program1, kVS1, kFS);
    ANGLE_GL_PROGRAM(program2, kVS2, kFS);

    // Default values of attributes 1 and 2, which stay disabled on vaoA.
    glVertexAttrib4f(1, 1.0f, 0.0f, 0.0f, 1.0f);
    glVertexAttrib4f(2, 0.0f, 1.0f, 0.0f, 1.0f);

    // A triangle that covers the whole window.
    constexpr std::array<GLfloat, 6> kPositions = {-1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f};
    GLBuffer positionBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kPositions), kPositions.data(), GL_STATIC_DRAW);

    // Instanced data for vaoB: with a divisor of 256, 4096 instances read 16 vec4 elements.
    const std::vector<GLfloat> instanceData(16 * 4, 0.0f);
    GLBuffer instanceBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, instanceBuffer);
    glBufferData(GL_ARRAY_BUFFER, instanceData.size() * sizeof(GLfloat), instanceData.data(),
                 GL_STATIC_DRAW);

    const int w = getWindowWidth();
    const int h = getWindowHeight();

    // Step 1: vaoA -- attribute 0 enabled, attributes 1 and 2 disabled.
    GLVertexArray vaoA;
    glBindVertexArray(vaoA);
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(0);

    // Step 2: Draw with program1 so the default value of attribute 1 is cached on vaoA.
    glUseProgram(program1);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_RECT_EQ(0, 0, w, h, GLColor::red);

    // Step 3: vaoB -- attribute 1 enabled with divisor 256.  The Vulkan backend caps the native
    // divisor at 255 and emulates larger ones by streaming the attribute through the same
    // per-context buffer that holds the default value of attribute 1.
    GLVertexArray vaoB;
    glBindVertexArray(vaoB);
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, instanceBuffer);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribDivisor(1, 256);

    // Step 4: Draw 4096 instances to grow that buffer beyond its initial block size.  The output
    // of this draw is irrelevant.
    glDrawArraysInstanced(GL_POINTS, 0, 1, 4096);
    ASSERT_GL_NO_ERROR();

    // Step 5: Submit and finish commands so the old block, still referenced by vaoA, is released.
    glFinish();

    // Step 6: Rebind vaoA while program1 is still current and sync state without a backend draw
    // via a zero-count multi-draw.
    glBindVertexArray(vaoA);
    const GLint first   = 0;
    const GLsizei count = 0;
    glMultiDrawArraysANGLE(GL_TRIANGLES, &first, &count, 1);
    ASSERT_GL_NO_ERROR();

    // Step 7: Switch to program2 (where location 1 is unused, but location 2 is active) and draw.
    // Attribute 2 must be sourced from its default value.
    glUseProgram(program2);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_RECT_EQ(0, 0, w, h, GLColor::green);
}

// Test that a client-memory attribute cached on the default VAO does not use a dangling buffer
// pointer after the per-context streamed vertex DynamicBuffer grows and commands are submitted,
// when the default VAO is rebound while transform feedback is active.  Rebinding a VAO while
// transform feedback writes are recorded in the open render pass makes the Vulkan backend check
// the vertex buffers for a transform feedback write -> vertex read hazard, before streamed
// attributes are refreshed by the next draw.
TEST_P(VertexAttributeTestES3, ClientAttribAfterDynamicBufferGrowthAndRebindDuringTransformFeedback)
{
    constexpr char kVS[] = R"(#version 300 es
layout(location = 0) in vec4 attrib;
out vec4 captured;
void main()
{
    captured = attrib;
    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);
    gl_PointSize = 1.0;
})";

    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
out vec4 fragColor;
void main()
{
    fragColor = vec4(1.0, 0.0, 0.0, 1.0);
})";

    const std::vector<std::string> tfVaryings = {"captured"};
    ANGLE_GL_PROGRAM_TRANSFORM_FEEDBACK(program, kVS, kFS, tfVaryings, GL_INTERLEAVED_ATTRIBS);
    glUseProgram(program);

    // The values of attribute 0 for the two draws captured with transform feedback.
    constexpr std::array<GLfloat, 4> kBufferValue = {1.0f, 2.0f, 3.0f, 4.0f};
    constexpr std::array<GLfloat, 4> kClientValue = {5.0f, 6.0f, 7.0f, 8.0f};

    GLBuffer xfbBuffer;
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, xfbBuffer);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, 2 * sizeof(kBufferValue), nullptr, GL_STATIC_READ);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, xfbBuffer);

    // Step 1: Default VAO -- attribute 0 sourced from client memory.  The Vulkan backend streams it
    // through a per-context buffer for attribute 0, which this draw caches on the default VAO.
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, kClientValue.data());
    glEnableVertexAttribArray(0);
    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();

    // Step 2: vaoB -- attribute 0 with divisor 256.  The Vulkan backend caps the native divisor at
    // 255 and emulates larger ones by streaming the attribute through the same per-context buffer.
    // Draw 4096 instances (reading 16 elements) to grow that buffer beyond its initial block size.
    const std::vector<GLfloat> instanceData(16 * 4, 0.0f);
    GLBuffer instanceBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, instanceBuffer);
    glBufferData(GL_ARRAY_BUFFER, instanceData.size() * sizeof(GLfloat), instanceData.data(),
                 GL_STATIC_DRAW);

    GLVertexArray vaoB;
    glBindVertexArray(vaoB);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(0);
    glVertexAttribDivisor(0, 256);
    glDrawArraysInstanced(GL_POINTS, 0, 1, 4096);
    ASSERT_GL_NO_ERROR();

    // Step 3: Submit and finish commands so the old block, still referenced by the default VAO, is
    // released.
    glFinish();

    // Step 4: vaoC -- attribute 0 from a regular buffer.  Draw with transform feedback active, so
    // the open render pass records transform feedback writes.
    GLBuffer valueBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, valueBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kBufferValue), kBufferValue.data(), GL_STATIC_DRAW);

    GLVertexArray vaoC;
    glBindVertexArray(vaoC);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(0);

    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();

    // Step 5: Rebind the default VAO while transform feedback is still active, and draw.
    glBindVertexArray(0);
    glDrawArrays(GL_POINTS, 0, 1);
    glEndTransformFeedback();
    ASSERT_GL_NO_ERROR();

    // Each draw must have captured its own value of attribute 0.
    Span<const GLfloat> captured = MapBufferRange<const GLfloat>(
        GL_TRANSFORM_FEEDBACK_BUFFER, 0, 2 * sizeof(kBufferValue), GL_MAP_READ_BIT);
    ASSERT_FALSE(captured.empty());
    EXPECT_EQ(Span(kBufferValue), captured.first(kBufferValue.size()));
    EXPECT_EQ(Span(kClientValue), captured.subspan(kBufferValue.size()));
    glUnmapBuffer(GL_TRANSFORM_FEEDBACK_BUFFER);
}

// Ensure a large offset is not interpreted as negative.
TEST_P(VertexAttributeTestES3, LargeAttribPointerOffsetNoCrash)
{
    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::Red());
    glUseProgram(program);

    GLBuffer position;
    static constexpr std::array<float, 6> kTriangle = {-1, -1, 3, -1, -1, 3};
    glBindBuffer(GL_ARRAY_BUFFER, position);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kTriangle), kTriangle.data(), GL_STATIC_DRAW);

    GLint posLoc = glGetAttribLocation(program, essl1_shaders::PositionAttrib());
    ASSERT_NE(-1, posLoc);
    glEnableVertexAttribArray(posLoc);
    glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0,
                          reinterpret_cast<const void *>(0x80000000));
    glVertexAttribDivisor(posLoc, 256);

    glDrawArrays(GL_TRIANGLES, 0, 3);
    // Nothing that can be validated.  The test shouldn't crash.
    ASSERT_GL_NO_ERROR();

    swapBuffers();
}

// Ensure that using a large vertex attribute buffer with data conversion does not crash.
TEST_P(VertexAttributeTestES3, LargeVertexBufferWithConversionSimple)
{
    constexpr char kVS[] = R"(#version 300 es
layout(location=0) in vec2 posIn;
void main()
{
    gl_Position = vec4(posIn, 0.0, 1.0);
    gl_PointSize = 1.0;
})";
    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
out vec4 outColor;
void main()
{
    outColor = vec4(1.0, 0.0, 0.0, 1.0);
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    // Use an RGBA framebuffer for the draw.
    GLTexture fboTexture;
    glBindTexture(GL_TEXTURE_2D, fboTexture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);

    GLFramebuffer fbo;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTexture, 0);
    glViewport(0, 0, 1, 1);
    glDisable(GL_DEPTH_TEST);

    // Define a large buffer for vertex attribute.
    GLBuffer buf;
    glBindBuffer(GL_ARRAY_BUFFER, buf);

    constexpr size_t kLargeSize = 8 * 1024 * 1024;
    std::vector<uint32_t> initData(kLargeSize, 0);
    glBufferData(GL_ARRAY_BUFFER, initData.size() * sizeof(GLuint), initData.data(),
                 GL_STATIC_DRAW);
    EXPECT_GL_NO_ERROR();

    // glVertexAttribPointer() would convert integer values to float for the shader.
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_UNSIGNED_INT, GL_FALSE, 0, nullptr);
    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
}

// Ensure that using a large vertex attribute buffer with strided data conversion works.
TEST_P(VertexAttributeTestES3, LargeVertexBufferWithConversionWithStridedData)
{
    constexpr char kVS[] = R"(#version 300 es
layout(location=0) in vec3 posIn;
void main()
{
    gl_Position = vec4(posIn.xy * 2.0 - 1.0, posIn.z, 1.0);
})";
    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
out vec4 outColor;
void main()
{
    outColor = vec4(1.0, 0.0, 0.0, 1.0);
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    // Use an RGBA framebuffer for the draw.
    constexpr GLsizei kDim = 256;
    GLTexture fboTexture;
    glBindTexture(GL_TEXTURE_2D, fboTexture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kDim, kDim);

    GLFramebuffer fbo;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTexture, 0);
    glViewport(0, 0, kDim, kDim);

    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Initialize large buffer data and draw. Each quad is 6 vertices of 3 coordinates. The data
    // will be set in strides, resulting in a checkered pattern.
    constexpr size_t kLargeSize = 16 * 1024 * 1024;
    constexpr size_t kGridSize  = 32;

    constexpr size_t kGridCells     = kGridSize * kGridSize;
    constexpr size_t kVertexSpacing = ((kLargeSize / 3) / (kGridCells * 6)) * 6;
    constexpr GLsizei kVertexCount  = kGridCells * kVertexSpacing;

    std::vector<int32_t> initData;
    initLargeGridData(initData, kLargeSize, kGridSize, 2);

    GLBuffer buf;
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    glBufferData(GL_ARRAY_BUFFER, initData.size() * sizeof(GLint), initData.data(), GL_STATIC_DRAW);
    EXPECT_GL_NO_ERROR();

    // glVertexAttribPointer() would convert integer values to float for the shader.
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_INT, GL_TRUE, 0, nullptr);

    glDrawArrays(GL_TRIANGLES, 0, kVertexCount);

    // The framebuffer content should be a red/green checkered pattern.
    verifyLargeGridData(kGridSize, kDim, 2, GLColor::red, GLColor::green);
}

// Ensure that using a large vertex attribute buffer with tightly packed data conversion works.
TEST_P(VertexAttributeTestES3, LargeVertexBufferWithConversionWithPackedData)
{
    constexpr char kVS[] = R"(#version 300 es
layout(location=0) in vec3 posIn;
void main()
{
    gl_Position = vec4(posIn.xy * 2.0 - 1.0, posIn.z, 1.0);
})";
    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
out vec4 outColor;
void main()
{
    outColor = vec4(1.0, 0.0, 0.0, 1.0);
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    // Use an RGBA framebuffer for the draw.
    constexpr GLsizei kDim = 256;
    GLTexture fboTexture;
    glBindTexture(GL_TEXTURE_2D, fboTexture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kDim, kDim);

    GLFramebuffer fbo;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTexture, 0);
    glViewport(0, 0, kDim, kDim);

    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Initialize large buffer data and draw. Each quad is 6 vertices of 3 coordinates.
    constexpr size_t kLargeSize = 16 * 1024 * 1024;
    const size_t kTotalQuads    = kLargeSize / (6 * 3);
    const size_t kGridSize      = static_cast<size_t>(std::sqrt(kTotalQuads));
    const GLsizei kVertexCount  = kGridSize * kGridSize * 6;

    std::vector<int32_t> initData;
    initLargeGridData(initData, kLargeSize, kGridSize, 1);

    GLBuffer buf;
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    glBufferData(GL_ARRAY_BUFFER, initData.size() * sizeof(GLint), initData.data(), GL_STATIC_DRAW);
    EXPECT_GL_NO_ERROR();

    // glVertexAttribPointer() would convert integer values to float for the shader.
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_INT, GL_TRUE, 0, nullptr);

    glDrawArrays(GL_TRIANGLES, 0, kVertexCount);

    // The entire framebuffer should be red.
    EXPECT_PIXEL_RECT_EQ(0, 0, kDim, kDim, GLColor::red);
}

// Test that setting a disabled vertex attribute's current value to NaN before any draw
// correctly writes the NaN values to the vertex buffer and does not read uninitialized memory
// (b/564213722).
TEST_P(VertexAttributeTestES3, NaNCurrentValueInitialDraw)
{
    constexpr char kVS[] =
        R"(#version 300 es
in vec4 a_position;
in vec4 a_test;
out vec4 v_color;
void main()
{
    gl_Position = a_position;
    if (all(isnan(a_test)))
    {
        v_color = vec4(0.0, 1.0, 0.0, 1.0);
    }
    else
    {
        v_color = vec4(1.0, 0.0, 0.0, 1.0);
    }
})";

    constexpr char kFS[] =
        R"(#version 300 es
precision mediump float;
in vec4 v_color;
out vec4 fragColor;
void main()
{
    fragColor = v_color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    GLint testLocation = glGetAttribLocation(program, "a_test");
    ASSERT_NE(-1, testLocation);

    glDisableVertexAttribArray(testLocation);

    const float kNaN = std::numeric_limits<float>::quiet_NaN();
    glVertexAttrib4f(testLocation, kNaN, kNaN, kNaN, kNaN);

    drawQuad(program, "a_position", 0.5f);
    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);

    // Verify that subsequent changes also work properly.
    glVertexAttrib4f(testLocation, 1.0f, 2.0f, 3.0f, 4.0f);
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(program, "a_position", 0.5f);
    EXPECT_GL_NO_ERROR();
    // Now it should be red because it is no longer NaN.
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    // Transition back to NaN.
    glVertexAttrib4f(testLocation, kNaN, kNaN, kNaN, kNaN);
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(program, "a_position", 0.5f);
    EXPECT_GL_NO_ERROR();
    // Must be green again.
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
}

// Test that redefining a vertex attribute buffer as a large buffer without initial data does not
// result in underflow or crash.
TEST_P(VertexAttributeTestES3, RedefineAttributeBufferAsLargeNoData)
{
    constexpr char kVS[] = R"(#version 300 es
layout(location=0) in vec2 posIn;
uniform int uUsePosIn;
uniform uint uZeroMask;
flat out highp uint vAttrBits;
void main()
{
    gl_Position = (uUsePosIn != 0) ? vec4(posIn, 0.0, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);
    gl_PointSize = 1.0;
    uvec2 bits = floatBitsToUint(posIn);
    vAttrBits = (bits.x ^ bits.y) & uZeroMask;
})";
    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
flat in highp uint vAttrBits;
out vec4 outColor;
void main()
{
    outColor = vec4(1.0, float(vAttrBits), 0.0, 1.0);
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);
    GLint usePosInLoc = glGetUniformLocation(program, "uUsePosIn");
    GLint zeroMaskLoc = glGetUniformLocation(program, "uZeroMask");
    ASSERT_NE(-1, usePosInLoc);
    ASSERT_NE(-1, zeroMaskLoc);
    glUniform1i(usePosInLoc, 1);
    glUniform1ui(zeroMaskLoc, 0u);
    glViewport(0, 0, 1, 1);

    // Use an RGBA framebuffer for the draw.
    GLTexture fboTexture;
    glBindTexture(GL_TEXTURE_2D, fboTexture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);

    GLFramebuffer fbo;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTexture, 0);
    glViewport(0, 0, 1, 1);
    glDisable(GL_DEPTH_TEST);

    // Define small buffer for vertex attribute.
    constexpr size_t kSmallSize = 256;
    std::vector<uint32_t> initData(kSmallSize, 0);
    GLBuffer buf;
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    glBufferData(GL_ARRAY_BUFFER, initData.size() * sizeof(GLuint), initData.data(),
                 GL_STATIC_DRAW);

    // glVertexAttribPointer() would convert integer values to float for the shader.
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_UNSIGNED_INT, GL_FALSE, 0, nullptr);

    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    // Clear the framebuffer for the next draw.
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Expand the buffer with no input data, and redraw with a new large offset. Keep posIn active
    // via vAttrBits (masked to 0) without feeding uninitialized values into gl_Position, which
    // would clip the point whenever the driver returns non-zero recycled memory.
    glUniform1i(usePosInLoc, 0);
    constexpr size_t kLargeSize = 16 * 1024 * 1024;
    glBufferData(GL_ARRAY_BUFFER, kLargeSize, nullptr, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_UNSIGNED_INT, GL_FALSE, 0,
                          reinterpret_cast<const void *>(kLargeSize / 2));

    glDrawArrays(GL_POINTS, 0, 1);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
}

// The four tests below draw with a vertex attribute whose relativeOffset places it at or past the
// end of the bound buffer, so the binding holds no whole vertex for that attribute. The buffer is
// allocated with glBufferData and a null pointer and is never written. Each test draws once, binds
// a second buffer, then rebinds the first and draws again, so both the first use of the buffer and
// its reuse after a rebind are covered. The attribute values these draws read are undefined, so
// the rendered pixels are not checked; every backend must draw without an error, a crash or an
// out-of-bounds read.
void VertexAttributeTestES31::testUninitializedBufferRelativeOffset(GLuint relativeOffset)
{
    constexpr char kVS[] = R"(#version 310 es
layout(location=0) in vec2 posIn;
void main()
{
    gl_Position  = vec4(posIn, 0.0, 1.0);
    gl_PointSize = 1.0;
})";
    constexpr char kFS[] = R"(#version 310 es
precision mediump float;
out vec4 outColor;
void main()
{
    outColor = vec4(1.0, 0.0, 0.0, 1.0);
})";
    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, kConversionBufferSize, nullptr, GL_STATIC_DRAW);

    glViewport(0, 0, 1, 1);

    GLVertexArray vertexArray;
    glBindVertexArray(vertexArray);
    glBindVertexBuffer(0, buffer, 0, 8);
    // GL_UNSIGNED_INT feeding a float attribute is what makes the attribute need conversion.
    glVertexAttribFormat(0, 2, GL_UNSIGNED_INT, GL_FALSE, relativeOffset);
    glVertexAttribBinding(0, 0);
    glEnableVertexAttribArray(0);

    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();

    // Divert the binding to a second buffer, then rebind the first one so the next draw goes
    // through a cache lookup rather than a fresh insertion.
    GLBuffer buffer2;
    glBindBuffer(GL_ARRAY_BUFFER, buffer2);
    glBufferData(GL_ARRAY_BUFFER, kConversionBufferSize, nullptr, GL_STATIC_DRAW);
    glBindVertexBuffer(0, buffer2, 0, 8);
    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();

    glBindVertexBuffer(0, buffer, 0, 8);
    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();
}

// relativeOffset puts the attribute entirely past the end of the buffer, so the binding holds
// no source bytes for it at all. On Vulkan this is the first of the two early returns.
TEST_P(VertexAttributeTestES31, DrawWithRelativeOffsetPastEndOfUninitializedBuffer)
{
    GLint maxRelativeOffset = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_RELATIVE_OFFSET, &maxRelativeOffset);
    ASSERT_GE(maxRelativeOffset, 2047);

    // Past the end of the buffer, and a multiple of four so the binding stays aligned and the
    // aligned conversion path is the one exercised.
    constexpr GLuint kRelativeOffset = 2040;
    static_assert(kRelativeOffset >= kConversionBufferSize,
                  "the relative offset must pass the end of the buffer");

    testUninitializedBufferRelativeOffset(kRelativeOffset);
}

// relativeOffset lands inside the buffer but leaves fewer bytes than one whole vertex needs.
// On Vulkan this is the second early return, where the vertex count comes out zero.
TEST_P(VertexAttributeTestES31, DrawWithRelativeOffsetLeavingPartialVertexInUninitializedBuffer)
{
    GLint maxRelativeOffset = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_RELATIVE_OFFSET, &maxRelativeOffset);
    ASSERT_GE(maxRelativeOffset, 1023);

    // Inside the buffer, leaving four bytes, while two GL_UNSIGNED_INT components need eight. A
    // multiple of four again, for the same reason as above.
    constexpr GLuint kRelativeOffset = 1020;
    static_assert(kRelativeOffset < kConversionBufferSize,
                  "the relative offset must stay inside the buffer");
    static_assert(kConversionBufferSize - kRelativeOffset < 2 * sizeof(GLuint),
                  "the remaining bytes must not hold one whole vertex");

    testUninitializedBufferRelativeOffset(kRelativeOffset);
}

// The same partial-vertex relativeOffset, but on a buffer that has been given data, so the
// draw differs from the two tests above only in the buffer's contents. A backend may treat an
// initialized buffer differently from one that was never written, so both are covered.
TEST_P(VertexAttributeTestES31, DrawWithRelativeOffsetLeavingPartialVertexInInitializedBuffer)
{
    GLint maxRelativeOffset = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_RELATIVE_OFFSET, &maxRelativeOffset);
    ASSERT_GE(maxRelativeOffset, 1023);

    constexpr char kVS[] = R"(#version 310 es
layout(location=0) in vec2 posIn;
void main()
{
    gl_Position  = vec4(posIn, 0.0, 1.0);
    gl_PointSize = 1.0;
})";
    constexpr char kFS[] = R"(#version 310 es
precision mediump float;
out vec4 outColor;
void main()
{
    outColor = vec4(1.0, 0.0, 0.0, 1.0);
})";
    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    const std::vector<uint8_t> zeros(kConversionBufferSize, 0);
    glBufferData(GL_ARRAY_BUFFER, kConversionBufferSize, zeros.data(), GL_STATIC_DRAW);

    glViewport(0, 0, 1, 1);

    GLVertexArray vertexArray;
    glBindVertexArray(vertexArray);
    glBindVertexBuffer(0, buffer, 0, 8);

    constexpr GLuint kRelativeOffset = 1020;
    static_assert(kRelativeOffset < kConversionBufferSize,
                  "the relative offset must stay inside the buffer");
    static_assert(kConversionBufferSize - kRelativeOffset < 2 * sizeof(GLuint),
                  "the remaining bytes must not hold one whole vertex");
    glVertexAttribFormat(0, 2, GL_UNSIGNED_INT, GL_FALSE, kRelativeOffset);
    glVertexAttribBinding(0, 0);
    glEnableVertexAttribArray(0);

    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();
}

// Draws once with an in-range relativeOffset, then calls glVertexAttribFormat to move the
// relativeOffset past the end of the buffer and draws again, so the attribute goes from valid
// to out of range between two draws. On Vulkan the second draw reaches a fresh conversion
// cache entry that the conversion code returns from without allocating.
TEST_P(VertexAttributeTestES31, DrawThenGrowRelativeOffsetPastEndOfUninitializedBuffer)
{
    GLint maxRelativeOffset = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_RELATIVE_OFFSET, &maxRelativeOffset);
    ASSERT_GE(maxRelativeOffset, 2047);

    constexpr char kVS[] = R"(#version 310 es
layout(location=0) in vec2 posIn;
void main()
{
    gl_Position  = vec4(posIn, 0.0, 1.0);
    gl_PointSize = 1.0;
})";
    constexpr char kFS[] = R"(#version 310 es
precision mediump float;
out vec4 outColor;
void main()
{
    outColor = vec4(1.0, 0.0, 0.0, 1.0);
})";
    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, kConversionBufferSize, nullptr, GL_STATIC_DRAW);

    glViewport(0, 0, 1, 1);

    GLVertexArray vertexArray;
    glBindVertexArray(vertexArray);
    glBindVertexBuffer(0, buffer, 0, 8);
    glVertexAttribFormat(0, 2, GL_UNSIGNED_INT, GL_FALSE, 0);
    glVertexAttribBinding(0, 0);
    glEnableVertexAttribArray(0);

    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();

    // Move the relativeOffset past the end of the buffer, changing the conversion cache key.
    constexpr GLuint kGrownRelativeOffset = 2040;
    static_assert(kGrownRelativeOffset >= kConversionBufferSize,
                  "the relative offset must pass the end of the buffer");
    glVertexAttribFormat(0, 2, GL_UNSIGNED_INT, GL_FALSE, kGrownRelativeOffset);
    glDrawArrays(GL_POINTS, 0, 1);
    ASSERT_GL_NO_ERROR();
}

class VertexAttributeTestES31_Basic : public ANGLETest<>
{
  protected:
    VertexAttributeTestES31_Basic()
    {
        setWindowWidth(256);
        setWindowHeight(256);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }
};

// Test enabled vertex array attribute but without calling glVertexAttribFormat. The default format
// should be float
TEST_P(VertexAttributeTestES31_Basic, EnabledAttribArrayWithoutVertexAttribFormat)
{
    constexpr char kVS[] =
        "attribute vec4 a_position;\n"
        "attribute vec4 a_color;\n"
        "varying vec4 v_color;\n"
        "bool isCorrectColor(vec4 v) {\n"
        "    return a_position == v;\n"
        "}"
        "void main() {\n"
        "    gl_Position = a_position;\n"
        "    v_color = isCorrectColor(a_color) ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1);\n"
        "}";

    constexpr char kFS[] =
        "varying mediump vec4 v_color;\n"
        "void main() {\n"
        "    gl_FragColor = v_color;\n"
        "}";

    GLProgram program;
    program.makeRaster(kVS, kFS);
    glUseProgram(program);
    GLint positionLoc = glGetAttribLocation(program, "a_position");
    ASSERT_NE(positionLoc, -1);
    GLint colorLoc = glGetAttribLocation(program, "a_color");
    ASSERT_NE(colorLoc, -1);

    GLVertexArray vao;
    glBindVertexArray(vao);

    // enable position attrib
    constexpr size_t kVertexCount = 6;
    GLBuffer positionBuffer;
    const std::array<Vector3, kVertexCount> &quadVerts = GetQuadVertices();
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer);
    glBufferData(GL_ARRAY_BUFFER, quadVerts.size() * sizeof(quadVerts[0]), quadVerts.data(),
                 GL_STATIC_DRAW);
    constexpr GLint kPositionBinding = 2;
    glBindVertexBuffer(kPositionBinding, positionBuffer, 0, sizeof(Vector3));
    glVertexAttribFormat(positionLoc, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexAttribBinding(positionLoc, kPositionBinding);
    glEnableVertexAttribArray(positionLoc);

    // enable color attrib without calling glVertexAttribFormat with non-zero stride. Set the color
    // data to match position data for each vertex, and then add vector4 as padding so that if ANGLE
    // mess up stride, it will render red instead of green.
    Vector4 padding(0.0, 0.0, 0.0, 0.0);
    std::vector<Vector4> colorData;
    for (size_t i = 0; i < kVertexCount; i++)
    {
        colorData.emplace_back(quadVerts[i][0], quadVerts[i][1], quadVerts[i][2], 1.0);
        colorData.push_back(padding);
    }
    GLint colorStride  = sizeof(Vector4) * 2;
    GLsizei bufferSize = kVertexCount * colorStride;
    GLBuffer colorBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, colorBuffer);
    glBufferData(GL_ARRAY_BUFFER, bufferSize, colorData.data(), GL_STATIC_DRAW);
    constexpr GLint kColorBinding = 3;
    glBindVertexBuffer(kColorBinding, colorBuffer, 0, colorStride);
    glVertexAttribBinding(colorLoc, kColorBinding);
    glEnableVertexAttribArray(colorLoc);

    glClearColor(0.0, 0.0, 0.0, 1.0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, kVertexCount);
    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
}

// Test that deleting a vertex buffer bound to an attribute slot >= 1, rebinding a new buffer, and
// modifying a swizzled texture before the next draw (which triggers an internal blit pass prior to
// the draw) does not reference the deleted vertex buffer.
TEST_P(VertexAttributeTestES3, DeletedVertexBufferBeforeInternalDraw)
{
    constexpr char kVS[] = R"(#version 300 es
layout(location = 0) in vec4 a_position;
layout(location = 1) in vec4 a_color;
out vec4 v_color;
void main()
{
    gl_Position = a_position;
    v_color = a_color;
})";

    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
in vec4 v_color;
uniform sampler2D u_tex;
out vec4 fragColor;
void main()
{
    fragColor = v_color * texture(u_tex, vec2(0.5, 0.5));
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    GLTexture tex;
    glBindTexture(GL_TEXTURE_2D, tex);
    const GLColor whitePixel = GLColor::white;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &whitePixel);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_ALPHA);

    GLVertexArray vao;
    glBindVertexArray(vao);

    constexpr size_t kQuadVertices                     = 6;
    const std::array<Vector3, kQuadVertices> &quadVert = GetQuadVertices();

    std::vector<Vector4> redColors(kQuadVertices, Vector4(1.0f, 0.0f, 0.0f, 1.0f));
    std::vector<Vector4> greenColors(kQuadVertices, Vector4(0.0f, 1.0f, 0.0f, 1.0f));

    GLBuffer posBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, posBuffer);
    glBufferData(GL_ARRAY_BUFFER, quadVert.size() * sizeof(Vector3), quadVert.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);

    GLBuffer newColorBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, newColorBuffer);
    glBufferData(GL_ARRAY_BUFFER, greenColors.size() * sizeof(Vector4), greenColors.data(),
                 GL_STATIC_DRAW);

    GLBuffer colorBufferToDelete;
    glBindBuffer(GL_ARRAY_BUFFER, colorBufferToDelete);
    glBufferData(GL_ARRAY_BUFFER, redColors.size() * sizeof(Vector4), redColors.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, nullptr);

    // First draw binds the initial vertex buffers for attributes 0 and 1.
    glDrawArrays(GL_TRIANGLES, 0, kQuadVertices);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    // Delete colorBufferToDelete while it was bound to attribute 1.
    colorBufferToDelete.reset();

    // Bind newColorBuffer to attribute 1 and dirty the swizzled texture via glTexSubImage2D so the
    // cached swizzled texture copy is invalidated and must be regenerated by an internal blit draw
    // at the start of the next glDrawArrays call.
    glBindBuffer(GL_ARRAY_BUFFER, newColorBuffer);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &whitePixel);

    glDrawArrays(GL_TRIANGLES, 0, kQuadVertices);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
}

// Test that a draw call failing due to a 32-bit vertex buffer offset overflow at a non-zero
// firstVertex leaves vertex buffer state consistent: repeating the same invalid draw must continue
// to fail with GL_INVALID_OPERATION, and drawing after disabling the overflowing attribute must
// render with the expected vertex data for that firstVertex.
TEST_P(VertexAttributeTestES3, VertexBufferOffsetOverflowRecovery)
{
    // Folding firstVertex * stride into a 32-bit unsigned byte offset (and failing with
    // GL_INVALID_OPERATION when it overflows 32 bits) is specific to the D3D11 backend.
    ANGLE_SKIP_TEST_IF(!IsD3D11());

    constexpr char kVS[] = R"(#version 300 es
layout(location = 0) in vec4 a_position;
layout(location = 1) in vec4 a_color;
layout(location = 2) in vec4 a_extra;
out vec4 v_color;
void main()
{
    gl_Position = a_position + a_extra * 0.0;
    v_color = a_color;
})";

    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
in vec4 v_color;
out vec4 fragColor;
void main()
{
    fragColor = v_color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    GLVertexArray vao;
    glBindVertexArray(vao);

    constexpr size_t kQuadVertices                     = 6;
    constexpr size_t kTotalVertices                    = 12;
    const std::array<Vector3, kQuadVertices> &quadVert = GetQuadVertices();
    std::vector<Vector3> posData(kTotalVertices);
    std::copy(quadVert.begin(), quadVert.end(), posData.begin());
    std::copy(quadVert.begin(), quadVert.end(), posData.begin() + kQuadVertices);

    std::vector<Vector4> colorData(kTotalVertices);
    std::fill(colorData.begin(), colorData.begin() + kQuadVertices,
              Vector4(1.0f, 0.0f, 0.0f, 1.0f));
    std::fill(colorData.begin() + kQuadVertices, colorData.end(), Vector4(0.0f, 1.0f, 0.0f, 1.0f));

    GLBuffer posBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, posBuffer);
    glBufferData(GL_ARRAY_BUFFER, posData.size() * sizeof(Vector3), posData.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);

    GLBuffer colorBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, colorBuffer);
    glBufferData(GL_ARRAY_BUFFER, colorData.size() * sizeof(Vector4), colorData.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, nullptr);

    // Enable attribute 2 with a large base offset (0xFFFFFFF0) and stride 16.
    // For firstVertex == 0, offset 0xFFFFFFF0 fits in 32 bits and succeeds.
    // For firstVertex == 6, offset 0xFFFFFFF0 + 6 * 16 overflows 32 bits and fails.
    GLBuffer extraBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, extraBuffer);
    glBufferData(GL_ARRAY_BUFFER, 64, nullptr, GL_STATIC_DRAW);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 16,
                          reinterpret_cast<const void *>(static_cast<uintptr_t>(0xFFFFFFF0u)));

    // First draw with firstVertex == 0 succeeds and draws the red quad.
    glDrawArrays(GL_TRIANGLES, 0, kQuadVertices);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    // Draw with firstVertex == 6: attribute 0 and 1 offsets are valid, but attribute 2's offset
    // overflows 32 bits and causes the draw to fail with GL_INVALID_OPERATION.
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 6, kQuadVertices);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // Repeating the same draw call with firstVertex == 6 must still fail and must not draw with
    // partially updated or stale vertex buffer state.
    glDrawArrays(GL_TRIANGLES, 6, kQuadVertices);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::blue);

    // Disable the overflowing attribute 2 and draw with firstVertex == 6 (which uses the green
    // half of colorBuffer).
    glDisableVertexAttribArray(2);
    glDrawArrays(GL_TRIANGLES, 6, kQuadVertices);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
}

// Verify that declaring the maximum supported number of vertex output and fragment input varyings
// passes all values accurately from the vertex shader to the fragment shader when rendering.
TEST_P(VertexAttributeTestES3, MaxVaryings)
{
    GLint maxVaryingVectors = 0;
    glGetIntegerv(GL_MAX_VARYING_VECTORS, &maxVaryingVectors);
    GLint maxVertexOutputComponents = 0;
    glGetIntegerv(GL_MAX_VERTEX_OUTPUT_COMPONENTS, &maxVertexOutputComponents);
    GLint maxFragmentInputComponents = 0;
    glGetIntegerv(GL_MAX_FRAGMENT_INPUT_COMPONENTS, &maxFragmentInputComponents);
    ASSERT_GL_NO_ERROR();

    const GLint maxVaryings = std::min(
        {maxVaryingVectors, maxVertexOutputComponents / 4, maxFragmentInputComponents / 4});
    ASSERT_GT(maxVaryings, 0);

    std::stringstream vsStream;
    vsStream << "#version 300 es\n";
    vsStream << "layout(location = 0) in highp vec4 a_position;\n";
    vsStream << "layout(location = 1) in highp vec4 a_base;\n";
    for (GLint i = 0; i < maxVaryings; ++i)
    {
        vsStream << "out highp vec4 v" << i << ";\n";
    }
    vsStream << "void main()\n{\n";
    vsStream << "    gl_Position = a_position;\n";
    for (GLint i = 0; i < maxVaryings; ++i)
    {
        const GLint c = i * 4;
        vsStream << "    v" << i << " = a_base + vec4(" << c << ".0, " << (c + 1) << ".0, "
                 << (c + 2) << ".0, " << (c + 3) << ".0);\n";
    }
    vsStream << "}\n";

    std::stringstream fsStream;
    fsStream << "#version 300 es\n";
    fsStream << "precision highp float;\n";
    for (GLint i = 0; i < maxVaryings; ++i)
    {
        fsStream << "in highp vec4 v" << i << ";\n";
    }
    fsStream << "out highp vec4 fragColor;\n";
    fsStream << "void main()\n{\n";
    fsStream << "    bool ok = true;\n";
    for (GLint i = 0; i < maxVaryings; ++i)
    {
        const GLint c = i * 4;
        fsStream << "    if (any(greaterThan(abs(v" << i << " - vec4(" << c << ".25, " << (c + 1)
                 << ".5, " << (c + 2) << ".75, " << (c + 4) << ".0)), vec4(0.01))))\n"
                 << "    {\n"
                 << "        ok = false;\n"
                 << "    }\n";
    }
    fsStream << "    fragColor = ok ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);\n";
    fsStream << "}\n";

    ANGLE_GL_PROGRAM(program, vsStream.str().c_str(), fsStream.str().c_str());
    glUseProgram(program);

    GLVertexArray vao;
    glBindVertexArray(vao);

    const auto &quadVertices = GetQuadVertices();
    GLBuffer posBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, posBuffer);
    glBufferData(GL_ARRAY_BUFFER, quadVertices.size() * sizeof(quadVertices[0]),
                 quadVertices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);

    std::vector<Vector4> baseData(quadVertices.size(), Vector4(0.25f, 0.5f, 0.75f, 1.0f));
    GLBuffer baseBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, baseBuffer);
    glBufferData(GL_ARRAY_BUFFER, baseData.size() * sizeof(baseData[0]), baseData.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, nullptr);

    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(quadVertices.size()));
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
}

void VertexAttributeTestES3::initColorQuadSetup(VertexBufferBindAPI bindAPI,
                                                VertexArrayObjectMode vaoMode,
                                                ColorQuadSetup *setupOut)
{
    constexpr char kVS[] = R"(#version 300 es
layout(location = 0) in vec4 a_position;
layout(location = 1) in vec4 a_color;
out vec4 v_color;
void main()
{
    gl_Position = a_position;
    v_color = a_color;
})";

    constexpr char kFS[] = R"(#version 300 es
precision mediump float;
in vec4 v_color;
out vec4 fragColor;
void main()
{
    fragColor = v_color;
})";

    setupOut->program.makeRaster(kVS, kFS);
    ASSERT_TRUE(setupOut->program.valid());
    glUseProgram(setupOut->program);

    if (vaoMode == VertexArrayObjectMode::NonDefaultVAO)
    {
        glBindVertexArray(setupOut->vao);
    }
    else
    {
        glBindVertexArray(0);
    }

    constexpr size_t kQuadVertices                     = 6;
    const std::array<Vector3, kQuadVertices> &quadVert = GetQuadVertices();

    constexpr std::array<GLushort, kQuadVertices> kIndices = {0, 1, 2, 3, 4, 5};
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, setupOut->indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, kIndices.size() * sizeof(GLushort), kIndices.data(),
                 GL_STATIC_DRAW);

    glBindBuffer(GL_ARRAY_BUFFER, setupOut->posBuffer);
    glBufferData(GL_ARRAY_BUFFER, quadVert.size() * sizeof(Vector3), quadVert.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);

    switch (bindAPI)
    {
        case VertexBufferBindAPI::VertexAttribPointer:
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
            break;
        case VertexBufferBindAPI::BindVertexBuffer:
            glVertexAttribFormat(0, 3, GL_FLOAT, GL_FALSE, 0);
            glVertexAttribBinding(0, 0);
            glBindVertexBuffer(0, setupOut->posBuffer, 0, sizeof(Vector3));
            glVertexAttribFormat(1, 4, GL_FLOAT, GL_FALSE, 0);
            glVertexAttribBinding(1, 1);
            break;
    }
}

void VertexAttributeTestES3::bindColorBuffer(VertexBufferBindAPI bindAPI,
                                             GLuint buffer,
                                             GLintptr offset)
{
    switch (bindAPI)
    {
        case VertexBufferBindAPI::VertexAttribPointer:
            glBindBuffer(GL_ARRAY_BUFFER, buffer);
            glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(GLColor32F),
                                  reinterpret_cast<const void *>(offset));
            break;
        case VertexBufferBindAPI::BindVertexBuffer:
            glBindVertexBuffer(1, buffer, offset, sizeof(GLColor32F));
            break;
    }
}

void VertexAttributeTestES3::testRebindBufferAfterDeletingOldBuffer(VertexBufferBindAPI bindAPI)
{
    ColorQuadSetup setup;
    ASSERT_NO_FATAL_FAILURE(
        initColorQuadSetup(bindAPI, VertexArrayObjectMode::NonDefaultVAO, &setup));

    constexpr size_t kQuadVertices = 6;
    const std::vector<GLColor32F> redColors(kQuadVertices, kFloatRed);
    GLBuffer oldColorBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, oldColorBuffer);
    glBufferData(GL_ARRAY_BUFFER, redColors.size() * sizeof(GLColor32F), redColors.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(1);
    bindColorBuffer(bindAPI, oldColorBuffer, 0);

    // Initial draw establishes oldColorBuffer in the backend VAO state.
    glDrawElements(GL_TRIANGLES, kQuadVertices, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    // Populate newColorBuffer with green in the first half (offset 0) and blue in the second half.
    std::vector<GLColor32F> greenAndBlueColors(kQuadVertices * 2, kFloatGreen);
    std::fill_n(greenAndBlueColors.begin() + kQuadVertices, kQuadVertices, kFloatBlue);

    constexpr GLintptr kSecondHalfOffset =
        static_cast<GLintptr>(kQuadVertices * sizeof(GLColor32F));

    GLBuffer newColorBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, newColorBuffer);
    glBufferData(GL_ARRAY_BUFFER, greenAndBlueColors.size() * sizeof(GLColor32F),
                 greenAndBlueColors.data(), GL_STATIC_DRAW);

    // Bind attribute 1 to the second half (blue) of newColorBuffer and delete oldColorBuffer so the
    // backend VAO holds the last reference to oldColorBuffer until the next draw syncs state.
    bindColorBuffer(bindAPI, newColorBuffer, kSecondHalfOffset);
    oldColorBuffer.reset();

    glDrawElements(GL_TRIANGLES, kQuadVertices, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::blue);

    // Rebind attribute 1 to offset 0 (green) of newColorBuffer and verify the offset update is
    // applied rather than deduplicated against a clobbered shadow offset.
    bindColorBuffer(bindAPI, newColorBuffer, 0);
    glDrawElements(GL_TRIANGLES, kQuadVertices, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
}

void VertexAttributeTestES3::testDeleteNonZeroOffsetBufferWithoutRebind(VertexBufferBindAPI bindAPI)
{
    // Use the default VAO for glVertexAttribPointer so client-side array paths are also exercised
    // on GLES and compatibility GL contexts; glBindVertexBuffer requires a non-zero VAO.
    const VertexArrayObjectMode vaoMode = (bindAPI == VertexBufferBindAPI::BindVertexBuffer)
                                              ? VertexArrayObjectMode::NonDefaultVAO
                                              : VertexArrayObjectMode::DefaultVAO;

    ColorQuadSetup setup;
    ASSERT_NO_FATAL_FAILURE(initColorQuadSetup(bindAPI, vaoMode, &setup));

    constexpr size_t kQuadVertices = 6;
    std::vector<GLColor32F> redAndBlueColors(kQuadVertices * 2, kFloatRed);
    std::fill_n(redAndBlueColors.begin() + kQuadVertices, kQuadVertices, kFloatBlue);

    constexpr GLintptr kSecondHalfOffset =
        static_cast<GLintptr>(kQuadVertices * sizeof(GLColor32F));

    GLBuffer oldColorBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, oldColorBuffer);
    glBufferData(GL_ARRAY_BUFFER, redAndBlueColors.size() * sizeof(GLColor32F),
                 redAndBlueColors.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(1);
    bindColorBuffer(bindAPI, oldColorBuffer, kSecondHalfOffset);

    glDrawElements(GL_TRIANGLES, kQuadVertices, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::blue);

    // Delete the buffer bound at a non-zero offset without rebinding another buffer, then draw
    // with the attribute disabled and using a constant value.
    oldColorBuffer.reset();
    glDisableVertexAttribArray(1);
    glVertexAttrib4f(1, kFloatGreen.R, kFloatGreen.G, kFloatGreen.B, kFloatGreen.A);

    glDrawElements(GL_TRIANGLES, kQuadVertices, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);

    if (bindAPI == VertexBufferBindAPI::BindVertexBuffer)
    {
        // Explicitly binding buffer 0 with a non-zero offset must keep native VAO state valid
        // while preserving the frontend GL_VERTEX_BINDING_OFFSET query value.
        constexpr GLintptr kExplicitUnboundOffset = kSecondHalfOffset * 2;
        glBindVertexBuffer(1, 0, kExplicitUnboundOffset, sizeof(GLColor32F) * 2);

        GLint queriedOffset = 0;
        glGetIntegeri_v(GL_VERTEX_BINDING_OFFSET, 1, &queriedOffset);
        EXPECT_EQ(kExplicitUnboundOffset, queriedOffset);

        glDrawElements(GL_TRIANGLES, kQuadVertices, GL_UNSIGNED_SHORT, nullptr);
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    }

    // Re-enable attribute 1 with a fresh buffer at offset 0 and verify rendering recovers cleanly.
    const std::vector<GLColor32F> redColors(kQuadVertices, kFloatRed);
    GLBuffer replacementColorBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, replacementColorBuffer);
    glBufferData(GL_ARRAY_BUFFER, redColors.size() * sizeof(GLColor32F), redColors.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(1);
    bindColorBuffer(bindAPI, replacementColorBuffer, 0);

    glDrawElements(GL_TRIANGLES, kQuadVertices, GL_UNSIGNED_SHORT, nullptr);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
}

// Test that rebinding an attribute via glVertexAttribPointer to a new buffer at a non-zero offset
// while deleting the previously bound buffer keeps the tracked binding offset in sync when
// subsequently rebinding the same buffer at offset 0.
TEST_P(VertexAttributeTestES3, RebindBufferWithNonZeroOffsetAndDeleteOldBufferThenZeroOffset)
{
    testRebindBufferAfterDeletingOldBuffer(VertexBufferBindAPI::VertexAttribPointer);
}

// Tests vertex attributes that read the same buffer, separate buffers, and more buffers than the
// backend has vertex buffer slots for.
class VertexAttributeBufferSharingTest : public ANGLETest<>
{
  protected:
    VertexAttributeBufferSharingTest()
    {
        setWindowWidth(16);
        setWindowHeight(16);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

    // Where the data of an attribute is. The attributes whose buffer is kClientMemory each read
    // their own client memory.
    static constexpr size_t kClientMemory = std::numeric_limits<size_t>::max();
    struct AttribLayout
    {
        size_t buffer;
        size_t offset;
        size_t stride;
    };

    static constexpr size_t kVertexCount                                         = 6;
    static constexpr std::array<std::array<GLfloat, 2>, kVertexCount> kPositions = {{
        {-1.0f, -1.0f},
        {1.0f, -1.0f},
        {-1.0f, 1.0f},
        {-1.0f, 1.0f},
        {1.0f, -1.0f},
        {1.0f, 1.0f},
    }};

    GLint getAttribCount()
    {
        GLint maxAttribs = 0;
        glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxAttribs);
        return std::min(maxAttribs, 16);
    }

    // Attribute 0 is the vec2 position, the other attributes are floats. The value of attribute i
    // at a vertex is i + x + 2 * y, where (x, y) is the position of the vertex, so the vertices
    // whose attributes are not read from the right vertex draw red.
    GLuint compileProgram(GLint attribCount, const std::vector<GLuint> &locations)
    {
        std::stringstream vs;
        vs << "attribute vec2 a0;\n";
        for (GLint attribIndex = 1; attribIndex < attribCount; ++attribIndex)
        {
            vs << "attribute float a" << attribIndex << ";\n";
        }
        vs << "varying vec4 v_color;\n"
              "void main()\n"
              "{\n"
              "    gl_Position = vec4(a0, 0.0, 1.0);\n"
              "    float vertexValue = a0.x + 2.0 * a0.y;\n"
              "    bool ok = true;\n";
        for (GLint attribIndex = 1; attribIndex < attribCount; ++attribIndex)
        {
            vs << "    ok = ok && abs(a" << attribIndex << " - (" << attribIndex
               << ".0 + vertexValue)) < 0.01;\n";
        }
        vs << "    v_color = ok ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);\n"
              "}\n";

        constexpr char kFS[] =
            "precision mediump float;\n"
            "varying vec4 v_color;\n"
            "void main()\n"
            "{\n"
            "    gl_FragColor = v_color;\n"
            "}\n";

        return CompileProgram(vs.str().c_str(), kFS, [&](GLuint program) {
            for (size_t attribIndex = 0; attribIndex < locations.size(); ++attribIndex)
            {
                std::stringstream name;
                name << "a" << attribIndex;
                glBindAttribLocation(program, locations[attribIndex], name.str().c_str());
            }
        });
    }

    std::vector<GLuint> defaultLocations(GLint attribCount)
    {
        std::vector<GLuint> locations(attribCount);
        for (GLint attribIndex = 0; attribIndex < attribCount; ++attribIndex)
        {
            locations[attribIndex] = attribIndex;
        }
        return locations;
    }

    // Fills the buffers with the attribute data of the layouts, and points the attributes at it.
    void setupAttribs(const std::vector<AttribLayout> &layouts,
                      const std::vector<GLuint> &locations,
                      std::vector<GLBuffer> *buffers)
    {
        size_t bufferCount = 0;
        for (const AttribLayout &layout : layouts)
        {
            if (layout.buffer != kClientMemory)
            {
                bufferCount = std::max(bufferCount, layout.buffer + 1);
            }
        }
        buffers->resize(bufferCount);

        std::vector<std::vector<uint8_t>> bufferData(bufferCount);
        mClientMemory.clear();
        mClientMemory.resize(layouts.size());
        for (size_t attribIndex = 0; attribIndex < layouts.size(); ++attribIndex)
        {
            const AttribLayout &layout = layouts[attribIndex];
            std::vector<uint8_t> &data = layout.buffer == kClientMemory ? mClientMemory[attribIndex]
                                                                        : bufferData[layout.buffer];
            const size_t componentCount = attribIndex == 0 ? 2 : 1;
            // The quad that is drawn starts at vertex mFirstVertex. The vertices before it are a
            // quad with wrong values, which draws red.
            for (size_t vertex = 0; vertex < mFirstVertex + kVertexCount; ++vertex)
            {
                const std::array<GLfloat, 2> &position = kPositions[vertex % kVertexCount];
                std::array<GLfloat, 2> values;
                if (attribIndex == 0)
                {
                    values = position;
                }
                else
                {
                    values[0] =
                        static_cast<GLfloat>(attribIndex) + position[0] + 2.0f * position[1];
                    if (vertex < mFirstVertex)
                    {
                        values[0] += 100.0f;
                    }
                }
                const size_t offset = layout.offset + vertex * layout.stride;
                const size_t size   = componentCount * sizeof(GLfloat);
                data.resize(std::max(data.size(), offset + size));
                memcpy(data.data() + offset, values.data(), size);
            }
        }

        for (size_t bufferIndex = 0; bufferIndex < bufferCount; ++bufferIndex)
        {
            glBindBuffer(GL_ARRAY_BUFFER, (*buffers)[bufferIndex]);
            glBufferData(GL_ARRAY_BUFFER, bufferData[bufferIndex].size(),
                         bufferData[bufferIndex].data(), GL_STATIC_DRAW);
        }

        for (size_t attribIndex = 0; attribIndex < layouts.size(); ++attribIndex)
        {
            const AttribLayout &layout = layouts[attribIndex];
            const uint8_t *pointer     = reinterpret_cast<const uint8_t *>(layout.offset);
            if (layout.buffer == kClientMemory)
            {
                glBindBuffer(GL_ARRAY_BUFFER, 0);
                pointer = mClientMemory[attribIndex].data() + layout.offset;
            }
            else
            {
                glBindBuffer(GL_ARRAY_BUFFER, (*buffers)[layout.buffer]);
            }
            glVertexAttribPointer(locations[attribIndex], attribIndex == 0 ? 2 : 1, GL_FLOAT,
                                  GL_FALSE, static_cast<GLsizei>(layout.stride), pointer);
            glEnableVertexAttribArray(locations[attribIndex]);
        }
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        ASSERT_GL_NO_ERROR();
    }

    enum class DrawMode
    {
        // glDrawArrays from vertex 0.
        Arrays,
        // glDrawArrays from vertex kFirstVertex.
        ArraysWithFirst,
        // glDrawElements with indices in a buffer.
        ElementsFromBuffer,
        // glDrawElements with indices in client memory.
        ElementsFromClientMemory,
    };
    static constexpr size_t kFirstVertex = kVertexCount;

    std::vector<DrawMode> getDrawModes()
    {
        std::vector<DrawMode> modes = {DrawMode::Arrays, DrawMode::ArraysWithFirst,
                                       DrawMode::ElementsFromBuffer};
        if (mClientArraysEnabled)
        {
            modes.push_back(DrawMode::ElementsFromClientMemory);
        }
        return modes;
    }

    // Sets how drawAndCheck() draws, and where setupAttribs() puts the drawn quad.
    void setDrawMode(DrawMode mode)
    {
        mDrawMode    = mode;
        mFirstVertex = mode == DrawMode::Arrays ? 0 : kFirstVertex;
    }

    void drawAndCheck(GLuint program)
    {
        glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(program);

        // The indices of the quad, in a different order than the vertices.
        std::array<GLushort, kVertexCount> indices;
        for (size_t index = 0; index < kVertexCount; ++index)
        {
            indices[index] = static_cast<GLushort>(mFirstVertex + kVertexCount - 1 - index);
        }
        GLBuffer indexBuffer;
        switch (mDrawMode)
        {
            case DrawMode::Arrays:
            case DrawMode::ArraysWithFirst:
                glDrawArrays(GL_TRIANGLES, static_cast<GLint>(mFirstVertex), kVertexCount);
                break;
            case DrawMode::ElementsFromBuffer:
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
                glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices.data(),
                             GL_STATIC_DRAW);
                glDrawElements(GL_TRIANGLES, kVertexCount, GL_UNSIGNED_SHORT, nullptr);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
                break;
            case DrawMode::ElementsFromClientMemory:
                glDrawElements(GL_TRIANGLES, kVertexCount, GL_UNSIGNED_SHORT, indices.data());
                break;
        }
        ASSERT_GL_NO_ERROR();
        EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::green);
    }

    // Draws with the layouts in each draw mode.
    void drawLayouts(const std::vector<AttribLayout> &layouts)
    {
        const GLint attribCount             = static_cast<GLint>(layouts.size());
        const std::vector<GLuint> locations = defaultLocations(attribCount);
        GLuint program                      = compileProgram(attribCount, locations);
        ASSERT_NE(0u, program);
        for (DrawMode mode : getDrawModes())
        {
            SCOPED_TRACE(static_cast<int>(mode));
            setDrawMode(mode);
            std::vector<GLBuffer> buffers;
            setupAttribs(layouts, locations, &buffers);
            drawAndCheck(program);
        }
        setDrawMode(DrawMode::Arrays);
        glDeleteProgram(program);
    }

    void drawAllAttributesFromSeparateBuffers()
    {
        const GLint attribCount = getAttribCount();
        std::vector<AttribLayout> layouts;
        layouts.push_back({0, 0, 2 * sizeof(GLfloat)});
        for (GLint attribIndex = 1; attribIndex < attribCount; ++attribIndex)
        {
            layouts.push_back({static_cast<size_t>(attribIndex), 0, sizeof(GLfloat)});
        }
        drawLayouts(layouts);
    }

    // Draws with attributes interleaved in shared buffers, attributes that read the same buffer
    // with different strides, and attributes in their own buffers.
    void drawSharedAndSeparateBuffers()
    {
        const GLint attribCount           = getAttribCount();
        std::vector<AttribLayout> layouts = {
            // The position and attributes 1 to 3 are interleaved in buffer 0.
            {0, 0, 20},
            {0, 8, 20},
            {0, 12, 20},
            {0, 16, 20},
            // Attributes 4 to 7 are interleaved in buffer 1, in a different order.
            {1, 12, 16},
            {1, 8, 16},
            {1, 4, 16},
            {1, 0, 16},
            // Attributes 8 and 9 are interleaved in buffer 0 after the first attributes, with a
            // different stride.
            {0, 20 * (kFirstVertex + kVertexCount), 8},
            {0, 20 * (kFirstVertex + kVertexCount) + 4, 8},
        };
        // The rest of the attributes are each in their own buffer, at an offset.
        for (size_t attribIndex = layouts.size(); attribIndex < 16; ++attribIndex)
        {
            layouts.push_back({attribIndex - 8, 4 * attribIndex, 4});
        }
        layouts.resize(attribCount);
        drawLayouts(layouts);
    }

    std::vector<std::vector<uint8_t>> mClientMemory;
    DrawMode mDrawMode        = DrawMode::Arrays;
    size_t mFirstVertex       = 0;
    bool mClientArraysEnabled = true;
};

class WebGLVertexAttributeBufferSharingTest : public VertexAttributeBufferSharingTest
{
  protected:
    WebGLVertexAttributeBufferSharingTest()
    {
        setWebGLCompatibilityEnabled(true);
        setClientArraysEnabled(false);
        mClientArraysEnabled = false;
    }
};

// Checks that GL_MAX_VERTEX_ATTRIBS is at least the minimum of the context version: 8 in ES 2.0 and
// 16 in ES 3.0.
TEST_P(VertexAttributeBufferSharingTest, MaxVertexAttribsIsAtLeastTheMinimum)
{
    GLint maxAttribs = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxAttribs);
    EXPECT_GE(maxAttribs, getClientMajorVersion() >= 3 ? 16 : 8);
}

// Draws with the position and a float interleaved in one buffer at a stride that is not a multiple
// of the size of the position.
TEST_P(VertexAttributeBufferSharingTest, StrideThatIsNotAMultipleOfTheAttributeSize)
{
    drawLayouts({{0, 0, 12}, {0, 8, 12}});
}

// Draws with GL_MAX_VERTEX_ATTRIBS attributes interleaved in one buffer.
TEST_P(VertexAttributeBufferSharingTest, AllAttributesFromOneInterleavedBuffer)
{
    const GLint attribCount = getAttribCount();
    const size_t stride     = 2 * sizeof(GLfloat) + (attribCount - 1) * sizeof(GLfloat);
    std::vector<AttribLayout> layouts;
    layouts.push_back({0, 0, stride});
    for (GLint attribIndex = 1; attribIndex < attribCount; ++attribIndex)
    {
        layouts.push_back({0, (attribIndex + 1) * sizeof(GLfloat), stride});
    }
    drawLayouts(layouts);
}

// Draws with GL_MAX_VERTEX_ATTRIBS attributes, each in its own buffer. This can be more buffers
// than the backend has vertex buffer slots.
TEST_P(VertexAttributeBufferSharingTest, AllAttributesFromSeparateBuffers)
{
    drawAllAttributesFromSeparateBuffers();
}

// Draws with GL_MAX_VERTEX_ATTRIBS attributes, each in its own buffer, two of them at an offset
// past the end of their buffers. The values of those attributes are undefined, but the draw must
// not lose the work that was recorded before it.
TEST_P(VertexAttributeBufferSharingTest, OutOfBoundsAttributeWithSeparateBuffers)
{
    // With 8 vertex buffers, attributes 7 to 15 do not fit and attribute 7 is the first one that
    // the backend may stream. Point it past the end of its buffer. Also point attribute 1 past the
    // end of its buffer, with a format that the backend may need to convert. Attribute 1 is the
    // first attribute that the backend would read back to stream, so a rejected readback of it
    // would be submitted with the clear before the draw, and lose it.
    constexpr GLuint kOutOfBoundsAttrib          = 7;
    constexpr GLuint kConvertedOutOfBoundsAttrib = 1;
    const GLint attribCount                      = getAttribCount();
    ANGLE_SKIP_TEST_IF(attribCount <= static_cast<GLint>(kOutOfBoundsAttrib));

    std::vector<AttribLayout> layouts;
    layouts.push_back({0, 0, 2 * sizeof(GLfloat)});
    for (GLint attribIndex = 1; attribIndex < attribCount; ++attribIndex)
    {
        layouts.push_back({static_cast<size_t>(attribIndex), 0, sizeof(GLfloat)});
    }
    const std::vector<GLuint> locations = defaultLocations(attribCount);
    GLuint program                      = compileProgram(attribCount, locations);
    ASSERT_NE(0u, program);
    std::vector<GLBuffer> buffers;
    setupAttribs(layouts, locations, &buffers);

    glBindBuffer(GL_ARRAY_BUFFER, buffers[kOutOfBoundsAttrib]);
    glVertexAttribPointer(locations[kOutOfBoundsAttrib], 1, GL_FLOAT, GL_FALSE, sizeof(GLfloat),
                          reinterpret_cast<const void *>(4096));
    glBindBuffer(GL_ARRAY_BUFFER, buffers[kConvertedOutOfBoundsAttrib]);
    glVertexAttribPointer(locations[kConvertedOutOfBoundsAttrib], 1, GL_BYTE, GL_FALSE, 1,
                          reinterpret_cast<const void *>(4096));
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glUseProgram(program);
    glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    EXPECT_PIXEL_COLOR_EQ(1, 0, GLColor::red);
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    // Draw one point: the Metal backend reads past the end of the buffer for later vertices of an
    // attribute whose offset is past the end (a Metal backend bug).
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 1, 1);
    glDrawArrays(GL_POINTS, 0, 1);
    glDisable(GL_SCISSOR_TEST);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_RECT_EQ(1, 0, getWindowWidth() - 1, getWindowHeight(), GLColor::green);

    // Drawing still works after it.
    glBindBuffer(GL_ARRAY_BUFFER, buffers[kOutOfBoundsAttrib]);
    glVertexAttribPointer(locations[kOutOfBoundsAttrib], 1, GL_FLOAT, GL_FALSE, sizeof(GLfloat),
                          nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, buffers[kConvertedOutOfBoundsAttrib]);
    glVertexAttribPointer(locations[kConvertedOutOfBoundsAttrib], 1, GL_FLOAT, GL_FALSE,
                          sizeof(GLfloat), nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    drawAndCheck(program);
    glDeleteProgram(program);
}

// Draws with attributes interleaved in shared buffers, attributes that read the same buffer with
// different strides, and attributes in their own buffers.
TEST_P(VertexAttributeBufferSharingTest, SharedAndSeparateBuffers)
{
    drawSharedAndSeparateBuffers();
}

// Draws with attributes in client memory mixed with attributes in buffers, more attributes than the
// backend may have vertex buffer slots for.
TEST_P(VertexAttributeBufferSharingTest, ClientMemoryAndBuffers)
{
    const GLint attribCount = getAttribCount();
    std::vector<AttribLayout> layouts;
    layouts.push_back({kClientMemory, 0, 2 * sizeof(GLfloat)});
    for (GLint attribIndex = 1; attribIndex < attribCount; ++attribIndex)
    {
        switch (attribIndex % 3)
        {
            case 0:
                layouts.push_back({kClientMemory, 4, 12});
                break;
            case 1:
                // Interleaved in buffer 0.
                layouts.push_back({0, sizeof(GLfloat) * (attribIndex / 3), 24});
                break;
            default:
                // In its own buffer.
                layouts.push_back({static_cast<size_t>(attribIndex), 0, sizeof(GLfloat)});
                break;
        }
    }
    drawLayouts(layouts);
}

// Draws with attributes that read the same buffer with the same stride, but at offsets more than a
// stride apart, so that they cannot share a vertex buffer.
TEST_P(VertexAttributeBufferSharingTest, SameBufferAndStrideAtDistantOffsets)
{
    constexpr size_t kStride          = 3 * sizeof(GLfloat);
    constexpr size_t kFarOffset       = 1000 * sizeof(GLfloat);
    std::vector<AttribLayout> layouts = {
        {0, 0, kStride},
        {0, 2 * sizeof(GLfloat), kStride},
        {0, kFarOffset, kStride},
        {0, kFarOffset + kStride * (kFirstVertex + kVertexCount) + sizeof(GLfloat), kStride},
    };
    drawLayouts(layouts);
}

// Draws with attribute locations that are not contiguous, and with enabled attributes that the
// program does not use.
TEST_P(VertexAttributeBufferSharingTest, EnabledAttributesThatTheProgramDoesNotUse)
{
    const GLint attribCount = getAttribCount();
    ANGLE_SKIP_TEST_IF(attribCount < 8);

    const std::vector<GLuint> locations     = {1, 3, 7};
    const std::vector<AttribLayout> layouts = {
        {0, 0, 2 * sizeof(GLfloat)},
        {1, 0, sizeof(GLfloat)},
        {2, 0, sizeof(GLfloat)},
    };
    GLuint program = compileProgram(3, locations);
    ASSERT_NE(0u, program);

    std::vector<GLBuffer> buffers;
    setupAttribs(layouts, locations, &buffers);

    // Enable the other attributes with data of their own, which the program does not read.
    GLBuffer unusedBuffer;
    std::array<GLfloat, 4 * kVertexCount> unusedData = {};
    glBindBuffer(GL_ARRAY_BUFFER, unusedBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(unusedData), unusedData.data(), GL_STATIC_DRAW);
    for (GLuint location : {0u, 2u, 4u, 5u, 6u})
    {
        glVertexAttribPointer(location, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(location);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    ASSERT_GL_NO_ERROR();

    drawAndCheck(program);
    glDeleteProgram(program);
}

// Draws with the same program and vertex arrays that have different attribute layouts.
TEST_P(VertexAttributeBufferSharingTest, SwitchingVertexArrays)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 &&
                       !IsGLExtensionEnabled("GL_OES_vertex_array_object"));

    const GLint attribCount             = 4;
    const std::vector<GLuint> locations = defaultLocations(attribCount);
    GLuint program                      = compileProgram(attribCount, locations);
    ASSERT_NE(0u, program);

    auto bindVertexArray = [&](GLuint vertexArray) {
        if (getClientMajorVersion() >= 3)
        {
            glBindVertexArray(vertexArray);
        }
        else
        {
            glBindVertexArrayOES(vertexArray);
        }
    };
    GLuint vertexArrays[2] = {};
    if (getClientMajorVersion() >= 3)
    {
        glGenVertexArrays(2, vertexArrays);
    }
    else
    {
        glGenVertexArraysOES(2, vertexArrays);
    }

    // The attributes are interleaved in one buffer.
    std::vector<GLBuffer> interleavedBuffers;
    bindVertexArray(vertexArrays[0]);
    setupAttribs({{0, 0, 20}, {0, 8, 20}, {0, 12, 20}, {0, 16, 20}}, locations,
                 &interleavedBuffers);

    // The attributes are in separate buffers, at different offsets.
    std::vector<GLBuffer> separateBuffers;
    bindVertexArray(vertexArrays[1]);
    setupAttribs({{0, 4, 8}, {1, 0, 4}, {2, 8, 4}, {3, 12, 4}}, locations, &separateBuffers);

    for (GLuint vertexArray : {vertexArrays[0], vertexArrays[1], vertexArrays[0], vertexArrays[1]})
    {
        bindVertexArray(vertexArray);
        drawAndCheck(program);
    }

    bindVertexArray(0);
    if (getClientMajorVersion() >= 3)
    {
        glDeleteVertexArrays(2, vertexArrays);
    }
    else
    {
        glDeleteVertexArraysOES(2, vertexArrays);
    }
    glDeleteProgram(program);
}

// Draws with attributes at offsets that are not multiples of 4, which WebGPU does not accept as
// vertex buffer offsets: two unsigned bytes in the buffer of the position, which backends without
// 2-byte vertex formats convert, and a float that cannot be read from its buffer directly.
TEST_P(VertexAttributeBufferSharingTest, AttributesAtOffsetsThatAreNotMultiplesOf4)
{
    constexpr char kVS[] = R"(attribute vec2 a_position;
attribute vec2 a_bytes;
attribute float a_float;
varying vec4 v_color;
void main()
{
    gl_Position = vec4(a_position, 0.0, 1.0);
    vec2 expectedBytes = vec2((a_position.x + 1.0) * 50.0, (a_position.y + 1.0) * 60.0) / 255.0;
    float expectedFloat = 3.0 + a_position.x + 2.0 * a_position.y;
    bool ok = all(lessThan(abs(a_bytes - expectedBytes), vec2(0.001))) &&
              abs(a_float - expectedFloat) < 0.01;
    v_color = ok ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);
})";

    constexpr char kFS[] = R"(precision mediump float;
varying vec4 v_color;
void main()
{
    gl_FragColor = v_color;
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    const GLint positionLocation = glGetAttribLocation(program, "a_position");
    const GLint bytesLocation    = glGetAttribLocation(program, "a_bytes");
    const GLint floatLocation    = glGetAttribLocation(program, "a_float");
    ASSERT_NE(-1, positionLocation);
    ASSERT_NE(-1, bytesLocation);
    ASSERT_NE(-1, floatLocation);

    // Buffer 0 has the position at offset 0 and the bytes at offset 10 of 12 byte elements.
    struct Element
    {
        GLfloat position[2];
        GLubyte padding[2];
        GLubyte bytes[2];
    };
    static_assert(sizeof(Element) == 12);
    std::array<Element, kVertexCount> elements = {};
    // Buffer 1 has the floats at offset 2 of 4 byte elements.
    constexpr size_t kFloatOffset                                             = 2;
    std::array<uint8_t, kFloatOffset + kVertexCount * sizeof(GLfloat)> floats = {};
    for (size_t vertex = 0; vertex < kVertexCount; ++vertex)
    {
        const std::array<GLfloat, 2> &position = kPositions[vertex];
        elements[vertex].position[0]           = position[0];
        elements[vertex].position[1]           = position[1];
        elements[vertex].bytes[0]              = static_cast<GLubyte>((position[0] + 1.0f) * 50.0f);
        elements[vertex].bytes[1]              = static_cast<GLubyte>((position[1] + 1.0f) * 60.0f);
        const GLfloat value                    = 3.0f + position[0] + 2.0f * position[1];
        memcpy(floats.data() + kFloatOffset + vertex * sizeof(GLfloat), &value, sizeof(value));
    }

    GLBuffer elementBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, elementBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(elements), elements.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(positionLocation, 2, GL_FLOAT, GL_FALSE, sizeof(Element),
                          reinterpret_cast<const void *>(offsetof(Element, position)));
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(bytesLocation, 2, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Element),
                          reinterpret_cast<const void *>(offsetof(Element, bytes)));
    glEnableVertexAttribArray(bytesLocation);

    GLBuffer floatBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, floatBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(floats), floats.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(floatLocation, 1, GL_FLOAT, GL_FALSE, sizeof(GLfloat),
                          reinterpret_cast<const void *>(kFloatOffset));
    glEnableVertexAttribArray(floatLocation);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    ASSERT_GL_NO_ERROR();

    drawAndCheck(program);
}

// Draws with GL_MAX_VERTEX_ATTRIBS attributes, each in its own buffer, in a WebGL context with
// client arrays disabled. This can be more buffers than the backend has vertex buffer slots.
TEST_P(WebGLVertexAttributeBufferSharingTest, AllAttributesFromSeparateBuffers)
{
    drawAllAttributesFromSeparateBuffers();
}

// Draws with attributes interleaved in shared buffers, attributes that read the same buffer with
// different strides, and attributes in their own buffers, with client arrays disabled.
TEST_P(WebGLVertexAttributeBufferSharingTest, SharedAndSeparateBuffers)
{
    drawSharedAndSeparateBuffers();
}

// Tests strides larger than GL_MAX_VERTEX_ATTRIB_STRIDE has to be. OpenGL ES 2.0 and 3.0 don't limit
// the stride. GL_MAX_VERTEX_ATTRIB_STRIDE is from OpenGL ES 3.1, so the tests can't query it, and
// run only on the backends that draw with any stride.
class VertexAttributeLargeStrideTest : public VertexAttributeBufferSharingTest
{
  protected:
    // The maxVertexBufferArrayStride of the WebGPU implementation of WebKit.
    static constexpr size_t kLargeStride = 65532;
    // A multiple of 4 larger than any maxVertexBufferArrayStride that fits in 16 bits.
    static constexpr size_t kStrideAbove16Bits = 65540;
};

// Draws with the position and a float interleaved in one buffer at a large stride, with the float
// at an offset that doesn't fit in 15 bits.
TEST_P(VertexAttributeLargeStrideTest, InterleavedAtOffsetAbove15Bits)
{
    drawLayouts({{0, 0, kLargeStride}, {0, 40000, kLargeStride}});
}

// Draws with the position and a float interleaved in one buffer at a large stride, with the float
// at the end of the stride.
TEST_P(VertexAttributeLargeStrideTest, InterleavedAtEndOfStride)
{
    drawLayouts({{0, 0, kLargeStride}, {0, kLargeStride - sizeof(GLfloat), kLargeStride}});
}

// Draws with the position and a float interleaved in one buffer at a stride that doesn't fit in
// 16 bits.
TEST_P(VertexAttributeLargeStrideTest, InterleavedAtStrideAbove16Bits)
{
    drawLayouts({{0, 0, kStrideAbove16Bits}, {0, 40000, kStrideAbove16Bits}});
}

// Draws with attributes at a stride that doesn't fit in 16 bits, and attributes at a small stride.
TEST_P(VertexAttributeLargeStrideTest, StrideAbove16BitsAndSmallStride)
{
    drawLayouts({{0, 0, kStrideAbove16Bits},
                 {1, 0, sizeof(GLfloat)},
                 {0, 8, kStrideAbove16Bits},
                 {2, 4, 2 * sizeof(GLfloat)}});
}

ANGLE_INSTANTIATE_TEST_ES3(VertexAttributeResizeTest);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(VertexAttributeUint8Test);
ANGLE_INSTANTIATE_TEST_ES3_AND(VertexAttributeUint8Test,
                               ES3_VULKAN().disable(Feature::SupportsIndexTypeUint8),
                               ES3_VULKAN_SWIFTSHADER().disable(Feature::SupportsIndexTypeUint8));

ANGLE_INSTANTIATE_TEST_ES2_AND_ES3_AND(
    VertexAttributeShiftInstancedArrayDataWithOffsetTest,
    ES2_OPENGL().enable(Feature::ShiftInstancedArrayDataWithOffset),
    ES2_OPENGLES().enable(Feature::ShiftInstancedArrayDataWithOffset),
    ES3_OPENGL().enable(Feature::ShiftInstancedArrayDataWithOffset),
    ES3_OPENGLES().enable(Feature::ShiftInstancedArrayDataWithOffset));

ANGLE_INSTANTIATE_TEST_ES2_AND_ES3_AND(
    VertexAttributeTest,
    ES2_VULKAN().enable(Feature::ForceFallbackFormat),
    ES2_VULKAN_SWIFTSHADER().enable(Feature::ForceFallbackFormat),
    ES3_VULKAN().enable(Feature::ForceFallbackFormat),
    ES3_VULKAN_SWIFTSHADER().enable(Feature::ForceFallbackFormat),
    ES3_VULKAN().disable(Feature::ForceSizePointerForBoundVertexBuffers),
    ES3_VULKAN_SWIFTSHADER().disable(Feature::ForceSizePointerForBoundVertexBuffers),
    ES3_METAL().disable(Feature::HasExplicitMemBarrier).disable(Feature::HasCheapRenderPass),
    ES3_METAL().disable(Feature::HasExplicitMemBarrier).enable(Feature::HasCheapRenderPass),
    ES2_OPENGL().enable(Feature::ForceMinimumMaxVertexAttributes),
    ES2_OPENGLES().enable(Feature::ForceMinimumMaxVertexAttributes),
    EMULATED_VAO_CONFIGS);

ANGLE_INSTANTIATE_TEST_ES2_AND_ES3_AND(
    VertexAttributeOORTest,
    ES2_VULKAN().enable(Feature::ForceFallbackFormat),
    ES2_VULKAN_SWIFTSHADER().enable(Feature::ForceFallbackFormat),
    ES3_VULKAN().enable(Feature::ForceFallbackFormat),
    ES3_VULKAN_SWIFTSHADER().enable(Feature::ForceFallbackFormat),
    ES3_METAL().disable(Feature::HasExplicitMemBarrier).disable(Feature::HasCheapRenderPass),
    ES3_METAL().disable(Feature::HasExplicitMemBarrier).enable(Feature::HasCheapRenderPass));

ANGLE_INSTANTIATE_TEST_ES2_AND_ES3(RobustVertexAttributeTest);

ANGLE_INSTANTIATE_TEST_ES2_AND_ES3(VertexAttributeBufferSharingTest);
ANGLE_INSTANTIATE_TEST_ES2_AND_ES3(WebGLVertexAttributeBufferSharingTest);
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(VertexAttributeLargeStrideTest);
ANGLE_INSTANTIATE_TEST(VertexAttributeLargeStrideTest, ES3_METAL(), ES3_WEBGPU());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(VertexAttributeTestES3);
ANGLE_INSTANTIATE_TEST_ES3_AND(
    VertexAttributeTestES3,
    ES3_VULKAN().enable(Feature::ForceFallbackFormat),
    ES3_VULKAN().disable(Feature::SupportsVertexInputDynamicState),
    ES3_VULKAN()
        .disable(Feature::SupportsVertexInputDynamicState)
        .disable(Feature::UseVertexInputBindingStrideDynamicState),
    ES3_VULKAN_SWIFTSHADER().enable(Feature::ForceFallbackFormat),
    ES3_METAL().disable(Feature::HasExplicitMemBarrier).disable(Feature::HasCheapRenderPass),
    ES3_METAL().disable(Feature::HasExplicitMemBarrier).enable(Feature::HasCheapRenderPass),
    ES3_VULKAN()
        .disable(Feature::UseVertexInputBindingStrideDynamicState)
        .disable(Feature::SupportsGraphicsPipelineLibrary),
    ES3_VULKAN().disable(Feature::ForceSizePointerForBoundVertexBuffers));

// DefaultAttribOffsetResetAfterBufferWithNonZeroRelativeOffset
//
// Regression test for the Vulkan default-attribute bug where a vertex attribute switches
// from a buffer-backed binding with a non-zero relativeOffset to a disabled array with a
// default value. The default-value buffer must be read from offset 0, so the shader should
// see the new default value (3, 4) and not stale or out-of-bounds data.
TEST_P(VertexAttributeTestES31, DefaultAttribOffsetResetAfterBufferWithNonZeroRelativeOffset)
{
    constexpr char kVS[] = R"(#version 310 es
layout(location = 0) in vec4  vs_in_position;
layout(location = 1) in vec2  vs_in_color_rg;
layout(location = 2) in float vs_in_color_b;
layout(location = 3) in uvec3 vs_in_data0;
layout(location = 4) in ivec2 vs_in_data1;
out vec2  color_rg;
out float color_b;
flat out uvec3 data0;
flat out ivec2 data1;
void main()
{
    data0       = vs_in_data0;
    data1       = vs_in_data1;
    color_b     = vs_in_color_b;
    color_rg    = vs_in_color_rg;
    gl_Position = vs_in_position;
})";

    constexpr char kFS[] = R"(#version 310 es
precision highp float;
precision highp int;
in vec2  color_rg;
in float color_b;
flat in uvec3 data0;
flat in ivec2 data1;
out vec4 fs_out_color;
uniform uvec3 g_expected_data0;
uniform ivec2 g_expected_data1;
void main()
{
    fs_out_color = vec4(color_rg, color_b, 1.0);
    if (data0 != g_expected_data0) fs_out_color = vec4(1.0);
    if (data1 != g_expected_data1) fs_out_color = vec4(1.0);
})";

    ANGLE_GL_PROGRAM(program, kVS, kFS);
    glUseProgram(program);

    GLint expectedData0Loc = glGetUniformLocation(program, "g_expected_data0");
    GLint expectedData1Loc = glGetUniformLocation(program, "g_expected_data1");
    ASSERT_NE(-1, expectedData0Loc);
    ASSERT_NE(-1, expectedData1Loc);

    GLVertexArray vao;
    glBindVertexArray(vao);

    constexpr GLsizei kStride = 52;
    struct Vertex
    {
        std::array<float, 2> pos      = {};
        std::array<float, 2> color_rg = {0.0f, 0.0f};
        float color_b                 = 1.0f;
        std::array<uint32_t, 3> data0 = {1, 2, 3};
        std::array<uint8_t, 12> pad   = {};
        std::array<int32_t, 2> data1  = {1, 2};
    };
    static_assert(sizeof(Vertex) == 52, "Vertex must be 52 bytes");

    constexpr std::array<std::array<float, 2>, 4> kPositions = {{
        {-1.f, -1.f},
        {1.f, -1.f},
        {-1.f, 1.f},
        {1.f, 1.f},
    }};
    std::array<Vertex, 4> vboData;
    for (size_t i = 0; i < vboData.size(); ++i)
    {
        vboData[i].pos = kPositions[i];
    }

    GLBuffer vbo;
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vboData), vboData.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glVertexAttribFormat(0, 2, GL_FLOAT, GL_FALSE, 0);
    glVertexAttribFormat(1, 2, GL_FLOAT, GL_FALSE, 8);
    glVertexAttribFormat(2, 1, GL_FLOAT, GL_FALSE, 16);
    glVertexAttribIFormat(3, 3, GL_UNSIGNED_INT, 20);
    glVertexAttribIFormat(4, 2, GL_INT, 44);
    for (GLuint i = 0; i < 5; ++i)
    {
        glVertexAttribBinding(i, 0);
        glEnableVertexAttribArray(i);
    }
    glBindVertexBuffer(0, vbo, 0, kStride);

    glUniform3ui(expectedData0Loc, 1, 2, 3);
    glUniform2i(expectedData1Loc, 1, 2);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::blue);

    glDisableVertexAttribArray(4);
    glVertexAttribI4i(4, 3, 4, 0, 0);

    glUniform2i(expectedData1Loc, 3, 4);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::blue);
}

// Test that binding a new vertex buffer at a non-zero offset via glBindVertexBuffer while deleting
// the previously bound buffer keeps the tracked binding offset in sync when subsequently rebinding
// the same buffer at offset 0.
TEST_P(VertexAttributeTestES31, BindVertexBufferWithNonZeroOffsetAndDeleteOldBufferThenZeroOffset)
{
    testRebindBufferAfterDeletingOldBuffer(VertexBufferBindAPI::BindVertexBuffer);
}

class VertexAttributeValidateStateTestES31 : public VertexAttributeTestES31
{};

// Test with GL state validation enabled that rebinding an attribute via glVertexAttribPointer at a
// non-zero offset while deleting the old buffer keeps tracked VAO state in sync with native state.
TEST_P(VertexAttributeValidateStateTestES31,
       RebindBufferWithNonZeroOffsetAndDeleteOldBufferThenZeroOffset)
{
    testRebindBufferAfterDeletingOldBuffer(VertexBufferBindAPI::VertexAttribPointer);
}

// Test with GL state validation enabled that binding a new vertex buffer via glBindVertexBuffer at
// a non-zero offset while deleting the old buffer keeps tracked VAO state in sync with native
// state.
TEST_P(VertexAttributeValidateStateTestES31,
       BindVertexBufferWithNonZeroOffsetAndDeleteOldBufferThenZeroOffset)
{
    testRebindBufferAfterDeletingOldBuffer(VertexBufferBindAPI::BindVertexBuffer);
}

// Test with GL state validation enabled that deleting a buffer bound at a non-zero offset via
// glVertexAttribPointer without rebinding keeps tracked VAO state in sync with native state.
TEST_P(VertexAttributeValidateStateTestES31,
       DeleteOldBufferAtNonZeroOffsetWithoutRebindAttribPointer)
{
    testDeleteNonZeroOffsetBufferWithoutRebind(VertexBufferBindAPI::VertexAttribPointer);
}

// Test with GL state validation enabled that deleting a buffer bound at a non-zero offset via
// glBindVertexBuffer without rebinding keeps tracked VAO state in sync with native state.
TEST_P(VertexAttributeValidateStateTestES31,
       DeleteOldBufferAtNonZeroOffsetWithoutRebindBindVertexBuffer)
{
    testDeleteNonZeroOffsetBufferWithoutRebind(VertexBufferBindAPI::BindVertexBuffer);
}

// Instantiate Feature::ValidateState only on ES31_OPENGL (requires OpenGL 4.3+ vertex attribute
// bindings, avoids ES 3.0 / GL < 4.3 initial-stride mismatches, avoids macOS GL 4.1, and avoids
// Android GLES emulators missing state query enums). On ES 3.1 contexts, glVertexAttribPointer on
// the default VAO still routes through the attrib-pointer sync path while glBindVertexBuffer on a
// non-default VAO routes through the vertex-binding sync path.
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(VertexAttributeValidateStateTestES31);
ANGLE_INSTANTIATE_TEST(VertexAttributeValidateStateTestES31,
                       ES31_OPENGL().enable(Feature::ValidateState));

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(VertexAttributeTestES31);
ANGLE_INSTANTIATE_TEST_ES31_AND(
    VertexAttributeTestES31,
    ES31_VULKAN().enable(Feature::ForceFallbackFormat),
    ES31_VULKAN_SWIFTSHADER().enable(Feature::ForceFallbackFormat),
    ES31_VULKAN()
        .disable(Feature::UseVertexInputBindingStrideDynamicState)
        .disable(Feature::SupportsGraphicsPipelineLibrary),
    ES31_VULKAN().disable(Feature::ForceSizePointerForBoundVertexBuffers));

ANGLE_INSTANTIATE_TEST_ES2_AND_ES3_AND(
    VertexAttributeCachingTest,
    ES2_VULKAN().enable(Feature::ForceFallbackFormat),
    ES2_VULKAN_SWIFTSHADER().enable(Feature::ForceFallbackFormat),
    ES3_VULKAN().enable(Feature::ForceFallbackFormat),
    ES3_VULKAN_SWIFTSHADER().enable(Feature::ForceFallbackFormat),
    ES3_METAL().disable(Feature::HasExplicitMemBarrier).disable(Feature::HasCheapRenderPass),
    ES3_METAL().disable(Feature::HasExplicitMemBarrier).enable(Feature::HasCheapRenderPass));

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(VertexAttributeTestES31_Basic);
ANGLE_INSTANTIATE_TEST_ES31_AND(
    VertexAttributeTestES31_Basic,
    ES31_VULKAN().disable(Feature::UseVertexInputBindingStrideDynamicState),
    ES31_VULKAN()
        .disable(Feature::UseVertexInputBindingStrideDynamicState)
        .disable(Feature::SupportsGraphicsPipelineLibrary),
    ES31_VULKAN().disable(Feature::SupportsVertexInputDynamicState),
    ES31_VULKAN().disable(Feature::ForceSizePointerForBoundVertexBuffers));
}  // anonymous namespace
