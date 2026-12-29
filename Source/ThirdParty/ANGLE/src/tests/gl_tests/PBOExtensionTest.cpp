//
// Copyright 2015 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#include "test_utils/ANGLETest.h"
#include "test_utils/gl_raii.h"

#include <array>
#include <cstring>
#include <string>
#include <vector>

using namespace angle;

namespace
{
constexpr char kVS[] = R"(attribute vec4 aTest;
attribute vec2 aPosition;
varying vec4 vTest;

void main()
{
    vTest        = aTest;
    gl_Position  = vec4(aPosition, 0.0, 1.0);
    gl_PointSize = 1.0;
})";

constexpr char kFS[] = R"(precision mediump float;
varying vec4 vTest;
void main()
{
    gl_FragColor = vTest;
})";
}  // namespace

class PBOExtensionTest : public ANGLETest<>
{
  protected:
    PBOExtensionTest()
    {
        setWindowWidth(32);
        setWindowHeight(32);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

    void testSetUp() override
    {
        if (IsGLExtensionEnabled("NV_pixel_buffer_object"))
        {
            glGenBuffers(1, &mPBO);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, mPBO);
            glBufferData(GL_PIXEL_PACK_BUFFER, 4 * getWindowWidth() * getWindowHeight(), nullptr,
                         GL_STATIC_DRAW);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);

            mProgram = CompileProgram(kVS, kFS);

            glGenBuffers(1, &mPositionVBO);
            glBindBuffer(GL_ARRAY_BUFFER, mPositionVBO);
            glBufferData(GL_ARRAY_BUFFER, 128, nullptr, GL_DYNAMIC_DRAW);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
        }
        ASSERT_GL_NO_ERROR();
    }

    void testTearDown() override
    {
        glDeleteBuffers(1, &mPBO);
        glDeleteProgram(mProgram);
    }

    GLuint mPBO         = 0;
    GLuint mProgram     = 0;
    GLuint mPositionVBO = 0;
};

TEST_P(PBOExtensionTest, PBOWithOtherTarget)
{
    if (IsGLExtensionEnabled("NV_pixel_buffer_object"))
    {
        glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        EXPECT_GL_NO_ERROR();

        glBindBuffer(GL_PIXEL_PACK_BUFFER, mPBO);
        glReadPixels(0, 0, 16, 16, GL_RGBA, GL_UNSIGNED_BYTE, 0);

        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glBindBuffer(GL_ARRAY_BUFFER, mPBO);

        const Span<const GLColor> pixels =
            MapBufferRangeEXT<const GLColor>(GL_ARRAY_BUFFER, 0, 32, GL_MAP_READ_BIT);
        EXPECT_GL_NO_ERROR();

        EXPECT_EQ(GLColor::red, pixels[0]);

        glUnmapBufferOES(GL_ARRAY_BUFFER);
    }
    EXPECT_GL_NO_ERROR();
}

TEST_P(PBOExtensionTest, PBOWithExistingData)
{
    if (IsGLExtensionEnabled("NV_pixel_buffer_object"))
    {
        // Clear backbuffer to red
        glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        EXPECT_GL_NO_ERROR();

        // Read 16x16 region from red backbuffer to PBO
        glBindBuffer(GL_PIXEL_PACK_BUFFER, mPBO);
        glReadPixels(0, 0, 16, 16, GL_RGBA, GL_UNSIGNED_BYTE, 0);

        // Clear backbuffer to green
        glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        EXPECT_GL_NO_ERROR();

        // Read 16x16 region from green backbuffer to PBO at offset 16
        glReadPixels(0, 0, 16, 16, GL_RGBA, GL_UNSIGNED_BYTE, reinterpret_cast<void *>(16));
        // Map through pixel 16, the last one checked below.
        const Span<const GLColor> pixels = MapBufferRangeEXT<const GLColor>(
            GL_PIXEL_PACK_BUFFER, 0, 17 * sizeof(GLColor), GL_MAP_READ_BIT);
        EXPECT_GL_NO_ERROR();

        // Test pixel 0 is red (existing data)
        EXPECT_EQ(GLColor::red, pixels[0]);

        // Test pixel 16 is green (new data)
        EXPECT_EQ(GLColor::green, pixels[16]);

        glUnmapBufferOES(GL_PIXEL_PACK_BUFFER);
    }
    EXPECT_GL_NO_ERROR();
}

// Tests the uploads to textures from pixel unpack buffers. The OpenGL ES 3.0 specification, section
// 3.7.1, says that the data argument of an upload is an offset into the buffer bound to
// GL_PIXEL_UNPACK_BUFFER, and section 3.7.2 that the unpack parameters lay out the data from that
// offset as they lay out data in client memory.
class PixelUnpackBufferTestES3 : public ANGLETest<>
{
  protected:
    static constexpr GLsizei kWindowSize = 128;

