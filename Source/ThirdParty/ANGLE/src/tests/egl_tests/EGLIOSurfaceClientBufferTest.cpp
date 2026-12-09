//
// Copyright 2017 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// EGLIOSurfaceClientBufferTest.cpp: tests for the EGL_ANGLE_iosurface_client_buffer extension.
//

#include "test_utils/ANGLETest.h"

#include "common/mathutil.h"
#include "common/unsafe_buffers.h"
#include "test_utils/gl_raii.h"
#include "util/EGLWindow.h"

#include <CoreFoundation/CoreFoundation.h>
#if TARGET_OS_OSX
#    include <IOSurface/IOSurface.h>
#else
#    include <IOSurface/IOSurfaceRef.h>
#endif
using namespace angle;

namespace
{

constexpr char kIOSurfaceExt[] = "EGL_ANGLE_iosurface_client_buffer";

void AddIntegerValue(CFMutableDictionaryRef dictionary, const CFStringRef key, int32_t value)
{
    CFNumberRef number = CFNumberCreate(nullptr, kCFNumberSInt32Type, &value);
    CFDictionaryAddValue(dictionary, key, number);
    CFRelease(number);
}

class [[nodiscard]] ScopedIOSurfaceRef : angle::NonCopyable
{
  public:
    explicit ScopedIOSurfaceRef(IOSurfaceRef surface) : mSurface(surface) {}

    ~ScopedIOSurfaceRef()
    {
        if (mSurface != nullptr)
        {
            CFRelease(mSurface);
            mSurface = nullptr;
        }
    }

    IOSurfaceRef get() const { return mSurface; }

    ScopedIOSurfaceRef(ScopedIOSurfaceRef &&other)
    {
        if (mSurface != nullptr)
        {
            CFRelease(mSurface);
        }
        mSurface       = other.mSurface;
        other.mSurface = nullptr;
    }

    ScopedIOSurfaceRef &operator=(ScopedIOSurfaceRef &&other)
    {
        if (mSurface != nullptr)
        {
            CFRelease(mSurface);
        }
        mSurface       = other.mSurface;
        other.mSurface = nullptr;

        return *this;
    }

  private:
    IOSurfaceRef mSurface = nullptr;
};

struct IOSurfacePlaneInfo
{
    int width;
    int height;
    int bytesPerElement;
};

ScopedIOSurfaceRef CreateIOSurface(int32_t format, const std::vector<IOSurfacePlaneInfo> &planes)
{
    EXPECT_GT(planes.size(), 0u);

    CFMutableDictionaryRef dict = CFDictionaryCreateMutable(
        kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    AddIntegerValue(dict, kIOSurfaceWidth, planes[0].width);
    AddIntegerValue(dict, kIOSurfaceHeight, planes[0].height);
    AddIntegerValue(dict, kIOSurfacePixelFormat, format);

    if (planes.size() > 1)
    {
        CFMutableArrayRef planesInfo =
            CFArrayCreateMutable(kCFAllocatorDefault, planes.size(), &kCFTypeArrayCallBacks);
        for (const IOSurfacePlaneInfo &plane : planes)
        {
            CFMutableDictionaryRef planeInfo =
                CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                          &kCFTypeDictionaryValueCallBacks);
            AddIntegerValue(planeInfo, kIOSurfacePlaneWidth, plane.width);
            AddIntegerValue(planeInfo, kIOSurfacePlaneHeight, plane.height);
            AddIntegerValue(planeInfo, kIOSurfacePlaneBytesPerElement, plane.bytesPerElement);

            CFArrayAppendValue(planesInfo, planeInfo);
            CFRelease(planeInfo);
        }

        CFDictionaryAddValue(dict, kIOSurfacePlaneInfo, planesInfo);
        CFRelease(planesInfo);
    }
    else
    {
        AddIntegerValue(dict, kIOSurfaceBytesPerElement, planes[0].bytesPerElement);
    }

    IOSurfaceRef ioSurface = IOSurfaceCreate(dict);
    EXPECT_NE(nullptr, ioSurface);
    CFRelease(dict);

    return ScopedIOSurfaceRef(ioSurface);
}

ScopedIOSurfaceRef CreateSinglePlaneIOSurface(int width,
                                              int height,
                                              int32_t format,
                                              int bytesPerElement)
{
    std::vector<IOSurfacePlaneInfo> planes{{width, height, bytesPerElement}};
    return CreateIOSurface(format, planes);
}

}  // anonymous namespace

class IOSurfaceClientBufferTest : public ANGLETest<>
{
  protected:
    EGLint getTextureTarget() const
    {
        EGLint target = 0;
        eglGetConfigAttrib(mDisplay, mConfig, EGL_BIND_TO_TEXTURE_TARGET_ANGLE, &target);
        return target;
    }

    GLint getGLTextureTarget() const
    {
        EGLint targetEGL = getTextureTarget();
        GLenum targetGL  = 0;
        switch (targetEGL)
        {
            case EGL_TEXTURE_2D:
                targetGL = GL_TEXTURE_2D;
                break;
            case EGL_TEXTURE_RECTANGLE_ANGLE:
                targetGL = GL_TEXTURE_RECTANGLE_ANGLE;
                break;
            default:
                break;
        }
        return targetGL;
    }

    IOSurfaceClientBufferTest() : mConfig(0), mDisplay(nullptr) {}

    void testSetUp() override
    {
        mConfig  = getEGLWindow()->getConfig();
        mDisplay = getEGLWindow()->getDisplay();
    }

    void createIOSurfacePbuffer(const ScopedIOSurfaceRef &ioSurface,
                                EGLint width,
                                EGLint height,
                                EGLint plane,
                                GLenum internalFormat,
                                GLenum type,
                                EGLSurface *pbuffer) const
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         width,
            EGL_HEIGHT,                        height,
            EGL_IOSURFACE_PLANE_ANGLE,         plane,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE,
                static_cast<EGLint>(internalFormat),
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            static_cast<EGLint>(type),
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        *pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE, ioSurface.get(),
                                                    mConfig, attribs);
        EXPECT_NE(EGL_NO_SURFACE, *pbuffer);
    }

    void bindIOSurfaceToTexture(const ScopedIOSurfaceRef &ioSurface,
                                EGLint width,
                                EGLint height,
                                EGLint plane,
                                GLenum internalFormat,
                                GLenum type,
                                EGLSurface *pbuffer,
                                GLTexture *texture) const
    {
        createIOSurfacePbuffer(ioSurface, width, height, plane, internalFormat, type, pbuffer);

        // Bind the pbuffer
        glBindTexture(getGLTextureTarget(), *texture);
        EGLBoolean result = eglBindTexImage(mDisplay, *pbuffer, EGL_BACK_BUFFER);
        EXPECT_EGL_TRUE(result);
        EXPECT_EGL_SUCCESS();
    }

    void doClearTest(const ScopedIOSurfaceRef &ioSurface,
                     EGLint width,
                     EGLint height,
                     EGLint plane,
                     GLenum internalFormat,
                     GLenum type,
                     const GLColor &data)
    {
        std::array<uint8_t, 4> dataArray{data.R, data.G, data.B, data.A};
        doClearTest(ioSurface, width, height, plane, internalFormat, type, dataArray);
    }

    template <typename T, size_t dataSize>
    void doClearTest(const ScopedIOSurfaceRef &ioSurface,
                     EGLint width,
                     EGLint height,
                     EGLint plane,
                     GLenum internalFormat,
                     GLenum type,
                     const std::array<T, dataSize> &data)
    {
        // Bind the IOSurface to a texture and clear it.
        EGLSurface pbuffer;
        GLTexture texture;
        bindIOSurfaceToTexture(ioSurface, width, height, plane, internalFormat, type, &pbuffer,
                               &texture);

        GLFramebuffer fbo;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        EXPECT_GL_NO_ERROR();
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, getGLTextureTarget(), texture,
                               0);
        EXPECT_GL_NO_ERROR();
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        EXPECT_GL_NO_ERROR();

        glClearColor(1.0f / 255.0f, 2.0f / 255.0f, 3.0f / 255.0f, 4.0f / 255.0f);
        EXPECT_GL_NO_ERROR();
        glClear(GL_COLOR_BUFFER_BIT);
        EXPECT_GL_NO_ERROR();

        // Unbind pbuffer and check content.
        EGLBoolean result = eglReleaseTexImage(mDisplay, pbuffer, EGL_BACK_BUFFER);
        EXPECT_EGL_TRUE(result);
        EXPECT_EGL_SUCCESS();

        // IOSurface client buffer's rendering doesn't automatically finish after
        // eglReleaseTexImage(). Need to explicitly call glFinish().
        glFinish();

        IOSurfaceLock(ioSurface.get(), kIOSurfaceLockReadOnly, nullptr);
        std::array<T, dataSize> iosurfaceData;
        ANGLE_UNSAFE_TODO(memcpy(iosurfaceData.data(),
                                 IOSurfaceGetBaseAddressOfPlane(ioSurface.get(), plane),
                                 sizeof(T) * data.size()));
        IOSurfaceUnlock(ioSurface.get(), kIOSurfaceLockReadOnly, nullptr);

        if (internalFormat == GL_RGB && IsMac() && IsOpenGL())
        {
            // Ignore alpha component for BGRX, the alpha value is undefined
            for (int i = 0; i < 3; i++)
            {
                ASSERT_EQ(data[i], iosurfaceData[i]);
            }
        }
        else
        {
            ASSERT_EQ(data, iosurfaceData);
        }

        result = eglDestroySurface(mDisplay, pbuffer);
        EXPECT_EGL_TRUE(result);
        EXPECT_EGL_SUCCESS();
    }

    enum ColorMask
    {
        R = 1,
        G = 2,
        B = 4,
        A = 8,
    };
    void doSampleTestWithExtraSteps(const ScopedIOSurfaceRef &ioSurface,
                                    EGLint width,
                                    EGLint height,
                                    EGLint plane,
                                    GLenum internalFormat,
                                    GLenum type,
                                    void *data,
                                    size_t dataSize,
                                    int mask,
                                    const std::function<void()> &extraStepsBeforeSample)
    {
        // Write the data to the IOSurface
        IOSurfaceLock(ioSurface.get(), 0, nullptr);
        ANGLE_UNSAFE_TODO(
            memcpy(IOSurfaceGetBaseAddressOfPlane(ioSurface.get(), plane), data, dataSize));
        IOSurfaceUnlock(ioSurface.get(), 0, nullptr);

        GLTexture texture;
        glBindTexture(getGLTextureTarget(), texture);
        glTexParameteri(getGLTextureTarget(), GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(getGLTextureTarget(), GL_TEXTURE_MAG_FILTER, GL_NEAREST);

        // Bind the IOSurface to a texture and clear it.
        EGLSurface pbuffer;
        bindIOSurfaceToTexture(ioSurface, width, height, plane, internalFormat, type, &pbuffer,
                               &texture);

        if (extraStepsBeforeSample)
        {
            extraStepsBeforeSample();
        }

        doSampleTestWithTexture(texture, mask);

        EGLBoolean result = eglDestroySurface(mDisplay, pbuffer);
        EXPECT_EGL_TRUE(result);
        EXPECT_EGL_SUCCESS();
    }

    void doSampleTest(const ScopedIOSurfaceRef &ioSurface,
                      EGLint width,
                      EGLint height,
                      EGLint plane,
                      GLenum internalFormat,
                      GLenum type,
                      void *data,
                      size_t dataSize,
                      int mask)
    {
        doSampleTestWithExtraSteps(ioSurface, width, height, plane, internalFormat, type, data,
                                   dataSize, mask, nullptr);
    }

    void doSampleTestWithTexture(const GLTexture &texture, int mask)
    {
        constexpr char kVS[] =
            "attribute vec4 position;\n"
            "void main()\n"
            "{\n"
            "    gl_Position = vec4(position.xy, 0.0, 1.0);\n"
            "}\n";
        constexpr char kFS_rect[] =
            "#extension GL_ARB_texture_rectangle : require\n"
            "precision mediump float;\n"
            "uniform sampler2DRect tex;\n"
            "void main()\n"
            "{\n"
            "    gl_FragColor = texture2DRect(tex, vec2(0, 0));\n"
            "}\n";
        constexpr char kFS_2D[] =
            "precision mediump float;\n"
            "uniform sampler2D tex;\n"
            "void main()\n"
            "{\n"
            "    gl_FragColor = texture2D(tex, vec2(0, 0));\n"
            "}\n";

        ANGLE_GL_PROGRAM(program, kVS,
                         (getTextureTarget() == EGL_TEXTURE_RECTANGLE_ANGLE ? kFS_rect : kFS_2D));
        glUseProgram(program);

        GLint location = glGetUniformLocation(program, "tex");
        ASSERT_NE(-1, location);
        glUniform1i(location, 0);

        glClearColor(0.0, 0.0, 0.0, 0.0);
        glClear(GL_COLOR_BUFFER_BIT);
        drawQuad(program, "position", 0.5f, 1.0f, false);

        GLColor expectedColor((mask & R) ? 1 : 0, (mask & G) ? 2 : 0, (mask & B) ? 3 : 0,
                              (mask & A) ? 4 : 255);
        EXPECT_PIXEL_COLOR_EQ(0, 0, expectedColor);
        ASSERT_GL_NO_ERROR();
    }

    void doBlitTest(bool ioSurfaceIsSource, int width, int height)
    {
        if (!hasBlitExt())
        {
            return;
        }

        // Create IOSurface and bind it to a texture.
        ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(width, height, 'BGRA', 4);
        EGLSurface pbuffer;
        GLTexture texture;
        bindIOSurfaceToTexture(ioSurface, width, height, 0, GL_BGRA_EXT, GL_UNSIGNED_BYTE, &pbuffer,
                               &texture);

        GLFramebuffer iosurfaceFbo;
        glBindFramebuffer(GL_FRAMEBUFFER, iosurfaceFbo);
        EXPECT_GL_NO_ERROR();
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, getGLTextureTarget(), texture,
                               0);
        EXPECT_GL_NO_ERROR();
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        EXPECT_GL_NO_ERROR();

        // Create another framebuffer with a regular renderbuffer.
        GLFramebuffer fbo;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        EXPECT_GL_NO_ERROR();
        GLRenderbuffer rbo;
        glBindRenderbuffer(GL_RENDERBUFFER, rbo);
        EXPECT_GL_NO_ERROR();
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
        EXPECT_GL_NO_ERROR();
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo);
        EXPECT_GL_NO_ERROR();
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        EXPECT_GL_NO_ERROR();

        glBindRenderbuffer(GL_RENDERBUFFER, 0);
        EXPECT_GL_NO_ERROR();
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        EXPECT_GL_NO_ERROR();

        // Choose which is going to be the source and destination.
        GLFramebuffer &src = ioSurfaceIsSource ? iosurfaceFbo : fbo;
        GLFramebuffer &dst = ioSurfaceIsSource ? fbo : iosurfaceFbo;

        // Clear source to known color.
        glBindFramebuffer(GL_FRAMEBUFFER, src);
        glClearColor(1.0f / 255.0f, 2.0f / 255.0f, 3.0f / 255.0f, 4.0f / 255.0f);
        EXPECT_GL_NO_ERROR();
        glClear(GL_COLOR_BUFFER_BIT);
        EXPECT_GL_NO_ERROR();

        // Blit to destination.
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, dst);
        glBlitFramebufferANGLE(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT,
                               GL_NEAREST);

        // Read back from destination.
        glBindFramebuffer(GL_FRAMEBUFFER, dst);
        GLColor expectedColor(1, 2, 3, 4);
        EXPECT_PIXEL_COLOR_EQ(0, 0, expectedColor);

        // Unbind pbuffer and check content.
        EGLBoolean result = eglReleaseTexImage(mDisplay, pbuffer, EGL_BACK_BUFFER);
        EXPECT_EGL_TRUE(result);
        EXPECT_EGL_SUCCESS();

        result = eglDestroySurface(mDisplay, pbuffer);
        EXPECT_EGL_TRUE(result);
        EXPECT_EGL_SUCCESS();
    }

    bool hasIOSurfaceExt() const { return IsEGLDisplayExtensionEnabled(mDisplay, kIOSurfaceExt); }
    bool hasBlitExt() const
    {
        return IsEGLDisplayExtensionEnabled(mDisplay, "ANGLE_framebuffer_blit");
    }

    EGLConfig mConfig;
    EGLDisplay mDisplay;
};

