//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// EGLSurfaceLostTest.cpp:
//   Tests verifying that an EGLContext recovers cleanly on a replacement EGLSurface after a
//   window surface is lost mid-frame while offscreen GL work is pending.
//

#include <android/native_window.h>
#include <dlfcn.h>
#include <gtest/gtest.h>

#include <vector>

#include "common/span.h"
#include "test_utils/ANGLETest.h"
#include "test_utils/gl_raii.h"
#include "util/EGLWindow.h"
#include "util/shader_utils.h"
#include "util/test_utils.h"

using namespace angle;

namespace
{

// Owns an isolated native window that can be destroyed mid-frame while an EGLSurface is current,
// triggering surface loss without disturbing the test fixture's primary window.
class DestroyableNativeWindow : angle::NonCopyable
{
  public:
    DestroyableNativeWindow() = default;
    ~DestroyableNativeWindow() { destroy(); }

    static bool IsSupported() { return GetMediaNdk().valid(); }

    bool initialize(int width, int height)
    {
        destroy();
        const MediaNdk &ndk = GetMediaNdk();
        // Mirrors AIMAGE_FORMAT_RGBA_8888 from Android NDK <media/NdkImage.h>.
        constexpr int32_t kAImageFormatRgba8888 = 0x1;
        constexpr int32_t kMaxImages            = 3;
        if (ndk.imageReaderNew(width, height, kAImageFormatRgba8888, kMaxImages, &mReader) != 0 ||
            mReader == nullptr)
        {
            mReader = nullptr;
            return false;
        }
        if (ndk.imageReaderGetWindow(mReader, &mWindow) != 0 || mWindow == nullptr)
        {
            destroy();
            return false;
        }
        return true;
    }

    EGLNativeWindowType getNativeWindow() const { return mWindow; }

    void destroy()
    {
        if (mReader != nullptr)
        {
            // AImageReader owns the ANativeWindow returned by AImageReader_getWindow.
            GetMediaNdk().imageReaderDelete(mReader);
            mReader = nullptr;
            mWindow = nullptr;
        }
    }

  private:
    struct AImageReader;

    // Resolve Android NDK AImageReader APIs dynamically (<media/NdkImageReader.h>) to avoid adding
    // a link-time libmediandk dependency across build configurations.
    struct MediaNdk
    {
        using PfnImageReaderNew = int32_t (*)(int32_t, int32_t, int32_t, int32_t, AImageReader **);
        using PfnImageReaderDelete    = void (*)(AImageReader *);
        using PfnImageReaderGetWindow = int32_t (*)(AImageReader *, ANativeWindow **);

        PfnImageReaderNew imageReaderNew             = nullptr;
        PfnImageReaderDelete imageReaderDelete       = nullptr;
        PfnImageReaderGetWindow imageReaderGetWindow = nullptr;

        MediaNdk()
        {
            void *lib = dlopen("libmediandk.so", RTLD_NOW | RTLD_LOCAL);
            if (lib == nullptr)
            {
                return;
            }
            imageReaderNew = reinterpret_cast<PfnImageReaderNew>(dlsym(lib, "AImageReader_new"));
            imageReaderDelete =
                reinterpret_cast<PfnImageReaderDelete>(dlsym(lib, "AImageReader_delete"));
            imageReaderGetWindow =
                reinterpret_cast<PfnImageReaderGetWindow>(dlsym(lib, "AImageReader_getWindow"));
        }

        bool valid() const
        {
            return imageReaderNew != nullptr && imageReaderDelete != nullptr &&
                   imageReaderGetWindow != nullptr;
        }
    };

    static const MediaNdk &GetMediaNdk()
    {
        static const MediaNdk ndk;
        return ndk;
    }

    AImageReader *mReader  = nullptr;
    ANativeWindow *mWindow = nullptr;
};

class GLQueryES3 : public GLWrapper
{
  public:
    GLQueryES3() : GLWrapper(&glGenQueries, &glDeleteQueries) {}
};

class EGLSurfaceLostTest : public ANGLETest<>
{
  protected:
    static constexpr GLsizei kWindowSize = 128;