    PixelUnpackBufferTestES3()
    {
        setWindowWidth(kWindowSize);
        setWindowHeight(kWindowSize);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

    // Where the data of an upload is.
    enum class Source
    {
        // In client memory, with no pixel unpack buffer bound.
        ClientMemory,
        // In a pixel unpack buffer, written by glBufferData.
        BufferData,
        // In a pixel unpack buffer, written by glBufferSubData just before the upload.
        BufferSubData,
        // In a pixel unpack buffer, copied from another buffer by glCopyBufferSubData just before
        // the upload.
        CopyBufferSubData,
    };

    static const char *GetSourceName(Source source)
    {
        switch (source)
        {
            case Source::ClientMemory:
                return "ClientMemory";
            case Source::BufferData:
                return "BufferData";
            case Source::BufferSubData:
                return "BufferSubData";
            case Source::CopyBufferSubData:
                return "CopyBufferSubData";
        }
        return "";
    }

    // An upload to the level 0 of a texture.
    struct Upload
    {
        // GL_TEXTURE_2D, a face of a cube map, GL_TEXTURE_3D or GL_TEXTURE_2D_ARRAY.
        GLenum target         = GL_TEXTURE_2D;
        GLenum internalFormat = GL_RGBA8;
        GLenum format         = GL_RGBA;
        GLenum type           = GL_UNSIGNED_BYTE;
        // The size of the level.
        GLsizei width  = 4;
        GLsizei height = 4;
        GLsizei depth  = 1;
        // Whether the upload is a glTexSubImage*D of the region below, to a level that is defined
        // first, rather than a glTexImage*D of the whole level.
        bool subImage     = false;
        GLint x           = 0;
        GLint y           = 0;
        GLint z           = 0;
        GLsizei subWidth  = 0;
        GLsizei subHeight = 0;
        GLsizei subDepth  = 0;
        // The unpack parameters.
        GLint alignment   = 4;
        GLint rowLength   = 0;
        GLint imageHeight = 0;
        GLint skipPixels  = 0;
        GLint skipRows    = 0;
        GLint skipImages  = 0;
        // The offset of the data in the buffer, or in the client memory.
        size_t offset = 0;
    };

    static bool IsCubeFace(GLenum target)
    {
        return target >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && target <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z;
    }

    static bool Is3DUpload(GLenum target)
    {
        return target == GL_TEXTURE_3D || target == GL_TEXTURE_2D_ARRAY;
    }

    static GLenum GetBindTarget(GLenum target)
    {
        return IsCubeFace(target) ? GL_TEXTURE_CUBE_MAP : target;
    }

    static size_t GetPixelBytes(GLenum format, GLenum type)
    {
        if (type == GL_UNSIGNED_SHORT_4_4_4_4)
        {
            return 2;
        }
        switch (format)
        {
            case GL_RGBA:
                return 4;
            case GL_RGB:
                return 3;
            case GL_RED:
                return 1;
            default:
                return 0;
        }
    }

    // The color that a texel of the data at `data` samples as.
    static GLColor GetTexelColor(GLenum format, GLenum type, const uint8_t *data)
    {
        if (type == GL_UNSIGNED_SHORT_4_4_4_4)
        {
            const uint16_t value = static_cast<uint16_t>(data[0] | (data[1] << 8));
            auto channel         = [value](int shift) {
                return static_cast<GLubyte>(((value >> shift) & 0xF) * 17);
            };
            return GLColor(channel(12), channel(8), channel(4), channel(0));
        }
        switch (format)
        {
            case GL_RGBA:
                return GLColor(data[0], data[1], data[2], data[3]);
            case GL_RGB:
                return GLColor(data[0], data[1], data[2], 255);
            case GL_RED:
                return GLColor(data[0], 0, 0, 255);
            default:
                return GLColor::transparentBlack;
        }
    }

    // Data whose bytes differ from those at nearby offsets.
    static std::vector<uint8_t> MakeData(size_t size, uint32_t seed)
    {
        std::vector<uint8_t> data(size);
        for (size_t i = 0; i < size; ++i)
        {
            data[i] = static_cast<uint8_t>(i * 7 + (i >> 8) * 13 + seed * 101 + 1);
        }
        return data;
    }

    // The layout of the data of an upload, as the OpenGL ES 3.0 specification, section 3.7.2, lays
    // it out.
    struct Layout
    {
        size_t pixelBytes  = 0;
        size_t rowStride   = 0;
        size_t imageStride = 0;
        // The offset of the first texel, from the start of the data.
        size_t firstTexel = 0;
        // The size of the data, from the start of the data to the end of its last texel.
        size_t size = 0;

        size_t getTexelOffset(GLint x, GLint y, GLint z) const
        {
            return firstTexel + z * imageStride + y * rowStride + x * pixelBytes;
        }
    };

    static Upload Normalize(Upload upload)
    {
        if (!upload.subImage)
        {
            upload.x         = 0;
            upload.y         = 0;
            upload.z         = 0;
            upload.subWidth  = upload.width;
            upload.subHeight = upload.height;
            upload.subDepth  = upload.depth;
        }
        if (!Is3DUpload(upload.target))
        {
            upload.subDepth = 1;
        }
        return upload;
    }

    static Layout GetLayout(const Upload &upload)
    {
        const bool is3D = Is3DUpload(upload.target);
        Layout layout;
        layout.pixelBytes = GetPixelBytes(upload.format, upload.type);
        const size_t rowPixels =
            upload.rowLength > 0 ? upload.rowLength : static_cast<size_t>(upload.subWidth);
        const size_t alignment = upload.alignment;
        layout.rowStride = (rowPixels * layout.pixelBytes + alignment - 1) / alignment * alignment;
        const size_t imageRows = is3D && upload.imageHeight > 0
                                     ? upload.imageHeight
                                     : static_cast<size_t>(upload.subHeight);
        layout.imageStride     = layout.rowStride * imageRows;
        layout.firstTexel      = upload.offset + upload.skipRows * layout.rowStride +
                                 upload.skipPixels * layout.pixelBytes +
                                 (is3D ? upload.skipImages * layout.imageStride : 0);
        layout.size =
            layout.getTexelOffset(upload.subWidth - 1, upload.subHeight - 1, upload.subDepth - 1) +
            layout.pixelBytes;
        return layout;
    }

    void testSetUp() override
    {
        // Draws the texel p of the layer u_layer at the pixel u_origin + p of the window.
        constexpr char kVS[] = R"(#version 300 es
in vec4 a_position;
void main()
{
    gl_Position = a_position;
})";

        const std::string kFSHeader = R"(#version 300 es
precision highp float;
precision highp int;
uniform ivec2 u_origin;
uniform int u_layer;
uniform vec2 u_size;
out vec4 color;
)";

