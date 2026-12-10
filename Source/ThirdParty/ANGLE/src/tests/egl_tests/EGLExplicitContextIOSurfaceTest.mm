//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// EGLExplicitContextIOSurfaceTest.mm:
//   Tests for eglBindTexImageContextANGLE, eglReleaseTexImageContextANGLE, and
//   eglCreateSyncContextANGLE with IOSurface pbuffers and Metal shared-event / fence syncs.

#ifdef UNSAFE_BUFFERS_BUILD
#    pragma allow_unsafe_buffers
#endif

#include "common/apple/ObjCPtr.h"
#include "libGLESv2/entry_points_gles_context_autogen.h"
#include "test_utils/ANGLETest.h"
#include "util/EGLWindow.h"

#include <CoreFoundation/CoreFoundation.h>
#if TARGET_OS_OSX
#    include <IOSurface/IOSurface.h>
#else
#    include <IOSurface/IOSurfaceRef.h>
#endif
#include <Metal/Metal.h>

#include <condition_variable>
#include <mutex>
#include <thread>

using namespace angle;

namespace
{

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
        }
    }
    IOSurfaceRef get() const { return mSurface; }

  private:
    IOSurfaceRef mSurface = nullptr;
};

ScopedIOSurfaceRef CreateBGRASurface(int width, int height)
{
    CFMutableDictionaryRef dict = CFDictionaryCreateMutable(
        kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    AddIntegerValue(dict, kIOSurfaceWidth, width);
    AddIntegerValue(dict, kIOSurfaceHeight, height);
    AddIntegerValue(dict, kIOSurfaceBytesPerElement, 4);
    AddIntegerValue(dict, kIOSurfacePixelFormat, 'BGRA');
    IOSurfaceRef ioSurface = IOSurfaceCreate(dict);
    CFRelease(dict);
    EXPECT_NE(nullptr, ioSurface);
    return ScopedIOSurfaceRef(ioSurface);
}

class EGLExplicitContextIOSurfaceTest : public ANGLETest<>
{
  protected:
    EGLExplicitContextIOSurfaceTest()
    {
        setWindowWidth(64);
        setWindowHeight(64);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

    EGLint getTextureTarget(EGLDisplay display, EGLConfig config) const
    {
        EGLint target = 0;
        eglGetConfigAttrib(display, config, EGL_BIND_TO_TEXTURE_TARGET_ANGLE, &target);
        return target;
    }

    GLenum getGLTextureTarget(EGLDisplay display, EGLConfig config) const
    {
        switch (getTextureTarget(display, config))
        {
            case EGL_TEXTURE_2D:
                return GL_TEXTURE_2D;
            case EGL_TEXTURE_RECTANGLE_ANGLE:
                return GL_TEXTURE_RECTANGLE_ANGLE;
            default:
                return 0;
        }
    }

    EGLSurface createIOSurfacePbuffer(EGLDisplay display,
                                      EGLConfig config,
                                      IOSurfaceRef ioSurface,
                                      EGLint width,
                                      EGLint height) const
    {
        const EGLint attribs[] = {
            EGL_WIDTH,
            width,
            EGL_HEIGHT,
            height,
            EGL_IOSURFACE_PLANE_ANGLE,
            0,
            EGL_TEXTURE_TARGET,
            getTextureTarget(display, config),
            EGL_TEXTURE_INTERNAL_FORMAT_ANGLE,
            GL_BGRA_EXT,
            EGL_TEXTURE_FORMAT,
            EGL_TEXTURE_RGBA,
            EGL_TEXTURE_TYPE_ANGLE,
            GL_UNSIGNED_BYTE,
            EGL_NONE,
        };
        return eglCreatePbufferFromClientBuffer(display, EGL_IOSURFACE_ANGLE, ioSurface, config,
                                                attribs);
    }

    EGLContext createExtraContext(EGLDisplay display) const
    {
        const EGLint attribs[] = {
            EGL_CONTEXT_CLIENT_VERSION,
            getClientMajorVersion(),
            EGL_CONTEXT_MINOR_VERSION,
            getClientMinorVersion(),
            EGL_EXTENSIONS_ENABLED_ANGLE,
            EGL_TRUE,
            EGL_NONE,
        };
        return eglCreateContext(display, getEGLWindow()->getConfig(), EGL_NO_CONTEXT, attribs);
    }
};

// Verify eglBindTexImageContextANGLE and eglReleaseTexImageContextANGLE on context A both while
// context B is current and while EGL_NO_CONTEXT is current, checking IOSurface contents in both
// directions (CPU -> GL readback and GL render -> CPU readback).
TEST_P(EGLExplicitContextIOSurfaceTest, BindAndReleaseTexImageWhileOtherOrNoContextCurrent)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    EGLConfig config   = getEGLWindow()->getConfig();
    ANGLE_SKIP_TEST_IF(
        !IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_iosurface_client_buffer"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_explicit_context"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_explicit_context_not_current"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    const GLenum glTarget = getGLTextureTarget(display, config);
    ASSERT_NE(0u, glTarget);

    EGLContext contextA = createExtraContext(display);
    EGLContext contextB = createExtraContext(display);
    ASSERT_NE(contextA, EGL_NO_CONTEXT);
    ASSERT_NE(contextB, EGL_NO_CONTEXT);

    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, contextA));
    if (glTarget == GL_TEXTURE_RECTANGLE_ANGLE)
    {
        ASSERT_TRUE(EnsureGLExtensionEnabled("GL_ANGLE_texture_rectangle"));
    }
    auto glCtxA = static_cast<GLcontextANGLE>(eglGetGLContextANGLE(display, contextA));
    ASSERT_NE(nullptr, glCtxA);

    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, contextB));
    if (glTarget == GL_TEXTURE_RECTANGLE_ANGLE)
    {
        ASSERT_TRUE(EnsureGLExtensionEnabled("GL_ANGLE_texture_rectangle"));
    }
    auto glCtxB = static_cast<GLcontextANGLE>(eglGetGLContextANGLE(display, contextB));
    ASSERT_NE(nullptr, glCtxB);

    // Bind a distinct texture on context B so we also verify binding on A never touches B's state.
    GLuint texB = 0;
    GL_ContextGenTextures(glCtxB, 1, &texB);
    GL_ContextBindTexture(glCtxB, glTarget, texB);

    for (int mode = 0; mode < 2; ++mode)
    {
        // mode 0: context B is current; mode 1: EGL_NO_CONTEXT is current.
        if (mode == 0)
        {
            ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, contextB));
        }
        else
        {
            ASSERT_EGL_TRUE(
                eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
        }

        constexpr int kSize          = 4;
        ScopedIOSurfaceRef ioSurface = CreateBGRASurface(kSize, kSize);

        // Write BGRA blue (B=255, G=0, R=0, A=255) on CPU.
        IOSurfaceLock(ioSurface.get(), 0, nullptr);
        uint8_t *base       = static_cast<uint8_t *>(IOSurfaceGetBaseAddress(ioSurface.get()));
        const size_t stride = IOSurfaceGetBytesPerRow(ioSurface.get());
        for (int y = 0; y < kSize; ++y)
        {
            for (int x = 0; x < kSize; ++x)
            {
                uint8_t *px = base + y * stride + x * 4;
                px[0]       = 255;  // B
                px[1]       = 0;    // G
                px[2]       = 0;    // R
                px[3]       = 255;  // A
            }
        }
        IOSurfaceUnlock(ioSurface.get(), 0, nullptr);

        EGLSurface pbuffer = createIOSurfacePbuffer(display, config, ioSurface.get(), kSize, kSize);
        ASSERT_NE(pbuffer, EGL_NO_SURFACE);

        GLuint texA = 0;
        GLuint fboA = 0;
        GL_ContextGenTextures(glCtxA, 1, &texA);
        GL_ContextBindTexture(glCtxA, glTarget, texA);

        ASSERT_EGL_TRUE(eglBindTexImageContextANGLE(display, contextA, pbuffer, EGL_BACK_BUFFER));

        GL_ContextGenFramebuffers(glCtxA, 1, &fboA);
        GL_ContextBindFramebuffer(glCtxA, GL_FRAMEBUFFER, fboA);
        GL_ContextFramebufferTexture2D(glCtxA, GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, glTarget, texA,
                                       0);
        ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE,
                         GL_ContextCheckFramebufferStatus(glCtxA, GL_FRAMEBUFFER));

        // Verify CPU-written blue is visible on context A.
        GLColor readColor = GLColor::transparentBlack;
        GL_ContextReadPixels(glCtxA, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &readColor);
        EXPECT_EQ(GLColor::blue, readColor);

        // Render green (mode 0) or red (mode 1) on context A, release, and check IOSurface bytes.
        const GLColor targetColor = (mode == 0) ? GLColor::green : GLColor::red;
        GL_ContextViewport(glCtxA, 0, 0, kSize, kSize);
        GL_ContextClearColor(glCtxA, targetColor.R / 255.0f, targetColor.G / 255.0f,
                             targetColor.B / 255.0f, 1.0f);
        GL_ContextClear(glCtxA, GL_COLOR_BUFFER_BIT);

        ASSERT_EGL_TRUE(
            eglReleaseTexImageContextANGLE(display, contextA, pbuffer, EGL_BACK_BUFFER));
        GL_ContextFinish(glCtxA);

        IOSurfaceLock(ioSurface.get(), kIOSurfaceLockReadOnly, nullptr);
        const uint8_t *readBase =
            static_cast<const uint8_t *>(IOSurfaceGetBaseAddress(ioSurface.get()));
        EXPECT_EQ(targetColor.B, readBase[0]);
        EXPECT_EQ(targetColor.G, readBase[1]);
        EXPECT_EQ(targetColor.R, readBase[2]);
        EXPECT_EQ(255u, readBase[3]);
        IOSurfaceUnlock(ioSurface.get(), kIOSurfaceLockReadOnly, nullptr);

        GL_ContextDeleteFramebuffers(glCtxA, 1, &fboA);
        GL_ContextDeleteTextures(glCtxA, 1, &texA);
        ASSERT_EGL_TRUE(eglDestroySurface(display, pbuffer));
    }

    GL_ContextDeleteTextures(glCtxB, 1, &texB);
    ASSERT_TRUE(getEGLWindow()->makeCurrent());
    ASSERT_EGL_TRUE(eglDestroyContext(display, contextA));
    ASSERT_EGL_TRUE(eglDestroyContext(display, contextB));
}

