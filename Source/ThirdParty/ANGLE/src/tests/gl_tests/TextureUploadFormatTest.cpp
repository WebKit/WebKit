//
// Copyright 2015 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// TextureUploadFormatTest.cpp:
//   Test all texture unpack/upload formats for sampling correctness.
//

#include <algorithm>

#include "common/gl_enum_utils.h"
#include "common/mathutil.h"
#include "common/span.h"
#include "image_util/copyimage.h"
#include "image_util/imageformats.h"
#include "test_utils/ANGLETest.h"
#include "test_utils/gl_raii.h"
#include "util/shader_utils.h"

using namespace angle;

namespace
{
enum class UploadSource
{
    ClientMemory,
    PBO,
};

class TextureUploadFormatTest : public ANGLETest<>
{
  protected:
    void TestAll(UploadSource uploadSource);
};

class TextureUploadFormatTest_ES3 : public TextureUploadFormatTest
{};

struct TexFormat final
{
    GLenum internalFormat;
    GLenum unpackFormat;
    GLenum unpackType;

    TexFormat() = delete;
    TexFormat(GLenum internalFormat, GLenum unpackFormat, GLenum unpackType)
        : internalFormat(internalFormat), unpackFormat(unpackFormat), unpackType(unpackType)
    {}

    uint8_t bytesPerPixel() const
    {
        uint8_t bytesPerChannel;
        switch (unpackType)
        {
            case GL_UNSIGNED_SHORT_5_6_5:
            case GL_UNSIGNED_SHORT_4_4_4_4:
            case GL_UNSIGNED_SHORT_5_5_5_1:
                return 2;

            case GL_UNSIGNED_INT_2_10_10_10_REV:
            case GL_UNSIGNED_INT_24_8:
            case GL_UNSIGNED_INT_10F_11F_11F_REV:
            case GL_UNSIGNED_INT_5_9_9_9_REV:
                return 4;

            case GL_FLOAT_32_UNSIGNED_INT_24_8_REV:
                return 8;

            case GL_UNSIGNED_BYTE:
            case GL_BYTE:
                bytesPerChannel = 1;
                break;

            case GL_UNSIGNED_SHORT:
            case GL_SHORT:
            case GL_HALF_FLOAT:
            case GL_HALF_FLOAT_OES:
                bytesPerChannel = 2;
                break;

            case GL_UNSIGNED_INT:
            case GL_INT:
            case GL_FLOAT:
                bytesPerChannel = 4;
                break;

            default:
                assert(false);
                return 0;
        }

        switch (unpackFormat)
        {
            case GL_RGBA:
            case GL_RGBA_INTEGER:
                return bytesPerChannel * 4;

            case GL_RGB:
            case GL_RGB_INTEGER:
                return bytesPerChannel * 3;

            case GL_RG:
            case GL_RG_INTEGER:
            case GL_LUMINANCE_ALPHA:
                return bytesPerChannel * 2;

            case GL_RED:
            case GL_RED_INTEGER:
            case GL_LUMINANCE:
            case GL_ALPHA:
            case GL_DEPTH_COMPONENT:
                return bytesPerChannel * 1;

            default:
                assert(false);
                return 0;
        }
    }
};

template <const uint8_t bits>
constexpr uint32_t EncodeNormUint(const float val)
{
    return static_cast<uint32_t>(val * static_cast<float>(UINT32_MAX >> (32 - bits)) +
                                 0.5f);  // round-half-up
}

}  // anonymous namespace

namespace
{

template <typename DestT, typename SrcT, size_t SrcN>
void ZeroAndCopy(DestT &dest, const SrcT (&src)[SrcN])
{
    dest.fill(0);
    Span(dest).copy_prefix_from(as_byte_span(src));
}

std::string EnumStr(const GLenum v)
{
    std::stringstream ret;
    ret << "0x" << std::hex << v;
    return ret.str();
}

template <typename ColorT, typename DestT>
void EncodeThenZeroAndCopy(DestT &dest, Span<const float, 4> srcVals)
{
    ColorF srcValsF(srcVals[0], srcVals[1], srcVals[2], srcVals[3]);

    ColorT encoded;
    ColorT::writeColor(&encoded, &srcValsF);

    dest.fill(0);
    Span(dest).copy_prefix_from(byte_span_from_ref(encoded));
}
}  // anonymous namespace