        auto makeProgram = [&](const char *sampler, const char *body) {
            const std::string fs = kFSHeader + "uniform highp " + sampler + " s;\n" +
                                   "void main()\n{\n" +
                                   "    ivec2 p = ivec2(gl_FragCoord.xy) - u_origin;\n" +
                                   "    vec2 st = (vec2(p) + 0.5) / u_size;\n" + body + "}\n";

            GLuint program = CompileProgram(kVS, fs.c_str());
            EXPECT_NE(0u, program);
            return program;
        };
        m2DProgram = makeProgram("sampler2D", "    color = texelFetch(s, p, 0);\n");
        m3DProgram = makeProgram("sampler3D", "    color = texelFetch(s, ivec3(p, u_layer), 0);\n");
        mArrayProgram =
            makeProgram("sampler2DArray", "    color = texelFetch(s, ivec3(p, u_layer), 0);\n");
        // texture() of the cube maps samples the centers of the texels, and the textures have
        // nearest filtering. The direction to the center of the texel of the face u_layer, from the
        // OpenGL ES 3.0 specification, section 3.8.10, table 3.21.
        mCubeProgram = makeProgram("samplerCube", R"(    vec2 sc = st * 2.0 - 1.0;
    vec3 dir;
    if (u_layer == 0)
        dir = vec3(1.0, -sc.y, -sc.x);
    else if (u_layer == 1)
        dir = vec3(-1.0, -sc.y, sc.x);
    else if (u_layer == 2)
        dir = vec3(sc.x, 1.0, sc.y);
    else if (u_layer == 3)
        dir = vec3(sc.x, -1.0, -sc.y);
    else if (u_layer == 4)
        dir = vec3(sc.x, -sc.y, 1.0);
    else
        dir = vec3(-sc.x, -sc.y, -1.0);
    color = texture(s, dir);
)");
        ASSERT_GL_NO_ERROR();
    }

    void testTearDown() override
    {
        glDeleteProgram(m2DProgram);
        glDeleteProgram(m3DProgram);
        glDeleteProgram(mArrayProgram);
        glDeleteProgram(mCubeProgram);
    }

    GLuint getProgram(GLenum target) const
    {
        switch (target)
        {
            case GL_TEXTURE_2D:
                return m2DProgram;
            case GL_TEXTURE_3D:
                return m3DProgram;
            case GL_TEXTURE_2D_ARRAY:
                return mArrayProgram;
            default:
                return mCubeProgram;
        }
    }

    // Uses the program that draws the layer `layer` of a texture of `target` of `width` x `height`
    // texels, one pixel per texel, from the origin of the window.
    GLuint useProgram(GLenum target, GLsizei width, GLsizei height, GLint layer)
    {
        const GLuint program = getProgram(target);
        glUseProgram(program);
        glUniform2i(glGetUniformLocation(program, "u_origin"), 0, 0);
        glUniform1i(glGetUniformLocation(program, "u_layer"), layer);
        glUniform2f(glGetUniformLocation(program, "u_size"), static_cast<GLfloat>(width),
                    static_cast<GLfloat>(height));
        return program;
    }

    static void SetUnpackState(const Upload &upload)
    {
        glPixelStorei(GL_UNPACK_ALIGNMENT, upload.alignment);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, upload.rowLength);
        glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, upload.imageHeight);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, upload.skipPixels);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, upload.skipRows);
        glPixelStorei(GL_UNPACK_SKIP_IMAGES, upload.skipImages);
    }

    static void ResetUnpackState() { SetUnpackState(Upload()); }

    // Defines the level 0 of `texture`, of every face of a cube map, with texels of `initialData`,
    // except the level that the upload defines. Leaves the texture bound.
    void defineTexture(GLuint texture,
                       const Upload &upload,
                       const std::vector<uint8_t> &initialData)
    {
        const GLenum bindTarget = GetBindTarget(upload.target);
        glBindTexture(bindTarget, texture);
        glTexParameteri(bindTarget, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(bindTarget, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        if (IsCubeFace(upload.target))
        {
            for (GLenum face = GL_TEXTURE_CUBE_MAP_POSITIVE_X;
                 face <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z; ++face)
            {
                if (upload.subImage || face != upload.target)
                {
                    glTexImage2D(face, 0, upload.internalFormat, upload.width, upload.height, 0,
                                 upload.format, upload.type, initialData.data());
                }
            }
        }
        else if (upload.subImage && Is3DUpload(upload.target))
        {
            glTexImage3D(upload.target, 0, upload.internalFormat, upload.width, upload.height,
                         upload.depth, 0, upload.format, upload.type, initialData.data());
        }
        else if (upload.subImage)
        {
            glTexImage2D(upload.target, 0, upload.internalFormat, upload.width, upload.height, 0,
                         upload.format, upload.type, initialData.data());
        }
        ResetUnpackState();
    }

    // Uploads to the bound texture from `pixels`, a pointer to client memory, or an offset into the
    // bound pixel unpack buffer.
    static void DoUpload(const Upload &upload, const void *pixels)
    {
        SetUnpackState(upload);
        if (Is3DUpload(upload.target) && upload.subImage)
        {
            glTexSubImage3D(upload.target, 0, upload.x, upload.y, upload.z, upload.subWidth,
                            upload.subHeight, upload.subDepth, upload.format, upload.type, pixels);
        }
        else if (Is3DUpload(upload.target))
        {
            glTexImage3D(upload.target, 0, upload.internalFormat, upload.width, upload.height,
                         upload.depth, 0, upload.format, upload.type, pixels);
        }
        else if (upload.subImage)
        {
            glTexSubImage2D(upload.target, 0, upload.x, upload.y, upload.subWidth, upload.subHeight,
                            upload.format, upload.type, pixels);
        }
        else
        {
            glTexImage2D(upload.target, 0, upload.internalFormat, upload.width, upload.height, 0,
                         upload.format, upload.type, pixels);
        }
        ResetUnpackState();
    }

    // Puts `data` in `unpackBuffer` as `source` does, and binds it to GL_PIXEL_UNPACK_BUFFER.
    static void FillUnpackBuffer(Source source,
                                 const std::vector<uint8_t> &data,
                                 GLuint unpackBuffer,
                                 GLuint copySourceBuffer)
    {
        const GLsizeiptr size = static_cast<GLsizeiptr>(data.size());
        switch (source)
        {
            case Source::ClientMemory:
                break;
            case Source::BufferData:
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
                glBufferData(GL_PIXEL_UNPACK_BUFFER, size, data.data(), GL_STATIC_DRAW);
                break;
            case Source::BufferSubData:
            {
                const std::vector<uint8_t> garbage(data.size(), 0xEE);
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
                glBufferData(GL_PIXEL_UNPACK_BUFFER, size, garbage.data(), GL_DYNAMIC_DRAW);
                glBufferSubData(GL_PIXEL_UNPACK_BUFFER, 0, size, data.data());
                break;
            }
            case Source::CopyBufferSubData:
                glBindBuffer(GL_COPY_READ_BUFFER, copySourceBuffer);
                glBufferData(GL_COPY_READ_BUFFER, size, data.data(), GL_STATIC_DRAW);
                glBindBuffer(GL_COPY_WRITE_BUFFER, unpackBuffer);
                glBufferData(GL_COPY_WRITE_BUFFER, size, nullptr, GL_STATIC_DRAW);
                glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, size);
                glBindBuffer(GL_COPY_READ_BUFFER, 0);
                glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
                break;
        }
    }

    // Draws the layer `layer` of the level 0 of `texture`, or the face `layer` of a cube map, to
    // the window, one pixel per texel, and reads it back.
    std::vector<GLColor> readLayer(GLuint texture, const Upload &upload, GLint layer)
    {
        const GLuint program =
            useProgram(GetBindTarget(upload.target), upload.width, upload.height, layer);
        glBindTexture(GetBindTarget(upload.target), texture);
        glViewport(0, 0, upload.width, upload.height);
        drawQuad(program, essl3_shaders::PositionAttrib(), 0.5f);
        std::vector<GLColor> pixels(upload.width * upload.height);
        glReadPixels(0, 0, upload.width, upload.height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glViewport(0, 0, getWindowWidth(), getWindowHeight());
        return pixels;
    }

    // Expects the level 0 of `texture` to have the texels of the upload from `data` in the region
    // of the upload, and the texels of `initialData` elsewhere.
    void expectUpload(GLuint texture,
                      const Upload &upload,
                      const std::vector<uint8_t> &initialData,
                      const std::vector<uint8_t> &data)
    {
        const Layout layout = GetLayout(upload);
        const GLColor initialColor =
            initialData.empty() ? GLColor::transparentBlack
                                : GetTexelColor(upload.format, upload.type, initialData.data());
        const bool isCube      = IsCubeFace(upload.target);
        const GLint layerCount = isCube ? 1 : upload.depth;
        for (GLint layer = 0; layer < layerCount; ++layer)
        {
            const GLint layerIndex =
                isCube ? static_cast<GLint>(upload.target - GL_TEXTURE_CUBE_MAP_POSITIVE_X) : layer;
            const std::vector<GLColor> pixels = readLayer(texture, upload, layerIndex);
            ASSERT_GL_NO_ERROR();
            const GLint z = isCube ? 0 : layer;
            for (GLint y = 0; y < upload.height; ++y)
            {
                for (GLint x = 0; x < upload.width; ++x)
                {
                    const bool inRegion = x >= upload.x && x < upload.x + upload.subWidth &&
                                          y >= upload.y && y < upload.y + upload.subHeight &&
                                          z >= upload.z && z < upload.z + upload.subDepth;
                    const GLColor expected =
                        inRegion ? GetTexelColor(upload.format, upload.type,
                                                 &data[layout.getTexelOffset(
                                                     x - upload.x, y - upload.y, z - upload.z)])
                                 : initialColor;
                    const GLColor &actual = pixels[y * upload.width + x];
                    const auto near = [](GLubyte a, GLubyte b) { return std::abs(a - b) <= 1; };
                    if (!near(expected.R, actual.R) || !near(expected.G, actual.G) ||
                        !near(expected.B, actual.B) || !near(expected.A, actual.A))
                    {
                        // Report the first texel that differs in each layer.
                        ADD_FAILURE() << "Texel (" << x << ", " << y << ", " << z << "): expected "
                                      << expected << ", actual " << actual;
                        y = upload.height;
                        break;
                    }
                }
            }
        }
    }

    // Tests `upload` from each source.
    void testUpload(const Upload &uploadIn)
    {
        const Upload upload = Normalize(uploadIn);
        const Layout layout = GetLayout(upload);
        // The buffer has a few bytes past the data, which the upload doesn't read.
        const size_t dataSize           = (layout.size + 3) / 4 * 4 + 8;
        const std::vector<uint8_t> data = MakeData(dataSize, 0);
        const std::vector<uint8_t> initialData(
            upload.width * upload.height * upload.depth * layout.pixelBytes, 0xC3);
        for (Source source : {Source::ClientMemory, Source::BufferData, Source::BufferSubData,
                              Source::CopyBufferSubData})
        {
            SCOPED_TRACE(GetSourceName(source));
            GLTexture texture;
            GLBuffer unpackBuffer;
            GLBuffer copySourceBuffer;
            defineTexture(texture, upload, initialData);
            FillUnpackBuffer(source, data, unpackBuffer, copySourceBuffer);
            const void *pixels = source == Source::ClientMemory
                                     ? static_cast<const void *>(data.data() + upload.offset)
                                     : reinterpret_cast<const void *>(upload.offset);
            DoUpload(upload, pixels);
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            ASSERT_GL_NO_ERROR();
            expectUpload(texture, upload, initialData, data);
        }
    }

    GLuint m2DProgram    = 0;
    GLuint m3DProgram    = 0;
    GLuint mArrayProgram = 0;
    GLuint mCubeProgram  = 0;
};

// Tests a glTexImage2D of the data at the offset 0.
TEST_P(PixelUnpackBufferTestES3, TexImage2D)
{
    Upload upload;
    testUpload(upload);
}

// Tests a glTexImage2D of the data at a nonzero offset.
TEST_P(PixelUnpackBufferTestES3, TexImage2DWithOffset)
{
    Upload upload;
    upload.offset = 20;
    testUpload(upload);
}

// Tests a glTexSubImage2D of the data at the offset 0.
TEST_P(PixelUnpackBufferTestES3, TexSubImage2D)
{
    Upload upload;
    upload.width     = 8;
    upload.height    = 8;
    upload.subImage  = true;
    upload.x         = 2;
    upload.y         = 1;
    upload.subWidth  = 4;
    upload.subHeight = 5;
    testUpload(upload);
}

// Tests a glTexSubImage2D of the data at a nonzero offset.
TEST_P(PixelUnpackBufferTestES3, TexSubImage2DWithOffset)
{
    Upload upload;
    upload.width     = 8;
    upload.height    = 8;
    upload.subImage  = true;
    upload.x         = 3;
    upload.y         = 2;
    upload.subWidth  = 5;
    upload.subHeight = 3;
    upload.offset    = 36;
    testUpload(upload);
}

// Tests a glTexImage2D of rows of 256 bytes, which WebGPU can copy from a buffer to a texture.
TEST_P(PixelUnpackBufferTestES3, TexImage2DRowsOf256Bytes)
{
    Upload upload;
    upload.width  = 64;
    upload.height = 4;
    testUpload(upload);
}

// Tests a glTexSubImage2D of rows of 256 bytes at a nonzero offset.
TEST_P(PixelUnpackBufferTestES3, TexSubImage2DRowsOf256BytesWithOffset)
{
    Upload upload;
    upload.width     = 64;
    upload.height    = 4;
    upload.subImage  = true;
    upload.y         = 1;
    upload.subWidth  = 64;
    upload.subHeight = 3;
    upload.offset    = 256 + 16;
    testUpload(upload);
}

// Tests a glTexSubImage2D of a single row at an offset that is not a multiple of 4.
TEST_P(PixelUnpackBufferTestES3, TexSubImage2DSingleRow)
{
    Upload upload;
    upload.internalFormat = GL_R8;
    upload.format         = GL_RED;
    upload.width          = 8;
    upload.height         = 4;
    upload.subImage       = true;
    upload.x              = 1;
    upload.y              = 2;
    upload.subWidth       = 6;
    upload.subHeight      = 1;
    upload.offset         = 3;
    testUpload(upload);
}

// Tests GL_UNPACK_ROW_LENGTH that makes rows of 256 bytes.
TEST_P(PixelUnpackBufferTestES3, RowLengthOf256Bytes)
{
    Upload upload;
    upload.width     = 8;
    upload.height    = 8;
    upload.subImage  = true;
    upload.x         = 1;
    upload.y         = 2;
    upload.subWidth  = 5;
    upload.subHeight = 3;
    upload.rowLength = 64;
    upload.offset    = 4;
    testUpload(upload);
}

// Tests GL_UNPACK_ROW_LENGTH that makes rows of other sizes.
TEST_P(PixelUnpackBufferTestES3, RowLength)
{
    Upload upload;
    upload.width     = 8;
    upload.height    = 8;
    upload.subImage  = true;
    upload.x         = 1;
    upload.y         = 2;
    upload.subWidth  = 5;
    upload.subHeight = 3;
    upload.rowLength = 7;
    upload.offset    = 8;
    testUpload(upload);
}

// Tests a glTexImage2D with GL_UNPACK_ROW_LENGTH less than the width, which makes rows of 256
// bytes that overlap. Each row starts 256 bytes after the previous one, and its last texels are
// the first texels of the next row.
TEST_P(PixelUnpackBufferTestES3, RowLengthLessThanWidth)
{
    Upload upload;
    upload.width     = 80;
    upload.height    = 3;
    upload.rowLength = 64;
    upload.offset    = 4;
    testUpload(upload);
}

// Tests a glTexSubImage2D with GL_UNPACK_ROW_LENGTH less than the width, which makes rows of 256
// bytes that overlap.
TEST_P(PixelUnpackBufferTestES3, TexSubImage2DRowLengthLessThanWidth)
{
    Upload upload;
    upload.width     = 100;
    upload.height    = 4;
    upload.subImage  = true;
    upload.x         = 2;
    upload.y         = 1;
    upload.subWidth  = 96;
    upload.subHeight = 2;
    upload.rowLength = 64;
    upload.skipRows  = 1;
    testUpload(upload);
}

// Tests GL_UNPACK_SKIP_PIXELS.
TEST_P(PixelUnpackBufferTestES3, SkipPixels)
{
    Upload upload;
    upload.width      = 8;
    upload.height     = 8;
    upload.subImage   = true;
    upload.x          = 2;
    upload.y          = 1;
    upload.subWidth   = 4;
    upload.subHeight  = 4;
    upload.rowLength  = 8;
    upload.skipPixels = 3;
    testUpload(upload);
}

// Tests GL_UNPACK_SKIP_ROWS.
TEST_P(PixelUnpackBufferTestES3, SkipRows)
{
    Upload upload;
    upload.width     = 8;
    upload.height    = 8;
    upload.subImage  = true;
    upload.x         = 2;
    upload.y         = 1;
    upload.subWidth  = 4;
    upload.subHeight = 4;
    upload.skipRows  = 2;
    upload.offset    = 4;
    testUpload(upload);
}

// Tests GL_UNPACK_SKIP_PIXELS and GL_UNPACK_SKIP_ROWS with rows of 256 bytes.
TEST_P(PixelUnpackBufferTestES3, SkipPixelsAndRowsWithRowsOf256Bytes)
{
    Upload upload;
    upload.width      = 8;
    upload.height     = 8;
    upload.subImage   = true;
    upload.x          = 1;
    upload.y          = 1;
    upload.subWidth   = 6;
    upload.subHeight  = 5;
    upload.rowLength  = 64;
    upload.skipPixels = 5;
    upload.skipRows   = 2;
    testUpload(upload);
}

// Tests GL_UNPACK_ALIGNMENT of 8 with rows whose size is not a multiple of 8.
TEST_P(PixelUnpackBufferTestES3, Alignment)
{
    Upload upload;
    upload.width     = 3;
    upload.height    = 4;
    upload.alignment = 8;
    testUpload(upload);
}

// Tests a format whose data is converted, RGB8, with GL_UNPACK_ALIGNMENT of 8.
TEST_P(PixelUnpackBufferTestES3, RGB8Alignment)
{
    Upload upload;
    upload.internalFormat = GL_RGB8;
    upload.format         = GL_RGB;
    upload.width          = 3;
    upload.height         = 4;
    upload.alignment      = 8;
    upload.offset         = 8;
    testUpload(upload);
}

// Tests RGB8 with GL_UNPACK_ALIGNMENT of 1, at an offset that is not a multiple of 4.
TEST_P(PixelUnpackBufferTestES3, RGB8UnalignedOffset)
{
    Upload upload;
    upload.internalFormat = GL_RGB8;
    upload.format         = GL_RGB;
    upload.width          = 8;
    upload.height         = 8;
    upload.subImage       = true;
    upload.x              = 1;
    upload.y              = 2;
    upload.subWidth       = 5;
    upload.subHeight      = 3;
    upload.alignment      = 1;
    upload.skipPixels     = 1;
    upload.offset         = 3;
    testUpload(upload);
}

// Tests RGBA4 of GL_UNSIGNED_SHORT_4_4_4_4, whose data is converted, at a nonzero offset.
TEST_P(PixelUnpackBufferTestES3, RGBA4WithOffset)
{
    Upload upload;
    upload.internalFormat = GL_RGBA4;
    upload.format         = GL_RGBA;
    upload.type           = GL_UNSIGNED_SHORT_4_4_4_4;
    upload.width          = 6;
    upload.height         = 4;
    upload.subImage       = true;
    upload.x              = 1;
    upload.subWidth       = 4;
    upload.subHeight      = 3;
    upload.alignment      = 2;
    upload.offset         = 6;
    testUpload(upload);
}

// Tests R8 with rows of 256 bytes at an odd offset.
TEST_P(PixelUnpackBufferTestES3, R8RowsOf256BytesOddOffset)
{
    Upload upload;
    upload.internalFormat = GL_R8;
    upload.format         = GL_RED;
    upload.width          = 8;
    upload.height         = 8;
    upload.subImage       = true;
    upload.x              = 2;
    upload.y              = 1;
    upload.subWidth       = 5;
    upload.subHeight      = 6;
    upload.alignment      = 1;
    upload.rowLength      = 256;
    upload.offset         = 1;
    testUpload(upload);
}

// Tests a glTexImage2D of a face of a cube map.
TEST_P(PixelUnpackBufferTestES3, CubeMapFaceTexImage2D)
{
    Upload upload;
    upload.target = GL_TEXTURE_CUBE_MAP_NEGATIVE_Y;
    upload.offset = 8;
    testUpload(upload);
}

// Tests a glTexSubImage2D of a face of a cube map, with the unpack parameters.
TEST_P(PixelUnpackBufferTestES3, CubeMapFaceTexSubImage2D)
{
    Upload upload;
    upload.target     = GL_TEXTURE_CUBE_MAP_POSITIVE_Z;
    upload.width      = 8;
    upload.height     = 8;
    upload.subImage   = true;
    upload.x          = 1;
    upload.y          = 3;
    upload.subWidth   = 6;
    upload.subHeight  = 4;
    upload.rowLength  = 64;
    upload.skipPixels = 2;
    upload.skipRows   = 1;
    upload.offset     = 12;
    testUpload(upload);
}

// Tests a glTexImage3D of a 3D texture.
TEST_P(PixelUnpackBufferTestES3, Texture3DTexImage3D)
{
    Upload upload;
    upload.target = GL_TEXTURE_3D;
    upload.depth  = 3;
    upload.offset = 4;
    testUpload(upload);
}

// Tests a glTexSubImage3D of a 3D texture, with the unpack parameters.
TEST_P(PixelUnpackBufferTestES3, Texture3DTexSubImage3D)
{
    Upload upload;
    upload.target      = GL_TEXTURE_3D;
    upload.depth       = 4;
    upload.subImage    = true;
    upload.x           = 1;
    upload.z           = 1;
    upload.subWidth    = 2;
    upload.subHeight   = 3;
    upload.subDepth    = 2;
    upload.rowLength   = 6;
    upload.imageHeight = 5;
    upload.skipPixels  = 1;
    upload.skipRows    = 1;
    upload.skipImages  = 1;
    upload.offset      = 8;
    testUpload(upload);
}

// Tests a glTexSubImage3D of a 3D texture, with rows of 256 bytes.
TEST_P(PixelUnpackBufferTestES3, Texture3DRowsOf256Bytes)
{
    Upload upload;
    upload.target      = GL_TEXTURE_3D;
    upload.depth       = 4;
    upload.subImage    = true;
    upload.y           = 1;
    upload.z           = 1;
    upload.subWidth    = 3;
    upload.subHeight   = 2;
    upload.subDepth    = 3;
    upload.rowLength   = 64;
    upload.imageHeight = 3;
    upload.skipImages  = 1;
    upload.offset      = 256;
    testUpload(upload);
}

// Tests a glTexImage3D of a 2D array texture.
TEST_P(PixelUnpackBufferTestES3, Texture2DArrayTexImage3D)
{
    Upload upload;
    upload.target = GL_TEXTURE_2D_ARRAY;
    upload.depth  = 3;
    upload.offset = 16;
    testUpload(upload);
}

// Tests a glTexSubImage3D of layers of a 2D array texture, with the unpack parameters.
TEST_P(PixelUnpackBufferTestES3, Texture2DArrayTexSubImage3D)
{
    Upload upload;
    upload.target      = GL_TEXTURE_2D_ARRAY;
    upload.depth       = 4;
    upload.subImage    = true;
    upload.x           = 1;
    upload.y           = 1;
    upload.z           = 1;
    upload.subWidth    = 3;
    upload.subHeight   = 2;
    upload.subDepth    = 2;
    upload.imageHeight = 6;
    upload.skipRows    = 1;
    upload.skipImages  = 2;
    upload.offset      = 4;
    testUpload(upload);
}

// Tests a glTexSubImage3D of layers of a 2D array texture, with rows of 256 bytes.
TEST_P(PixelUnpackBufferTestES3, Texture2DArrayRowsOf256Bytes)
{
    Upload upload;
    upload.target      = GL_TEXTURE_2D_ARRAY;
    upload.depth       = 3;
    upload.subImage    = true;
    upload.z           = 1;
    upload.subWidth    = 4;
    upload.subHeight   = 4;
    upload.subDepth    = 2;
    upload.rowLength   = 64;
    upload.imageHeight = 5;
    upload.skipPixels  = 2;
    testUpload(upload);
}

// Tests a glTexImage3D of a 3D texture with GL_UNPACK_IMAGE_HEIGHT less than the height, which
// makes images that overlap. Each image starts 2 rows of 256 bytes after the previous one, and its
// last rows are the first rows of the next image.
TEST_P(PixelUnpackBufferTestES3, Texture3DImageHeightLessThanHeight)
{
    Upload upload;
    upload.target      = GL_TEXTURE_3D;
    upload.width       = 64;
    upload.height      = 4;
    upload.depth       = 2;
    upload.imageHeight = 2;
    upload.offset      = 8;
    testUpload(upload);
}

// Tests a glTexSubImage3D of a 3D texture with GL_UNPACK_IMAGE_HEIGHT less than the height, which
// makes images that overlap. Each image of 3 rows starts 2 rows after the previous one, and the
// region is offset in each dimension.
TEST_P(PixelUnpackBufferTestES3, Texture3DTexSubImage3DImageHeightLessThanHeight)
{
    Upload upload;
    upload.target      = GL_TEXTURE_3D;
    upload.depth       = 4;
    upload.subImage    = true;
    upload.x           = 1;
    upload.y           = 1;
    upload.z           = 1;
    upload.subWidth    = 3;
    upload.subHeight   = 3;
    upload.subDepth    = 3;
    upload.imageHeight = 2;
    upload.skipImages  = 1;
    upload.offset      = 16;
    testUpload(upload);
}

// Tests a glTexImage3D of a 3D texture with GL_UNPACK_IMAGE_HEIGHT less than the height, from an
// offset that isn't a multiple of the size of a texel. The data isn't copied from the buffer as
// it is, but drawn an image at a time.
TEST_P(PixelUnpackBufferTestES3, Texture3DImageHeightLessThanHeightUnalignedOffset)
{
    Upload upload;
    upload.target      = GL_TEXTURE_3D;
    upload.width       = 64;
    upload.height      = 4;
    upload.depth       = 3;
    upload.imageHeight = 1;
    upload.offset      = 2;
    testUpload(upload);
}

// Tests a glTexImage3D of a 3D texture of RGB8, whose data is converted, with
// GL_UNPACK_IMAGE_HEIGHT less than the height, which makes images that overlap.
TEST_P(PixelUnpackBufferTestES3, Texture3DRGB8ImageHeightLessThanHeight)
{
    Upload upload;
    upload.target         = GL_TEXTURE_3D;
    upload.internalFormat = GL_RGB8;
    upload.format         = GL_RGB;
    upload.width          = 3;
    upload.height         = 4;
    upload.depth          = 3;
    upload.alignment      = 1;
    upload.imageHeight    = 2;
    upload.offset         = 5;
    testUpload(upload);
}

// Tests a glTexSubImage3D of layers of a 2D array texture with GL_UNPACK_IMAGE_HEIGHT less than
// the height, which makes images that overlap.
TEST_P(PixelUnpackBufferTestES3, Texture2DArrayImageHeightLessThanHeight)
{
    Upload upload;
    upload.target      = GL_TEXTURE_2D_ARRAY;
    upload.width       = 64;
    upload.height      = 4;
    upload.depth       = 4;
    upload.subImage    = true;
    upload.z           = 1;
    upload.subWidth    = 64;
    upload.subHeight   = 4;
    upload.subDepth    = 3;
    upload.imageHeight = 1;
    upload.skipImages  = 1;
    testUpload(upload);
}

// Tests a glTexImage3D of a 2D array texture of layers of a single row, with GL_UNPACK_ROW_LENGTH
// less than the width, which makes rows of 256 bytes that overlap.
TEST_P(PixelUnpackBufferTestES3, Texture2DArraySingleRowRowLengthLessThanWidth)
{
    Upload upload;
    upload.target    = GL_TEXTURE_2D_ARRAY;
    upload.width     = 72;
    upload.height    = 1;
    upload.depth     = 3;
    upload.rowLength = 64;
    testUpload(upload);
}

// Tests a glTexImage3D of a 2D array texture of RGB8, whose data is converted.
TEST_P(PixelUnpackBufferTestES3, Texture2DArrayRGB8)
{
    Upload upload;
    upload.target         = GL_TEXTURE_2D_ARRAY;
    upload.internalFormat = GL_RGB8;
    upload.format         = GL_RGB;
    upload.width          = 3;
    upload.height         = 2;
    upload.depth          = 2;
    upload.alignment      = 1;
    upload.offset         = 5;
    testUpload(upload);
}

// Tests an upload between draws that sample the texture. The draw before the upload samples the
// earlier contents, and the draw after it the uploaded data.
TEST_P(PixelUnpackBufferTestES3, UploadBetweenDraws)
{
    Upload upload;
    upload.width     = 64;
    upload.height    = 4;
    upload.subImage  = true;
    upload.subWidth  = 64;
    upload.subHeight = 4;
    upload.offset    = 512;

    upload                          = Normalize(upload);
    const Layout layout             = GetLayout(upload);
    const std::vector<uint8_t> data = MakeData(layout.size, 0);
    const std::vector<uint8_t> initialData(upload.width * upload.height * 4, 0xC3);
    for (Source source : {Source::BufferData, Source::BufferSubData, Source::CopyBufferSubData})
    {
        SCOPED_TRACE(GetSourceName(source));
        GLTexture texture;
        GLBuffer unpackBuffer;
        GLBuffer copySourceBuffer;
        defineTexture(texture, upload, initialData);
        FillUnpackBuffer(source, data, unpackBuffer, copySourceBuffer);

        useProgram(GL_TEXTURE_2D, upload.width, upload.height, 0);
        glViewport(0, 0, upload.width, upload.height);
        drawQuad(m2DProgram, essl3_shaders::PositionAttrib(), 0.5f);
        DoUpload(upload, reinterpret_cast<const void *>(upload.offset));
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glUniform2i(glGetUniformLocation(m2DProgram, "u_origin"), 0, upload.height);
        glViewport(0, upload.height, upload.width, upload.height);
        drawQuad(m2DProgram, essl3_shaders::PositionAttrib(), 0.5f);
        glViewport(0, 0, getWindowWidth(), getWindowHeight());
        ASSERT_GL_NO_ERROR();

        EXPECT_PIXEL_RECT_EQ(0, 0, upload.width, upload.height,
                             GetTexelColor(upload.format, upload.type, initialData.data()));
        for (GLint y = 0; y < upload.height; ++y)
        {
            for (GLint x = 0; x < upload.width; x += 7)
            {
                EXPECT_PIXEL_COLOR_EQ(x, upload.height + y,
                                      GetTexelColor(upload.format, upload.type,
                                                    &data[layout.getTexelOffset(x, y, 0)]));
            }
        }
    }
}

// Tests writes to the buffer after uploads from it, which the uploads don't see. Each write is
// followed by another upload, which sees it.
class PixelUnpackBufferWriteAfterUploadTestES3 : public PixelUnpackBufferTestES3
{
  protected:
    enum class Write
    {
        BufferSubData,
        BufferData,
        CopyBufferSubData,
    };

    void testWriteAfterUpload(Write write)
    {
        Upload upload;
        upload.width  = 64;
        upload.height = 2;
        upload.offset = 256;

        upload                           = Normalize(upload);
        const Layout layout              = GetLayout(upload);
        const size_t dataSize            = (layout.size + 3) / 4 * 4;
        const std::vector<uint8_t> data0 = MakeData(dataSize, 0);
        const std::vector<uint8_t> data1 = MakeData(dataSize, 1);
        const std::vector<uint8_t> initialData;
        for (Source source : {Source::BufferData, Source::BufferSubData, Source::CopyBufferSubData})
        {
            SCOPED_TRACE(GetSourceName(source));
            GLTexture texture0;
            GLTexture texture1;
            GLBuffer unpackBuffer;
            GLBuffer copySourceBuffer;
            FillUnpackBuffer(source, data0, unpackBuffer, copySourceBuffer);
            defineTexture(texture0, upload, initialData);
            DoUpload(upload, reinterpret_cast<const void *>(upload.offset));

            const GLsizeiptr size = static_cast<GLsizeiptr>(dataSize);
            GLBuffer copySourceBuffer1;
            switch (write)
            {
                case Write::BufferSubData:
                    glBufferSubData(GL_PIXEL_UNPACK_BUFFER, 0, size, data1.data());
                    break;
                case Write::BufferData:
                    glBufferData(GL_PIXEL_UNPACK_BUFFER, size, data1.data(), GL_STATIC_DRAW);
                    break;
                case Write::CopyBufferSubData:
                    glBindBuffer(GL_COPY_READ_BUFFER, copySourceBuffer1);
                    glBufferData(GL_COPY_READ_BUFFER, size, data1.data(), GL_STATIC_DRAW);
                    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_PIXEL_UNPACK_BUFFER, 0, 0, size);
                    glBindBuffer(GL_COPY_READ_BUFFER, 0);
                    break;
            }
            defineTexture(texture1, upload, initialData);
            DoUpload(upload, reinterpret_cast<const void *>(upload.offset));
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            ASSERT_GL_NO_ERROR();

            expectUpload(texture0, upload, initialData, data0);
            expectUpload(texture1, upload, initialData, data1);
        }
    }
};