// Test using RGBA8888 IOSurfaces for rendering
TEST_P(IOSurfaceClientBufferTest, RenderToRGBA8888IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    // DesktopOpenGL doesn't support RGBA IOSurface.
    ANGLE_SKIP_TEST_IF(IsDesktopOpenGL());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'RGBA', 4);

    GLColor color(1, 2, 3, 4);
    doClearTest(ioSurface, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, color);
}

// Test reading from RGBA8888 IOSurfaces
TEST_P(IOSurfaceClientBufferTest, ReadFromRGBA8888IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    // DesktopOpenGL doesn't support RGBA IOSurface.
    ANGLE_SKIP_TEST_IF(IsDesktopOpenGL());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'RGBA', 4);

    GLColor color(1, 2, 3, 4);
    doSampleTest(ioSurface, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &color, sizeof(color),
                 R | G | B | A);
}

// Test using BGRA8888 IOSurfaces for rendering
TEST_P(IOSurfaceClientBufferTest, RenderToBGRA8888IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'BGRA', 4);

    GLColor color(3, 2, 1, 4);
    doClearTest(ioSurface, 1, 1, 0, GL_BGRA_EXT, GL_UNSIGNED_BYTE, color);
}

// Test reading from BGRA8888 IOSurfaces
TEST_P(IOSurfaceClientBufferTest, ReadFromBGRA8888IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'BGRA', 4);

    GLColor color(3, 2, 1, 4);
    doSampleTest(ioSurface, 1, 1, 0, GL_BGRA_EXT, GL_UNSIGNED_BYTE, &color, sizeof(color),
                 R | G | B | A);
}

// Test using RGBX8888 IOSurfaces for rendering
TEST_P(IOSurfaceClientBufferTest, RenderToRGBX8888IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    // DesktopOpenGL doesn't support RGBA IOSurface.
    ANGLE_SKIP_TEST_IF(IsDesktopOpenGL());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'RGBA', 4);

    GLColor color(1, 2, 3, 255);
    doClearTest(ioSurface, 1, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, color);
}

// Test reading from RGBX8888 IOSurfaces
TEST_P(IOSurfaceClientBufferTest, ReadFromRGBX8888IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    // DesktopOpenGL doesn't support RGBA IOSurface.
    ANGLE_SKIP_TEST_IF(IsDesktopOpenGL());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'RGBA', 4);

    GLColor color(1, 2, 3, 255);
    doSampleTest(ioSurface, 1, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, &color, sizeof(color), R | G | B);
}

// Test using BGRX8888 IOSurfaces for rendering
TEST_P(IOSurfaceClientBufferTest, RenderToBGRX8888IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'BGRA', 4);

    GLColor color(3, 2, 1, 255);
    doClearTest(ioSurface, 1, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, color);
}

// Test reading from BGRX8888 IOSurfaces
TEST_P(IOSurfaceClientBufferTest, ReadFromBGRX8888IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'BGRA', 4);

    GLColor color(3, 2, 1, 4);
    doSampleTest(ioSurface, 1, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, &color, sizeof(color), R | G | B);
}

// Test using RG88 IOSurfaces for rendering
TEST_P(IOSurfaceClientBufferTest, RenderToRG88IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, '2C08', 2);

    std::array<uint8_t, 2> color{1, 2};
    doClearTest(ioSurface, 1, 1, 0, GL_RG, GL_UNSIGNED_BYTE, color);
}

// Test reading from RG88 IOSurfaces
TEST_P(IOSurfaceClientBufferTest, ReadFromRG88IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, '2C08', 2);

    uint8_t color[2] = {1, 2};
    doSampleTest(ioSurface, 1, 1, 0, GL_RG, GL_UNSIGNED_BYTE, &color, sizeof(color), R | G);
}

// Test using R8 IOSurfaces for rendering
TEST_P(IOSurfaceClientBufferTest, RenderToR8IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'L008', 1);

    std::array<uint8_t, 1> color{1};
    doClearTest(ioSurface, 1, 1, 0, GL_RED, GL_UNSIGNED_BYTE, color);
}

// Test reading from R8 IOSurfaces
TEST_P(IOSurfaceClientBufferTest, ReadFromR8IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'L008', 1);

    uint8_t color = 1;
    doSampleTest(ioSurface, 1, 1, 0, GL_RED, GL_UNSIGNED_BYTE, &color, sizeof(color), R);
}

// Test using RG1616 IOSurfaces for rendering
TEST_P(IOSurfaceClientBufferTest, RenderToRG1616IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_texture_norm16"));

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, '2C16', 4);

    std::array<uint16_t, 2> color{257, 514};
    doClearTest(ioSurface, 1, 1, 0, GL_RG, GL_UNSIGNED_SHORT, color);
}

// Test reading from RG1616 IOSurfaces
TEST_P(IOSurfaceClientBufferTest, ReadFromRG1616IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_texture_norm16"));

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, '2C16', 4);

    uint16_t color[2] = {257, 514};
    doSampleTest(ioSurface, 1, 1, 0, GL_RG, GL_UNSIGNED_SHORT, &color, sizeof(color), R | G);
}

// Test using R16 IOSurfaces for rendering
TEST_P(IOSurfaceClientBufferTest, RenderToR16IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_texture_norm16"));

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'L016', 2);

    std::array<uint16_t, 1> color{257};
    doClearTest(ioSurface, 1, 1, 0, GL_RED, GL_UNSIGNED_SHORT, color);
}

// Test reading from R16 IOSurfaces
TEST_P(IOSurfaceClientBufferTest, ReadFromR16IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_texture_norm16"));

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'L016', 2);

    uint16_t color = 257;
    doSampleTest(ioSurface, 1, 1, 0, GL_RED, GL_UNSIGNED_SHORT, &color, sizeof(color), R);
}

// Test using BGRA_1010102 IOSurfaces for rendering
TEST_P(IOSurfaceClientBufferTest, RenderToBGRA1010102IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'l10r', 4);

    std::array<uint32_t, 1> color{(0 << 30) | (1 << 22) | (2 << 12) | (3 << 2)};
    doClearTest(ioSurface, 1, 1, 0, GL_RGB10_A2, GL_UNSIGNED_INT_2_10_10_10_REV, color);
}

// Test reading from BGRA_1010102 IOSurfaces
TEST_P(IOSurfaceClientBufferTest, ReadFromBGRA1010102IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'l10r', 4);

    uint32_t color = (3 << 30) | (1 << 22) | (2 << 12) | (3 << 2);
    doSampleTest(ioSurface, 1, 1, 0, GL_RGB10_A2, GL_UNSIGNED_INT_2_10_10_10_REV, &color,
                 sizeof(color),
                 R | G | B);  // Don't test alpha, unorm '4' can't be represented with 2 bits.
}

// Test using RGBA_16F IOSurfaces for rendering
TEST_P(IOSurfaceClientBufferTest, RenderToRGBA16FIOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'RGhA', 8);

    std::array<GLushort, 4> color{
        gl::float32ToFloat16(1.0f / 255.0f), gl::float32ToFloat16(2.0f / 255.0f),
        gl::float32ToFloat16(3.0f / 255.0f), gl::float32ToFloat16(4.0f / 255.0f)};
    doClearTest(ioSurface, 1, 1, 0, GL_RGBA, GL_HALF_FLOAT, color);
}

// Test reading from RGBA_16F IOSurfaces
TEST_P(IOSurfaceClientBufferTest, ReadFromToRGBA16FIOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'RGhA', 8);

    std::array<GLushort, 4> color{
        gl::float32ToFloat16(1.0f / 255.0f), gl::float32ToFloat16(2.0f / 255.0f),
        gl::float32ToFloat16(3.0f / 255.0f), gl::float32ToFloat16(4.0f / 255.0f)};
    doSampleTest(ioSurface, 1, 1, 0, GL_RGBA, GL_HALF_FLOAT, color.data(), sizeof(GLushort) * 4,
                 R | G | B | A);
}

// Test using YUV420 IOSurfaces for rendering
TEST_P(IOSurfaceClientBufferTest, RenderToYUV420IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    std::vector<IOSurfacePlaneInfo> planes{{2, 2, 1}, {1, 1, 2}};
    ScopedIOSurfaceRef ioSurface = CreateIOSurface('420v', planes);

    {
        std::array<GLubyte, 1> colors{1};
        doClearTest(ioSurface, planes[0].width, planes[0].height, 0, GL_RED, GL_UNSIGNED_BYTE,
                    colors);
    }

    {
        std::array<GLubyte, 2> colors{1, 2};
        doClearTest(ioSurface, planes[1].width, planes[1].height, 1, GL_RG, GL_UNSIGNED_BYTE,
                    colors);
    }
}

// Test reading from YUV420 IOSurfaces
TEST_P(IOSurfaceClientBufferTest, ReadFromToYUV420IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    std::vector<IOSurfacePlaneInfo> planes{{2, 2, 1}, {1, 1, 2}};
    ScopedIOSurfaceRef ioSurface = CreateIOSurface('420v', planes);

    {
        std::array<GLubyte, 1> colors{1};
        doSampleTest(ioSurface, planes[0].width, planes[0].height, 0, GL_RED, GL_UNSIGNED_BYTE,
                     colors.data(), sizeof(GLubyte) * colors.size(), R);
    }

    {
        std::array<GLubyte, 2> colors{1, 2};
        doSampleTest(ioSurface, planes[1].width, planes[1].height, 1, GL_RG, GL_UNSIGNED_BYTE,
                     colors.data(), sizeof(GLubyte) * colors.size(), R | G);
    }
}

// Test using P010 IOSurfaces for rendering
TEST_P(IOSurfaceClientBufferTest, RenderToP010IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    std::vector<IOSurfacePlaneInfo> planes{{2, 2, 2}, {1, 1, 4}};
    ScopedIOSurfaceRef ioSurface = CreateIOSurface('x420', planes);

    {
        std::array<GLushort, 1> colors{257};
        doClearTest(ioSurface, planes[0].width, planes[0].height, 0, GL_RED, GL_UNSIGNED_SHORT,
                    colors);
    }

    {
        std::array<GLushort, 2> colors{257, 514};
        doClearTest(ioSurface, planes[1].width, planes[1].height, 1, GL_RG, GL_UNSIGNED_SHORT,
                    colors);
    }
}

// Test reading from P010 IOSurfaces
TEST_P(IOSurfaceClientBufferTest, ReadFromToP010IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    std::vector<IOSurfacePlaneInfo> planes{{2, 2, 2}, {1, 1, 4}};
    ScopedIOSurfaceRef ioSurface = CreateIOSurface('x420', planes);

    {
        std::array<GLushort, 1> colors{257};
        doSampleTest(ioSurface, planes[0].width, planes[0].height, 0, GL_RED, GL_UNSIGNED_SHORT,
                     colors.data(), sizeof(GLushort) * colors.size(), R);
    }

    {
        std::array<GLushort, 2> colors{257, 514};
        doSampleTest(ioSurface, planes[1].width, planes[1].height, 1, GL_RG, GL_UNSIGNED_SHORT,
                     colors.data(), sizeof(GLushort) * colors.size(), R | G);
    }
}

// Test blitting from IOSurface
TEST_P(IOSurfaceClientBufferTest, BlitFromIOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    doBlitTest(true, 2, 2);
}

// Test blitting to IOSurface
TEST_P(IOSurfaceClientBufferTest, BlitToIOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    doBlitTest(false, 2, 2);
}

// Test using glCopyTexSubImage to copy to BGRX8888 IOSurfaces works.
TEST_P(IOSurfaceClientBufferTest, CopySubImageToBGRX8888IOSurface)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'BGRA', 4);

    GLTexture texture;
    glBindTexture(getGLTextureTarget(), texture);
    glTexParameteri(getGLTextureTarget(), GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(getGLTextureTarget(), GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    // Bind the IOSurface to a texture and clear it.
    EGLSurface pbuffer;
    bindIOSurfaceToTexture(ioSurface, 1, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, &pbuffer, &texture);

    // 1. Clear default framebuffer with desired color.
    GLColor color(1, 2, 3, 4);
    glClearColor(color.R / 255.f, color.G / 255.f, color.B / 255.f, color.A / 255.f);
    glClear(GL_COLOR_BUFFER_BIT);

    // 2. Copy color from default framebuffer to iosurface's bound texture.
    glCopyTexSubImage2D(getGLTextureTarget(), 0, 0, 0, 0, 0, 1, 1);
    EXPECT_GL_NO_ERROR();

    // 3. Do texture sampling verification.
    doSampleTestWithTexture(texture, R | G | B);
}

// Test the validation errors for missing attributes for eglCreatePbufferFromClientBuffer with
// IOSurface
TEST_P(IOSurfaceClientBufferTest, NegativeValidationMissingAttributes)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(10, 10, 'BGRA', 4);

    // Success case
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format off

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE, ioSurface.get(), mConfig, attribs);
        EXPECT_NE(EGL_NO_SURFACE, pbuffer);

        EGLBoolean result = eglDestroySurface(mDisplay, pbuffer);
        EXPECT_EGL_TRUE(result);
        EXPECT_EGL_SUCCESS();
    }

    // Missing EGL_WIDTH
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_PARAMETER);
    }

    // Missing EGL_HEIGHT
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_PARAMETER);
    }

    // Missing EGL_IOSURFACE_PLANE_ANGLE
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        10,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_PARAMETER);
    }

    // Missing EGL_TEXTURE_TARGET - EGL_BAD_MATCH from the base spec of
    // eglCreatePbufferFromClientBuffer
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_MATCH);
    }

    // Missing EGL_TEXTURE_INTERNAL_FORMAT_ANGLE
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_PARAMETER);
    }

    // Missing EGL_TEXTURE_FORMAT - EGL_BAD_MATCH from the base spec of
    // eglCreatePbufferFromClientBuffer
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_MATCH);
    }

    // Missing EGL_TEXTURE_TYPE_ANGLE
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_PARAMETER);
    }
}