// Upload (1,2,5,3) to integer formats, and (1,2,5,3)/8.0 to float formats.
// Draw a point into a 1x1 renderbuffer and readback the result for comparison with expectations.
// Test all internalFormat/unpackFormat/unpackType combinations from ES3.0.
void TextureUploadFormatTest::TestAll(UploadSource uploadSource)
{
    constexpr char kVertShaderES2[]     = R"(
        void main()
        {
            gl_PointSize = 1.0;
            gl_Position = vec4(0, 0, 0, 1);
        })";
    constexpr char kFragShader_Floats[] = R"(
        precision mediump float;
        uniform sampler2D uTex;

        void main()
        {
            gl_FragColor = texture2D(uTex, vec2(0,0));
        })";
    ANGLE_GL_PROGRAM(floatsProg, kVertShaderES2, kFragShader_Floats);

    glDisable(GL_DITHER);

    ASSERT_GL_NO_ERROR();

    // Create the 1x1 framebuffer

    GLRenderbuffer backbufferRB;
    glBindRenderbuffer(GL_RENDERBUFFER, backbufferRB);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 1, 1);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    GLFramebuffer backbufferFB;
    glBindFramebuffer(GL_FRAMEBUFFER, backbufferFB);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, backbufferRB);
    ASSERT_GL_NO_ERROR();
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glViewport(0, 0, 1, 1);

    // Create and bind our test texture

    GLTexture testTex;
    glBindTexture(GL_TEXTURE_2D, testTex);
    // Must be nearest because some texture formats aren't filterable!
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    ASSERT_GL_NO_ERROR();

    // Initialize our test variables

    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    const bool hasSubrectUploads = !glGetError();

    constexpr uint8_t srcIntVals[4] = {1u, 2u, 5u, 3u};
    constexpr float srcVals[4] = {srcIntVals[0] / 8.0f, srcIntVals[1] / 8.0f, srcIntVals[2] / 8.0f,
                                  srcIntVals[3] / 8.0f};
    constexpr uint8_t refVals[4] = {static_cast<uint8_t>(EncodeNormUint<8>(srcVals[0])),
                                    static_cast<uint8_t>(EncodeNormUint<8>(srcVals[1])),
                                    static_cast<uint8_t>(EncodeNormUint<8>(srcVals[2])),
                                    static_cast<uint8_t>(EncodeNormUint<8>(srcVals[3]))};

    // Test a format with the specified data

    const auto fnTestData = [&](const TexFormat &format, const void *const data, const GLColor &err,
                                const char *const info) {
        ASSERT_GL_NO_ERROR();
        glTexImage2D(GL_TEXTURE_2D, 0, format.internalFormat, 1, 1, 0, format.unpackFormat,
                     format.unpackType, data);
        const auto uploadErr = glGetError();
        if (uploadErr)  // Format might not be supported. (e.g. on ES2)
            return;

        glClearColor(1, 0, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_POINTS, 0, 1);

        const auto actual = ReadColor(0, 0);

        GLColor expected;
        std::optional<GLColor> alternativeExpected;
        switch (format.unpackFormat)
        {
            case GL_RGBA:
            case GL_RGBA_INTEGER:
                expected = {refVals[0], refVals[1], refVals[2], refVals[3]};
                break;
            case GL_RGB:
                expected = {refVals[0], refVals[1], refVals[2], 255};
                break;
            case GL_RG:
                expected = {refVals[0], refVals[1], 0, 255};
                break;
            case GL_DEPTH_COMPONENT:
            case GL_DEPTH_STENCIL:
                expected = {refVals[0], 0, 0, 255};
                // The green and blue channels are undefined. Some backends treat these textures are
                // luminance while others return 0 in g/b channels.
                alternativeExpected = {refVals[0], refVals[0], refVals[0], 255};
                break;
            case GL_RED:
                expected = {refVals[0], 0, 0, 255};
                break;

            case GL_RGB_INTEGER:
                expected = {refVals[0], refVals[1], refVals[2], refVals[0]};
                break;
            case GL_RG_INTEGER:
                expected = {refVals[0], refVals[1], 0, refVals[0]};
                break;
            case GL_RED_INTEGER:
                expected = {refVals[0], 0, 0, refVals[0]};
                break;

            case GL_LUMINANCE_ALPHA:
                expected = {refVals[0], refVals[0], refVals[0], refVals[1]};
                break;
            case GL_LUMINANCE:
                expected = {refVals[0], refVals[0], refVals[0], 255};
                break;
            case GL_ALPHA:
                expected = {0, 0, 0, refVals[0]};
                break;

            default:
                assert(false);
        }

        ASSERT_GL_NO_ERROR();
        auto result = actual.ExpectNear(expected, err);
        if (!result && alternativeExpected.has_value())
        {
            result = actual.ExpectNear(*alternativeExpected, err);
        }
        EXPECT_TRUE(result) << " [" << EnumStr(format.internalFormat) << "/"
                            << EnumStr(format.unpackFormat) << "/" << EnumStr(format.unpackType)
                            << " " << info << "]";
    };

    // Provide buffers for test data, and a func to run the test on both the data directly, and on
    // a basic subrect selection to ensure pixel byte size is calculated correctly.
    // Possible todo here is to add tests to ensure stride calculation.

    std::array<uint8_t, sizeof(float) * 4> srcBuffer;

    std::array<uint8_t, srcBuffer.size() * 2> subrectBuffer;

    GLBuffer pboBuffer;
    const bool usePBO = uploadSource == UploadSource::PBO;
    if (usePBO)
    {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pboBuffer);
        glBufferData(GL_PIXEL_UNPACK_BUFFER, subrectBuffer.size(), nullptr, GL_DYNAMIC_DRAW);
    }

    const auto fnTest = [&](const TexFormat &format, const GLColor &err) {
        if (usePBO)
        {
            glBufferSubData(GL_PIXEL_UNPACK_BUFFER, 0, srcBuffer.size(), srcBuffer.data());
            fnTestData(format, nullptr, err, "simple");
        }
        else
        {
            fnTestData(format, srcBuffer.data(), err, "simple");
        }

        if (!hasSubrectUploads)
            return;

        const auto bytesPerPixel = format.bytesPerPixel();

        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 1);

        subrectBuffer.fill(0);
        Span(subrectBuffer)
            .subspan(bytesPerPixel)
            .copy_prefix_from(Span(srcBuffer).first(bytesPerPixel));
        if (usePBO)
        {
            glBufferSubData(GL_PIXEL_UNPACK_BUFFER, 0, subrectBuffer.size(), subrectBuffer.data());
            fnTestData(format, nullptr, err, "simple");
        }
        else
        {
            fnTestData(format, subrectBuffer.data(), err, "subrect");
        }

        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    };

    // Test All The Formats, organized by unpack format and type.
    // (Combos from GLES 3.0.5 p111-112: Table 3.2: "Valid combinations of format, type, and sized
    // internalformat.")

    // Start with normalized ints
    glUseProgram(floatsProg);

    // RGBA+UNSIGNED_BYTE
    {
        constexpr uint8_t src[] = {static_cast<uint8_t>(EncodeNormUint<8>(srcVals[0])),
                                   static_cast<uint8_t>(EncodeNormUint<8>(srcVals[1])),
                                   static_cast<uint8_t>(EncodeNormUint<8>(srcVals[2])),
                                   static_cast<uint8_t>(EncodeNormUint<8>(srcVals[3]))};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_BYTE), {8, 8, 8, 255});
        fnTest(TexFormat(GL_RGBA4, GL_RGBA, GL_UNSIGNED_BYTE), {16, 16, 16, 16});

        fnTest(TexFormat(GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE), {1, 1, 1, 0});
        fnTest(TexFormat(GL_RGB565, GL_RGB, GL_UNSIGNED_BYTE), {8, 4, 8, 0});

        fnTest(TexFormat(GL_RG8, GL_RG, GL_UNSIGNED_BYTE), {1, 1, 0, 0});

        fnTest(TexFormat(GL_R8, GL_RED, GL_UNSIGNED_BYTE), {1, 0, 0, 0});

        fnTest(TexFormat(GL_RGBA, GL_RGBA, GL_UNSIGNED_BYTE), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RGB, GL_RGB, GL_UNSIGNED_BYTE), {1, 1, 1, 0});
        fnTest(TexFormat(GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE), {1, 1, 1, 1});
        fnTest(TexFormat(GL_LUMINANCE, GL_LUMINANCE, GL_UNSIGNED_BYTE), {1, 1, 1, 0});
        fnTest(TexFormat(GL_ALPHA, GL_ALPHA, GL_UNSIGNED_BYTE), {0, 0, 0, 1});
        if (IsGLExtensionEnabled("GL_OES_required_internalformat"))
        {
            fnTest(TexFormat(GL_LUMINANCE4_ALPHA4_OES, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE),
                   {4, 4, 4, 4});
            fnTest(TexFormat(GL_LUMINANCE8_ALPHA8_OES, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE),
                   {1, 1, 1, 1});
            fnTest(TexFormat(GL_LUMINANCE8_OES, GL_LUMINANCE, GL_UNSIGNED_BYTE), {1, 1, 1, 0});
            fnTest(TexFormat(GL_ALPHA8_OES, GL_ALPHA, GL_UNSIGNED_BYTE), {0, 0, 0, 1});
        }
    }

    // RGBA+BYTE
    {
        constexpr uint8_t src[] = {static_cast<uint8_t>(EncodeNormUint<7>(srcVals[0])),
                                   static_cast<uint8_t>(EncodeNormUint<7>(srcVals[1])),
                                   static_cast<uint8_t>(EncodeNormUint<7>(srcVals[2])),
                                   static_cast<uint8_t>(EncodeNormUint<7>(srcVals[3]))};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGBA8_SNORM, GL_RGBA, GL_BYTE), {2, 2, 2, 2});
        fnTest(TexFormat(GL_RGB8_SNORM, GL_RGB, GL_BYTE), {2, 2, 2, 0});
        fnTest(TexFormat(GL_RG8_SNORM, GL_RG, GL_BYTE), {2, 2, 0, 0});
        fnTest(TexFormat(GL_R8_SNORM, GL_RED, GL_BYTE), {2, 0, 0, 0});
    }

    // RGB+UNSIGNED_SHORT_5_6_5
    {
        constexpr uint16_t src[] = {static_cast<uint16_t>((EncodeNormUint<5>(srcVals[0]) << 11) |
                                                          (EncodeNormUint<6>(srcVals[1]) << 5) |
                                                          (EncodeNormUint<5>(srcVals[2]) << 0))};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGB565, GL_RGB, GL_UNSIGNED_SHORT_5_6_5), {8, 4, 8, 0});
        fnTest(TexFormat(GL_RGB, GL_RGB, GL_UNSIGNED_SHORT_5_6_5), {8, 4, 8, 0});
    }

    // RGBA+UNSIGNED_SHORT_4_4_4_4
    {
        constexpr uint16_t src[] = {static_cast<uint16_t>(
            (EncodeNormUint<4>(srcVals[0]) << 12) | (EncodeNormUint<4>(srcVals[1]) << 8) |
            (EncodeNormUint<4>(srcVals[2]) << 4) | (EncodeNormUint<4>(srcVals[3]) << 0))};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGBA4, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4), {16, 16, 16, 16});
        fnTest(TexFormat(GL_RGBA, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4), {16, 16, 16, 16});
    }

    // RGBA+UNSIGNED_SHORT_5_5_5_1
    {
        constexpr uint16_t src[] = {static_cast<uint16_t>(
            (EncodeNormUint<5>(srcVals[0]) << 11) | (EncodeNormUint<5>(srcVals[1]) << 6) |
            (EncodeNormUint<5>(srcVals[2]) << 1) | (EncodeNormUint<1>(srcVals[3]) << 0))};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGBA, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1), {8, 8, 8, 255});
        fnTest(TexFormat(GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1), {8, 8, 8, 255});
    }

    // RGBA+UNSIGNED_INT_2_10_10_10_REV
    {
        constexpr uint32_t src[] = {
            (EncodeNormUint<10>(srcVals[0]) << 0) | (EncodeNormUint<10>(srcVals[1]) << 10) |
            (EncodeNormUint<10>(srcVals[2]) << 20) | (EncodeNormUint<2>(srcVals[3]) << 30)};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV), {1, 1, 1, 128});
        fnTest(TexFormat(GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV), {8, 8, 8, 255});
        fnTest(TexFormat(GL_RGBA, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV), {1, 1, 1, 128});
    }

    // RGB+UNSIGNED_INT_2_10_10_10_REV
    {
        constexpr uint32_t src[] = {
            (EncodeNormUint<10>(srcVals[0]) << 0) | (EncodeNormUint<10>(srcVals[1]) << 10) |
            (EncodeNormUint<10>(srcVals[2]) << 20) | (EncodeNormUint<2>(srcVals[3]) << 30)};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGB, GL_RGB, GL_UNSIGNED_INT_2_10_10_10_REV), {1, 1, 1, 0});
    }

    // DEPTH_COMPONENT+UNSIGNED_SHORT
    {
        const uint16_t src[] = {static_cast<uint16_t>(EncodeNormUint<16>(srcVals[0]))};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT),
               {1, 0, 0, 0});
    }

    // DEPTH_COMPONENT+UNSIGNED_INT
    {
        constexpr uint32_t src[] = {EncodeNormUint<32>(srcVals[0])};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT), {1, 0, 0, 0});
        fnTest(TexFormat(GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT), {1, 0, 0, 0});
    }

    // DEPTH_STENCIL+UNSIGNED_INT_24_8
    {
        // Drop stencil.
        constexpr uint32_t src[] = {EncodeNormUint<24>(srcVals[0]) << 8};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8),
               {1, 0, 0, 0});
    }

    if (getClientMajorVersion() < 3)
        return;

    constexpr char kVertShaderES3[]    = R"(#version 300 es
        void main()
        {
            gl_PointSize = 1.0;
            gl_Position = vec4(0, 0, 0, 1);
        })";
    constexpr char kFragShader_Ints[]  = R"(#version 300 es
        precision mediump float;
        uniform highp isampler2D uTex;
        out vec4 oFragColor;

        void main()
        {
            oFragColor = vec4(texture(uTex, vec2(0,0))) / 8.0;
        })";
    constexpr char kFragShader_Uints[] = R"(#version 300 es
        precision mediump float;
        uniform highp usampler2D uTex;
        out vec4 oFragColor;

        void main()
        {
            oFragColor = vec4(texture(uTex, vec2(0,0))) / 8.0;
        })";
    ANGLE_GL_PROGRAM(intsProg, kVertShaderES3, kFragShader_Ints);
    ANGLE_GL_PROGRAM(uintsProg, kVertShaderES3, kFragShader_Uints);

    // Non-normalized ints
    glUseProgram(intsProg);

    // RGBA_INTEGER+UNSIGNED_BYTE
    {
        constexpr uint8_t src[4] = {srcIntVals[0], srcIntVals[1], srcIntVals[2], srcIntVals[3]};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGBA8I, GL_RGBA_INTEGER, GL_BYTE), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RGB8I, GL_RGB_INTEGER, GL_BYTE), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RG8I, GL_RG_INTEGER, GL_BYTE), {1, 1, 1, 1});
        fnTest(TexFormat(GL_R8I, GL_RED_INTEGER, GL_BYTE), {1, 1, 1, 1});
    }

    // RGBA_INTEGER+UNSIGNED_SHORT
    {
        constexpr uint16_t src[4] = {srcIntVals[0], srcIntVals[1], srcIntVals[2], srcIntVals[3]};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGBA16I, GL_RGBA_INTEGER, GL_SHORT), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RGB16I, GL_RGB_INTEGER, GL_SHORT), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RG16I, GL_RG_INTEGER, GL_SHORT), {1, 1, 1, 1});
        fnTest(TexFormat(GL_R16I, GL_RED_INTEGER, GL_SHORT), {1, 1, 1, 1});
    }

    // RGBA_INTEGER+UNSIGNED_INT
    {
        constexpr uint32_t src[4] = {srcIntVals[0], srcIntVals[1], srcIntVals[2], srcIntVals[3]};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGBA32I, GL_RGBA_INTEGER, GL_INT), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RGB32I, GL_RGB_INTEGER, GL_INT), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RG32I, GL_RG_INTEGER, GL_INT), {1, 1, 1, 1});
        fnTest(TexFormat(GL_R32I, GL_RED_INTEGER, GL_INT), {1, 1, 1, 1});
    }

    // Non-normalized uints
    glUseProgram(uintsProg);

    // RGBA_INTEGER+UNSIGNED_BYTE
    {
        constexpr uint8_t src[4] = {srcIntVals[0], srcIntVals[1], srcIntVals[2], srcIntVals[3]};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGBA8UI, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RGB8UI, GL_RGB_INTEGER, GL_UNSIGNED_BYTE), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RG8UI, GL_RG_INTEGER, GL_UNSIGNED_BYTE), {1, 1, 1, 1});
        fnTest(TexFormat(GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE), {1, 1, 1, 1});
    }

    // RGBA_INTEGER+UNSIGNED_SHORT
    {
        constexpr uint16_t src[4] = {srcIntVals[0], srcIntVals[1], srcIntVals[2], srcIntVals[3]};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGBA16UI, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RGB16UI, GL_RGB_INTEGER, GL_UNSIGNED_SHORT), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RG16UI, GL_RG_INTEGER, GL_UNSIGNED_SHORT), {1, 1, 1, 1});
        fnTest(TexFormat(GL_R16UI, GL_RED_INTEGER, GL_UNSIGNED_SHORT), {1, 1, 1, 1});
    }

    // RGBA_INTEGER+UNSIGNED_INT
    {
        constexpr uint32_t src[4] = {srcIntVals[0], srcIntVals[1], srcIntVals[2], srcIntVals[3]};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGBA32UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RGB32UI, GL_RGB_INTEGER, GL_UNSIGNED_INT), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RG32UI, GL_RG_INTEGER, GL_UNSIGNED_INT), {1, 1, 1, 1});
        fnTest(TexFormat(GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT), {1, 1, 1, 1});
    }

    // RGBA_INTEGER+UNSIGNED_INT_2_10_10_10_REV
    {
        constexpr uint32_t src[] = {static_cast<uint32_t>(srcIntVals[0] << 0) |
                                    static_cast<uint32_t>(srcIntVals[1] << 10) |
                                    static_cast<uint32_t>(srcIntVals[2] << 20) |
                                    static_cast<uint32_t>(srcIntVals[3] << 30)};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_RGB10_A2UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT_2_10_10_10_REV),
               {1, 1, 1, 1});
    }

    // True floats
    glUseProgram(floatsProg);

    // RGBA+HALF_FLOAT
    {
        EncodeThenZeroAndCopy<R16G16B16A16F>(srcBuffer, srcVals);

        fnTest(TexFormat(GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT), {1, 1, 1, 1});

        fnTest(TexFormat(GL_RGB16F, GL_RGB, GL_HALF_FLOAT), {1, 1, 1, 0});
        fnTest(TexFormat(GL_R11F_G11F_B10F, GL_RGB, GL_HALF_FLOAT), {1, 1, 1, 0});
        fnTest(TexFormat(GL_RGB9_E5, GL_RGB, GL_HALF_FLOAT), {1, 1, 1, 0});

        fnTest(TexFormat(GL_RG16F, GL_RG, GL_HALF_FLOAT), {1, 1, 0, 0});

        fnTest(TexFormat(GL_R16F, GL_RED, GL_HALF_FLOAT), {1, 0, 0, 0});

        fnTest(TexFormat(GL_RGBA, GL_RGBA, GL_HALF_FLOAT_OES), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RGB, GL_RGB, GL_HALF_FLOAT_OES), {1, 1, 1, 0});
        fnTest(TexFormat(GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA, GL_HALF_FLOAT_OES), {1, 1, 1, 1});
        fnTest(TexFormat(GL_LUMINANCE, GL_LUMINANCE, GL_HALF_FLOAT_OES), {1, 1, 1, 0});
        fnTest(TexFormat(GL_ALPHA, GL_ALPHA, GL_HALF_FLOAT_OES), {0, 0, 0, 1});
    }

    // RGBA+FLOAT
    {
        ZeroAndCopy(srcBuffer, srcVals);

        fnTest(TexFormat(GL_RGBA32F, GL_RGBA, GL_FLOAT), {1, 1, 1, 1});
        fnTest(TexFormat(GL_RGBA16F, GL_RGBA, GL_FLOAT), {1, 1, 1, 1});

        fnTest(TexFormat(GL_RGB32F, GL_RGB, GL_FLOAT), {1, 1, 1, 0});
        fnTest(TexFormat(GL_RGB16F, GL_RGB, GL_FLOAT), {1, 1, 1, 0});
        fnTest(TexFormat(GL_R11F_G11F_B10F, GL_RGB, GL_FLOAT), {1, 1, 1, 0});
        fnTest(TexFormat(GL_RGB9_E5, GL_RGB, GL_FLOAT), {1, 1, 1, 0});

        fnTest(TexFormat(GL_RG32F, GL_RG, GL_FLOAT), {1, 1, 0, 0});
        fnTest(TexFormat(GL_RG16F, GL_RG, GL_FLOAT), {1, 1, 0, 0});

        fnTest(TexFormat(GL_R32F, GL_RED, GL_FLOAT), {1, 0, 0, 0});
        fnTest(TexFormat(GL_R16F, GL_RED, GL_FLOAT), {1, 0, 0, 0});
    }

    // UNSIGNED_INT_10F_11F_11F_REV
    {
        EncodeThenZeroAndCopy<R11G11B10F>(srcBuffer, srcVals);

        fnTest(TexFormat(GL_R11F_G11F_B10F, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV), {1, 1, 1, 0});
    }

    // UNSIGNED_INT_5_9_9_9_REV
    {
        EncodeThenZeroAndCopy<R9G9B9E5>(srcBuffer, srcVals);

        fnTest(TexFormat(GL_RGB9_E5, GL_RGB, GL_UNSIGNED_INT_5_9_9_9_REV), {1, 1, 1, 0});
    }

    // DEPTH_COMPONENT+FLOAT
    {
        // Skip stencil.
        constexpr float src[] = {srcVals[0], 0};
        ZeroAndCopy(srcBuffer, src);

        fnTest(TexFormat(GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT), {1, 0, 0, 0});
        fnTest(TexFormat(GL_DEPTH32F_STENCIL8, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV),
               {1, 0, 0, 0});
    }

    EXPECT_GL_NO_ERROR();
}