// Tests a glBufferSubData of the buffer after an upload from it.
TEST_P(PixelUnpackBufferWriteAfterUploadTestES3, BufferSubData)
{
    testWriteAfterUpload(Write::BufferSubData);
}

// Tests a glBufferData of the buffer after an upload from it.
TEST_P(PixelUnpackBufferWriteAfterUploadTestES3, BufferData)
{
    testWriteAfterUpload(Write::BufferData);
}

// Tests a glCopyBufferSubData to the buffer after an upload from it.
TEST_P(PixelUnpackBufferWriteAfterUploadTestES3, CopyBufferSubData)
{
    testWriteAfterUpload(Write::CopyBufferSubData);
}

// Tests writes to a buffer that is copied from, uploaded from and written to in turn, without a
// flush in between. The copies and the uploads read the contents of the buffer as of each of them.
TEST_P(PixelUnpackBufferWriteAfterUploadTestES3, CopyUploadAndWriteInTurn)
{
    Upload upload;
    upload.width          = 64;
    upload.height         = 2;
    upload                = Normalize(upload);
    const Layout layout   = GetLayout(upload);
    const GLsizeiptr size = static_cast<GLsizeiptr>(layout.size);
    const std::vector<uint8_t> initialData;
    std::array<std::vector<uint8_t>, 3> data;
    std::array<GLTexture, 3> textures;
    std::array<GLBuffer, 3> copies;
    GLBuffer unpackBuffer;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
    for (size_t i = 0; i < data.size(); ++i)
    {
        data[i] = MakeData(layout.size, static_cast<uint32_t>(i));
        if (i == 0)
        {
            glBufferData(GL_PIXEL_UNPACK_BUFFER, size, data[i].data(), GL_DYNAMIC_DRAW);
        }
        else if (i == 1)
        {
            // Two writes, of different ranges.
            const GLsizeiptr half = size / 2;
            glBufferSubData(GL_PIXEL_UNPACK_BUFFER, half, size - half, data[i].data() + half);
            glBufferSubData(GL_PIXEL_UNPACK_BUFFER, 0, half, data[i].data());
        }
        else
        {
            glBufferData(GL_PIXEL_UNPACK_BUFFER, size, data[i].data(), GL_DYNAMIC_DRAW);
        }
        glBindBuffer(GL_COPY_WRITE_BUFFER, copies[i]);
        glBufferData(GL_COPY_WRITE_BUFFER, size, nullptr, GL_STATIC_READ);
        glCopyBufferSubData(GL_PIXEL_UNPACK_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, size);
        defineTexture(textures[i], upload, initialData);
        DoUpload(upload, nullptr);
    }
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    ASSERT_GL_NO_ERROR();

    for (size_t i = 0; i < data.size(); ++i)
    {
        SCOPED_TRACE(i);
        expectUpload(textures[i], upload, initialData, data[i]);
        glBindBuffer(GL_COPY_WRITE_BUFFER, copies[i]);
        const uint8_t *copy = static_cast<const uint8_t *>(
            glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, size, GL_MAP_READ_BIT));
        ASSERT_NE(nullptr, copy);
        EXPECT_EQ(0, memcmp(copy, data[i].data(), data[i].size()));
        glUnmapBuffer(GL_COPY_WRITE_BUFFER);
    }
    ASSERT_GL_NO_ERROR();
}