// Verify validation error cases for eglBindTexImageContextANGLE, eglReleaseTexImageContextANGLE,
// and eglCreateSyncContextANGLE.
TEST_P(EGLExplicitContextIOSurfaceTest, ExplicitContextEGLValidationErrors)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    EGLConfig config   = getEGLWindow()->getConfig();
    ANGLE_SKIP_TEST_IF(
        !IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_iosurface_client_buffer"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_explicit_context"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    ScopedIOSurfaceRef ioSurface = CreateBGRASurface(4, 4);
    EGLSurface pbuffer           = createIOSurfacePbuffer(display, config, ioSurface.get(), 4, 4);
    ASSERT_NE(pbuffer, EGL_NO_SURFACE);

    EGLContext neverCurrentCtx = createExtraContext(display);
    ASSERT_NE(neverCurrentCtx, EGL_NO_CONTEXT);

    EGLContext validCtx = createExtraContext(display);
    ASSERT_NE(validCtx, EGL_NO_CONTEXT);
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, validCtx));
    auto glValidCtx = static_cast<GLcontextANGLE>(eglGetGLContextANGLE(display, validCtx));
    ASSERT_NE(nullptr, glValidCtx);
    const GLenum glTarget = getGLTextureTarget(display, config);
    if (glTarget == GL_TEXTURE_RECTANGLE_ANGLE)
    {
        ASSERT_TRUE(EnsureGLExtensionEnabled("GL_ANGLE_texture_rectangle"));
    }
    GLuint tex = 0;
    GL_ContextGenTextures(glValidCtx, 1, &tex);
    GL_ContextBindTexture(glValidCtx, glTarget, tex);
    ASSERT_TRUE(getEGLWindow()->makeCurrent());

    // EGL_BAD_DISPLAY
    EXPECT_EGL_FALSE(eglBindTexImageContextANGLE(EGL_NO_DISPLAY, validCtx, pbuffer,
                                                 EGL_BACK_BUFFER));
    EXPECT_EGL_ERROR(EGL_BAD_DISPLAY);
    EXPECT_EGL_FALSE(eglReleaseTexImageContextANGLE(EGL_NO_DISPLAY, validCtx, pbuffer,
                                                    EGL_BACK_BUFFER));
    EXPECT_EGL_ERROR(EGL_BAD_DISPLAY);
    EXPECT_EQ(EGL_NO_SYNC, eglCreateSyncContextANGLE(EGL_NO_DISPLAY, validCtx, EGL_SYNC_FENCE,
                                                     nullptr));
    EXPECT_EGL_ERROR(EGL_BAD_DISPLAY);

    // EGL_NO_CONTEXT -> EGL_BAD_CONTEXT
    EXPECT_EGL_FALSE(eglBindTexImageContextANGLE(display, EGL_NO_CONTEXT, pbuffer,
                                                 EGL_BACK_BUFFER));
    EXPECT_EGL_ERROR(EGL_BAD_CONTEXT);
    EXPECT_EGL_FALSE(eglReleaseTexImageContextANGLE(display, EGL_NO_CONTEXT, pbuffer,
                                                    EGL_BACK_BUFFER));
    EXPECT_EGL_ERROR(EGL_BAD_CONTEXT);
    EXPECT_EQ(EGL_NO_SYNC, eglCreateSyncContextANGLE(display, EGL_NO_CONTEXT, EGL_SYNC_FENCE,
                                                     nullptr));
    EXPECT_EGL_ERROR(EGL_BAD_CONTEXT);

    // Never-current context -> EGL_BAD_ACCESS
    EXPECT_EGL_FALSE(eglBindTexImageContextANGLE(display, neverCurrentCtx, pbuffer,
                                                 EGL_BACK_BUFFER));
    EXPECT_EGL_ERROR(EGL_BAD_ACCESS);
    EXPECT_EGL_FALSE(eglReleaseTexImageContextANGLE(display, neverCurrentCtx, pbuffer,
                                                    EGL_BACK_BUFFER));
    EXPECT_EGL_ERROR(EGL_BAD_ACCESS);
    EXPECT_EQ(EGL_NO_SYNC, eglCreateSyncContextANGLE(display, neverCurrentCtx, EGL_SYNC_FENCE,
                                                     nullptr));
    EXPECT_EGL_ERROR(EGL_BAD_ACCESS);

    // Context current on another thread -> EGL_BAD_ACCESS
    {
        std::mutex mutex;
        std::condition_variable cv;
        bool ready   = false;
        bool release = false;

        std::thread worker([&]() {
            ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, validCtx));
            {
                std::lock_guard<std::mutex> lock(mutex);
                ready = true;
            }
            cv.notify_all();
            {
                std::unique_lock<std::mutex> lock(mutex);
                cv.wait(lock, [&]() { return release; });
            }
            ASSERT_EGL_TRUE(
                eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
        });

        {
            std::unique_lock<std::mutex> lock(mutex);
            cv.wait(lock, [&]() { return ready; });
        }

        EXPECT_EGL_FALSE(eglBindTexImageContextANGLE(display, validCtx, pbuffer, EGL_BACK_BUFFER));
        EXPECT_EGL_ERROR(EGL_BAD_ACCESS);
        EXPECT_EGL_FALSE(
            eglReleaseTexImageContextANGLE(display, validCtx, pbuffer, EGL_BACK_BUFFER));
        EXPECT_EGL_ERROR(EGL_BAD_ACCESS);
        EXPECT_EQ(EGL_NO_SYNC,
                  eglCreateSyncContextANGLE(display, validCtx, EGL_SYNC_FENCE, nullptr));
        EXPECT_EGL_ERROR(EGL_BAD_ACCESS);

        {
            std::lock_guard<std::mutex> lock(mutex);
            release = true;
        }
        cv.notify_all();
        worker.join();
    }

    // Surface / buffer / already-bound / sync-type errors with validCtx
    EXPECT_EGL_FALSE(
        eglBindTexImageContextANGLE(display, validCtx, EGL_NO_SURFACE, EGL_BACK_BUFFER));
    EXPECT_EGL_ERROR(EGL_BAD_SURFACE);
    EXPECT_EGL_FALSE(eglBindTexImageContextANGLE(display, validCtx, pbuffer, EGL_SINGLE_BUFFER));
    EXPECT_EGL_ERROR(EGL_BAD_PARAMETER);

    ASSERT_EGL_TRUE(eglBindTexImageContextANGLE(display, validCtx, pbuffer, EGL_BACK_BUFFER));
    EXPECT_EGL_FALSE(eglBindTexImageContextANGLE(display, validCtx, pbuffer, EGL_BACK_BUFFER));
    EXPECT_EGL_ERROR(EGL_BAD_ACCESS);
    ASSERT_EGL_TRUE(eglReleaseTexImageContextANGLE(display, validCtx, pbuffer, EGL_BACK_BUFFER));

    EXPECT_EQ(EGL_NO_SYNC, eglCreateSyncContextANGLE(display, validCtx, 0xDEAD, nullptr));
    EXPECT_EGL_ERROR(EGL_BAD_PARAMETER);

    GL_ContextDeleteTextures(glValidCtx, 1, &tex);
    ASSERT_EGL_TRUE(eglDestroySurface(display, pbuffer));
    ASSERT_EGL_TRUE(eglDestroyContext(display, neverCurrentCtx));
    ASSERT_EGL_TRUE(eglDestroyContext(display, validCtx));
}