// Test uploadings without PBO
TEST_P(TextureUploadFormatTest, All)
{
    TestAll(UploadSource::ClientMemory);
}

// Test uploadings with PBO
TEST_P(TextureUploadFormatTest_ES3, AllWithPBO)
{
    TestAll(UploadSource::PBO);
}

// Test invalid upload format combinations in ES2
TEST_P(TextureUploadFormatTest, InvalidTypeAndFormat)
{
    constexpr std::array<uint32_t, 16> kData{};

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);

    if (IsGLExtensionEnabled("GL_OES_rgb8_rgba8") && IsGLExtensionEnabled("GL_OES_texture_float"))
    {
        // Regression test for when the format check for GL_UNSIGNED_INT_2_10_10_10_REV_EXT
        // accidentally allowed all formats.
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 1, 1, 0, GL_RGB, GL_FLOAT, kData.data());
        EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    }

    if (IsGLExtensionEnabled("GL_OES_required_internalformat") &&
        IsGLExtensionEnabled("GL_OES_texture_float"))
    {
        // Regression test for when the format check for GL_UNSIGNED_INT_2_10_10_10_REV_EXT
        // accidentally allowed all formats.
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB565_OES, 1, 1, 0, GL_RGB, GL_FLOAT, kData.data());
        EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    }
}

ANGLE_INSTANTIATE_TEST_ES2_AND_ES3(TextureUploadFormatTest);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(TextureUploadFormatTest_ES3);
ANGLE_INSTANTIATE_TEST_ES3(TextureUploadFormatTest_ES3);