// Tests glReadPixels into a pixel pack buffer, and an upload from the buffer bound as a pixel
// unpack buffer after it. The OpenGL ES 3.0 specification, section 4.3.1, says that the data
// argument of glReadPixels is an offset into the buffer bound to GL_PIXEL_PACK_BUFFER, and that the
// pack parameters lay out the pixels from that offset. The bytes that the pixels don't cover keep
// their contents.
class PixelPackBufferTestES3 : public PixelUnpackBufferTestES3
{
  protected:
    // How the buffer gets its earlier contents.
    enum class Creation
    {
        // glBufferData on GL_PIXEL_PACK_BUFFER.
        PixelPackBufferData,
        // glBufferData on GL_PIXEL_UNPACK_BUFFER.
        PixelUnpackBufferData,
        // glBufferData on GL_PIXEL_PACK_BUFFER, and a glCopyBufferSubData to the buffer.
        PixelPackCopyBufferSubData,
        // glBufferData on GL_COPY_WRITE_BUFFER, and a glCopyBufferSubData to the buffer.
        CopyWriteCopyBufferSubData,
    };

    static const char *GetCreationName(Creation creation)
    {
        switch (creation)
        {
            case Creation::PixelPackBufferData:
                return "PixelPackBufferData";
            case Creation::PixelUnpackBufferData:
                return "PixelUnpackBufferData";
            case Creation::PixelPackCopyBufferSubData:
                return "PixelPackCopyBufferSubData";
            case Creation::CopyWriteCopyBufferSubData:
                return "CopyWriteCopyBufferSubData";
        }
        return "";
    }