    EGLSurfaceLostTest()
    {
        setWindowWidth(kWindowSize);
        setWindowHeight(kWindowSize);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

    void testSetUp() override
    {
        ANGLE_SKIP_TEST_IF(!DestroyableNativeWindow::IsSupported());

        EGLWindow *eglWindow = getEGLWindow();
        mDisplay             = eglWindow->getDisplay();
        ASSERT_TRUE(mWindow.initialize(kWindowSize, kWindowSize));
        mLostSurface = eglCreateWindowSurface(mDisplay, eglWindow->getConfig(),
                                              mWindow.getNativeWindow(), nullptr);
        ASSERT_NE(mLostSurface, EGL_NO_SURFACE);
        ASSERT_EGL_SUCCESS();

        ASSERT_EGL_TRUE(
            eglMakeCurrent(mDisplay, mLostSurface, mLostSurface, eglWindow->getContext()));
        ASSERT_EGL_SUCCESS();
        glViewport(0, 0, kWindowSize, kWindowSize);
    }

    void testTearDown() override
    {
        if (mLostSurface != EGL_NO_SURFACE)
        {
            eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            eglDestroySurface(mDisplay, mLostSurface);
            mLostSurface = EGL_NO_SURFACE;
            (void)eglGetError();
        }
        mWindow.destroy();
        EGLWindow *eglWindow = getEGLWindow();
        if (eglWindow != nullptr && eglWindow->isGLInitialized())
        {
            eglWindow->makeCurrent();
        }
    }

    void initTexture(GLuint texture, const GLColor &color) const
    {
        const std::vector<GLColor> pixels(static_cast<size_t>(kWindowSize) * kWindowSize, color);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kWindowSize, kWindowSize, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, pixels.data());
    }

    void createColorFBO(const GLColor &color, GLTexture *textureOut, GLFramebuffer *fboOut) const
    {
        initTexture(*textureOut, color);
        glBindFramebuffer(GL_FRAMEBUFFER, *fboOut);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *textureOut, 0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    }

    // Destroys the native window backing mLostSurface while offscreen work is unflushed, triggers
    // surface loss, destroys mLostSurface, and resumes the same EGLContext on the fixture surface.
    void loseSurfaceAndResume()
    {
        ASSERT_GL_NO_ERROR();
        mWindow.destroy();

        bool observedLoss = false;
        {
            // Destroying the native window intentionally triggers driver window-system error
            // callbacks on some backends.
            ScopedIgnorePlatformMessages ignoreMessages;
            for (size_t attempt = 0; attempt < 3; ++attempt)
            {
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
                glClear(GL_COLOR_BUFFER_BIT);
                const EGLBoolean swapOk = eglSwapBuffers(mDisplay, mLostSurface);
                const GLenum glErr      = glGetError();
                const EGLint eglErr     = eglGetError();
                if (swapOk == EGL_FALSE || glErr != GL_NO_ERROR || eglErr != EGL_SUCCESS)
                {
                    observedLoss = true;
                    break;
                }
            }
        }
        ASSERT_TRUE(observedLoss) << "Expected surface loss error after native window destruction.";

        EXPECT_EGL_TRUE(eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
        EXPECT_EGL_TRUE(eglDestroySurface(mDisplay, mLostSurface));
        mLostSurface = EGL_NO_SURFACE;
        (void)eglGetError();

        ASSERT_TRUE(getEGLWindow()->makeCurrent());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, kWindowSize, kWindowSize);
    }

    void expectOcclusionQueryPassed(GLuint query) const
    {
        GLuint available = GL_FALSE;
        for (size_t attempt = 0; attempt < 200; ++attempt)
        {
            glGetQueryObjectuiv(query, GL_QUERY_RESULT_AVAILABLE, &available);
            ASSERT_GL_NO_ERROR();
            if (available == GL_TRUE)
            {
                break;
            }
            glFlush();
            angle::Sleep(5);
        }
        EXPECT_EQ(available, static_cast<GLuint>(GL_TRUE));
        if (available == GL_TRUE)
        {
            GLuint passed = 0;
            glGetQueryObjectuiv(query, GL_QUERY_RESULT, &passed);
            EXPECT_GL_NO_ERROR();
            EXPECT_EQ(passed, 1u);
        }
    }