namespace
{
// The channels a texture has, from its base internal format. OpenGL ES 3.0 section 3.8.15 and
// table 3.24 give the values sampling returns for them.
enum class TextureChannels
{
    RGBA,
    RGB,
    RG,
    R,
    Luminance,
    LuminanceAlpha,
    Alpha,
    Depth,
    // Sampling returns the depth. The test checks the stencil with stencil tests.
    DepthStencil,
    // Sampling returns the stencil. The test also checks it with stencil tests.
    Stencil,
};

// How a texture stores the channel values.
enum class TextureKind
{
    // Fixed point, normalized to [0, 1] or [-1, 1].
    Normalized,
    // Like Normalized, and sampling converts the color channels from sRGB to linear.
    SRGB,
    Float,
    Integer,
};

// A texture internal format, and a format and type of the data glTexImage2D and glTexSubImage2D
// accept for it: OpenGL ES 3.0 tables 3.2 and 3.3 and the extensions that add internal formats or
// combinations.
struct UploadCombination
{
    GLenum internalFormat;
    GLenum format;
    GLenum type;
    TextureChannels channels;
    TextureKind kind;
    // The bits of the channels the texture stores, in order R, G, B, A, or L, A for luminance
    // formats, A for alpha formats, D for depth and depth stencil formats and S for stencil
    // formats. 0 for floating point channels. Signed normalized channels have one bit less than
    // they store.
    std::array<uint8_t, 4> bits;
    // The extensions the internal format, or the format and type for it, need.
    const char *extension1;
    const char *extension2;
};

using Channels = TextureChannels;
using Kind     = TextureKind;

constexpr char kNoExt[]          = "";
constexpr char kHalfFloat[]      = "GL_OES_texture_half_float";
constexpr char kFloat[]          = "GL_OES_texture_float";
constexpr char kSRGB[]           = "GL_EXT_sRGB";
constexpr char kStorage[]        = "GL_EXT_texture_storage";
constexpr char kBGRA[]           = "GL_EXT_texture_format_BGRA8888";
constexpr char kNorm16[]         = "GL_EXT_texture_norm16";
constexpr char kType2101010[]    = "GL_EXT_texture_type_2_10_10_10_REV";
constexpr char kRequiredFormat[] = "GL_OES_required_internalformat";
constexpr char kRGBX[]           = "GL_ANGLE_rgbx_internal_format";
constexpr char kDepthTexture[]   = "GL_OES_depth_texture";

// clang-format off
constexpr UploadCombination kUploadCombinations[] = {
    // OpenGL ES 3.0 table 3.2
    {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, Channels::RGBA, Kind::Normalized, {8, 8, 8, 8}, kNoExt, kNoExt},
    {GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_BYTE, Channels::RGBA, Kind::Normalized, {5, 5, 5, 1}, kNoExt, kNoExt},
    {GL_RGBA4, GL_RGBA, GL_UNSIGNED_BYTE, Channels::RGBA, Kind::Normalized, {4, 4, 4, 4}, kNoExt, kNoExt},
    {GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, Channels::RGBA, Kind::SRGB, {8, 8, 8, 8}, kNoExt, kNoExt},
    {GL_RGBA8_SNORM, GL_RGBA, GL_BYTE, Channels::RGBA, Kind::Normalized, {7, 7, 7, 7}, kNoExt, kNoExt},
    {GL_RGBA4, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4, Channels::RGBA, Kind::Normalized, {4, 4, 4, 4}, kNoExt, kNoExt},
    {GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, Channels::RGBA, Kind::Normalized, {10, 10, 10, 2}, kNoExt, kNoExt},
    {GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, Channels::RGBA, Kind::Normalized, {5, 5, 5, 1}, kNoExt, kNoExt},
    {GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, Channels::RGBA, Kind::Normalized, {5, 5, 5, 1}, kNoExt, kNoExt},
    {GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, Channels::RGBA, Kind::Float, {}, kNoExt, kNoExt},
    {GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT_OES, Channels::RGBA, Kind::Float, {}, kHalfFloat, kNoExt},
    {GL_RGBA32F, GL_RGBA, GL_FLOAT, Channels::RGBA, Kind::Float, {}, kNoExt, kNoExt},
    {GL_RGBA16F, GL_RGBA, GL_FLOAT, Channels::RGBA, Kind::Float, {}, kNoExt, kNoExt},
    {GL_RGBA8UI, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, Channels::RGBA, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RGBA8I, GL_RGBA_INTEGER, GL_BYTE, Channels::RGBA, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RGBA16UI, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, Channels::RGBA, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RGBA16I, GL_RGBA_INTEGER, GL_SHORT, Channels::RGBA, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RGBA32UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT, Channels::RGBA, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RGBA32I, GL_RGBA_INTEGER, GL_INT, Channels::RGBA, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RGB10_A2UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT_2_10_10_10_REV, Channels::RGBA, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE, Channels::RGB, Kind::Normalized, {8, 8, 8, 0}, kNoExt, kNoExt},
    {GL_RGB565, GL_RGB, GL_UNSIGNED_BYTE, Channels::RGB, Kind::Normalized, {5, 6, 5, 0}, kNoExt, kNoExt},
    {GL_SRGB8, GL_RGB, GL_UNSIGNED_BYTE, Channels::RGB, Kind::SRGB, {8, 8, 8, 0}, kNoExt, kNoExt},
    {GL_RGB8_SNORM, GL_RGB, GL_BYTE, Channels::RGB, Kind::Normalized, {7, 7, 7, 0}, kNoExt, kNoExt},
    {GL_RGB565, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, Channels::RGB, Kind::Normalized, {5, 6, 5, 0}, kNoExt, kNoExt},
    {GL_R11F_G11F_B10F, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV, Channels::RGB, Kind::Float, {}, kNoExt, kNoExt},
    {GL_RGB9_E5, GL_RGB, GL_UNSIGNED_INT_5_9_9_9_REV, Channels::RGB, Kind::Float, {}, kNoExt, kNoExt},
    {GL_RGB16F, GL_RGB, GL_HALF_FLOAT, Channels::RGB, Kind::Float, {}, kNoExt, kNoExt},
    {GL_RGB16F, GL_RGB, GL_HALF_FLOAT_OES, Channels::RGB, Kind::Float, {}, kHalfFloat, kNoExt},
    {GL_R11F_G11F_B10F, GL_RGB, GL_HALF_FLOAT, Channels::RGB, Kind::Float, {}, kNoExt, kNoExt},
    {GL_R11F_G11F_B10F, GL_RGB, GL_HALF_FLOAT_OES, Channels::RGB, Kind::Float, {}, kHalfFloat, kNoExt},
    {GL_RGB9_E5, GL_RGB, GL_HALF_FLOAT, Channels::RGB, Kind::Float, {}, kNoExt, kNoExt},
    {GL_RGB9_E5, GL_RGB, GL_HALF_FLOAT_OES, Channels::RGB, Kind::Float, {}, kHalfFloat, kNoExt},
    {GL_RGB32F, GL_RGB, GL_FLOAT, Channels::RGB, Kind::Float, {}, kNoExt, kNoExt},
    {GL_RGB16F, GL_RGB, GL_FLOAT, Channels::RGB, Kind::Float, {}, kNoExt, kNoExt},
    {GL_R11F_G11F_B10F, GL_RGB, GL_FLOAT, Channels::RGB, Kind::Float, {}, kNoExt, kNoExt},
    {GL_RGB9_E5, GL_RGB, GL_FLOAT, Channels::RGB, Kind::Float, {}, kNoExt, kNoExt},
    {GL_RGB8UI, GL_RGB_INTEGER, GL_UNSIGNED_BYTE, Channels::RGB, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RGB8I, GL_RGB_INTEGER, GL_BYTE, Channels::RGB, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RGB16UI, GL_RGB_INTEGER, GL_UNSIGNED_SHORT, Channels::RGB, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RGB16I, GL_RGB_INTEGER, GL_SHORT, Channels::RGB, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RGB32UI, GL_RGB_INTEGER, GL_UNSIGNED_INT, Channels::RGB, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RGB32I, GL_RGB_INTEGER, GL_INT, Channels::RGB, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RG8, GL_RG, GL_UNSIGNED_BYTE, Channels::RG, Kind::Normalized, {8, 8, 0, 0}, kNoExt, kNoExt},
    {GL_RG8_SNORM, GL_RG, GL_BYTE, Channels::RG, Kind::Normalized, {7, 7, 0, 0}, kNoExt, kNoExt},
    {GL_RG16F, GL_RG, GL_HALF_FLOAT, Channels::RG, Kind::Float, {}, kNoExt, kNoExt},
    {GL_RG16F, GL_RG, GL_HALF_FLOAT_OES, Channels::RG, Kind::Float, {}, kHalfFloat, kNoExt},
    {GL_RG32F, GL_RG, GL_FLOAT, Channels::RG, Kind::Float, {}, kNoExt, kNoExt},
    {GL_RG16F, GL_RG, GL_FLOAT, Channels::RG, Kind::Float, {}, kNoExt, kNoExt},
    {GL_RG8UI, GL_RG_INTEGER, GL_UNSIGNED_BYTE, Channels::RG, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RG8I, GL_RG_INTEGER, GL_BYTE, Channels::RG, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RG16UI, GL_RG_INTEGER, GL_UNSIGNED_SHORT, Channels::RG, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RG16I, GL_RG_INTEGER, GL_SHORT, Channels::RG, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RG32UI, GL_RG_INTEGER, GL_UNSIGNED_INT, Channels::RG, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_RG32I, GL_RG_INTEGER, GL_INT, Channels::RG, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_R8, GL_RED, GL_UNSIGNED_BYTE, Channels::R, Kind::Normalized, {8, 0, 0, 0}, kNoExt, kNoExt},
    {GL_R8_SNORM, GL_RED, GL_BYTE, Channels::R, Kind::Normalized, {7, 0, 0, 0}, kNoExt, kNoExt},
    {GL_R16F, GL_RED, GL_HALF_FLOAT, Channels::R, Kind::Float, {}, kNoExt, kNoExt},
    {GL_R16F, GL_RED, GL_HALF_FLOAT_OES, Channels::R, Kind::Float, {}, kHalfFloat, kNoExt},
    {GL_R32F, GL_RED, GL_FLOAT, Channels::R, Kind::Float, {}, kNoExt, kNoExt},
    {GL_R16F, GL_RED, GL_FLOAT, Channels::R, Kind::Float, {}, kNoExt, kNoExt},
    {GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE, Channels::R, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_R8I, GL_RED_INTEGER, GL_BYTE, Channels::R, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_R16UI, GL_RED_INTEGER, GL_UNSIGNED_SHORT, Channels::R, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_R16I, GL_RED_INTEGER, GL_SHORT, Channels::R, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, Channels::R, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_R32I, GL_RED_INTEGER, GL_INT, Channels::R, Kind::Integer, {}, kNoExt, kNoExt},
    {GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, Channels::Depth, Kind::Normalized, {16, 0, 0, 0}, kNoExt, kNoExt},
    {GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, Channels::Depth, Kind::Normalized, {24, 0, 0, 0}, kNoExt, kNoExt},
    {GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, Channels::Depth, Kind::Normalized, {16, 0, 0, 0}, kNoExt, kNoExt},
    {GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, Channels::Depth, Kind::Float, {}, kNoExt, kNoExt},
    {GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, Channels::DepthStencil, Kind::Normalized, {24, 0, 0, 0}, kNoExt, kNoExt},
    {GL_DEPTH32F_STENCIL8, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV, Channels::DepthStencil, Kind::Float, {}, kNoExt, kNoExt},
    // OpenGL ES 3.0 table 3.3
    {GL_RGBA, GL_RGBA, GL_UNSIGNED_BYTE, Channels::RGBA, Kind::Normalized, {8, 8, 8, 8}, kNoExt, kNoExt},
    {GL_RGBA, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4, Channels::RGBA, Kind::Normalized, {4, 4, 4, 4}, kNoExt, kNoExt},
    {GL_RGBA, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, Channels::RGBA, Kind::Normalized, {5, 5, 5, 1}, kNoExt, kNoExt},
    {GL_RGB, GL_RGB, GL_UNSIGNED_BYTE, Channels::RGB, Kind::Normalized, {8, 8, 8, 0}, kNoExt, kNoExt},
    {GL_RGB, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, Channels::RGB, Kind::Normalized, {5, 6, 5, 0}, kNoExt, kNoExt},
    {GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, Channels::LuminanceAlpha, Kind::Normalized, {8, 0, 0, 8}, kNoExt, kNoExt},
    {GL_LUMINANCE, GL_LUMINANCE, GL_UNSIGNED_BYTE, Channels::Luminance, Kind::Normalized, {8, 0, 0, 0}, kNoExt, kNoExt},
    {GL_ALPHA, GL_ALPHA, GL_UNSIGNED_BYTE, Channels::Alpha, Kind::Normalized, {0, 0, 0, 8}, kNoExt, kNoExt},
    // OES_texture_half_float and OES_texture_float
    {GL_RGBA, GL_RGBA, GL_HALF_FLOAT_OES, Channels::RGBA, Kind::Float, {}, kHalfFloat, kNoExt},
    {GL_RGB, GL_RGB, GL_HALF_FLOAT_OES, Channels::RGB, Kind::Float, {}, kHalfFloat, kNoExt},
    {GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA, GL_HALF_FLOAT_OES, Channels::LuminanceAlpha, Kind::Float, {}, kHalfFloat, kNoExt},
    {GL_LUMINANCE, GL_LUMINANCE, GL_HALF_FLOAT_OES, Channels::Luminance, Kind::Float, {}, kHalfFloat, kNoExt},
    {GL_ALPHA, GL_ALPHA, GL_HALF_FLOAT_OES, Channels::Alpha, Kind::Float, {}, kHalfFloat, kNoExt},
    {GL_RGBA, GL_RGBA, GL_FLOAT, Channels::RGBA, Kind::Float, {}, kFloat, kNoExt},
    {GL_RGB, GL_RGB, GL_FLOAT, Channels::RGB, Kind::Float, {}, kFloat, kNoExt},
    {GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA, GL_FLOAT, Channels::LuminanceAlpha, Kind::Float, {}, kFloat, kNoExt},
    {GL_LUMINANCE, GL_LUMINANCE, GL_FLOAT, Channels::Luminance, Kind::Float, {}, kFloat, kNoExt},
    {GL_ALPHA, GL_ALPHA, GL_FLOAT, Channels::Alpha, Kind::Float, {}, kFloat, kNoExt},
    // OES_depth_texture, and OES_packed_depth_stencil, which needs it for textures
    {GL_DEPTH_COMPONENT, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, Channels::Depth, Kind::Normalized, {16, 0, 0, 0}, kDepthTexture, kNoExt},
    {GL_DEPTH_COMPONENT, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, Channels::Depth, Kind::Normalized, {32, 0, 0, 0}, kDepthTexture, kNoExt},
    {GL_DEPTH_STENCIL, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, Channels::DepthStencil, Kind::Normalized, {24, 0, 0, 0}, "GL_OES_packed_depth_stencil", kDepthTexture},
    // EXT_texture_storage
    {GL_ALPHA8_EXT, GL_ALPHA, GL_UNSIGNED_BYTE, Channels::Alpha, Kind::Normalized, {0, 0, 0, 8}, kStorage, kNoExt},
    {GL_LUMINANCE8_EXT, GL_LUMINANCE, GL_UNSIGNED_BYTE, Channels::Luminance, Kind::Normalized, {8, 0, 0, 0}, kStorage, kNoExt},
    {GL_LUMINANCE8_ALPHA8_EXT, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, Channels::LuminanceAlpha, Kind::Normalized, {8, 0, 0, 8}, kStorage, kNoExt},
    {GL_ALPHA32F_EXT, GL_ALPHA, GL_FLOAT, Channels::Alpha, Kind::Float, {}, kStorage, kFloat},
    {GL_LUMINANCE32F_EXT, GL_LUMINANCE, GL_FLOAT, Channels::Luminance, Kind::Float, {}, kStorage, kFloat},
    {GL_LUMINANCE_ALPHA32F_EXT, GL_LUMINANCE_ALPHA, GL_FLOAT, Channels::LuminanceAlpha, Kind::Float, {}, kStorage, kFloat},
    {GL_ALPHA16F_EXT, GL_ALPHA, GL_HALF_FLOAT_OES, Channels::Alpha, Kind::Float, {}, kStorage, kHalfFloat},
    {GL_LUMINANCE16F_EXT, GL_LUMINANCE, GL_HALF_FLOAT_OES, Channels::Luminance, Kind::Float, {}, kStorage, kHalfFloat},
    {GL_LUMINANCE_ALPHA16F_EXT, GL_LUMINANCE_ALPHA, GL_HALF_FLOAT_OES, Channels::LuminanceAlpha, Kind::Float, {}, kStorage, kHalfFloat},
    // EXT_sRGB, EXT_texture_sRGB_R8 and EXT_texture_sRGB_RG8
    {GL_SRGB8, GL_SRGB_EXT, GL_UNSIGNED_BYTE, Channels::RGB, Kind::SRGB, {8, 8, 8, 0}, kSRGB, kNoExt},
    {GL_SRGB8_ALPHA8, GL_SRGB_ALPHA_EXT, GL_UNSIGNED_BYTE, Channels::RGBA, Kind::SRGB, {8, 8, 8, 8}, kSRGB, kNoExt},
    {GL_SR8_EXT, GL_RED, GL_UNSIGNED_BYTE, Channels::R, Kind::SRGB, {8, 0, 0, 0}, "GL_EXT_texture_sRGB_R8", kNoExt},
    {GL_SRG8_EXT, GL_RG, GL_UNSIGNED_BYTE, Channels::RG, Kind::SRGB, {8, 8, 0, 0}, "GL_EXT_texture_sRGB_RG8", kNoExt},
    // EXT_texture_format_BGRA8888
    {GL_BGRA_EXT, GL_BGRA_EXT, GL_UNSIGNED_BYTE, Channels::RGBA, Kind::Normalized, {8, 8, 8, 8}, kBGRA, kNoExt},
    {GL_BGRA8_EXT, GL_BGRA_EXT, GL_UNSIGNED_BYTE, Channels::RGBA, Kind::Normalized, {8, 8, 8, 8}, kBGRA, kStorage},
    // EXT_texture_norm16
    {GL_R16_EXT, GL_RED, GL_UNSIGNED_SHORT, Channels::R, Kind::Normalized, {16, 0, 0, 0}, kNorm16, kNoExt},
    {GL_RG16_EXT, GL_RG, GL_UNSIGNED_SHORT, Channels::RG, Kind::Normalized, {16, 16, 0, 0}, kNorm16, kNoExt},
    {GL_RGB16_EXT, GL_RGB, GL_UNSIGNED_SHORT, Channels::RGB, Kind::Normalized, {16, 16, 16, 0}, kNorm16, kNoExt},
    {GL_RGBA16_EXT, GL_RGBA, GL_UNSIGNED_SHORT, Channels::RGBA, Kind::Normalized, {16, 16, 16, 16}, kNorm16, kNoExt},
    {GL_R16_SNORM_EXT, GL_RED, GL_SHORT, Channels::R, Kind::Normalized, {15, 0, 0, 0}, kNorm16, kNoExt},
    {GL_RG16_SNORM_EXT, GL_RG, GL_SHORT, Channels::RG, Kind::Normalized, {15, 15, 0, 0}, kNorm16, kNoExt},
    {GL_RGB16_SNORM_EXT, GL_RGB, GL_SHORT, Channels::RGB, Kind::Normalized, {15, 15, 15, 0}, kNorm16, kNoExt},
    {GL_RGBA16_SNORM_EXT, GL_RGBA, GL_SHORT, Channels::RGBA, Kind::Normalized, {15, 15, 15, 15}, kNorm16, kNoExt},
    // EXT_texture_type_2_10_10_10_REV
    {GL_RGBA, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, Channels::RGBA, Kind::Normalized, {10, 10, 10, 2}, kType2101010, kNoExt},
    {GL_RGB, GL_RGB, GL_UNSIGNED_INT_2_10_10_10_REV, Channels::RGB, Kind::Normalized, {10, 10, 10, 0}, kType2101010, kNoExt},
    // OES_required_internalformat
    {GL_LUMINANCE4_ALPHA4_OES, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, Channels::LuminanceAlpha, Kind::Normalized, {4, 0, 0, 4}, kRequiredFormat, kNoExt},
    {GL_DEPTH_COMPONENT32_OES, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, Channels::Depth, Kind::Normalized, {32, 0, 0, 0}, kRequiredFormat, "GL_OES_depth32"},
    {GL_RGB10_EXT, GL_RGB, GL_UNSIGNED_INT_2_10_10_10_REV, Channels::RGB, Kind::Normalized, {10, 10, 10, 0}, kRequiredFormat, kType2101010},
    {GL_RGB8_OES, GL_RGB, GL_UNSIGNED_INT_2_10_10_10_REV, Channels::RGB, Kind::Normalized, {8, 8, 8, 0}, kRequiredFormat, kType2101010},
    {GL_RGB565_OES, GL_RGB, GL_UNSIGNED_INT_2_10_10_10_REV, Channels::RGB, Kind::Normalized, {5, 6, 5, 0}, kRequiredFormat, kType2101010},
    // OES_texture_stencil8
    {GL_STENCIL_INDEX8, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, Channels::Stencil, Kind::Integer, {}, "GL_OES_texture_stencil8", kNoExt},
    // ANGLE_rgbx_internal_format
    {GL_RGBX8_ANGLE, GL_RGB, GL_UNSIGNED_BYTE, Channels::RGB, Kind::Normalized, {8, 8, 8, 0}, kRGBX, kNoExt},
    {GL_RGBX8_ANGLE, GL_RGBA, GL_UNSIGNED_BYTE, Channels::RGB, Kind::Normalized, {8, 8, 8, 0}, kRGBX, kNoExt},
};
// clang-format on

enum class UploadFunction
{
    // glTexImage2D with the data.
    TexImage2D,
    // glTexStorage2D, or glTexImage2D without data for unsized internal formats, then
    // glTexSubImage2D with the data into a part of the texture.
    TexSubImage2D,
};

enum class UploadDataSource
{
    ClientMemory,
    PixelUnpackBuffer,
    // A pixel unpack buffer with the data at an offset of one element of the type, the smallest
    // that OpenGL ES 3.0 section 3.7.2.1 allows, which is not a multiple of the size of a pixel of
    // more than one component.
    PixelUnpackBufferAtOffset,
};

// The GL_UNPACK_ROW_LENGTH of the upload.
enum class UploadRowLength
{
    // 0: rows of the width of the upload, padded to the default GL_UNPACK_ALIGNMENT of 4.
    Width,
    // One pixel less than the width of the upload, with a GL_UNPACK_ALIGNMENT of 1, so that the
    // last pixel of a row is the first pixel of the next row. OpenGL ES 3.0 section 3.7.2.1
    // doesn't require the row length to be at least the width.
    LessThanWidth,
};

struct UploadVariant
{
    size_t combination;
    UploadFunction function;
    UploadDataSource dataSource;
    UploadRowLength rowLength;
};

bool IsUnsizedInternalFormat(GLenum internalFormat)
{
    switch (internalFormat)
    {
        case GL_RGBA:
        case GL_RGB:
        case GL_LUMINANCE_ALPHA:
        case GL_LUMINANCE:
        case GL_ALPHA:
        case GL_BGRA_EXT:
        case GL_DEPTH_COMPONENT:
        case GL_DEPTH_STENCIL:
            return true;
        default:
            return false;
    }
}

std::vector<UploadVariant> AllUploadVariants()
{
    std::vector<UploadVariant> variants;
    for (size_t combination = 0; combination < std::size(kUploadCombinations); ++combination)
    {
        for (UploadFunction function : {UploadFunction::TexImage2D, UploadFunction::TexSubImage2D})
        {
            // ANGLE_rgbx_internal_format defines only glTexSubImage* uploads to GL_RGBX8_ANGLE.
            if (function == UploadFunction::TexImage2D &&
                kUploadCombinations[combination].internalFormat == GL_RGBX8_ANGLE)
            {
                continue;
            }
            for (UploadDataSource dataSource :
                 {UploadDataSource::ClientMemory, UploadDataSource::PixelUnpackBuffer,
                  UploadDataSource::PixelUnpackBufferAtOffset})
            {
                for (UploadRowLength rowLength :
                     {UploadRowLength::Width, UploadRowLength::LessThanWidth})
                {
                    variants.push_back({combination, function, dataSource, rowLength});
                }
            }
        }
    }
    return variants;
}

using UploadCombinationTestParams = std::tuple<angle::PlatformParameters, UploadVariant>;

std::string UploadCombinationTestPrint(
    const ::testing::TestParamInfo<UploadCombinationTestParams> &info)
{
    const UploadVariant &variant         = std::get<1>(info.param);
    const UploadCombination &combination = kUploadCombinations[variant.combination];
    std::ostringstream out;
    out << std::get<0>(info.param) << "__"
        << gl::GLenumToString(gl::GLESEnum::AllEnums, combination.internalFormat) << "_"
        << gl::GLenumToString(gl::GLESEnum::AllEnums, combination.format) << "_"
        << gl::GLenumToString(gl::GLESEnum::AllEnums, combination.type) << "_"
        << (variant.function == UploadFunction::TexImage2D ? "TexImage2D" : "TexSubImage2D") << "_"
        << (variant.dataSource == UploadDataSource::ClientMemory ? "ClientMemory"
            : variant.dataSource == UploadDataSource::PixelUnpackBuffer
                ? "PixelUnpackBuffer"
                : "PixelUnpackBufferAtOffset");
    if (variant.rowLength == UploadRowLength::LessThanWidth)
    {
        out << "_RowLengthLessThanWidth";
    }
    return out.str();
}

// The channels of the data, the components of a pixel of the data are some of these.
enum class DataChannel
{
    R,
    G,
    B,
    A,
    L,
    D,
    S,
};

// The components of a pixel of the data in memory order, OpenGL ES 3.0 section 3.7.2, table 3.5.
std::vector<DataChannel> DataComponents(GLenum format)
{
    switch (format)
    {
        case GL_RGBA:
        case GL_RGBA_INTEGER:
        case GL_SRGB_ALPHA_EXT:
            return {DataChannel::R, DataChannel::G, DataChannel::B, DataChannel::A};
        case GL_BGRA_EXT:
            return {DataChannel::B, DataChannel::G, DataChannel::R, DataChannel::A};
        case GL_RGB:
        case GL_RGB_INTEGER:
        case GL_SRGB_EXT:
            return {DataChannel::R, DataChannel::G, DataChannel::B};
        case GL_RG:
        case GL_RG_INTEGER:
            return {DataChannel::R, DataChannel::G};
        case GL_RED:
        case GL_RED_INTEGER:
            return {DataChannel::R};
        case GL_LUMINANCE_ALPHA:
            return {DataChannel::L, DataChannel::A};
        case GL_LUMINANCE:
            return {DataChannel::L};
        case GL_ALPHA:
            return {DataChannel::A};
        case GL_DEPTH_COMPONENT:
            return {DataChannel::D};
        case GL_DEPTH_STENCIL:
            return {DataChannel::D, DataChannel::S};
        case GL_STENCIL_INDEX:
            return {DataChannel::S};
        default:
            UNREACHABLE();
            return {};
    }
}

bool IsIntegerFormat(GLenum format)
{
    return format == GL_RGBA_INTEGER || format == GL_RGB_INTEGER || format == GL_RG_INTEGER ||
           format == GL_RED_INTEGER || format == GL_STENCIL_INDEX;
}

bool IsSignedIntegerType(GLenum type)
{
    return type == GL_BYTE || type == GL_SHORT || type == GL_INT;
}

// The bits of a channel of the data, 0 for floating point data. Signed normalized data has one
// bit less than it stores.
uint32_t DataBits(GLenum type, DataChannel channel)
{
    switch (type)
    {
        case GL_UNSIGNED_BYTE:
            return 8;
        case GL_BYTE:
            return 7;
        case GL_UNSIGNED_SHORT:
            return 16;
        case GL_SHORT:
            return 15;
        case GL_UNSIGNED_INT:
            return 32;
        case GL_UNSIGNED_SHORT_5_6_5:
            return channel == DataChannel::G ? 6 : 5;
        case GL_UNSIGNED_SHORT_4_4_4_4:
            return 4;
        case GL_UNSIGNED_SHORT_5_5_5_1:
            return channel == DataChannel::A ? 1 : 5;
        case GL_UNSIGNED_INT_2_10_10_10_REV:
            return channel == DataChannel::A ? 2 : 10;
        case GL_UNSIGNED_INT_24_8:
            return 24;
        default:
            return 0;
    }
}

uint32_t TextureBits(const UploadCombination &combination, DataChannel channel)
{
    switch (channel)
    {
        case DataChannel::R:
        case DataChannel::L:
        case DataChannel::D:
            return combination.bits[0];
        case DataChannel::G:
            return combination.bits[1];
        case DataChannel::B:
            return combination.bits[2];
        case DataChannel::A:
            return combination.bits[3];
        case DataChannel::S:
            return 8;
    }
}

// Rounds a value in [0, 1] to the nearest value a normalized channel of the given bits holds.
float Quantize(float value, uint32_t bits)
{
    if (bits == 0)
    {
        return value;
    }
    const double maxValue = static_cast<double>((uint64_t{1} << bits) - 1);
    return static_cast<float>(std::round(value * maxValue) / maxValue);
}

uint32_t EncodeUnorm(float value, uint32_t bits)
{
    const double maxValue = static_cast<double>((uint64_t{1} << bits) - 1);
    return static_cast<uint32_t>(std::round(value * maxValue));
}

constexpr int kUploadTextureSize = 4;

class TextureUploadFormatCombinationTest : public ANGLETest<UploadCombinationTestParams>
{
  protected:
    TextureUploadFormatCombinationTest()
    {
        setWindowWidth(kUploadTextureSize);
        setWindowHeight(kUploadTextureSize);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

    const UploadCombination &combination() const
    {
        return kUploadCombinations[std::get<1>(GetParam()).combination];
    }

    bool isSupported() const
    {
        const UploadCombination &c = combination();
        for (const char *extension : {c.extension1, c.extension2})
        {
            if (extension[0] != '\0' && !IsGLExtensionEnabled(extension))
            {
                return false;
            }
        }
        return true;
    }

    // The stencil of the pixel of the data at the index. The stencils of the pixels differ, none
    // is 0, and none is a byte of the depth or of the unused bits that the data of a pixel has, so
    // that an upload that drops the stencil, takes it from another byte or from another pixel
    // stores another value.
    static GLuint StencilValue(int index) { return 0x50 + static_cast<GLuint>(index); }

    // The value of a channel of the pixel of the data at the index. The values of the channels
    // of a pixel differ, and so do those of adjacent pixels. Channels of 2 or less bits get 0 or
    // 1 only, as the conversion between them and channels of more bits can round either way.
    float channelValue(int index, DataChannel channel) const
    {
        const UploadCombination &c = combination();
        if (channel == DataChannel::S)
        {
            return static_cast<float>(StencilValue(index));
        }
        const int level = (index + static_cast<int>(channel)) % 4;
        if (c.kind == Kind::Integer)
        {
            return static_cast<float>(level);
        }
        const uint32_t dataBits    = DataBits(c.type, channel);
        const uint32_t textureBits = TextureBits(c, channel);
        if ((dataBits != 0 && dataBits <= 2) || (textureBits != 0 && textureBits <= 2))
        {
            constexpr float kBinaryLevels[] = {0.0f, 1.0f, 1.0f, 0.0f};
            return kBinaryLevels[level];
        }
        constexpr float kLevels[] = {0.0f, 0.2f, 0.6f, 1.0f};
        return kLevels[level];
    }

    // Writes the data of a pixel.
    void encodePixel(int index, uint8_t *out) const
    {
        const UploadCombination &c                = combination();
        const std::vector<DataChannel> components = DataComponents(c.format);
        auto value = [&](DataChannel channel) { return channelValue(index, channel); };
        auto write = [&](auto v) { memcpy(out, &v, sizeof(v)); };
        switch (c.type)
        {
            case GL_UNSIGNED_SHORT_5_6_5:
                write(static_cast<uint16_t>((EncodeUnorm(value(DataChannel::R), 5) << 11) |
                                            (EncodeUnorm(value(DataChannel::G), 6) << 5) |
                                            EncodeUnorm(value(DataChannel::B), 5)));
                return;
            case GL_UNSIGNED_SHORT_4_4_4_4:
                write(static_cast<uint16_t>((EncodeUnorm(value(DataChannel::R), 4) << 12) |
                                            (EncodeUnorm(value(DataChannel::G), 4) << 8) |
                                            (EncodeUnorm(value(DataChannel::B), 4) << 4) |
                                            EncodeUnorm(value(DataChannel::A), 4)));
                return;
            case GL_UNSIGNED_SHORT_5_5_5_1:
                write(static_cast<uint16_t>((EncodeUnorm(value(DataChannel::R), 5) << 11) |
                                            (EncodeUnorm(value(DataChannel::G), 5) << 6) |
                                            (EncodeUnorm(value(DataChannel::B), 5) << 1) |
                                            EncodeUnorm(value(DataChannel::A), 1)));
                return;
            case GL_UNSIGNED_INT_2_10_10_10_REV:
            {
                auto encode = [&](DataChannel channel, uint32_t bits) {
                    return c.kind == Kind::Integer ? static_cast<uint32_t>(value(channel))
                                                   : EncodeUnorm(value(channel), bits);
                };
                // The two most significant bits are not used for RGB data. They are set so that
                // they don't read as an opaque alpha either.
                const uint32_t alpha = c.format == GL_RGB ? 1u : encode(DataChannel::A, 2);
                write(encode(DataChannel::R, 10) | (encode(DataChannel::G, 10) << 10) |
                      (encode(DataChannel::B, 10) << 20) | (alpha << 30));
                return;
            }
            case GL_UNSIGNED_INT_10F_11F_11F_REV:
            {
                const ColorF color(value(DataChannel::R), value(DataChannel::G),
                                   value(DataChannel::B), 1.0f);
                R11G11B10F encoded;
                R11G11B10F::writeColor(&encoded, &color);
                write(encoded);
                return;
            }
            case GL_UNSIGNED_INT_5_9_9_9_REV:
            {
                const ColorF color(value(DataChannel::R), value(DataChannel::G),
                                   value(DataChannel::B), 1.0f);
                R9G9B9E5 encoded;
                R9G9B9E5::writeColor(&encoded, &color);
                write(encoded);
                return;
            }
            case GL_UNSIGNED_INT_24_8:
                write((EncodeUnorm(value(DataChannel::D), 24) << 8) | StencilValue(index));
                return;
            case GL_FLOAT_32_UNSIGNED_INT_24_8_REV:
                // The depth, then the stencil in the 8 least significant bits of a 32 bit word.
                // The other 24 bits of the word are unused, and hold a pattern that isn't zero.
                write(value(DataChannel::D));
                out += 4;
                write(0xC3A5E100u | StencilValue(index));
                return;
            default:
                break;
        }
        const bool isInteger = IsIntegerFormat(c.format);
        for (DataChannel channel : components)
        {
            const float v = value(channel);
            switch (c.type)
            {
                case GL_UNSIGNED_BYTE:
                    write(static_cast<uint8_t>(isInteger ? v : EncodeUnorm(v, 8)));
                    out += 1;
                    break;
                case GL_BYTE:
                    write(static_cast<int8_t>(isInteger ? v : EncodeUnorm(v, 7)));
                    out += 1;
                    break;
                case GL_UNSIGNED_SHORT:
                    write(static_cast<uint16_t>(isInteger ? v : EncodeUnorm(v, 16)));
                    out += 2;
                    break;
                case GL_SHORT:
                    write(static_cast<int16_t>(isInteger ? v : EncodeUnorm(v, 15)));
                    out += 2;
                    break;
                case GL_UNSIGNED_INT:
                    write(static_cast<uint32_t>(isInteger ? v : EncodeUnorm(v, 32)));
                    out += 4;
                    break;
                case GL_INT:
                    write(static_cast<int32_t>(v));
                    out += 4;
                    break;
                case GL_HALF_FLOAT:
                case GL_HALF_FLOAT_OES:
                    write(static_cast<uint16_t>(gl::float32ToFloat16(v)));
                    out += 2;
                    break;
                case GL_FLOAT:
                    write(v);
                    out += 4;
                    break;
                default:
                    UNREACHABLE();
            }
        }
    }

    // The size of the GL data type of the type (OpenGL ES 3.0 table 3.4): of a whole pixel for
    // most packed types, of a component for the others. GL_FLOAT_32_UNSIGNED_INT_24_8_REV has none,
    // and pixel unpack buffer offsets for it are multiples of 4 (section 3.7.2.1).
    size_t elementBytes() const
    {
        const UploadCombination &c = combination();
        switch (c.type)
        {
            case GL_UNSIGNED_BYTE:
            case GL_BYTE:
                return 1;
            case GL_UNSIGNED_SHORT:
            case GL_SHORT:
            case GL_HALF_FLOAT:
            case GL_HALF_FLOAT_OES:
            case GL_UNSIGNED_SHORT_5_6_5:
            case GL_UNSIGNED_SHORT_4_4_4_4:
            case GL_UNSIGNED_SHORT_5_5_5_1:
                return 2;
            default:
                return 4;
        }
    }

    bool isPackedType() const
    {
        switch (combination().type)
        {
            case GL_UNSIGNED_SHORT_5_6_5:
            case GL_UNSIGNED_SHORT_4_4_4_4:
            case GL_UNSIGNED_SHORT_5_5_5_1:
            case GL_UNSIGNED_INT_2_10_10_10_REV:
            case GL_UNSIGNED_INT_10F_11F_11F_REV:
            case GL_UNSIGNED_INT_5_9_9_9_REV:
            case GL_UNSIGNED_INT_24_8:
            case GL_FLOAT_32_UNSIGNED_INT_24_8_REV:
                return true;
            default:
                return false;
        }
    }

    size_t pixelBytes() const
    {
        if (combination().type == GL_FLOAT_32_UNSIGNED_INT_24_8_REV)
        {
            return 8;
        }
        return isPackedType() ? elementBytes()
                              : elementBytes() * DataComponents(combination().format).size();
    }

    // The 8 bit value the test shader writes for a channel of the texture with the value of a
    // channel of the data, and the difference to allow.
    std::pair<int, int> expectedChannel(int index, DataChannel channel) const
    {
        const UploadCombination &c = combination();
        const float value          = channelValue(index, channel);
        if (channel == DataChannel::S)
        {
            // The shader writes the stencil divided by 255.
            return {static_cast<int>(value), 0};
        }
        switch (c.kind)
        {
            case Kind::Integer:
                // The shader writes the integer divided by 8.
                return {static_cast<int>(std::round(value / 8.0f * 255.0f)), 1};
            case Kind::Float:
                return {static_cast<int>(std::round(value * 255.0f)), 2};
            case Kind::SRGB:
            {
                const uint8_t encoded = static_cast<uint8_t>(EncodeUnorm(value, 8));
                if (channel == DataChannel::A)
                {
                    return {encoded, 1};
                }
                return {static_cast<int>(std::round(gl::sRGBToLinear(encoded) * 255.0f)), 2};
            }
            case Kind::Normalized:
            {
                const uint32_t dataBits    = DataBits(c.type, channel);
                const uint32_t textureBits = TextureBits(c, channel);
                const float stored         = Quantize(Quantize(value, dataBits), textureBits);
                // Storing more bits than the texture's is allowed, so the result can be off by
                // one step of the texture's bits, or of the 8 bits of the framebuffer.
                int tolerance = 1;
                if (textureBits > 2 && textureBits < 8)
                {
                    const double step = 255.0 / static_cast<double>((1u << textureBits) - 1);
                    tolerance         = static_cast<int>(std::ceil(step)) + 1;
                }
                return {static_cast<int>(std::round(stored * 255.0f)), tolerance};
            }
        }
        UNREACHABLE();
        return {0, 0};
    }

    // The color the test shader writes for a pixel of the texture, and the difference to allow
    // in each channel. A negative difference means any value.
    std::pair<GLColor, std::array<int, 4>> expectedColor(int index) const
    {
        const UploadCombination &c = combination();
        // The value sampling returns for missing channels, OpenGL ES 3.0 section 3.8.15.
        const int one = c.kind == Kind::Integer ? 32 : 255;
        std::array<std::pair<int, int>, 4> channels;
        auto channel = [&](DataChannel dataChannel) { return expectedChannel(index, dataChannel); };
        const std::pair<int, int> zero{0, 0};
        const std::pair<int, int> opaque{one, 1};
        const std::pair<int, int> any{0, -1};
        switch (c.channels)
        {
            case Channels::RGBA:
                channels = {channel(DataChannel::R), channel(DataChannel::G),
                            channel(DataChannel::B), channel(DataChannel::A)};
                break;
            case Channels::RGB:
                channels = {channel(DataChannel::R), channel(DataChannel::G),
                            channel(DataChannel::B), opaque};
                break;
            case Channels::RG:
                channels = {channel(DataChannel::R), channel(DataChannel::G), zero, opaque};
                break;
            case Channels::R:
                channels = {channel(DataChannel::R), zero, zero, opaque};
                break;
            case Channels::Luminance:
                channels = {channel(DataChannel::L), channel(DataChannel::L),
                            channel(DataChannel::L), opaque};
                break;
            case Channels::LuminanceAlpha:
                channels = {channel(DataChannel::L), channel(DataChannel::L),
                            channel(DataChannel::L), channel(DataChannel::A)};
                break;
            case Channels::Alpha:
                channels = {zero, zero, zero, channel(DataChannel::A)};
                break;
            case Channels::Depth:
            case Channels::DepthStencil:
                // expectDepths() checks the depths.
                UNREACHABLE();
                break;
            case Channels::Stencil:
                channels = {channel(DataChannel::S), any, any, any};
                break;
        }
        GLColor color;
        std::array<int, 4> tolerance;
        for (size_t i = 0; i < 4; ++i)
        {
            color.data()[i] = static_cast<GLubyte>(std::clamp(channels[i].first, 0, 255));
            tolerance[i]    = channels[i].second;
        }
        return {color, tolerance};
    }

    // The fragment shader that writes the values sampling returns for a texel of a color or
    // stencil texture to an RGBA8 color buffer. It writes integers divided by 8, and stencils
    // divided by 255.
    std::string fragmentShader() const
    {
        const UploadCombination &c = combination();
        const char *sampler        = "sampler2D";
        const char *scale          = "";
        if (c.kind == Kind::Integer)
        {
            sampler = IsSignedIntegerType(c.type) ? "isampler2D" : "usampler2D";
            scale   = c.channels == Channels::Stencil ? " / 255.0" : " / 8.0";
        }
        std::ostringstream fs;
        fs << "#version 300 es\n"
              "precision highp float;\n"
              "uniform highp "
           << sampler
           << " tex;\n"
              "out vec4 color;\n"
              "void main()\n"
              "{\n"
              "    color = vec4(texelFetch(tex, ivec2(gl_FragCoord.xy), 0))"
           << scale
           << ";\n"
              "}\n";
        return fs.str();
    }

    // Draws the texture bound to texture unit 0 with the fragment shader into a color buffer of
    // the size of the texture and of the given format, and reads the pixels of the color buffer
    // with the given format and type.
    void drawTexture(const std::string &fs,
                     GLenum colorFormat,
                     GLenum readFormat,
                     GLenum readType,
                     void *pixels)
    {
        GLProgram program;
        program.makeRaster(essl3_shaders::vs::Simple(), fs.c_str());
        ASSERT_TRUE(program.valid());
        glUseProgram(program);
        glUniform1i(glGetUniformLocation(program, "tex"), 0);

        GLRenderbuffer renderbuffer;
        glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
        glRenderbufferStorage(GL_RENDERBUFFER, colorFormat, kUploadTextureSize, kUploadTextureSize);
        GLFramebuffer framebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                  renderbuffer);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        glViewport(0, 0, kUploadTextureSize, kUploadTextureSize);
        drawQuad(program, essl3_shaders::PositionAttrib(), 0.5f);
        ASSERT_GL_NO_ERROR();
        glReadPixels(0, 0, kUploadTextureSize, kUploadTextureSize, readFormat, readType, pixels);
        ASSERT_GL_NO_ERROR();
    }