    static void CreateBuffer(Creation creation,
                             const std::vector<uint8_t> &contents,
                             GLuint buffer,
                             GLuint copySourceBuffer)
    {
        const GLsizeiptr size = static_cast<GLsizeiptr>(contents.size());
        switch (creation)
        {
            case Creation::PixelPackBufferData:
                glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
                glBufferData(GL_PIXEL_PACK_BUFFER, size, contents.data(), GL_STREAM_READ);
                glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
                break;
            case Creation::PixelUnpackBufferData:
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
                glBufferData(GL_PIXEL_UNPACK_BUFFER, size, contents.data(), GL_STREAM_READ);
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
                break;
            case Creation::PixelPackCopyBufferSubData:
            case Creation::CopyWriteCopyBufferSubData:
            {
                const GLenum target = creation == Creation::PixelPackCopyBufferSubData
                                          ? GL_PIXEL_PACK_BUFFER
                                          : GL_COPY_WRITE_BUFFER;
                glBindBuffer(target, buffer);
                glBufferData(target, size, nullptr, GL_STREAM_READ);
                glBindBuffer(GL_COPY_READ_BUFFER, copySourceBuffer);
                glBufferData(GL_COPY_READ_BUFFER, size, contents.data(), GL_STATIC_DRAW);
                glCopyBufferSubData(GL_COPY_READ_BUFFER, target, 0, 0, size);
                glBindBuffer(GL_COPY_READ_BUFFER, 0);
                glBindBuffer(target, 0);
                break;
            }
        }
    }