// Test the validation errors for bad parameters for eglCreatePbufferFromClientBuffer with IOSurface
TEST_P(IOSurfaceClientBufferTest, NegativeValidationBadAttributes)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(10, 10, 'BGRA', 4);

    // Success case
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format off

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE, ioSurface.get(), mConfig, attribs);
        EXPECT_NE(EGL_NO_SURFACE, pbuffer);

        EGLBoolean result = eglDestroySurface(mDisplay, pbuffer);
        EXPECT_EGL_TRUE(result);
        EXPECT_EGL_SUCCESS();
    }

    // EGL_TEXTURE_FORMAT must be EGL_TEXTURE_RGBA
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGB,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_ATTRIBUTE);
    }

    // EGL_WIDTH must be at least 1
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         0,
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_ATTRIBUTE);
    }

    // EGL_WIDTH must be at most the width of the IOSurface
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         11,
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_ATTRIBUTE);
    }

    // EGL_HEIGHT must be at least 1
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        0,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_ATTRIBUTE);
    }

    // EGL_HEIGHT must be at most the height of the IOSurface
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        11,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_ATTRIBUTE);
    }

    // EGL_TEXTURE_FORMAT must be equal to the config's texture target
    {
        EGLint target      = getTextureTarget();
        EGLint wrongTarget = 0;
        switch (target)
        {
            case EGL_TEXTURE_RECTANGLE_ANGLE:
                wrongTarget = EGL_TEXTURE_2D;
                break;
            case EGL_TEXTURE_2D:
                wrongTarget = EGL_TEXTURE_RECTANGLE_ANGLE;
                break;
            default:
                break;
        }
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                wrongTarget,
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_ATTRIBUTE);
    }

    // EGL_IOSURFACE_PLANE_ANGLE must be at least 0
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         -1,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_ATTRIBUTE);
    }

    // EGL_IOSURFACE_PLANE_ANGLE must less than the number of planes of the IOSurface
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         1,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_ATTRIBUTE);
    }

    // The internal format / type most be listed in the table
    {
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         10,
            EGL_HEIGHT,                        10,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_RGBA,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_FLOAT,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on

        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), mConfig, attribs);
        EXPECT_EQ(EGL_NO_SURFACE, pbuffer);
        EXPECT_EGL_ERROR(EGL_BAD_ATTRIBUTE);
    }
}

// Test IOSurface pbuffers can be made current
TEST_P(IOSurfaceClientBufferTest, MakeCurrent)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(10, 10, 'BGRA', 4);

    EGLSurface pbuffer;
    createIOSurfacePbuffer(ioSurface, 10, 10, 0, GL_BGRA_EXT, GL_UNSIGNED_BYTE, &pbuffer);

    EGLContext context = getEGLWindow()->getContext();
    EGLBoolean result  = eglMakeCurrent(mDisplay, pbuffer, pbuffer, context);
    EXPECT_EGL_TRUE(result);
    EXPECT_EGL_SUCCESS();
    // The test harness expects the EGL state to be restored before the test exits.
    result = eglMakeCurrent(mDisplay, getEGLWindow()->getSurface(), getEGLWindow()->getSurface(),
                            context);
    EXPECT_EGL_TRUE(result);
    EXPECT_EGL_SUCCESS();
}

// Test reading from BGRX8888 IOSurfaces with bound texture's base/max level set to zero.
// This to verify that changing base/level shouldn't delete the binding.
// bug: https://bugs.chromium.org/p/chromium/issues/detail?id=1337324
TEST_P(IOSurfaceClientBufferTest, ReadFromBGRX8888IOSurfaceWithTexBaseMaxLevelSetToZero)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3);

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'BGRA', 4);

    GLColor color(3, 2, 1, 4);
    doSampleTestWithExtraSteps(ioSurface, 1, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, &color, sizeof(color),
                               R | G | B, /* extra steps */ [this] {
                                   glTexParameteri(getGLTextureTarget(), GL_TEXTURE_BASE_LEVEL, 0);
                                   glTexParameteri(getGLTextureTarget(), GL_TEXTURE_MAX_LEVEL, 0);
                               });
}

// Test that the following scenario works:
// - change IOSurface bound texture's max level to 0.
// - attach IOSurface bound texture to a FBO 1.
// - bind FBO 1
// - clear FBO 1 -> this should trigger render targets initialization in backends.
// - bind FBO 0.
// - draw IOSurface bound texture to FBO 0.
//   -> In the past, this could trigger the texture's render targets invalidation in metal backend.
//   See https://issues.chromium.org/issues/335353385
// - bind FBO 1
// - blit FBO 0 to FBO 1.
//   -> this will reconstruct render pass descriptor in metal backend.
// - flush to restart render encoder with new render pass descriptor.
// - draw.
TEST_P(IOSurfaceClientBufferTest, SetMaxLevelWouldInvalidateRenderTargetBug)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3);

    ANGLE_GL_PROGRAM(blueProgram, angle::essl1_shaders::vs::Simple(),
                     angle::essl1_shaders::fs::Blue());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'BGRA', 4);

    GLTexture texture;
    glBindTexture(getGLTextureTarget(), texture);

    // Bind the IOSurface to a texture.
    EGLSurface pbuffer;
    bindIOSurfaceToTexture(ioSurface, 1, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, &pbuffer, &texture);

    // 1. Change the texture's max level to 0.
    glTexParameteri(getGLTextureTarget(), GL_TEXTURE_MAX_LEVEL, 0);
    EXPECT_GL_NO_ERROR();

    // 2. Attach IOSurface bound texture to a FBO and clear it.
    GLFramebuffer fbo;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    EXPECT_GL_NO_ERROR();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, getGLTextureTarget(), texture, 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glClearColor(1.0f / 255.0f, 2.0f / 255.0f, 3.0f / 255.0f, 4.0f / 255.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // 3. Draw IOSurface bound texture to default FBO.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    doSampleTestWithTexture(texture, R | G | B);

    // 3. Draw to custom FBO again
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    glClear(GL_COLOR_BUFFER_BIT);
    // Using a blit is important: it will trigger render pass reconstruction in
    // metal backend due to DIRTY_BIT_COLOR_BUFFER_CONTENTS_0 dirty bit.
    glBlitFramebuffer(0, 0, 1, 1, 0, 0, 1, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glFlush();  // flush so that render encoder will be recreated again in metal backend.
    glUseProgram(blueProgram);
    drawQuad(blueProgram, angle::essl1_shaders::PositionAttrib(), 0.5f);
    glFlush();

    // Expect the final color to be accumulated color
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor(1, 2, 255, 255));
}

// Test using GL_EXT_multisampled_render_to_texture to render to BGRX IOSurface.
TEST_P(IOSurfaceClientBufferTest, MultisampledRenderToTextureBGRX)
{
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_EXT_multisampled_render_to_texture"));

    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    ANGLE_GL_PROGRAM(colorProgram, angle::essl1_shaders::vs::Simple(),
                     angle::essl1_shaders::fs::UniformColor());

    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'BGRA', 4);

    GLTexture texture;
    glBindTexture(getGLTextureTarget(), texture);

    // Bind the IOSurface to a texture.
    EGLSurface pbuffer;
    bindIOSurfaceToTexture(ioSurface, 1, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, &pbuffer, &texture);

    // Attach IOSurface bound texture to a single sampled FBO and clear it.
    GLFramebuffer singleSampledFbo;
    glBindFramebuffer(GL_FRAMEBUFFER, singleSampledFbo);
    EXPECT_GL_NO_ERROR();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, getGLTextureTarget(), texture, 0);
    glClearColor(1.0f / 255.0f, 2.0f / 255.0f, 3.0f / 255.0f, 4.0f / 255.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Attach IOSurface to a multisampled FBO and draw translucent blue color
    GLFramebuffer multisampledSampledFbo;
    glBindFramebuffer(GL_FRAMEBUFFER, multisampledSampledFbo);
    EXPECT_GL_NO_ERROR();
    glFramebufferTexture2DMultisampleEXT(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, getGLTextureTarget(),
                                         texture, 0, 4);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glUseProgram(colorProgram);
    const GLint colorUniformLocation =
        glGetUniformLocation(colorProgram, angle::essl1_shaders::ColorUniform());
    ASSERT_NE(colorUniformLocation, -1);
    glUniform4f(colorUniformLocation, 0, 0, 1, 0.5f);
    drawQuad(colorProgram, angle::essl1_shaders::PositionAttrib(), 0.5f);

    // Expect the final color to be accumulated color
    glBindFramebuffer(GL_FRAMEBUFFER, singleSampledFbo);
    EXPECT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor(1, 2, 255, 255));
}

// TODO(cwallez@chromium.org): Test setting width and height to less than the IOSurface's work as
// expected.

// Test that binding an IOSurface and setting base level to 3 does not cause an error.
TEST_P(IOSurfaceClientBufferTest, SetNonZeroBaseLevel)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());
    ANGLE_SKIP_TEST_IF(getGLTextureTarget() != GL_TEXTURE_2D);
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3);

    // Create a 1x1 IOSurface
    ScopedIOSurfaceRef ioSurface = CreateSinglePlaneIOSurface(1, 1, 'BGRA', 4);

    // Bind it to a texture
    EGLSurface pbuffer;
    GLTexture texture;
    bindIOSurfaceToTexture(ioSurface, 1, 1, 0, GL_BGRA_EXT, GL_UNSIGNED_BYTE, &pbuffer, &texture);

    // Set base level to 3
    glTexParameteri(getGLTextureTarget(), GL_TEXTURE_BASE_LEVEL, 3);
    EXPECT_GL_NO_ERROR();

    // Clean up
    EGLBoolean result = eglReleaseTexImage(mDisplay, pbuffer, EGL_BACK_BUFFER);
    EXPECT_EGL_TRUE(result);
    result = eglDestroySurface(mDisplay, pbuffer);
    EXPECT_EGL_TRUE(result);
}

ANGLE_INSTANTIATE_TEST(IOSurfaceClientBufferTest,
                       ES2_VULKAN_SWIFTSHADER(),
                       ES3_VULKAN_SWIFTSHADER(),
                       ES2_METAL(),
                       ES3_METAL(),
                       ES3_METAL()
                           .enable(Feature::EnableMultisampledRenderToTextureOnNonTilers)
                           .enable(Feature::EmulateDontCareLoadWithRandomClear));