    // Expects the pixels of the region of the color or stencil texture to sample as the values of
    // the data. Rows of the data start rowPixels pixels apart.
    void expectColors(int x, int y, int width, int height, int rowPixels)
    {
        std::vector<GLColor> actual(kUploadTextureSize * kUploadTextureSize);
        ASSERT_NO_FATAL_FAILURE(
            drawTexture(fragmentShader(), GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, actual.data()));
        for (int row = 0; row < height; ++row)
        {
            for (int column = 0; column < width; ++column)
            {
                const auto [expected, tolerance] = expectedColor(row * rowPixels + column);
                const GLColor &pixel = actual[(y + row) * kUploadTextureSize + x + column];
                for (size_t i = 0; i < 4; ++i)
                {
                    if (tolerance[i] >= 0)
                    {
                        EXPECT_NEAR(expected.data()[i], pixel.data()[i], tolerance[i])
                            << "channel " << i << " of x: " << x + column << " y: " << y + row
                            << ", expected " << expected << ", actual " << pixel;
                    }
                }
            }
        }
    }

    // Expects the pixels of the region of the depth or depth stencil texture to sample as the
    // depths of the data. Sampling returns the depth in red and 1 in alpha (OpenGL ES 3.0 section
    // 3.9.2), which the shader writes as the bits of the floats to an unsigned integer color
    // buffer, so that glReadPixels returns them exactly. Floating point depths are those of the
    // data. Normalized depths convert back to the stored value of the texture's bits, or of 24 bits
    // for textures of more. Floats hold distinct values for all 24 bit values, but adjacent ones
    // differ by about a step of 24 bits in [0.5, 1], so a conversion to float that isn't rounded to
    // the nearest float can convert back to an adjacent value. Rows of the data start rowPixels
    // pixels apart.
    void expectDepths(int x, int y, int width, int height, int rowPixels)
    {
        constexpr char kDepthFS[] = R"(#version 300 es
precision highp float;
uniform highp sampler2D tex;
out highp uvec4 color;
void main()
{
    vec4 depth = texelFetch(tex, ivec2(gl_FragCoord.xy), 0);
    color = uvec4(floatBitsToUint(depth.r), 0u, 0u, floatBitsToUint(depth.a));
})";
        std::vector<GLuint> actual(kUploadTextureSize * kUploadTextureSize * 4);
        ASSERT_NO_FATAL_FAILURE(
            drawTexture(kDepthFS, GL_RGBA32UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT, actual.data()));