    // Reads the pixels of the region of `read` of the window, which has the texels of a texture
    // of `kPatternWidth` x `kPatternHeight`, into a buffer with the pack parameters of `read`, and
    // uploads them from the buffer, with the same unpack parameters, to a texture.
    void testReadPixels(const Upload &readIn)
    {
        constexpr GLsizei kPatternWidth  = 64;
        constexpr GLsizei kPatternHeight = 16;
        Upload pattern;
        pattern.width  = kPatternWidth;
        pattern.height = kPatternHeight;

        pattern                                = Normalize(pattern);
        const std::vector<uint8_t> patternData = MakeData(kPatternWidth * kPatternHeight * 4, 5);
        GLTexture patternTexture;
        defineTexture(patternTexture, pattern, {});
        DoUpload(pattern, patternData.data());
        useProgram(GL_TEXTURE_2D, kPatternWidth, kPatternHeight, 0);
        glViewport(0, 0, kPatternWidth, kPatternHeight);
        drawQuad(m2DProgram, essl3_shaders::PositionAttrib(), 0.5f);
        glViewport(0, 0, getWindowWidth(), getWindowHeight());
        ASSERT_GL_NO_ERROR();

        // The upload from the buffer is of a texture of the size of the region.
        const Upload read       = Normalize(readIn);
        const Layout layout     = GetLayout(read);
        const size_t bufferSize = (layout.size + 3) / 4 * 4 + 8;
        std::vector<uint8_t> expected(bufferSize, 0xEE);
        for (GLint y = 0; y < read.height; ++y)
        {
            for (GLint x = 0; x < read.width; ++x)
            {
                const size_t patternOffset = ((read.y + y) * kPatternWidth + read.x + x) * 4;
                memcpy(&expected[layout.getTexelOffset(x, y, 0)], &patternData[patternOffset], 4);
            }
        }
        const std::vector<uint8_t> initialContents(bufferSize, 0xEE);

        for (Creation creation :
             {Creation::PixelPackBufferData, Creation::PixelUnpackBufferData,
              Creation::PixelPackCopyBufferSubData, Creation::CopyWriteCopyBufferSubData})
        {
            SCOPED_TRACE(GetCreationName(creation));
            GLBuffer buffer;
            GLBuffer copySourceBuffer;
            CreateBuffer(creation, initialContents, buffer, copySourceBuffer);

            glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
            glPixelStorei(GL_PACK_ALIGNMENT, read.alignment);
            glPixelStorei(GL_PACK_ROW_LENGTH, read.rowLength);
            glPixelStorei(GL_PACK_SKIP_PIXELS, read.skipPixels);
            glPixelStorei(GL_PACK_SKIP_ROWS, read.skipRows);
            glReadPixels(read.x, read.y, read.width, read.height, GL_RGBA, GL_UNSIGNED_BYTE,
                         reinterpret_cast<void *>(read.offset));
            glPixelStorei(GL_PACK_ALIGNMENT, 4);
            glPixelStorei(GL_PACK_ROW_LENGTH, 0);
            glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
            glPixelStorei(GL_PACK_SKIP_ROWS, 0);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
            ASSERT_GL_NO_ERROR();

            Upload upload = read;
            upload.x      = 0;
            upload.y      = 0;
            GLTexture texture;
            defineTexture(texture, upload, {});
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
            DoUpload(upload, reinterpret_cast<const void *>(upload.offset));
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            ASSERT_GL_NO_ERROR();
            expectUpload(texture, upload, {}, expected);

            glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
            const uint8_t *contents = static_cast<const uint8_t *>(glMapBufferRange(
                GL_PIXEL_PACK_BUFFER, 0, static_cast<GLsizeiptr>(bufferSize), GL_MAP_READ_BIT));
            ASSERT_NE(nullptr, contents);
            for (size_t i = 0; i < bufferSize; ++i)
            {
                if (contents[i] != expected[i])
                {
                    ADD_FAILURE() << "Byte " << i << ": expected " << int(expected[i])
                                  << ", actual " << int(contents[i]);
                    break;
                }
            }
            glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
            ASSERT_GL_NO_ERROR();
        }
    }
};