namespace
{

enum class IOSurfacePixelFormat
{
    BGRA,
    RGBA,
};

enum class PbufferFormat
{
    RGB,
    RGBA,
    BGRA,
};

enum class UploadFormat
{
    RGBUnsignedByte,
    RGBAUnsignedByte,
    BGRAUnsignedByte,
    RGBUnsignedShort565,
    RGBUnsignedInt2101010Rev,
};

enum class UploadSource
{
    ClientMemory,
    PixelUnpackBuffer,
};

enum class CopyMethod
{
    CopyTexSubImage2D,
    CopySubTextureCHROMIUM,
};

enum class UploadRegion
{
    Full,
    Partial,
};

constexpr int kUploadTestSize = 4;

const char *IOSurfacePixelFormatName(IOSurfacePixelFormat format)
{
    switch (format)
    {
        case IOSurfacePixelFormat::BGRA:
            return "BGRA";
        case IOSurfacePixelFormat::RGBA:
            return "RGBA";
    }
}

int32_t IOSurfacePixelFormatCode(IOSurfacePixelFormat format)
{
    switch (format)
    {
        case IOSurfacePixelFormat::BGRA:
            return 'BGRA';
        case IOSurfacePixelFormat::RGBA:
            return 'RGBA';
    }
}

const char *PbufferFormatName(PbufferFormat format)
{
    switch (format)
    {
        case PbufferFormat::RGB:
            return "RGB";
        case PbufferFormat::RGBA:
            return "RGBA";
        case PbufferFormat::BGRA:
            return "BGRA";
    }
}

GLenum PbufferInternalFormat(PbufferFormat format)
{
    switch (format)
    {
        case PbufferFormat::RGB:
            return GL_RGB;
        case PbufferFormat::RGBA:
            return GL_RGBA;
        case PbufferFormat::BGRA:
            return GL_BGRA_EXT;
    }
}

const char *UploadFormatName(UploadFormat format)
{
    switch (format)
    {
        case UploadFormat::RGBUnsignedByte:
            return "RGBUnsignedByte";
        case UploadFormat::RGBAUnsignedByte:
            return "RGBAUnsignedByte";
        case UploadFormat::BGRAUnsignedByte:
            return "BGRAUnsignedByte";
        case UploadFormat::RGBUnsignedShort565:
            return "RGBUnsignedShort565";
        case UploadFormat::RGBUnsignedInt2101010Rev:
            return "RGBUnsignedInt2101010Rev";
    }
}

GLenum UploadGLFormat(UploadFormat format)
{
    switch (format)
    {
        case UploadFormat::RGBUnsignedByte:
        case UploadFormat::RGBUnsignedShort565:
        case UploadFormat::RGBUnsignedInt2101010Rev:
            return GL_RGB;
        case UploadFormat::RGBAUnsignedByte:
            return GL_RGBA;
        case UploadFormat::BGRAUnsignedByte:
            return GL_BGRA_EXT;
    }
}

GLenum UploadGLType(UploadFormat format)
{
    switch (format)
    {
        case UploadFormat::RGBUnsignedByte:
        case UploadFormat::RGBAUnsignedByte:
        case UploadFormat::BGRAUnsignedByte:
            return GL_UNSIGNED_BYTE;
        case UploadFormat::RGBUnsignedShort565:
            return GL_UNSIGNED_SHORT_5_6_5;
        case UploadFormat::RGBUnsignedInt2101010Rev:
            return GL_UNSIGNED_INT_2_10_10_10_REV_EXT;
    }
}

size_t UploadPixelBytes(UploadFormat format)
{
    switch (format)
    {
        case UploadFormat::RGBUnsignedByte:
            return 3;
        case UploadFormat::RGBAUnsignedByte:
        case UploadFormat::BGRAUnsignedByte:
        case UploadFormat::RGBUnsignedInt2101010Rev:
            return 4;
        case UploadFormat::RGBUnsignedShort565:
            return 2;
    }
}

const char *UploadSourceName(UploadSource source)
{
    switch (source)
    {
        case UploadSource::ClientMemory:
            return "ClientMemory";
        case UploadSource::PixelUnpackBuffer:
            return "PixelUnpackBuffer";
    }
}

const char *CopyMethodName(CopyMethod method)
{
    switch (method)
    {
        case CopyMethod::CopyTexSubImage2D:
            return "CopyTexSubImage2D";
        case CopyMethod::CopySubTextureCHROMIUM:
            return "CopySubTextureCHROMIUM";
    }
}

const char *UploadRegionName(UploadRegion region)
{
    switch (region)
    {
        case UploadRegion::Full:
            return "FullRegion";
        case UploadRegion::Partial:
            return "PartialRegion";
    }
}

struct UploadRectangle
{
    int x;
    int y;
    int width;
    int height;
};

UploadRectangle GetUploadRectangle(UploadRegion region)
{
    switch (region)
    {
        case UploadRegion::Full:
            return {0, 0, kUploadTestSize, kUploadTestSize};
        case UploadRegion::Partial:
            // Rows of 3 pixels need padding for the default GL_UNPACK_ALIGNMENT of 4 with the 3 and
            // 2 byte pixel formats.
            return {1, 1, 3, 2};
    }
}

// The value of a channel of a pixel inside the upload region, distinct for each channel and pixel.
GLColor UploadColor(int index)
{
    return GLColor(static_cast<GLubyte>(0x10 + index), static_cast<GLubyte>(0x50 + index),
                   static_cast<GLubyte>(0x90 + index), static_cast<GLubyte>(0xD0 + index));
}

// The IOSurface contents before the upload.
const GLColor kBackgroundColor(0x21, 0x42, 0x63, 0x84);

GLubyte Unorm8FromUnorm(uint32_t value, uint32_t bits)
{
    uint32_t maxValue = (1u << bits) - 1;
    return static_cast<GLubyte>((value * 255 + maxValue / 2) / maxValue);
}

// The order of the color channels of a pixel of the IOSurface, as bound to the pbuffer. For
// GL_RGB the IOSurface pixel format determines the order. For the other internal formats the
// internal format determines it.
enum class IOSurfaceByteOrder
{
    RGBA,
    BGRA,
    RGBX,
    BGRX,
};

IOSurfaceByteOrder GetIOSurfaceByteOrder(IOSurfacePixelFormat ioSurfaceFormat,
                                         PbufferFormat pbufferFormat)
{
    switch (pbufferFormat)
    {
        case PbufferFormat::RGB:
            return ioSurfaceFormat == IOSurfacePixelFormat::BGRA ? IOSurfaceByteOrder::BGRX
                                                                 : IOSurfaceByteOrder::RGBX;
        case PbufferFormat::RGBA:
            return IOSurfaceByteOrder::RGBA;
        case PbufferFormat::BGRA:
            return IOSurfaceByteOrder::BGRA;
    }
}

std::array<GLubyte, 4> IOSurfaceBytes(IOSurfaceByteOrder order, const GLColor &color)
{
    switch (order)
    {
        case IOSurfaceByteOrder::RGBA:
        case IOSurfaceByteOrder::RGBX:
            return {color.R, color.G, color.B, color.A};
        case IOSurfaceByteOrder::BGRA:
        case IOSurfaceByteOrder::BGRX:
            return {color.B, color.G, color.R, color.A};
    }
}

bool HasAlpha(IOSurfaceByteOrder order)
{
    return order == IOSurfaceByteOrder::RGBA || order == IOSurfaceByteOrder::BGRA;
}

// An RGB texture reads alpha as 1.0, and the extension guarantees that the alpha channel of the
// IOSurface of an RGB pbuffer is reset to 1.0 when it is used.
GLColor WithOpaqueAlphaIfRGB(IOSurfaceByteOrder order, GLColor color)
{
    if (!HasAlpha(order))
    {
        color.A = 255;
    }
    return color;
}

// Base for the tests that write to an IOSurface pbuffer bound to a texture and check the result
// both through GL and in the IOSurface memory.
template <typename Params>
class IOSurfaceClientBufferUploadTestBase : public ANGLETest<Params>
{
  protected:
    IOSurfaceClientBufferUploadTestBase()
    {
        this->setWindowWidth(kUploadTestSize);
        this->setWindowHeight(kUploadTestSize);
        this->setConfigRedBits(8);
        this->setConfigGreenBits(8);
        this->setConfigBlueBits(8);
        this->setConfigAlphaBits(8);
    }

    void testSetUp() override
    {
        mConfig  = this->getEGLWindow()->getConfig();
        mDisplay = this->getEGLWindow()->getDisplay();
    }

    bool hasIOSurfaceExt() const { return IsEGLDisplayExtensionEnabled(mDisplay, kIOSurfaceExt); }

    GLenum getGLTextureTarget() const
    {
        EGLint target = 0;
        eglGetConfigAttrib(mDisplay, mConfig, EGL_BIND_TO_TEXTURE_TARGET_ANGLE, &target);
        return target == EGL_TEXTURE_RECTANGLE_ANGLE ? GL_TEXTURE_RECTANGLE_ANGLE : GL_TEXTURE_2D;
    }

    // Creates the IOSurface filled with kBackgroundColor, creates the pbuffer and binds it to
    // mTexture.
    void createAndBindPbuffer(IOSurfacePixelFormat ioSurfaceFormat, PbufferFormat pbufferFormat)
    {
        mByteOrder = GetIOSurfaceByteOrder(ioSurfaceFormat, pbufferFormat);
        mIOSurface = CreateSinglePlaneIOSurface(kUploadTestSize, kUploadTestSize,
                                                IOSurfacePixelFormatCode(ioSurfaceFormat), 4);
        ASSERT_NE(nullptr, mIOSurface.get());

        std::array<GLubyte, 4> backgroundBytes = IOSurfaceBytes(mByteOrder, kBackgroundColor);
        IOSurfaceLock(mIOSurface.get(), 0, nullptr);
        uint8_t *base      = static_cast<uint8_t *>(IOSurfaceGetBaseAddress(mIOSurface.get()));
        size_t bytesPerRow = IOSurfaceGetBytesPerRow(mIOSurface.get());
        for (int y = 0; y < kUploadTestSize; ++y)
        {
            for (int x = 0; x < kUploadTestSize; ++x)
            {
                ANGLE_UNSAFE_TODO(memcpy(base + y * bytesPerRow + x * 4, backgroundBytes.data(),
                                         backgroundBytes.size()));
            }
        }
        IOSurfaceUnlock(mIOSurface.get(), 0, nullptr);

        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         kUploadTestSize,
            EGL_HEIGHT,                        kUploadTestSize,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getGLTextureTarget() == GL_TEXTURE_2D
                                                   ? EGL_TEXTURE_2D
                                                   : EGL_TEXTURE_RECTANGLE_ANGLE,
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE,
                static_cast<EGLint>(PbufferInternalFormat(pbufferFormat)),
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on
        mPbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE, mIOSurface.get(),
                                                    mConfig, attribs);
        ASSERT_NE(EGL_NO_SURFACE, mPbuffer);
        ASSERT_EGL_SUCCESS();

        glBindTexture(getGLTextureTarget(), mTexture);
        ASSERT_EGL_TRUE(eglBindTexImage(mDisplay, mPbuffer, EGL_BACK_BUFFER));
        ASSERT_EGL_SUCCESS();
        ASSERT_GL_NO_ERROR();
    }

    // Checks the contents of the texture through GL, then releases and destroys the pbuffer and
    // checks the bytes of the IOSurface.
    void expectContentsAndDestroyPbuffer(const std::vector<GLColor> &expected)
    {
        GLFramebuffer fbo;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, getGLTextureTarget(), mTexture,
                               0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        std::vector<GLColor> actual(kUploadTestSize * kUploadTestSize);
        glReadPixels(0, 0, kUploadTestSize, kUploadTestSize, GL_RGBA, GL_UNSIGNED_BYTE,
                     actual.data());
        ASSERT_GL_NO_ERROR();
        for (int y = 0; y < kUploadTestSize; ++y)
        {
            for (int x = 0; x < kUploadTestSize; ++x)
            {
                EXPECT_EQ(expected[y * kUploadTestSize + x], actual[y * kUploadTestSize + x])
                    << "GL readback of x: " << x << " y: " << y;
            }
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        EXPECT_EGL_TRUE(eglReleaseTexImage(mDisplay, mPbuffer, EGL_BACK_BUFFER));
        EXPECT_EGL_SUCCESS();
        glFinish();

        IOSurfaceLock(mIOSurface.get(), kIOSurfaceLockReadOnly, nullptr);
        const uint8_t *base =
            static_cast<const uint8_t *>(IOSurfaceGetBaseAddress(mIOSurface.get()));
        size_t bytesPerRow = IOSurfaceGetBytesPerRow(mIOSurface.get());
        for (int y = 0; y < kUploadTestSize; ++y)
        {
            for (int x = 0; x < kUploadTestSize; ++x)
            {
                std::array<GLubyte, 4> actualBytes;
                ANGLE_UNSAFE_TODO(
                    memcpy(actualBytes.data(), base + y * bytesPerRow + x * 4, actualBytes.size()));
                EXPECT_EQ(IOSurfaceBytes(mByteOrder, expected[y * kUploadTestSize + x]),
                          actualBytes)
                    << "IOSurface bytes of x: " << x << " y: " << y;
            }
        }
        IOSurfaceUnlock(mIOSurface.get(), kIOSurfaceLockReadOnly, nullptr);

        EXPECT_EGL_TRUE(eglDestroySurface(mDisplay, mPbuffer));
        EXPECT_EGL_SUCCESS();
        mPbuffer = EGL_NO_SURFACE;
    }

    // The expected contents of the pbuffer: regionColors inside the region, kBackgroundColor
    // outside of it.
    std::vector<GLColor> expectedContents(const UploadRectangle &region,
                                          const std::vector<GLColor> &regionColors) const
    {
        std::vector<GLColor> expected(kUploadTestSize * kUploadTestSize,
                                      WithOpaqueAlphaIfRGB(mByteOrder, kBackgroundColor));
        for (int y = 0; y < region.height; ++y)
        {
            for (int x = 0; x < region.width; ++x)
            {
                expected[(region.y + y) * kUploadTestSize + region.x + x] =
                    WithOpaqueAlphaIfRGB(mByteOrder, regionColors[y * region.width + x]);
            }
        }
        return expected;
    }

    EGLConfig mConfig   = 0;
    EGLDisplay mDisplay = EGL_NO_DISPLAY;
    ScopedIOSurfaceRef mIOSurface{nullptr};
    EGLSurface mPbuffer = EGL_NO_SURFACE;
    GLTexture mTexture;
    IOSurfaceByteOrder mByteOrder = IOSurfaceByteOrder::RGBA;
};

using IOSurfaceClientBufferTexSubImageTestParams = std::tuple<PlatformParameters,
                                                              IOSurfacePixelFormat,
                                                              PbufferFormat,
                                                              UploadFormat,
                                                              UploadSource,
                                                              UploadRegion>;

std::string IOSurfaceClientBufferTexSubImageTestPrint(
    const ::testing::TestParamInfo<IOSurfaceClientBufferTexSubImageTestParams> &info)
{
    std::stringstream ss;
    ss << std::get<0>(info.param) << "__" << IOSurfacePixelFormatName(std::get<1>(info.param))
       << "IOSurface_" << PbufferFormatName(std::get<2>(info.param)) << "Pbuffer_"
       << UploadFormatName(std::get<3>(info.param)) << "_"
       << UploadSourceName(std::get<4>(info.param)) << "_"
       << UploadRegionName(std::get<5>(info.param));
    return ss.str();
}

}  // anonymous namespace

// Tests glTexSubImage2D into a texture bound to an IOSurface pbuffer.
class IOSurfaceClientBufferTexSubImageTest
    : public IOSurfaceClientBufferUploadTestBase<IOSurfaceClientBufferTexSubImageTestParams>
{};