        const UploadCombination &c     = combination();
        const uint32_t dataBits        = DataBits(c.type, DataChannel::D);
        const uint32_t textureBits     = TextureBits(c, DataChannel::D);
        const uint32_t comparedBits    = std::min<uint32_t>(textureBits, 24);
        const double comparedMax       = static_cast<double>((1u << comparedBits) - 1);
        const double comparedTolerance = comparedBits > 16 ? 1.0 : 0.0;
        for (int row = 0; row < height; ++row)
        {
            for (int column = 0; column < width; ++column)
            {
                const float value   = channelValue(row * rowPixels + column, DataChannel::D);
                const GLuint *pixel = &actual[((y + row) * kUploadTextureSize + x + column) * 4];
                const float depth   = gl::bitCast<float>(pixel[0]);
                if (c.kind == Kind::Float)
                {
                    EXPECT_EQ(gl::bitCast<GLuint>(value), pixel[0])
                        << "depth " << value << " expected, " << depth
                        << " found at x: " << x + column << " y: " << y + row;
                }
                else
                {
                    const float stored = Quantize(Quantize(value, dataBits), textureBits);
                    EXPECT_NEAR(std::round(stored * comparedMax), std::round(depth * comparedMax),
                                comparedTolerance)
                        << "depth " << stored << " expected, " << depth
                        << " found at x: " << x + column << " y: " << y + row;
                }
                EXPECT_EQ(gl::bitCast<GLuint>(1.0f), pixel[3])
                    << "alpha 1 expected, " << gl::bitCast<float>(pixel[3])
                    << " found at x: " << x + column << " y: " << y + row;
            }
        }
    }