    EGLDisplay mDisplay     = EGL_NO_DISPLAY;
    EGLSurface mLostSurface = EGL_NO_SURFACE;
    DestroyableNativeWindow mWindow;
};

// Unflushed texture upload + offscreen fragment sample before surface loss, then update and sample
// the same texture on the replacement surface.
TEST_P(EGLSurfaceLostTest, SampleTextureBeforeSurfaceLoss)
{
    ANGLE_GL_PROGRAM(texProgram, essl1_shaders::vs::Texture2D(), essl1_shaders::fs::Texture2D());

    GLTexture texA;
    GLTexture texB;
    GLFramebuffer fboB;
    initTexture(texA, GLColor::blue);
    ASSERT_NO_FATAL_FAILURE(createColorFBO(GLColor::black, &texB, &fboB));

    // Sample texA in offscreen fboB without flushing.
    glBindFramebuffer(GL_FRAMEBUFFER, fboB);
    glBindTexture(GL_TEXTURE_2D, texA);
    drawQuad(texProgram, essl1_shaders::PositionAttrib(), 0.5f);

    ASSERT_NO_FATAL_FAILURE(loseSurfaceAndResume());

    // Update texA and draw it to the replacement surface.
    const std::vector<GLColor> greenPixels(static_cast<size_t>(kWindowSize) * kWindowSize,
                                           GLColor::green);
    glBindTexture(GL_TEXTURE_2D, texA);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kWindowSize, kWindowSize, GL_RGBA, GL_UNSIGNED_BYTE,
                    greenPixels.data());
    drawQuad(texProgram, essl1_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    ASSERT_GL_NO_ERROR();
}

// Flushed texture sample, then offscreen render into that texture and delete its FBO and texture
// before surface loss.
TEST_P(EGLSurfaceLostTest, DeleteRenderTargetBeforeSurfaceLoss)
{
    ANGLE_GL_PROGRAM(texProgram, essl1_shaders::vs::Texture2D(), essl1_shaders::fs::Texture2D());
    ANGLE_GL_PROGRAM(greenProgram, essl1_shaders::vs::Simple(), essl1_shaders::fs::Green());

    GLTexture texA;
    GLTexture texB;
    GLFramebuffer fboB;
    initTexture(texA, GLColor::blue);
    ASSERT_NO_FATAL_FAILURE(createColorFBO(GLColor::black, &texB, &fboB));

    glBindFramebuffer(GL_FRAMEBUFFER, fboB);
    glBindTexture(GL_TEXTURE_2D, texA);
    drawQuad(texProgram, essl1_shaders::PositionAttrib(), 0.5f);
    glFinish();

    // Render to texA via fboA, then delete both before surface loss.
    GLFramebuffer fboA;
    glBindFramebuffer(GL_FRAMEBUFFER, fboA);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texA, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    drawQuad(greenProgram, essl1_shaders::PositionAttrib(), 0.5f);
    fboA.reset();
    texA.reset();

    ASSERT_NO_FATAL_FAILURE(loseSurfaceAndResume());

    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(greenProgram, essl1_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    ASSERT_GL_NO_ERROR();
}

// Flushed texture sample followed by an unflushed glCopyTexSubImage2D into that texture before
// surface loss.
TEST_P(EGLSurfaceLostTest, CopyTexSubImageBeforeSurfaceLoss)
{
    ANGLE_GL_PROGRAM(texProgram, essl1_shaders::vs::Texture2D(), essl1_shaders::fs::Texture2D());

    GLTexture texA;
    GLTexture texB;
    GLFramebuffer fboB;
    initTexture(texA, GLColor::blue);
    ASSERT_NO_FATAL_FAILURE(createColorFBO(GLColor::green, &texB, &fboB));

    glBindFramebuffer(GL_FRAMEBUFFER, fboB);
    glBindTexture(GL_TEXTURE_2D, texA);
    drawQuad(texProgram, essl1_shaders::PositionAttrib(), 0.5f);
    glFinish();

    // Clear fboB to a contrasting color (green) so the copy into blue texA is observable.
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();

    glBindTexture(GL_TEXTURE_2D, texA);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, kWindowSize, kWindowSize);

    ASSERT_NO_FATAL_FAILURE(loseSurfaceAndResume());

    glBindTexture(GL_TEXTURE_2D, texA);
    drawQuad(texProgram, essl1_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    ASSERT_GL_NO_ERROR();
}

// Unflushed asynchronous glReadPixels into a GL_STREAM_READ PBO before surface loss.
TEST_P(EGLSurfaceLostTest, ReadPixelsToPBOBeforeSurfaceLoss)
{
    constexpr GLsizei kReadSize = 16;

    GLTexture texB;
    GLFramebuffer fboB;
    ASSERT_NO_FATAL_FAILURE(createColorFBO(GLColor::green, &texB, &fboB));

    const std::vector<GLColor> initialPbo(static_cast<size_t>(kReadSize) * kReadSize, GLColor::red);
    GLBuffer pbo;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
    glBufferData(GL_PIXEL_PACK_BUFFER, static_cast<GLsizeiptr>(initialPbo.size() * sizeof(GLColor)),
                 initialPbo.data(), GL_STREAM_READ);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fboB);
    glReadPixels(0, 0, kReadSize, kReadSize, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);

    ASSERT_NO_FATAL_FAILURE(loseSurfaceAndResume());

    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
    const Span<const GLColor> mapped = MapBufferRange<const GLColor>(
        GL_PIXEL_PACK_BUFFER, 0, static_cast<GLsizeiptr>(initialPbo.size() * sizeof(GLColor)),
        GL_MAP_READ_BIT);
    ASSERT_EQ(mapped.size(), initialPbo.size());
    EXPECT_EQ(mapped.front(), GLColor::green);
    EXPECT_EQ(mapped.back(), GLColor::green);
    EXPECT_GL_TRUE(glUnmapBuffer(GL_PIXEL_PACK_BUFFER));
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    ASSERT_GL_NO_ERROR();
}

// Unflushed offscreen draw before surface loss, then delete that FBO and texture during rendering
// on the replacement surface.
TEST_P(EGLSurfaceLostTest, DeleteRenderTargetAfterResumeDraw)
{
    ANGLE_GL_PROGRAM(greenProgram, essl1_shaders::vs::Simple(), essl1_shaders::fs::Green());

    GLTexture texB;
    GLFramebuffer fboB;
    ASSERT_NO_FATAL_FAILURE(createColorFBO(GLColor::red, &texB, &fboB));

    glBindFramebuffer(GL_FRAMEBUFFER, fboB);
    drawQuad(greenProgram, essl1_shaders::PositionAttrib(), 0.5f);

    ASSERT_NO_FATAL_FAILURE(loseSurfaceAndResume());

    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(greenProgram, essl1_shaders::PositionAttrib(), 0.5f);
    fboB.reset();
    texB.reset();

    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    ASSERT_GL_NO_ERROR();
}

// Ended occlusion query from an offscreen draw interrupted by surface loss must still become
// available without hanging or erroring after resuming on a replacement surface.
TEST_P(EGLSurfaceLostTest, OcclusionQueryBeforeSurfaceLoss)
{
    ANGLE_GL_PROGRAM(greenProgram, essl1_shaders::vs::Simple(), essl1_shaders::fs::Green());

    GLTexture texB;
    GLFramebuffer fboB;
    ASSERT_NO_FATAL_FAILURE(createColorFBO(GLColor::black, &texB, &fboB));

    GLQueryES3 query;
    glBindFramebuffer(GL_FRAMEBUFFER, fboB);
    glBeginQuery(GL_ANY_SAMPLES_PASSED, query);
    drawQuad(greenProgram, essl1_shaders::PositionAttrib(), 0.5f);
    glEndQuery(GL_ANY_SAMPLES_PASSED);

    ASSERT_NO_FATAL_FAILURE(loseSurfaceAndResume());

    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    expectOcclusionQueryPassed(query);
}

// Unflushed offscreen rendering belongs to the EGLContext and should remain intact when the window
// surface is lost and replaced.
TEST_P(EGLSurfaceLostTest, PreserveOffscreenRenderAcrossSurfaceLoss)
{
    ANGLE_GL_PROGRAM(greenProgram, essl1_shaders::vs::Simple(), essl1_shaders::fs::Green());
    ANGLE_GL_PROGRAM(texProgram, essl1_shaders::vs::Texture2D(), essl1_shaders::fs::Texture2D());

    GLTexture texB;
    GLFramebuffer fboB;
    ASSERT_NO_FATAL_FAILURE(createColorFBO(GLColor::red, &texB, &fboB));

    glBindFramebuffer(GL_FRAMEBUFFER, fboB);
    drawQuad(greenProgram, essl1_shaders::PositionAttrib(), 0.5f);

    ASSERT_NO_FATAL_FAILURE(loseSurfaceAndResume());

    glBindTexture(GL_TEXTURE_2D, texB);
    drawQuad(texProgram, essl1_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    ASSERT_GL_NO_ERROR();
}

// Combined offscreen draw, occlusion query, glCopyTexSubImage2D, and PBO readback in the same
// interrupted frame must complete and preserve all results across surface loss.
TEST_P(EGLSurfaceLostTest, CombinedOffscreenOpsPreservedAcrossSurfaceLoss)
{
    ANGLE_GL_PROGRAM(greenProgram, essl1_shaders::vs::Simple(), essl1_shaders::fs::Green());
    ANGLE_GL_PROGRAM(texProgram, essl1_shaders::vs::Texture2D(), essl1_shaders::fs::Texture2D());

    GLTexture texA;
    GLTexture texB;
    GLFramebuffer fboB;
    initTexture(texA, GLColor::blue);
    ASSERT_NO_FATAL_FAILURE(createColorFBO(GLColor::red, &texB, &fboB));

    GLQueryES3 query;
    glBindFramebuffer(GL_FRAMEBUFFER, fboB);
    glBeginQuery(GL_ANY_SAMPLES_PASSED, query);
    drawQuad(greenProgram, essl1_shaders::PositionAttrib(), 0.5f);
    glEndQuery(GL_ANY_SAMPLES_PASSED);

    glBindTexture(GL_TEXTURE_2D, texA);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, kWindowSize, kWindowSize);

    GLBuffer pbo;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
    glBufferData(GL_PIXEL_PACK_BUFFER, sizeof(GLColor), &GLColor::red, GL_STREAM_READ);
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);