// Tests that glTexSubImage2D stores the uploaded R, G, B (and A) values in the channels of the
// IOSurface the pbuffer internal format defines, and generates GL_INVALID_OPERATION without
// modifying the texture if format and type are not valid for the internal format.
TEST_P(IOSurfaceClientBufferTexSubImageTest, TexSubImage)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    const IOSurfacePixelFormat ioSurfaceFormat = std::get<1>(GetParam());
    const PbufferFormat pbufferFormat          = std::get<2>(GetParam());
    const UploadFormat uploadFormat            = std::get<3>(GetParam());
    const UploadSource uploadSource            = std::get<4>(GetParam());
    const UploadRectangle region               = GetUploadRectangle(std::get<5>(GetParam()));
    const bool isES3                           = getClientMajorVersion() >= 3;

    // Pixel unpack buffers need ES 3.0 or GL_NV_pixel_buffer_object.
    ANGLE_SKIP_TEST_IF(uploadSource == UploadSource::PixelUnpackBuffer && !isES3 &&
                       !EnsureGLExtensionEnabled("GL_NV_pixel_buffer_object"));

    // OpenGL ES 3.0 section 3.8.5: TexSubImage2D accepts the format and type combinations that
    // TexImage2D accepts for the internal format of the texture, table 3.2. The internal formats
    // of the textures are RGB8, RGBA8 and EXT_texture_format_BGRA8888's BGRA_EXT, which accept
    // only RGB, RGBA and BGRA_EXT with UNSIGNED_BYTE. In OpenGL ES 2.0 the textures have the same
    // sized internal formats, and OES_required_internalformat gives RGB8_OES and RGBA8_OES the
    // same combinations. With EXT_texture_type_2_10_10_10_REV, OES_required_internalformat also
    // accepts RGB with UNSIGNED_INT_2_10_10_10_REV_EXT for RGB8_OES, in both versions.
    const GLenum textureFormat = PbufferInternalFormat(pbufferFormat);
    const bool has2101010Type  = IsGLExtensionEnabled("GL_EXT_texture_type_2_10_10_10_REV");
    bool isValid               = false;
    if (UploadGLFormat(uploadFormat) == textureFormat)
    {
        switch (UploadGLType(uploadFormat))
        {
            case GL_UNSIGNED_BYTE:
                isValid = true;
                break;
            case GL_UNSIGNED_INT_2_10_10_10_REV_EXT:
                isValid = has2101010Type && IsGLExtensionEnabled("GL_OES_required_internalformat");
                break;
            default:
                break;
        }
    }
    // OpenGL ES 3.0 section 2.5: a type the context doesn't have is an invalid enum. OpenGL ES 2.0
    // has UNSIGNED_INT_2_10_10_10_REV_EXT only with EXT_texture_type_2_10_10_10_REV.
    GLenum invalidError = GL_INVALID_OPERATION;
    if (!isES3 && UploadGLType(uploadFormat) == GL_UNSIGNED_INT_2_10_10_10_REV_EXT &&
        !has2101010Type)
    {
        invalidError = GL_INVALID_ENUM;
    }

    ASSERT_NO_FATAL_FAILURE(createAndBindPbuffer(ioSurfaceFormat, pbufferFormat));

    // Build the upload data with the default GL_UNPACK_ALIGNMENT of 4.
    const size_t pixelBytes = UploadPixelBytes(uploadFormat);
    const size_t rowPitch   = rx::roundUpPow2<size_t>(pixelBytes * region.width, 4);
    std::vector<GLubyte> data(rowPitch * region.height, 0);
    std::vector<GLColor> regionColors(region.width * region.height);
    for (int y = 0; y < region.height; ++y)
    {
        for (int x = 0; x < region.width; ++x)
        {
            const int index     = y * region.width + x;
            const GLColor c     = UploadColor(index);
            const size_t offset = y * rowPitch + x * pixelBytes;
            GLColor &expected   = regionColors[index];
            switch (uploadFormat)
            {
                case UploadFormat::RGBUnsignedByte:
                    data[offset + 0] = c.R;
                    data[offset + 1] = c.G;
                    data[offset + 2] = c.B;
                    expected         = GLColor(c.R, c.G, c.B, 255);
                    break;
                case UploadFormat::RGBAUnsignedByte:
                    data[offset + 0] = c.R;
                    data[offset + 1] = c.G;
                    data[offset + 2] = c.B;
                    data[offset + 3] = c.A;
                    expected         = c;
                    break;
                case UploadFormat::BGRAUnsignedByte:
                    data[offset + 0] = c.B;
                    data[offset + 1] = c.G;
                    data[offset + 2] = c.R;
                    data[offset + 3] = c.A;
                    expected         = c;
                    break;
                case UploadFormat::RGBUnsignedShort565:
                {
                    const uint16_t r     = (2 + index) & 0x1F;
                    const uint16_t g     = (10 + 3 * index) & 0x3F;
                    const uint16_t b     = (20 + index) & 0x1F;
                    const uint16_t value = static_cast<uint16_t>((r << 11) | (g << 5) | b);
                    // The data is in the native byte order, little endian on Apple platforms.
                    data[offset + 0] = static_cast<GLubyte>(value & 0xFF);
                    data[offset + 1] = static_cast<GLubyte>(value >> 8);
                    expected         = GLColor(Unorm8FromUnorm(r, 5), Unorm8FromUnorm(g, 6),
                                               Unorm8FromUnorm(b, 5), 255);
                    break;
                }
                case UploadFormat::RGBUnsignedInt2101010Rev:
                {
                    // Multiples of 341 convert to 8 bits exactly, whether the conversion rounds
                    // or truncates. The two most significant bits are not used for RGB data, so
                    // they must not end up in the alpha of the texture.
                    const uint32_t r     = 341u * static_cast<uint32_t>(index % 4);
                    const uint32_t g     = 341u * static_cast<uint32_t>((index / 4) % 4);
                    const uint32_t b     = 341u * static_cast<uint32_t>((index + 2) % 4);
                    const uint32_t value = r | (g << 10) | (b << 20) | (1u << 30);
                    // The data is in the native byte order, little endian on Apple platforms.
                    data[offset + 0] = static_cast<GLubyte>(value & 0xFF);
                    data[offset + 1] = static_cast<GLubyte>((value >> 8) & 0xFF);
                    data[offset + 2] = static_cast<GLubyte>((value >> 16) & 0xFF);
                    data[offset + 3] = static_cast<GLubyte>(value >> 24);
                    expected         = GLColor(Unorm8FromUnorm(r, 10), Unorm8FromUnorm(g, 10),
                                               Unorm8FromUnorm(b, 10), 255);
                    break;
                }
            }
        }
    }

    GLBuffer unpackBuffer;
    const void *pixels = data.data();
    if (uploadSource == UploadSource::PixelUnpackBuffer)
    {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
        glBufferData(GL_PIXEL_UNPACK_BUFFER, data.size(), data.data(), GL_STATIC_DRAW);
        pixels = nullptr;
    }
    glTexSubImage2D(getGLTextureTarget(), 0, region.x, region.y, region.width, region.height,
                    UploadGLFormat(uploadFormat), UploadGLType(uploadFormat), pixels);
    if (isValid)
    {
        EXPECT_GL_NO_ERROR();
    }
    else
    {
        EXPECT_GL_ERROR(invalidError);
    }
    if (uploadSource == UploadSource::PixelUnpackBuffer)
    {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    }

    expectContentsAndDestroyPbuffer(isValid ? expectedContents(region, regionColors)
                                            : expectedContents({0, 0, 0, 0}, {}));
}

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(IOSurfaceClientBufferTexSubImageTest);
ANGLE_INSTANTIATE_TEST_COMBINE_5(
    IOSurfaceClientBufferTexSubImageTest,
    IOSurfaceClientBufferTexSubImageTestPrint,
    testing::Values(IOSurfacePixelFormat::BGRA, IOSurfacePixelFormat::RGBA),
    testing::Values(PbufferFormat::RGB, PbufferFormat::RGBA, PbufferFormat::BGRA),
    testing::Values(UploadFormat::RGBUnsignedByte,
                    UploadFormat::RGBAUnsignedByte,
                    UploadFormat::BGRAUnsignedByte,
                    UploadFormat::RGBUnsignedShort565,
                    UploadFormat::RGBUnsignedInt2101010Rev),
    testing::Values(UploadSource::ClientMemory, UploadSource::PixelUnpackBuffer),
    testing::Values(UploadRegion::Full, UploadRegion::Partial),
    ES2_METAL(),
    ES3_METAL());

namespace
{

using IOSurfaceClientBufferCopyTestParams =
    std::tuple<PlatformParameters, IOSurfacePixelFormat, PbufferFormat, CopyMethod, UploadRegion>;

std::string IOSurfaceClientBufferCopyTestPrint(
    const ::testing::TestParamInfo<IOSurfaceClientBufferCopyTestParams> &info)
{
    std::stringstream ss;
    ss << std::get<0>(info.param) << "__" << IOSurfacePixelFormatName(std::get<1>(info.param))
       << "IOSurface_" << PbufferFormatName(std::get<2>(info.param)) << "Pbuffer_"
       << CopyMethodName(std::get<3>(info.param)) << "_"
       << UploadRegionName(std::get<4>(info.param));
    return ss.str();
}

}  // anonymous namespace

// Tests copies from an RGBA8 texture into a texture bound to an IOSurface pbuffer.
class IOSurfaceClientBufferCopyTest
    : public IOSurfaceClientBufferUploadTestBase<IOSurfaceClientBufferCopyTestParams>
{};

// Tests that glCopyTexSubImage2D and glCopySubTextureCHROMIUM store the copied R, G, B (and A)
// values in the channels of the IOSurface the pbuffer internal format defines.
TEST_P(IOSurfaceClientBufferCopyTest, Copy)
{
    ANGLE_SKIP_TEST_IF(!hasIOSurfaceExt());

    const IOSurfacePixelFormat ioSurfaceFormat = std::get<1>(GetParam());
    const PbufferFormat pbufferFormat          = std::get<2>(GetParam());
    const CopyMethod copyMethod                = std::get<3>(GetParam());
    const UploadRectangle region               = GetUploadRectangle(std::get<4>(GetParam()));

    ANGLE_SKIP_TEST_IF(copyMethod == CopyMethod::CopySubTextureCHROMIUM &&
                       !EnsureGLExtensionEnabled("GL_CHROMIUM_copy_texture"));

    // The source holds the copied colors at the same position as the destination region.
    std::vector<GLColor> sourceColors(kUploadTestSize * kUploadTestSize, GLColor::black);
    std::vector<GLColor> regionColors(region.width * region.height);
    for (int y = 0; y < region.height; ++y)
    {
        for (int x = 0; x < region.width; ++x)
        {
            const int index                                               = y * region.width + x;
            regionColors[index]                                           = UploadColor(index);
            sourceColors[(region.y + y) * kUploadTestSize + region.x + x] = UploadColor(index);
        }
    }
    GLTexture source;
    glBindTexture(GL_TEXTURE_2D, source);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kUploadTestSize, kUploadTestSize, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, sourceColors.data());
    ASSERT_GL_NO_ERROR();

    ASSERT_NO_FATAL_FAILURE(createAndBindPbuffer(ioSurfaceFormat, pbufferFormat));

    switch (copyMethod)
    {
        case CopyMethod::CopyTexSubImage2D:
        {
            GLFramebuffer sourceFramebuffer;
            glBindFramebuffer(GL_FRAMEBUFFER, sourceFramebuffer);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, source, 0);
            ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
            glCopyTexSubImage2D(getGLTextureTarget(), 0, region.x, region.y, region.x, region.y,
                                region.width, region.height);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            break;
        }
        case CopyMethod::CopySubTextureCHROMIUM:
            glCopySubTextureCHROMIUM(source, 0, getGLTextureTarget(), mTexture, 0, region.x,
                                     region.y, region.x, region.y, region.width, region.height,
                                     GL_FALSE, GL_FALSE, GL_FALSE);
            break;
    }
    EXPECT_GL_NO_ERROR();

    expectContentsAndDestroyPbuffer(expectedContents(region, regionColors));
}

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(IOSurfaceClientBufferCopyTest);
ANGLE_INSTANTIATE_TEST_COMBINE_4(
    IOSurfaceClientBufferCopyTest,
    IOSurfaceClientBufferCopyTestPrint,
    testing::Values(IOSurfacePixelFormat::BGRA, IOSurfacePixelFormat::RGBA),
    testing::Values(PbufferFormat::RGB, PbufferFormat::RGBA, PbufferFormat::BGRA),
    testing::Values(CopyMethod::CopyTexSubImage2D, CopyMethod::CopySubTextureCHROMIUM),
    testing::Values(UploadRegion::Full, UploadRegion::Partial),
    ES2_METAL(),
    ES3_METAL());