    // The color that the stencil check draws at the pixels whose stencil is that of the pixel of
    // the data at the index.
    static GLColor StencilColor(int index)
    {
        return GLColor(static_cast<GLubyte>(0x10 + 0x0F * index),
                       static_cast<GLubyte>(0xF0 - 0x0F * index), 0x80, 0xFF);
    }

    // Expects the pixels of the region of the depth stencil or stencil texture to have the stencils
    // of the data. Rows of the data start rowPixels pixels apart. The texture is the stencil
    // attachment of a framebuffer. A draw for each pixel of the data passes the stencil test at the
    // pixels whose stencil is that of the pixel, and writes a color of its own, so that each pixel
    // shows the stencil it has.
    void expectStencils(GLuint texture, int x, int y, int width, int height, int rowPixels)
    {
        const UploadCombination &c = combination();
        ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
        const GLint colorLocation = glGetUniformLocation(program, essl1_shaders::ColorUniform());

        GLRenderbuffer renderbuffer;
        glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kUploadTextureSize, kUploadTextureSize);
        GLFramebuffer framebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                  renderbuffer);
        glFramebufferTexture2D(
            GL_FRAMEBUFFER,
            c.channels == Channels::Stencil ? GL_STENCIL_ATTACHMENT : GL_DEPTH_STENCIL_ATTACHMENT,
            GL_TEXTURE_2D, texture, 0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        glViewport(0, 0, kUploadTextureSize, kUploadTextureSize);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);

        glEnable(GL_STENCIL_TEST);
        glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        glUseProgram(program);
        for (int index = 0; index < (height - 1) * rowPixels + width; ++index)
        {
            glStencilFunc(GL_EQUAL, StencilValue(index), 0xFF);
            glUniform4fv(colorLocation, 1, StencilColor(index).toNormalizedVector().data());
            drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f);
        }
        glDisable(GL_STENCIL_TEST);
        ASSERT_GL_NO_ERROR();

        for (int row = 0; row < height; ++row)
        {
            for (int column = 0; column < width; ++column)
            {
                const int index = row * rowPixels + column;
                EXPECT_PIXEL_COLOR_EQ(x + column, y + row, StencilColor(index))
                    << "stencil " << StencilValue(index) << " expected at x: " << x + column
                    << " y: " << y + row;
            }
        }
    }
};