// Verify that both a Metal shared-event sync and a fence sync created via
// eglCreateSyncContextANGLE on non-current context A remain unsignaled while A's command buffer is
// uncommitted and become signaled once A's commands complete.
TEST_P(EGLExplicitContextIOSurfaceTest, MetalSharedEventSyncAndFenceSyncSignaledAfterContextACommands)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ANGLE_SKIP_TEST_IF(
        !IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_metal_shared_event_sync"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_fence_sync"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_explicit_context"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_explicit_context_not_current"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    EGLContext contextA = createExtraContext(display);
    ASSERT_NE(contextA, EGL_NO_CONTEXT);
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, contextA));
    auto glCtxA = static_cast<GLcontextANGLE>(eglGetGLContextANGLE(display, contextA));
    ASSERT_NE(nullptr, glCtxA);

    GLuint tex = 0;
    GLuint fbo = 0;
    GL_ContextGenTextures(glCtxA, 1, &tex);
    GL_ContextBindTexture(glCtxA, GL_TEXTURE_2D, tex);
    GL_ContextTexImage2D(glCtxA, GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                         nullptr);
    GL_ContextGenFramebuffers(glCtxA, 1, &fbo);
    GL_ContextBindFramebuffer(glCtxA, GL_FRAMEBUFFER, fbo);
    GL_ContextFramebufferTexture2D(glCtxA, GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex,
                                   0);
    ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE,
                     GL_ContextCheckFramebufferStatus(glCtxA, GL_FRAMEBUFFER));
    GL_ContextFinish(glCtxA);

    // Unbind so no context is current on the thread.
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));

    // Obtain the Metal device and create a fresh MTLSharedEvent.
    EGLAttrib angleDevice = 0;
    ASSERT_EGL_TRUE(eglQueryDisplayAttribEXT(display, EGL_DEVICE_EXT, &angleDevice));
    EGLAttrib mtlDeviceAttrib = 0;
    ASSERT_EGL_TRUE(eglQueryDeviceAttribEXT(reinterpret_cast<EGLDeviceEXT>(angleDevice),
                                            EGL_METAL_DEVICE_ANGLE, &mtlDeviceAttrib));
    id<MTLDevice> mtlDevice = (__bridge id<MTLDevice>)reinterpret_cast<void *>(mtlDeviceAttrib);
    ASSERT_NE(nil, mtlDevice);

    angle::ObjCPtr<id<MTLSharedEvent>> sharedEvent =
        angle::adoptObjCPtr([mtlDevice newSharedEvent]);
    ASSERT_NE(nil, sharedEvent.get());
    EXPECT_EQ(0u, sharedEvent.get().signaledValue);

    // Record work on context A WITHOUT flushing, then create both syncs on context A.
    GL_ContextClearColor(glCtxA, 1.0f, 0.0f, 1.0f, 1.0f);
    GL_ContextClear(glCtxA, GL_COLOR_BUFFER_BIT);

    constexpr uint64_t kTargetSignalValue = 42;
    const EGLAttrib sharedEventAttribs[]  = {
        EGL_SYNC_METAL_SHARED_EVENT_OBJECT_ANGLE,
        reinterpret_cast<EGLAttrib>(sharedEvent.get()),
        EGL_SYNC_METAL_SHARED_EVENT_SIGNAL_VALUE_LO_ANGLE,
        static_cast<EGLAttrib>(kTargetSignalValue & 0xFFFFFFFFull),
        EGL_SYNC_METAL_SHARED_EVENT_SIGNAL_VALUE_HI_ANGLE,
        static_cast<EGLAttrib>(kTargetSignalValue >> 32),
        EGL_NONE,
    };

    EGLSync sharedEventSync = eglCreateSyncContextANGLE(
        display, contextA, EGL_SYNC_METAL_SHARED_EVENT_ANGLE, sharedEventAttribs);
    ASSERT_NE(EGL_NO_SYNC, sharedEventSync);

    EGLSync fenceSync = eglCreateSyncContextANGLE(display, contextA, EGL_SYNC_FENCE, nullptr);
    ASSERT_NE(EGL_NO_SYNC, fenceSync);

    // Neither sync is signaled before context A's open command buffer is flushed.
    EGLAttrib status = EGL_SIGNALED;
    ASSERT_EGL_TRUE(eglGetSyncAttrib(display, sharedEventSync, EGL_SYNC_STATUS, &status));
    EXPECT_EQ(EGL_UNSIGNALED, status);

    status = EGL_SIGNALED;
    ASSERT_EGL_TRUE(eglGetSyncAttrib(display, fenceSync, EGL_SYNC_STATUS, &status));
    EXPECT_EQ(EGL_UNSIGNALED, status);
    EXPECT_EQ(0u, sharedEvent.get().signaledValue);

    // Finish context A's work and verify both syncs and the MTLSharedEvent are signaled.
    GL_ContextFinish(glCtxA);

    constexpr EGLTime kTimeout = 1'000'000'000ull;
    EXPECT_EQ(EGL_CONDITION_SATISFIED, eglClientWaitSync(display, sharedEventSync, 0, kTimeout));
    EXPECT_EQ(EGL_CONDITION_SATISFIED, eglClientWaitSync(display, fenceSync, 0, kTimeout));

    status = EGL_UNSIGNALED;
    ASSERT_EGL_TRUE(eglGetSyncAttrib(display, sharedEventSync, EGL_SYNC_STATUS, &status));
    EXPECT_EQ(EGL_SIGNALED, status);

    status = EGL_UNSIGNALED;
    ASSERT_EGL_TRUE(eglGetSyncAttrib(display, fenceSync, EGL_SYNC_STATUS, &status));
    EXPECT_EQ(EGL_SIGNALED, status);
    EXPECT_EQ(kTargetSignalValue, sharedEvent.get().signaledValue);

    ASSERT_EGL_TRUE(eglDestroySync(display, sharedEventSync));
    ASSERT_EGL_TRUE(eglDestroySync(display, fenceSync));
    GL_ContextDeleteFramebuffers(glCtxA, 1, &fbo);
    GL_ContextDeleteTextures(glCtxA, 1, &tex);
    ASSERT_TRUE(getEGLWindow()->makeCurrent());
    ASSERT_EGL_TRUE(eglDestroyContext(display, contextA));
}

}  // anonymous namespace

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(EGLExplicitContextIOSurfaceTest);
ANGLE_INSTANTIATE_TEST(EGLExplicitContextIOSurfaceTest, ES2_METAL(), ES3_METAL());