// The tests below bind an IOSurface pbuffer to a texture, use the texture as a framebuffer
// attachment, release the pbuffer from the texture, and read the IOSurface on the CPU after
// glFinish.
//
// While the pbuffer is bound, the IOSurface's contents are undefined
// (EGL_ANGLE_iosurface_client_buffer). Once the pbuffer is released, ANGLE's IOSurface holds what
// the texture had, which WebKit and Chromium rely on. With robust resource initialization, an
// invalidated attachment is initialized at its next use, and a texture that stops using a pbuffer
// initializes it first, because nothing would initialize it afterwards. The IOSurfaces are BGRA. A
// GL_RGB pbuffer has no alpha channel, so all the IOSurface's alpha bytes are 0xFF once the pbuffer
// has been bound, whether or not anything wrote the texture.
namespace
{
// How the pbuffer is released from the texture.
enum class PbufferRelease
{
    // eglReleaseTexImage.
    ReleaseTexImage,
    // eglBindTexImage of another pbuffer to the texture.
    BindOtherPbuffer,
    // glTexImage2D on the texture.
    RespecifyTexture,
    // eglDestroySurface while the pbuffer is bound, then glDeleteTextures.
    DestroySurfaceThenDeleteTexture,
    // eglDestroyContext of the context of the texture while the pbuffer is bound.
    DestroyContext,
};

// What is done with the texture while the pbuffer is bound.
enum class PbufferUse
{
    // Nothing.
    None,
    // A draw that covers the left half of the texture.
    DrawPart,
    // A draw that covers all of the texture.
    Draw,
    // A draw that covers all of the texture, then glInvalidateFramebuffer or
    // glDiscardFramebufferEXT. Only with robust resource initialization, as otherwise the contents
    // are undefined.
    DrawThenInvalidate,
    // A glTexSubImage2D to the left half of the texture, with GL_UNSIGNED_BYTE data of the format
    // of the pbuffer's internal format: GL_RGB, GL_RGBA or GL_BGRA_EXT.
    TexSubImage,
    // A glClear of all of the texture.
    Clear,
    // A glClear of the left half of the texture, with the scissor test.
    PartialClear,
    // A glReadPixels of the texture.
    ReadPixels,
    // A draw to another texture that samples the texture.
    Sample,
    // glInvalidateFramebuffer or glDiscardFramebufferEXT with nothing written before. Only with
    // robust resource initialization.
    Invalidate,
    // A glClear of all of the texture, then glInvalidateFramebuffer or glDiscardFramebufferEXT.
    // Only with robust resource initialization.
    ClearThenInvalidate,
    // A glCopyTexSubImage2D to all of the texture.
    CopyTexSubImage,
};

// The contents of the IOSurface before the pbuffer is bound.
enum class IOSurfaceContents
{
    // All bytes zero, like a new IOSurface.
    Zero,
    // Green with zero alpha.
    Green,
};

using IOSurfaceClientBufferReleaseTestParams = std::
    tuple<PlatformParameters, PbufferRelease, PbufferUse, PbufferFormat, IOSurfaceContents, bool>;

std::string IOSurfaceClientBufferReleaseTestPrint(
    const ::testing::TestParamInfo<IOSurfaceClientBufferReleaseTestParams> &info)
{
    std::stringstream ss;
    ss << std::get<0>(info.param);
    switch (std::get<1>(info.param))
    {
        case PbufferRelease::ReleaseTexImage:
            ss << "__ReleaseTexImage";
            break;
        case PbufferRelease::BindOtherPbuffer:
            ss << "__BindOtherPbuffer";
            break;
        case PbufferRelease::RespecifyTexture:
            ss << "__RespecifyTexture";
            break;
        case PbufferRelease::DestroySurfaceThenDeleteTexture:
            ss << "__DestroySurfaceThenDeleteTexture";
            break;
        case PbufferRelease::DestroyContext:
            ss << "__DestroyContext";
            break;
    }
    switch (std::get<2>(info.param))
    {
        case PbufferUse::None:
            ss << "__NoUse";
            break;
        case PbufferUse::DrawPart:
            ss << "__DrawPart";
            break;
        case PbufferUse::Draw:
            ss << "__Draw";
            break;
        case PbufferUse::DrawThenInvalidate:
            ss << "__DrawThenInvalidate";
            break;
        case PbufferUse::TexSubImage:
            ss << "__TexSubImage";
            break;
        case PbufferUse::Clear:
            ss << "__Clear";
            break;
        case PbufferUse::PartialClear:
            ss << "__PartialClear";
            break;
        case PbufferUse::ReadPixels:
            ss << "__ReadPixels";
            break;
        case PbufferUse::Sample:
            ss << "__Sample";
            break;
        case PbufferUse::Invalidate:
            ss << "__Invalidate";
            break;
        case PbufferUse::ClearThenInvalidate:
            ss << "__ClearThenInvalidate";
            break;
        case PbufferUse::CopyTexSubImage:
            ss << "__CopyTexSubImage";
            break;
    }
    ss << "__" << PbufferFormatName(std::get<3>(info.param));
    switch (std::get<4>(info.param))
    {
        case IOSurfaceContents::Zero:
            ss << "__ZeroIOSurface";
            break;
        case IOSurfaceContents::Green:
            ss << "__GreenIOSurface";
            break;
    }
    if (std::get<5>(info.param))
    {
        ss << "__Multisampled";
    }
    return ss.str();
}

class IOSurfaceClientBufferReleaseTestBase
    : public ANGLETest<IOSurfaceClientBufferReleaseTestParams>
{
  protected:
    static constexpr int kSize = 4;

    explicit IOSurfaceClientBufferReleaseTestBase(bool robustResourceInit)
        : mRobustResourceInit(robustResourceInit)
    {
        setRobustResourceInit(robustResourceInit);
    }

    void testSetUp() override { mDisplay = getEGLWindow()->getDisplay(); }

    PbufferRelease release() const { return std::get<1>(GetParam()); }
    PbufferUse use() const { return std::get<2>(GetParam()); }
    // EGL_TEXTURE_INTERNAL_FORMAT_ANGLE of the pbuffer. GL_RGB on a BGRA IOSurface is what WebKit
    // uses for a WebGL context with alpha: false.
    PbufferFormat format() const { return std::get<3>(GetParam()); }
    IOSurfaceContents contents() const { return std::get<4>(GetParam()); }
    EGLint samples() const { return std::get<5>(GetParam()) ? 4 : 0; }
    IOSurfaceByteOrder byteOrder() const
    {
        return GetIOSurfaceByteOrder(IOSurfacePixelFormat::BGRA, format());
    }

    // Returns a config like the window's with samples(), or nullptr if there is none.
    EGLConfig chooseConfig() const
    {
        if (samples() == 0)
        {
            return getEGLWindow()->getConfig();
        }
        // clang-format off
        const EGLint attribs[] = {
            EGL_RED_SIZE,             8,
            EGL_GREEN_SIZE,           8,
            EGL_BLUE_SIZE,            8,
            EGL_ALPHA_SIZE,           8,
            EGL_SAMPLES,              samples(),
            EGL_SURFACE_TYPE,         EGL_PBUFFER_BIT,
            EGL_BIND_TO_TEXTURE_RGBA, EGL_TRUE,
            EGL_NONE,
        };
        // clang-format on
        EGLConfig config  = nullptr;
        EGLint numConfigs = 0;
        if (!eglChooseConfig(mDisplay, attribs, &config, 1, &numConfigs) || numConfigs < 1)
        {
            return nullptr;
        }
        EGLint configSamples = 0;
        eglGetConfigAttrib(mDisplay, config, EGL_SAMPLES, &configSamples);
        return configSamples == samples() ? config : nullptr;
    }

    // The color of the IOSurface before the pbuffer is bound.
    GLColor initialColor() const
    {
        return contents() == IOSurfaceContents::Green ? GLColor(0, 255, 0, 0)
                                                      : GLColor::transparentBlack;
    }

    // Creates a BGRA IOSurface that holds initialColor().
    ScopedIOSurfaceRef createIOSurface() const
    {
        const std::array<GLubyte, 4> bytes = IOSurfaceBytes(byteOrder(), initialColor());
        ScopedIOSurfaceRef ioSurface       = CreateSinglePlaneIOSurface(kSize, kSize, 'BGRA', 4);
        IOSurfaceLock(ioSurface.get(), 0, nullptr);
        uint8_t *base            = static_cast<uint8_t *>(IOSurfaceGetBaseAddress(ioSurface.get()));
        const size_t bytesPerRow = IOSurfaceGetBytesPerRow(ioSurface.get());
        for (int y = 0; y < kSize; ++y)
        {
            for (int x = 0; x < kSize; ++x)
            {
                ANGLE_UNSAFE_TODO(
                    memcpy(base + y * bytesPerRow + x * 4, bytes.data(), bytes.size()));
            }
        }
        IOSurfaceUnlock(ioSurface.get(), 0, nullptr);
        return ioSurface;
    }

    EGLint getTextureTarget(EGLConfig config) const
    {
        EGLint target = 0;
        eglGetConfigAttrib(mDisplay, config, EGL_BIND_TO_TEXTURE_TARGET_ANGLE, &target);
        return target;
    }

    EGLSurface createPbuffer(const ScopedIOSurfaceRef &ioSurface, EGLConfig config) const
    {
        const EGLint internalFormat = static_cast<EGLint>(PbufferInternalFormat(format()));
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         kSize,
            EGL_HEIGHT,                        kSize,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(config),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, internalFormat,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on
        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), config, attribs);
        EXPECT_NE(EGL_NO_SURFACE, pbuffer);
        return pbuffer;
    }

    // The color that the draws and uploads write. The alpha is zero, so that a write to the alpha
    // channel of a GL_RGB pbuffer shows.
    static GLColor drawColor() { return GLColor(255, 0, 0, 0); }

    // The color that the IOSurface is expected to have at x after the release.
    GLColor expectedColor(int x) const
    {
        GLColor color = initialColor();
        switch (use())
        {
            case PbufferUse::None:
                break;
            case PbufferUse::DrawPart:
            case PbufferUse::TexSubImage:
                if (x < kSize / 2)
                {
                    color = drawColor();
                }
                break;
            case PbufferUse::Draw:
            case PbufferUse::Clear:
            case PbufferUse::CopyTexSubImage:
                color = drawColor();
                break;
            case PbufferUse::DrawThenInvalidate:
            case PbufferUse::Invalidate:
            case PbufferUse::ClearThenInvalidate:
                color = GLColor::transparentBlack;
                break;
            case PbufferUse::PartialClear:
                if (x < kSize / 2)
                {
                    color = drawColor();
                }
                break;
            case PbufferUse::ReadPixels:
            case PbufferUse::Sample:
                break;
        }
        return WithOpaqueAlphaIfRGB(byteOrder(), color);
    }

    // Reads the IOSurface after glFinish, and expects every pixel to be expectedColor().
    void expectIOSurfaceAfterFinish(const ScopedIOSurfaceRef &ioSurface)
    {
        glFinish();
        IOSurfaceLock(ioSurface.get(), kIOSurfaceLockReadOnly, nullptr);
        const uint8_t *base =
            static_cast<const uint8_t *>(IOSurfaceGetBaseAddress(ioSurface.get()));
        const size_t bytesPerRow = IOSurfaceGetBytesPerRow(ioSurface.get());
        for (int y = 0; y < kSize; ++y)
        {
            for (int x = 0; x < kSize; ++x)
            {
                std::array<GLubyte, 4> actual;
                ANGLE_UNSAFE_TODO(
                    memcpy(actual.data(), base + y * bytesPerRow + x * 4, actual.size()));
                EXPECT_EQ(IOSurfaceBytes(byteOrder(), expectedColor(x)), actual)
                    << "at " << x << ", " << y;
            }
        }
        IOSurfaceUnlock(ioSurface.get(), kIOSurfaceLockReadOnly, nullptr);
    }

    // Invalidates the color attachment of the bound framebuffer. Returns false if neither
    // glInvalidateFramebuffer nor glDiscardFramebufferEXT is available.
    bool invalidateColorAttachment()
    {
        const GLenum attachment = GL_COLOR_ATTACHMENT0;
        if (getClientMajorVersion() >= 3)
        {
            glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &attachment);
        }
        else if (IsGLExtensionEnabled("GL_EXT_discard_framebuffer"))
        {
            glDiscardFramebufferEXT(GL_FRAMEBUFFER, 1, &attachment);
        }
        else
        {
            return false;
        }
        EXPECT_GL_NO_ERROR();
        return true;
    }

    // Draws drawColor() to the left half of the bound framebuffer, or all of it.
    void drawColorQuad(bool part)
    {
        ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
        glUseProgram(program);
        const GLint colorLocation = glGetUniformLocation(program, essl1_shaders::ColorUniform());
        ASSERT_NE(-1, colorLocation);
        glUniform4fv(colorLocation, 1, drawColor().toNormalizedVector().data());
        glViewport(0, 0, part ? kSize / 2 : kSize, kSize);
        drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f);
        glUseProgram(0);
        ASSERT_GL_NO_ERROR();
    }

    // Makes a new context of the window current, and makes the window's context current and
    // destroys the new context unless it is already destroyed when this goes out of scope.
    class ScopedOtherContext : angle::NonCopyable
    {
      public:
        ScopedOtherContext(EGLWindow *window, bool robustResourceInit, EGLint majorVersion)
            : mWindow(window)
        {
            const EGLint attribs[] = {
                EGL_CONTEXT_MAJOR_VERSION_KHR,
                majorVersion,
                EGL_ROBUST_RESOURCE_INITIALIZATION_ANGLE,
                robustResourceInit ? EGL_TRUE : EGL_FALSE,
                EGL_NONE,
            };
            mContext = eglCreateContext(mWindow->getDisplay(), mWindow->getConfig(), EGL_NO_CONTEXT,
                                        attribs);
            EXPECT_NE(EGL_NO_CONTEXT, mContext);
            if (mContext != EGL_NO_CONTEXT)
            {
                EXPECT_EGL_TRUE(eglMakeCurrent(mWindow->getDisplay(), mWindow->getSurface(),
                                               mWindow->getSurface(), mContext));
            }
        }
        ~ScopedOtherContext() { destroy(); }
        bool valid() const { return mContext != EGL_NO_CONTEXT; }
        void destroy()
        {
            if (mContext == EGL_NO_CONTEXT)
            {
                return;
            }
            EXPECT_EGL_TRUE(eglMakeCurrent(mWindow->getDisplay(), mWindow->getSurface(),
                                           mWindow->getSurface(), mWindow->getContext()));
            EXPECT_EGL_TRUE(eglDestroyContext(mWindow->getDisplay(), mContext));
            mContext = EGL_NO_CONTEXT;
        }

      private:
        EGLWindow *mWindow;
        EGLContext mContext = EGL_NO_CONTEXT;
    };

    void testRelease()
    {
        ANGLE_SKIP_TEST_IF(!IsEGLDisplayExtensionEnabled(mDisplay, kIOSurfaceExt));
        EGLConfig config = chooseConfig();
        ANGLE_SKIP_TEST_IF(config == nullptr);
        const bool canInvalidate =
            getClientMajorVersion() >= 3 || IsGLExtensionEnabled("GL_EXT_discard_framebuffer");
        const bool invalidates = use() == PbufferUse::DrawThenInvalidate ||
                                 use() == PbufferUse::Invalidate ||
                                 use() == PbufferUse::ClearThenInvalidate;
        ANGLE_SKIP_TEST_IF(invalidates && !canInvalidate);
        const GLenum textureTarget = getTextureTarget(config) == EGL_TEXTURE_RECTANGLE_ANGLE
                                         ? GL_TEXTURE_RECTANGLE_ANGLE
                                         : GL_TEXTURE_2D;

        ScopedIOSurfaceRef ioSurface = createIOSurface();
        EGLSurface pbuffer           = createPbuffer(ioSurface, config);
        ASSERT_NE(EGL_NO_SURFACE, pbuffer);

        // To release the pbuffer by destroying the context of the texture, the texture is made in
        // a context of its own.
        std::unique_ptr<ScopedOtherContext> otherContext;
        if (release() == PbufferRelease::DestroyContext)
        {
            otherContext = std::make_unique<ScopedOtherContext>(getEGLWindow(), mRobustResourceInit,
                                                                getClientMajorVersion());
            ASSERT_TRUE(otherContext->valid());
        }

        GLuint texture = 0;
        glGenTextures(1, &texture);
        glBindTexture(textureTarget, texture);
        ASSERT_EGL_TRUE(eglBindTexImage(mDisplay, pbuffer, EGL_BACK_BUFFER));

        GLuint framebuffer = 0;
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, textureTarget, texture, 0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

        switch (use())
        {
            case PbufferUse::None:
                break;
            case PbufferUse::DrawPart:
                drawColorQuad(true);
                break;
            case PbufferUse::Draw:
                drawColorQuad(false);
                break;
            case PbufferUse::DrawThenInvalidate:
                drawColorQuad(false);
                ASSERT_TRUE(invalidateColorAttachment());
                break;
            case PbufferUse::TexSubImage:
            {
                // OpenGL ES 3.0 section 3.8.5, table 3.2: the GL_RGB8 texture of an RGB pbuffer
                // takes GL_RGB data, the GL_RGBA8 texture of an RGBA pbuffer takes GL_RGBA data,
                // and the GL_BGRA8_EXT texture of a BGRA pbuffer takes GL_BGRA_EXT data
                // (EXT_texture_format_BGRA8888), all GL_UNSIGNED_BYTE.
                const GLenum dataFormat = PbufferInternalFormat(format());
                const GLColor color     = drawColor();
                const int width         = kSize / 2;
                const size_t pixelBytes = format() == PbufferFormat::RGB ? 3 : 4;
                // Rows are padded to the default GL_UNPACK_ALIGNMENT of 4.
                const size_t rowPitch = rx::roundUpPow2<size_t>(pixelBytes * width, 4);
                std::vector<GLubyte> data(rowPitch * kSize, 0);
                for (int y = 0; y < kSize; ++y)
                {
                    for (int x = 0; x < width; ++x)
                    {
                        const size_t offset = y * rowPitch + x * pixelBytes;
                        switch (format())
                        {
                            case PbufferFormat::RGB:
                                data[offset + 0] = color.R;
                                data[offset + 1] = color.G;
                                data[offset + 2] = color.B;
                                break;
                            case PbufferFormat::RGBA:
                                data[offset + 0] = color.R;
                                data[offset + 1] = color.G;
                                data[offset + 2] = color.B;
                                data[offset + 3] = color.A;
                                break;
                            case PbufferFormat::BGRA:
                                data[offset + 0] = color.B;
                                data[offset + 1] = color.G;
                                data[offset + 2] = color.R;
                                data[offset + 3] = color.A;
                                break;
                        }
                    }
                }
                glBindTexture(textureTarget, texture);
                glTexSubImage2D(textureTarget, 0, 0, 0, width, kSize, dataFormat, GL_UNSIGNED_BYTE,
                                data.data());
                ASSERT_GL_NO_ERROR();
                break;
            }
            case PbufferUse::Clear:
            case PbufferUse::PartialClear:
            case PbufferUse::ClearThenInvalidate:
            {
                const Vector4 color = drawColor().toNormalizedVector();
                glClearColor(color[0], color[1], color[2], color[3]);
                if (use() == PbufferUse::PartialClear)
                {
                    glEnable(GL_SCISSOR_TEST);
                    glScissor(0, 0, kSize / 2, kSize);
                }
                glClear(GL_COLOR_BUFFER_BIT);
                glDisable(GL_SCISSOR_TEST);
                ASSERT_GL_NO_ERROR();
                if (use() == PbufferUse::ClearThenInvalidate)
                {
                    ASSERT_TRUE(invalidateColorAttachment());
                }
                break;
            }
            case PbufferUse::Invalidate:
                ASSERT_TRUE(invalidateColorAttachment());
                break;
            case PbufferUse::CopyTexSubImage:
            {
                GLTexture source;
                glBindTexture(GL_TEXTURE_2D, source);
                std::vector<GLColor> pixels(kSize * kSize, drawColor());
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kSize, kSize, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                             pixels.data());
                GLFramebuffer sourceFramebuffer;
                glBindFramebuffer(GL_FRAMEBUFFER, sourceFramebuffer);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, source,
                                       0);
                ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
                glBindTexture(textureTarget, texture);
                glCopyTexSubImage2D(textureTarget, 0, 0, 0, 0, 0, kSize, kSize);
                glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
                ASSERT_GL_NO_ERROR();
                break;
            }
            case PbufferUse::ReadPixels:
                EXPECT_PIXEL_RECT_EQ(0, 0, kSize, kSize, expectedColor(0));
                break;
            case PbufferUse::Sample:
            {
                ASSERT_EQ(static_cast<GLenum>(GL_TEXTURE_2D), textureTarget);
                GLTexture destination;
                glBindTexture(GL_TEXTURE_2D, destination);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kSize, kSize, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                             nullptr);
                GLFramebuffer destinationFramebuffer;
                glBindFramebuffer(GL_FRAMEBUFFER, destinationFramebuffer);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                       destination, 0);
                ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

                glBindTexture(GL_TEXTURE_2D, texture);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Texture2D(),
                                 essl1_shaders::fs::Texture2D());
                glUseProgram(program);
                glUniform1i(glGetUniformLocation(program, essl1_shaders::Texture2DUniform()), 0);
                glViewport(0, 0, kSize, kSize);
                drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f);
                glUseProgram(0);
                EXPECT_PIXEL_RECT_EQ(0, 0, kSize, kSize, expectedColor(0));
                glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
                ASSERT_GL_NO_ERROR();
                break;
            }
        }

        ScopedIOSurfaceRef otherIOSurface(nullptr);
        EGLSurface otherPbuffer = EGL_NO_SURFACE;
        switch (release())
        {
            case PbufferRelease::ReleaseTexImage:
                EXPECT_EGL_TRUE(eglReleaseTexImage(mDisplay, pbuffer, EGL_BACK_BUFFER));
                break;
            case PbufferRelease::BindOtherPbuffer:
                otherIOSurface = createIOSurface();
                otherPbuffer   = createPbuffer(otherIOSurface, config);
                glBindTexture(textureTarget, texture);
                EXPECT_EGL_TRUE(eglBindTexImage(mDisplay, otherPbuffer, EGL_BACK_BUFFER));
                break;
            case PbufferRelease::RespecifyTexture:
                glBindTexture(textureTarget, texture);
                glTexImage2D(textureTarget, 0, GL_RGBA, kSize, kSize, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                             nullptr);
                break;
            case PbufferRelease::DestroySurfaceThenDeleteTexture:
                EXPECT_EGL_TRUE(eglDestroySurface(mDisplay, pbuffer));
                pbuffer = EGL_NO_SURFACE;
                glDeleteTextures(1, &texture);
                texture = 0;
                break;
            case PbufferRelease::DestroyContext:
                EXPECT_GL_NO_ERROR();
                otherContext->destroy();
                texture     = 0;
                framebuffer = 0;
                // The work of the destroyed context is submitted, but nothing waits for it. On
                // Metal, the contexts of a display submit to one command queue, so make the
                // window's context submit work after it for glFinish to wait for.
                glClear(GL_COLOR_BUFFER_BIT);
                break;
        }
        EXPECT_GL_NO_ERROR();
        EXPECT_EGL_SUCCESS();

        expectIOSurfaceAfterFinish(ioSurface);

        if (otherPbuffer != EGL_NO_SURFACE)
        {
            EXPECT_EGL_TRUE(eglReleaseTexImage(mDisplay, otherPbuffer, EGL_BACK_BUFFER));
            EXPECT_EGL_TRUE(eglDestroySurface(mDisplay, otherPbuffer));
        }
        if (pbuffer != EGL_NO_SURFACE)
        {
            EXPECT_EGL_TRUE(eglDestroySurface(mDisplay, pbuffer));
        }
        glDeleteFramebuffers(1, &framebuffer);
        glDeleteTextures(1, &texture);
    }

    const bool mRobustResourceInit;
    EGLDisplay mDisplay = EGL_NO_DISPLAY;
};