    ASSERT_NO_FATAL_FAILURE(loseSurfaceAndResume());

    // Verify copied offscreen texture is green.
    glBindTexture(GL_TEXTURE_2D, texA);
    drawQuad(texProgram, essl1_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);

    // Verify PBO readback captured green.
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
    const Span<const GLColor> mapped =
        MapBufferRange<const GLColor>(GL_PIXEL_PACK_BUFFER, 0, sizeof(GLColor), GL_MAP_READ_BIT);
    ASSERT_FALSE(mapped.empty());
    EXPECT_EQ(mapped[0], GLColor::green);
    EXPECT_GL_TRUE(glUnmapBuffer(GL_PIXEL_PACK_BUFFER));
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);

    // Verify occlusion query completed with passed == 1.
    expectOcclusionQueryPassed(query);
    ASSERT_GL_NO_ERROR();
}

// Drawing to both an offscreen FBO and the default framebuffer before surface loss must recover
// cleanly and preserve offscreen contents on the replacement surface.
TEST_P(EGLSurfaceLostTest, DefaultAndOffscreenDrawBeforeSurfaceLoss)
{
    ANGLE_GL_PROGRAM(greenProgram, essl1_shaders::vs::Simple(), essl1_shaders::fs::Green());
    ANGLE_GL_PROGRAM(texProgram, essl1_shaders::vs::Texture2D(), essl1_shaders::fs::Texture2D());

    GLTexture texB;
    GLFramebuffer fboB;
    ASSERT_NO_FATAL_FAILURE(createColorFBO(GLColor::red, &texB, &fboB));

    // Draw green to the offscreen FBO, then sample it to the default framebuffer before destroying
    // the native window.
    glBindFramebuffer(GL_FRAMEBUFFER, fboB);
    drawQuad(greenProgram, essl1_shaders::PositionAttrib(), 0.5f);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, texB);
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(texProgram, essl1_shaders::PositionAttrib(), 0.5f);

    ASSERT_NO_FATAL_FAILURE(loseSurfaceAndResume());

    glBindTexture(GL_TEXTURE_2D, texB);
    drawQuad(texProgram, essl1_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    ASSERT_GL_NO_ERROR();
}

}  // anonymous namespace

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(EGLSurfaceLostTest);
ANGLE_INSTANTIATE_TEST_ES3_AND(EGLSurfaceLostTest,
                               ES3_VULKAN().disable(Feature::UseVkEventForImageBarrier),
                               ES3_VULKAN().enable(Feature::UseVkEventForImageBarrier));