// Tests glReadPixels at the offset 0.
TEST_P(PixelPackBufferTestES3, ReadPixels)
{
    Upload read;
    read.x      = 2;
    read.y      = 3;
    read.width  = 8;
    read.height = 5;
    testReadPixels(read);
}

// Tests glReadPixels at a nonzero offset.
TEST_P(PixelPackBufferTestES3, ReadPixelsWithOffset)
{
    Upload read;
    read.x      = 1;
    read.y      = 4;
    read.width  = 5;
    read.height = 6;
    read.offset = 12;
    testReadPixels(read);
}

// Tests glReadPixels with GL_PACK_ROW_LENGTH, GL_PACK_SKIP_PIXELS and GL_PACK_SKIP_ROWS. The bytes
// between the rows keep their contents.
TEST_P(PixelPackBufferTestES3, ReadPixelsWithRowLengthAndSkip)
{
    Upload read;
    read.x          = 3;
    read.y          = 1;
    read.width      = 6;
    read.height     = 4;
    read.rowLength  = 11;
    read.skipPixels = 3;
    read.skipRows   = 2;
    read.offset     = 8;
    testReadPixels(read);
}

// Tests glReadPixels with rows of 256 bytes.
TEST_P(PixelPackBufferTestES3, ReadPixelsRowsOf256Bytes)
{
    Upload read;
    read.width     = 64;
    read.height    = 4;
    read.y         = 2;
    read.rowLength = 64;
    read.offset    = 256;
    testReadPixels(read);
}

// Tests glReadPixels at an offset that is not a multiple of 4, with GL_PACK_ALIGNMENT of 1.
TEST_P(PixelPackBufferTestES3, ReadPixelsUnalignedOffset)
{
    Upload read;
    read.x         = 5;
    read.y         = 2;
    read.width     = 3;
    read.height    = 3;
    read.alignment = 1;
    read.rowLength = 5;
    read.offset    = 1;
    testReadPixels(read);
}

// Use this to select which configurations (e.g. which renderer, which GLES major version) these
// tests should be run against.
ANGLE_INSTANTIATE_TEST_ES2_AND_ES3(PBOExtensionTest);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(PixelUnpackBufferTestES3);
ANGLE_INSTANTIATE_TEST_ES3(PixelUnpackBufferTestES3);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(PixelUnpackBufferWriteAfterUploadTestES3);
ANGLE_INSTANTIATE_TEST_ES3(PixelUnpackBufferWriteAfterUploadTestES3);

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(PixelPackBufferTestES3);
ANGLE_INSTANTIATE_TEST_ES3(PixelPackBufferTestES3);