class IOSurfaceClientBufferRobustInitTest : public IOSurfaceClientBufferReleaseTestBase
{
  protected:
    IOSurfaceClientBufferRobustInitTest() : IOSurfaceClientBufferReleaseTestBase(true) {}
};

class IOSurfaceClientBufferNoRobustInitTest : public IOSurfaceClientBufferReleaseTestBase
{
  protected:
    IOSurfaceClientBufferNoRobustInitTest() : IOSurfaceClientBufferReleaseTestBase(false) {}
};

}  // anonymous namespace

// Tests the contents of the IOSurface once the pbuffer is released, with robust resource
// initialization.
TEST_P(IOSurfaceClientBufferRobustInitTest, IOSurfaceContentsAfterRelease)
{
    testRelease();
}

// Tests the contents of the IOSurface once the pbuffer is released, without robust resource
// initialization.
TEST_P(IOSurfaceClientBufferNoRobustInitTest, IOSurfaceContentsAfterRelease)
{
    testRelease();
}

ANGLE_INSTANTIATE_TEST_COMBINE_5(IOSurfaceClientBufferRobustInitTest,
                                 IOSurfaceClientBufferReleaseTestPrint,
                                 testing::Values(PbufferRelease::ReleaseTexImage,
                                                 PbufferRelease::BindOtherPbuffer,
                                                 PbufferRelease::RespecifyTexture,
                                                 PbufferRelease::DestroySurfaceThenDeleteTexture,
                                                 PbufferRelease::DestroyContext),
                                 testing::Values(PbufferUse::None,
                                                 PbufferUse::DrawPart,
                                                 PbufferUse::Draw,
                                                 PbufferUse::DrawThenInvalidate,
                                                 PbufferUse::TexSubImage,
                                                 PbufferUse::Clear,
                                                 PbufferUse::PartialClear,
                                                 PbufferUse::ReadPixels,
                                                 PbufferUse::Sample,
                                                 PbufferUse::Invalidate,
                                                 PbufferUse::ClearThenInvalidate,
                                                 PbufferUse::CopyTexSubImage),
                                 testing::Values(PbufferFormat::RGB,
                                                 PbufferFormat::RGBA,
                                                 PbufferFormat::BGRA),
                                 testing::Values(IOSurfaceContents::Zero, IOSurfaceContents::Green),
                                 testing::Bool(),
                                 ES2_METAL(),
                                 ES3_METAL());
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(IOSurfaceClientBufferRobustInitTest);

ANGLE_INSTANTIATE_TEST_COMBINE_5(IOSurfaceClientBufferNoRobustInitTest,
                                 IOSurfaceClientBufferReleaseTestPrint,
                                 testing::Values(PbufferRelease::ReleaseTexImage,
                                                 PbufferRelease::BindOtherPbuffer,
                                                 PbufferRelease::RespecifyTexture,
                                                 PbufferRelease::DestroySurfaceThenDeleteTexture,
                                                 PbufferRelease::DestroyContext),
                                 testing::Values(PbufferUse::None,
                                                 PbufferUse::DrawPart,
                                                 PbufferUse::Draw,
                                                 PbufferUse::TexSubImage,
                                                 PbufferUse::Clear,
                                                 PbufferUse::PartialClear,
                                                 PbufferUse::ReadPixels,
                                                 PbufferUse::Sample,
                                                 PbufferUse::CopyTexSubImage),
                                 testing::Values(PbufferFormat::RGB,
                                                 PbufferFormat::RGBA,
                                                 PbufferFormat::BGRA),
                                 testing::Values(IOSurfaceContents::Zero, IOSurfaceContents::Green),
                                 testing::Bool(),
                                 ES2_METAL(),
                                 ES3_METAL());
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(IOSurfaceClientBufferNoRobustInitTest);

// The tests below make an IOSurface pbuffer current, use it, and read the IOSurface on the CPU
// after glFinish. The IOSurfaces are BGRA. A GL_RGB pbuffer has no alpha channel, and the extension
// guarantees that the alpha channel of the IOSurface is 1.0 once the pbuffer is used, so all the
// alpha bytes of the IOSurface are 0xFF after any use, whether or not it wrote the pixel.
// Optionally, the pbuffer is then bound to a texture, which reads what the use left.
namespace
{
// What is done with the pbuffer while it is current.
enum class CurrentPbufferUse
{
    // A glClear of all of the pbuffer.
    Clear,
    // A glClear of the left half of the pbuffer, with the scissor test.
    ScissoredClear,
    // A draw that covers all of the pbuffer.
    Draw,
    // A draw that covers the left half of the pbuffer.
    DrawPart,
    // glReadPixels with nothing written before.
    ReadPixels,
    // glCopyTexImage2D with nothing written before.
    CopyTexImage,
    // eglSwapBuffers with nothing written before. It has no effect on a pbuffer (EGL 1.5 section
    // 3.10.1).
    SwapBuffers,
    // glReadPixels of the pbuffer as the read surface, with another pbuffer as the draw surface.
    ReadSurfaceReadPixels,
    // glCopyTexImage2D from the pbuffer as the read surface, with another pbuffer as the draw
    // surface.
    ReadSurfaceCopyTexImage,
};

using IOSurfaceClientBufferCurrentTestParams =
    std::tuple<PlatformParameters, CurrentPbufferUse, PbufferFormat, IOSurfaceContents, bool, bool>;

std::string IOSurfaceClientBufferCurrentTestPrint(
    const ::testing::TestParamInfo<IOSurfaceClientBufferCurrentTestParams> &info)
{
    std::stringstream ss;
    ss << std::get<0>(info.param);
    switch (std::get<1>(info.param))
    {
        case CurrentPbufferUse::Clear:
            ss << "__Clear";
            break;
        case CurrentPbufferUse::ScissoredClear:
            ss << "__ScissoredClear";
            break;
        case CurrentPbufferUse::Draw:
            ss << "__Draw";
            break;
        case CurrentPbufferUse::DrawPart:
            ss << "__DrawPart";
            break;
        case CurrentPbufferUse::ReadPixels:
            ss << "__ReadPixels";
            break;
        case CurrentPbufferUse::CopyTexImage:
            ss << "__CopyTexImage";
            break;
        case CurrentPbufferUse::SwapBuffers:
            ss << "__SwapBuffers";
            break;
        case CurrentPbufferUse::ReadSurfaceReadPixels:
            ss << "__ReadSurfaceReadPixels";
            break;
        case CurrentPbufferUse::ReadSurfaceCopyTexImage:
            ss << "__ReadSurfaceCopyTexImage";
            break;
    }
    ss << "__" << PbufferFormatName(std::get<2>(info.param));
    switch (std::get<3>(info.param))
    {
        case IOSurfaceContents::Zero:
            ss << "__ZeroIOSurface";
            break;
        case IOSurfaceContents::Green:
            ss << "__GreenIOSurface";
            break;
    }
    if (std::get<4>(info.param))
    {
        ss << "__ThenBindTexImage";
    }
    if (std::get<5>(info.param))
    {
        ss << "__Multisampled";
    }
    return ss.str();
}

class IOSurfaceClientBufferCurrentTestBase
    : public ANGLETest<IOSurfaceClientBufferCurrentTestParams>
{
  protected:
    static constexpr int kSize = 4;

    explicit IOSurfaceClientBufferCurrentTestBase(bool robustResourceInit)
    {
        setRobustResourceInit(robustResourceInit);
    }

    void testSetUp() override { mDisplay = getEGLWindow()->getDisplay(); }

    CurrentPbufferUse use() const { return std::get<1>(GetParam()); }
    // EGL_TEXTURE_INTERNAL_FORMAT_ANGLE of the pbuffer.
    PbufferFormat format() const { return std::get<2>(GetParam()); }
    IOSurfaceContents contents() const { return std::get<3>(GetParam()); }
    // Whether the pbuffer is bound to a texture after the use.
    bool thenBindTexImage() const { return std::get<4>(GetParam()); }
    EGLint samples() const { return std::get<5>(GetParam()) ? 4 : 0; }
    IOSurfaceByteOrder byteOrder() const
    {
        return GetIOSurfaceByteOrder(IOSurfacePixelFormat::BGRA, format());
    }
    bool usesReadSurface() const
    {
        return use() == CurrentPbufferUse::ReadSurfaceReadPixels ||
               use() == CurrentPbufferUse::ReadSurfaceCopyTexImage;
    }

    // Returns a config like the window's with samples(), or nullptr if there is none.
    EGLConfig chooseConfig() const
    {
        if (samples() == 0)
        {
            return getEGLWindow()->getConfig();
        }
        // clang-format off
        const EGLint attribs[] = {
            EGL_RED_SIZE,             8,
            EGL_GREEN_SIZE,           8,
            EGL_BLUE_SIZE,            8,
            EGL_ALPHA_SIZE,           8,
            EGL_SAMPLES,              samples(),
            EGL_SURFACE_TYPE,         EGL_PBUFFER_BIT,
            EGL_BIND_TO_TEXTURE_RGBA, EGL_TRUE,
            EGL_NONE,
        };
        // clang-format on
        EGLConfig config  = nullptr;
        EGLint numConfigs = 0;
        if (!eglChooseConfig(mDisplay, attribs, &config, 1, &numConfigs) || numConfigs < 1)
        {
            return nullptr;
        }
        EGLint configSamples = 0;
        eglGetConfigAttrib(mDisplay, config, EGL_SAMPLES, &configSamples);
        return configSamples == samples() ? config : nullptr;
    }

    // The color of the IOSurface before the pbuffer is made current.
    GLColor initialColor() const
    {
        return contents() == IOSurfaceContents::Green ? GLColor(0, 255, 0, 0)
                                                      : GLColor::transparentBlack;
    }

    // Creates a BGRA IOSurface that holds initialColor().
    ScopedIOSurfaceRef createIOSurface() const
    {
        const std::array<GLubyte, 4> bytes = IOSurfaceBytes(byteOrder(), initialColor());
        ScopedIOSurfaceRef ioSurface       = CreateSinglePlaneIOSurface(kSize, kSize, 'BGRA', 4);
        IOSurfaceLock(ioSurface.get(), 0, nullptr);
        uint8_t *base            = static_cast<uint8_t *>(IOSurfaceGetBaseAddress(ioSurface.get()));
        const size_t bytesPerRow = IOSurfaceGetBytesPerRow(ioSurface.get());
        for (int y = 0; y < kSize; ++y)
        {
            for (int x = 0; x < kSize; ++x)
            {
                ANGLE_UNSAFE_TODO(
                    memcpy(base + y * bytesPerRow + x * 4, bytes.data(), bytes.size()));
            }
        }
        IOSurfaceUnlock(ioSurface.get(), 0, nullptr);
        return ioSurface;
    }

    EGLint getTextureTarget(EGLConfig config) const
    {
        EGLint target = 0;
        eglGetConfigAttrib(mDisplay, config, EGL_BIND_TO_TEXTURE_TARGET_ANGLE, &target);
        return target;
    }

    EGLSurface createPbuffer(const ScopedIOSurfaceRef &ioSurface, EGLConfig config) const
    {
        const EGLint internalFormat = static_cast<EGLint>(PbufferInternalFormat(format()));
        // clang-format off
        const EGLint attribs[] = {
            EGL_WIDTH,                         kSize,
            EGL_HEIGHT,                        kSize,
            EGL_IOSURFACE_PLANE_ANGLE,         0,
            EGL_TEXTURE_TARGET,                getTextureTarget(config),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, internalFormat,
            EGL_TEXTURE_FORMAT,                EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,            GL_UNSIGNED_BYTE,
            EGL_NONE,                          EGL_NONE,
        };
        // clang-format on
        EGLSurface pbuffer = eglCreatePbufferFromClientBuffer(mDisplay, EGL_IOSURFACE_ANGLE,
                                                              ioSurface.get(), config, attribs);
        EXPECT_NE(EGL_NO_SURFACE, pbuffer);
        return pbuffer;
    }

    // The color that the draws and clears write. The alpha is zero, so that a write to the alpha
    // channel of a GL_RGB pbuffer shows.
    static GLColor drawColor() { return GLColor(255, 0, 0, 0); }

    // The color that the other surface is cleared to, so that a read from it instead of the
    // pbuffer shows.
    static GLColor otherSurfaceColor() { return GLColor::blue; }

    // The color that the pbuffer is expected to have at x after the use, without the alpha that an
    // RGB pbuffer adds.
    GLColor writtenColor(int x) const
    {
        switch (use())
        {
            case CurrentPbufferUse::Clear:
            case CurrentPbufferUse::Draw:
                return drawColor();
            case CurrentPbufferUse::ScissoredClear:
            case CurrentPbufferUse::DrawPart:
                return x < kSize / 2 ? drawColor() : initialColor();
            case CurrentPbufferUse::ReadPixels:
            case CurrentPbufferUse::CopyTexImage:
            case CurrentPbufferUse::SwapBuffers:
            case CurrentPbufferUse::ReadSurfaceReadPixels:
            case CurrentPbufferUse::ReadSurfaceCopyTexImage:
                return initialColor();
        }
    }

    // The color that the IOSurface, and the texture image of the pbuffer, are expected to have at x
    // after the use.
    GLColor expectedColor(int x) const
    {
        return WithOpaqueAlphaIfRGB(byteOrder(), writtenColor(x));
    }

    // Expects pixels (x, y) of the bound read framebuffer to be expectedColor(x).
    void expectReadFramebufferColors()
    {
        EXPECT_PIXEL_RECT_EQ(0, 0, kSize / 2, kSize, expectedColor(0));
        EXPECT_PIXEL_RECT_EQ(kSize / 2, 0, kSize / 2, kSize, expectedColor(kSize - 1));
    }

    // Reads the IOSurface after glFinish, and expects every pixel to be expectedColor().
    void expectIOSurfaceAfterFinish(const ScopedIOSurfaceRef &ioSurface)
    {
        glFinish();
        IOSurfaceLock(ioSurface.get(), kIOSurfaceLockReadOnly, nullptr);
        const uint8_t *base =
            static_cast<const uint8_t *>(IOSurfaceGetBaseAddress(ioSurface.get()));
        const size_t bytesPerRow = IOSurfaceGetBytesPerRow(ioSurface.get());
        for (int y = 0; y < kSize; ++y)
        {
            for (int x = 0; x < kSize; ++x)
            {
                std::array<GLubyte, 4> actual;
                ANGLE_UNSAFE_TODO(
                    memcpy(actual.data(), base + y * bytesPerRow + x * 4, actual.size()));
                EXPECT_EQ(IOSurfaceBytes(byteOrder(), expectedColor(x)), actual)
                    << "at " << x << ", " << y;
            }
        }
        IOSurfaceUnlock(ioSurface.get(), kIOSurfaceLockReadOnly, nullptr);
    }

    // Draws drawColor() to the left half of the draw framebuffer, or all of it.
    void drawColorQuad(bool part)
    {
        ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
        glUseProgram(program);
        const GLint colorLocation = glGetUniformLocation(program, essl1_shaders::ColorUniform());
        ASSERT_NE(-1, colorLocation);
        glUniform4fv(colorLocation, 1, drawColor().toNormalizedVector().data());
        glViewport(0, 0, part ? kSize / 2 : kSize, kSize);
        drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f);
        glUseProgram(0);
        ASSERT_GL_NO_ERROR();
    }