// Tests that glTexImage2D and glTexSubImage2D convert the data of every format and type the
// internal format of the texture accepts to the values of the internal format, and generate an
// error if the extensions the combination needs are not enabled.
TEST_P(TextureUploadFormatCombinationTest, Upload)
{
    const UploadCombination &c        = combination();
    const UploadFunction function     = std::get<1>(GetParam()).function;
    const UploadDataSource dataSource = std::get<1>(GetParam()).dataSource;
    const UploadRowLength rowLength   = std::get<1>(GetParam()).rowLength;

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    // The uploaded region: the whole texture, or a part of it whose rows of 3 pixels need
    // padding for the default GL_UNPACK_ALIGNMENT of 4 with 1 and 3 byte pixels.
    int x = 0, y = 0, width = kUploadTextureSize, height = kUploadTextureSize;
    if (function == UploadFunction::TexSubImage2D)
    {
        x      = 1;
        y      = 1;
        width  = 3;
        height = 2;
    }

    // The pixels from the start of a row of the data to the start of the next row. The pixels
    // that rows share have the same index.
    const int rowPixels   = rowLength == UploadRowLength::LessThanWidth ? width - 1 : width;
    const size_t rowPitch = rowLength == UploadRowLength::LessThanWidth
                                ? pixelBytes() * rowPixels
                                : rx::roundUpPow2<size_t>(pixelBytes() * width, 4);
    std::vector<uint8_t> data(rowPitch * (height - 1) + pixelBytes() * width + 8, 0);
    for (int row = 0; row < height; ++row)
    {
        for (int column = 0; column < width; ++column)
        {
            encodePixel(row * rowPixels + column,
                        data.data() + row * rowPitch + column * pixelBytes());
        }
    }

    if (function == UploadFunction::TexSubImage2D)
    {
        if (IsUnsizedInternalFormat(c.internalFormat))
        {
            glTexImage2D(GL_TEXTURE_2D, 0, c.internalFormat, kUploadTextureSize, kUploadTextureSize,
                         0, c.format, c.type, nullptr);
        }
        else
        {
            glTexStorage2D(GL_TEXTURE_2D, 1, c.internalFormat, kUploadTextureSize,
                           kUploadTextureSize);
        }
        // Without the extensions the internal format, or the format and type, is invalid.
        if (glGetError() != GL_NO_ERROR)
        {
            EXPECT_FALSE(isSupported());
            return;
        }
    }

    GLBuffer unpackBuffer;
    const void *pixels = data.data();
    if (dataSource != UploadDataSource::ClientMemory)
    {
        const size_t offset =
            dataSource == UploadDataSource::PixelUnpackBufferAtOffset ? elementBytes() : 0;
        std::vector<uint8_t> bufferData(offset, 0);
        bufferData.insert(bufferData.end(), data.begin(), data.end());
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
        glBufferData(GL_PIXEL_UNPACK_BUFFER, bufferData.size(), bufferData.data(), GL_STATIC_DRAW);
        pixels = reinterpret_cast<const void *>(offset);
    }
    if (rowLength == UploadRowLength::LessThanWidth)
    {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, rowPixels);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    }
    if (function == UploadFunction::TexImage2D)
    {
        glTexImage2D(GL_TEXTURE_2D, 0, c.internalFormat, kUploadTextureSize, kUploadTextureSize, 0,
                     c.format, c.type, pixels);
    }
    else
    {
        glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, width, height, c.format, c.type, pixels);
    }
    const GLenum uploadError = glGetError();
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    if (!isSupported())
    {
        EXPECT_NE(static_cast<GLenum>(GL_NO_ERROR), uploadError);
        return;
    }
    ASSERT_EQ(static_cast<GLenum>(GL_NO_ERROR), uploadError);

    if (c.channels == Channels::Depth || c.channels == Channels::DepthStencil)
    {
        expectDepths(x, y, width, height, rowPixels);
    }
    else
    {
        expectColors(x, y, width, height, rowPixels);
    }
    if (c.channels == Channels::DepthStencil || c.channels == Channels::Stencil)
    {
        expectStencils(texture, x, y, width, height, rowPixels);
    }
}

}  // anonymous namespace

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(TextureUploadFormatCombinationTest);
ANGLE_INSTANTIATE_TEST_COMBINE_1(TextureUploadFormatCombinationTest,
                                 UploadCombinationTestPrint,
                                 testing::ValuesIn(AllUploadVariants()),
                                 ANGLE_ALL_TEST_PLATFORMS_ES3,
                                 ES3_WEBGPU());

namespace
{
// An unsized depth or depth stencil internal format, which is also the format of the data, and a
// type for it.
struct UnsizedDepthFormat
{
    GLenum format;
    GLenum type;
};

constexpr UnsizedDepthFormat kUnsizedDepthFormats[] = {
    {GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT},
    {GL_DEPTH_COMPONENT, GL_UNSIGNED_INT},
    {GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8},
};

enum class UploadPixels
{
    Data,
    NullData,
};

using UnsizedDepthUploadTestParams =
    std::tuple<angle::PlatformParameters, UnsizedDepthFormat, UploadPixels>;

std::string UnsizedDepthUploadTestPrint(
    const ::testing::TestParamInfo<UnsizedDepthUploadTestParams> &info)
{
    const UnsizedDepthFormat &format = std::get<1>(info.param);
    std::ostringstream out;
    out << std::get<0>(info.param) << "__"
        << gl::GLenumToString(gl::GLESEnum::AllEnums, format.format) << "_"
        << gl::GLenumToString(gl::GLESEnum::AllEnums, format.type) << "_"
        << (std::get<2>(info.param) == UploadPixels::Data ? "Data" : "NullData");
    return out.str();
}

// WebGL contexts, with the extensions disabled at the start.
class TextureUploadUnsizedDepthWebGLTest : public ANGLETest<UnsizedDepthUploadTestParams>
{
  protected:
    TextureUploadUnsizedDepthWebGLTest()
    {
        setWebGLCompatibilityEnabled(true);
        setExtensionsEnabled(false);
    }
};

// Tests that glTexImage2D rejects the unsized depth and depth stencil internal formats in WebGL
// contexts. WebGL 1 takes them as the internal format and the format only with
// WEBGL_depth_texture, which the test doesn't enable, so they are invalid enums. WebGL 2 has no
// such extension, and OpenGL ES 3.0 table 3.3 doesn't list them, so the combination of internal
// format, format and type is invalid (section 3.8.3).
TEST_P(TextureUploadUnsizedDepthWebGLTest, TexImage2D)
{
    const UnsizedDepthFormat &format = std::get<1>(GetParam());
    const std::array<GLuint, kUploadTextureSize * kUploadTextureSize> data{};

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, format.format, kUploadTextureSize, kUploadTextureSize, 0,
                 format.format, format.type,
                 std::get<2>(GetParam()) == UploadPixels::Data ? data.data() : nullptr);
    EXPECT_GL_ERROR(getClientMajorVersion() < 3 ? GL_INVALID_ENUM : GL_INVALID_OPERATION);
}

}  // anonymous namespace

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(TextureUploadUnsizedDepthWebGLTest);
ANGLE_INSTANTIATE_TEST_COMBINE_2(TextureUploadUnsizedDepthWebGLTest,
                                 UnsizedDepthUploadTestPrint,
                                 testing::ValuesIn(kUnsizedDepthFormats),
                                 testing::Values(UploadPixels::Data, UploadPixels::NullData),
                                 ANGLE_ALL_TEST_PLATFORMS_ES2,
                                 ANGLE_ALL_TEST_PLATFORMS_ES3);