    // Copies the read framebuffer to a new texture with glCopyTexImage2D, and expects the texture
    // to hold expectedColor(). The internal format is GL_RGB for a GL_RGB pbuffer, which has no
    // alpha to copy (OpenGL ES 3.0 section 3.8.5, table 3.15), and GL_RGBA otherwise.
    void copyTexImageAndExpectColors()
    {
        const GLenum internalFormat = format() == PbufferFormat::RGB ? GL_RGB : GL_RGBA;
        GLTexture copy;
        glBindTexture(GL_TEXTURE_2D, copy);
        glCopyTexImage2D(GL_TEXTURE_2D, 0, internalFormat, 0, 0, kSize, kSize, 0);
        ASSERT_GL_NO_ERROR();

        GLFramebuffer framebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, copy, 0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        expectReadFramebufferColors();
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    // Makes the window surface current again.
    void makeWindowCurrent()
    {
        EXPECT_EGL_TRUE(eglMakeCurrent(mDisplay, getEGLWindow()->getSurface(),
                                       getEGLWindow()->getSurface(), getEGLWindow()->getContext()));
    }

    void testCurrentPbuffer()
    {
        ANGLE_SKIP_TEST_IF(!IsEGLDisplayExtensionEnabled(mDisplay, kIOSurfaceExt));
        EGLConfig config = chooseConfig();
        ANGLE_SKIP_TEST_IF(config == nullptr);
        // The Metal backend reads from the draw surface of eglMakeCurrent instead of the read
        // surface.
        ANGLE_SKIP_TEST_IF(IsMetal() && usesReadSurface());
        // With a multisampled config, the Metal backend renders to a multisample texture that it
        // doesn't load from the IOSurface, so a write of part of the pbuffer replaces the rest of
        // the IOSurface with the contents of that texture.
        ANGLE_SKIP_TEST_IF(
            IsMetal() && samples() > 0 &&
            (use() == CurrentPbufferUse::ScissoredClear || use() == CurrentPbufferUse::DrawPart));

        ScopedIOSurfaceRef ioSurface = createIOSurface();
        EGLSurface pbuffer           = createPbuffer(ioSurface, config);
        ASSERT_NE(EGL_NO_SURFACE, pbuffer);

        EGLSurface drawSurface = pbuffer;
        if (usesReadSurface())
        {
            const EGLint attribs[] = {EGL_WIDTH, kSize, EGL_HEIGHT, kSize, EGL_NONE};
            drawSurface            = eglCreatePbufferSurface(mDisplay, config, attribs);
            ASSERT_NE(EGL_NO_SURFACE, drawSurface);
            ASSERT_EGL_TRUE(
                eglMakeCurrent(mDisplay, drawSurface, drawSurface, getEGLWindow()->getContext()));
            const Vector4 color = otherSurfaceColor().toNormalizedVector();
            glClearColor(color[0], color[1], color[2], color[3]);
            glClear(GL_COLOR_BUFFER_BIT);
            ASSERT_GL_NO_ERROR();
        }
        ASSERT_EGL_TRUE(
            eglMakeCurrent(mDisplay, drawSurface, pbuffer, getEGLWindow()->getContext()));

        switch (use())
        {
            case CurrentPbufferUse::Clear:
            case CurrentPbufferUse::ScissoredClear:
            {
                const Vector4 color = drawColor().toNormalizedVector();
                glClearColor(color[0], color[1], color[2], color[3]);
                if (use() == CurrentPbufferUse::ScissoredClear)
                {
                    glEnable(GL_SCISSOR_TEST);
                    glScissor(0, 0, kSize / 2, kSize);
                }
                glClear(GL_COLOR_BUFFER_BIT);
                glDisable(GL_SCISSOR_TEST);
                ASSERT_GL_NO_ERROR();
                break;
            }
            case CurrentPbufferUse::Draw:
            case CurrentPbufferUse::DrawPart:
                drawColorQuad(use() == CurrentPbufferUse::DrawPart);
                break;
            case CurrentPbufferUse::ReadPixels:
            case CurrentPbufferUse::ReadSurfaceReadPixels:
                expectReadFramebufferColors();
                break;
            case CurrentPbufferUse::CopyTexImage:
            case CurrentPbufferUse::ReadSurfaceCopyTexImage:
                copyTexImageAndExpectColors();
                break;
            case CurrentPbufferUse::SwapBuffers:
                EXPECT_EGL_TRUE(eglSwapBuffers(mDisplay, pbuffer));
                break;
        }
        EXPECT_GL_NO_ERROR();
        EXPECT_EGL_SUCCESS();

        expectIOSurfaceAfterFinish(ioSurface);

        // The pbuffer holds what the use left.
        expectReadFramebufferColors();

        makeWindowCurrent();
        if (drawSurface != pbuffer)
        {
            EXPECT_EGL_TRUE(eglDestroySurface(mDisplay, drawSurface));
        }

        if (thenBindTexImage())
        {
            const GLenum textureTarget = getTextureTarget(config) == EGL_TEXTURE_RECTANGLE_ANGLE
                                             ? GL_TEXTURE_RECTANGLE_ANGLE
                                             : GL_TEXTURE_2D;
            GLTexture texture;
            glBindTexture(textureTarget, texture);
            ASSERT_EGL_TRUE(eglBindTexImage(mDisplay, pbuffer, EGL_BACK_BUFFER));
            GLFramebuffer framebuffer;
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, textureTarget, texture, 0);
            ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
            expectReadFramebufferColors();
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            EXPECT_EGL_TRUE(eglReleaseTexImage(mDisplay, pbuffer, EGL_BACK_BUFFER));
            expectIOSurfaceAfterFinish(ioSurface);
        }

        EXPECT_EGL_TRUE(eglDestroySurface(mDisplay, pbuffer));
    }

    EGLDisplay mDisplay = EGL_NO_DISPLAY;
};

class IOSurfaceClientBufferCurrentRobustInitTest : public IOSurfaceClientBufferCurrentTestBase
{
  protected:
    IOSurfaceClientBufferCurrentRobustInitTest() : IOSurfaceClientBufferCurrentTestBase(true) {}
};

class IOSurfaceClientBufferCurrentNoRobustInitTest : public IOSurfaceClientBufferCurrentTestBase
{
  protected:
    IOSurfaceClientBufferCurrentNoRobustInitTest() : IOSurfaceClientBufferCurrentTestBase(false) {}
};

}  // anonymous namespace

// Tests the contents of the IOSurface after a use of the pbuffer as the current surface, with
// robust resource initialization.
TEST_P(IOSurfaceClientBufferCurrentRobustInitTest, IOSurfaceContentsAfterUse)
{
    testCurrentPbuffer();
}

// Tests the contents of the IOSurface after a use of the pbuffer as the current surface, without
// robust resource initialization.
TEST_P(IOSurfaceClientBufferCurrentNoRobustInitTest, IOSurfaceContentsAfterUse)
{
    testCurrentPbuffer();
}

ANGLE_INSTANTIATE_TEST_COMBINE_5(IOSurfaceClientBufferCurrentRobustInitTest,
                                 IOSurfaceClientBufferCurrentTestPrint,
                                 testing::Values(CurrentPbufferUse::Clear,
                                                 CurrentPbufferUse::ScissoredClear,
                                                 CurrentPbufferUse::Draw,
                                                 CurrentPbufferUse::DrawPart,
                                                 CurrentPbufferUse::ReadPixels,
                                                 CurrentPbufferUse::CopyTexImage,
                                                 CurrentPbufferUse::SwapBuffers,
                                                 CurrentPbufferUse::ReadSurfaceReadPixels,
                                                 CurrentPbufferUse::ReadSurfaceCopyTexImage),
                                 testing::Values(PbufferFormat::RGB,
                                                 PbufferFormat::RGBA,
                                                 PbufferFormat::BGRA),
                                 testing::Values(IOSurfaceContents::Zero, IOSurfaceContents::Green),
                                 testing::Bool(),
                                 testing::Bool(),
                                 ES2_METAL(),
                                 ES3_METAL());
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(IOSurfaceClientBufferCurrentRobustInitTest);

ANGLE_INSTANTIATE_TEST_COMBINE_5(IOSurfaceClientBufferCurrentNoRobustInitTest,
                                 IOSurfaceClientBufferCurrentTestPrint,
                                 testing::Values(CurrentPbufferUse::Clear,
                                                 CurrentPbufferUse::ScissoredClear,
                                                 CurrentPbufferUse::Draw,
                                                 CurrentPbufferUse::DrawPart,
                                                 CurrentPbufferUse::ReadPixels,
                                                 CurrentPbufferUse::CopyTexImage,
                                                 CurrentPbufferUse::SwapBuffers,
                                                 CurrentPbufferUse::ReadSurfaceReadPixels,
                                                 CurrentPbufferUse::ReadSurfaceCopyTexImage),
                                 testing::Values(PbufferFormat::RGB,
                                                 PbufferFormat::RGBA,
                                                 PbufferFormat::BGRA),
                                 testing::Values(IOSurfaceContents::Zero, IOSurfaceContents::Green),
                                 testing::Bool(),
                                 testing::Bool(),
                                 ES2_METAL(),
                                 ES3_METAL());
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(IOSurfaceClientBufferCurrentNoRobustInitTest);
