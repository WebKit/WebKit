//
// Copyright 2022 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// EGLWaitUntilWorkScheduledTest.cpp:
//   Checks the implementation of EGL_ANGLE_wait_until_work_scheduled.
//

#include <gtest/gtest.h>
#include <atomic>
#include <thread>
#include <tuple>
#include <vector>

#include "common/debug.h"
#include "common/string_utils.h"
#include "gpu_info_util/SystemInfo.h"
#include "test_utils/ANGLETest.h"
#include "test_utils/angle_test_platform.h"
#include "test_utils/system_info_util.h"
#include "util/OSWindow.h"

using namespace angle;

class EGLWaitUntilWorkScheduledTest : public ANGLETest<>
{
  public:
    void testSetUp() override { (void)GetSystemInfo(&mSystemInfo); }

  protected:
    EGLDisplay getDisplay() const { return getEGLWindow()->getDisplay(); }

    SystemInfo mSystemInfo;
};

class EGLWaitUntilWorkScheduledNoFixtureTest : public ANGLETest<>
{};

// Test if EGL_ANGLE_wait_until_work_scheduled is enabled that we can call
// eglWaitUntilWorkScheduledANGLE.
TEST_P(EGLWaitUntilWorkScheduledTest, WaitUntilWorkScheduled)
{
    ANGLE_SKIP_TEST_IF(
        !IsEGLDisplayExtensionEnabled(getDisplay(), "EGL_ANGLE_wait_until_work_scheduled"));

    // We're not checking anything except that the function can be called.
    eglWaitUntilWorkScheduledANGLE(getDisplay());
}

// Tests that eglWaitUntilWorkScheduledANGLE() is thread-safe when called concurrently across
// multiple threads alongside active context work, context creation/destruction, and races against
// eglInitialize() and eglTerminate().
TEST_P(EGLWaitUntilWorkScheduledNoFixtureTest, ConcurrentWaitUntilWorkScheduled)
{
    const EGLAttrib displayAttribs[] = {EGL_PLATFORM_ANGLE_TYPE_ANGLE, GetParam().getRenderer(),
                                        EGL_PLATFORM_ANGLE_DEVICE_TYPE_ANGLE,
                                        GetParam().getDeviceType(), EGL_NONE};
    EGLDisplay display               = eglGetPlatformDisplay(
        GetEglPlatform(), reinterpret_cast<void *>(EGL_DEFAULT_DISPLAY), displayAttribs);
    ASSERT_NE(display, EGL_NO_DISPLAY);
    ASSERT_EGL_TRUE(eglInitialize(display, nullptr, nullptr));

    const bool extensionSupported =
        IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_wait_until_work_scheduled") &&
        IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context");
    if (!extensionSupported)
    {
        EXPECT_EGL_TRUE(eglTerminate(display));
    }
    ANGLE_SKIP_TEST_IF(!extensionSupported);
    ASSERT_NE(eglWaitUntilWorkScheduledANGLE, nullptr);

    EGLint numConfigs       = 0;
    EGLConfig config        = nullptr;
    const EGLint cfgAttrs[] = {EGL_RED_SIZE,
                               8,
                               EGL_GREEN_SIZE,
                               8,
                               EGL_BLUE_SIZE,
                               8,
                               EGL_ALPHA_SIZE,
                               8,
                               EGL_RENDERABLE_TYPE,
                               EGL_OPENGL_ES2_BIT,
                               EGL_SURFACE_TYPE,
                               EGL_PBUFFER_BIT | EGL_WINDOW_BIT,
                               EGL_NONE};
    ASSERT_EGL_TRUE(eglChooseConfig(display, cfgAttrs, &config, 1, &numConfigs));
    ASSERT_GT(numConfigs, 0);

    const EGLint ctxAttrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLContext ctx1         = eglCreateContext(display, config, EGL_NO_CONTEXT, ctxAttrs);
    ASSERT_NE(ctx1, EGL_NO_CONTEXT);
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx1));

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE, glCheckFramebufferStatus(GL_FRAMEBUFFER));

    constexpr int kNumThreads = 4;
    constexpr int kLoops      = 8;

    std::atomic<int> readyForTerminate(0);
    std::atomic<bool> stop(false);
    std::vector<std::thread> threads;
    threads.reserve(kNumThreads);

    for (int t = 0; t < kNumThreads; ++t)
    {
        threads.emplace_back([&, t]() {
            // Phase 1: steady-state concurrent calls while the main thread renders and
            // creates/destroys contexts.
            for (int i = 0; i < kLoops; ++i)
            {
                eglWaitUntilWorkScheduledANGLE(display);
                EXPECT_EGL_SUCCESS();
            }

            if (t == 0)
            {
                eglWaitUntilWorkScheduledANGLE(EGL_NO_DISPLAY);
                EXPECT_EGL_ERROR(EGL_BAD_DISPLAY);
            }

            readyForTerminate.fetch_add(1, std::memory_order_release);

            // Phase 2: race eglWaitUntilWorkScheduledANGLE() against context teardown, redundant
            // eglInitialize(), and eglTerminate().
            while (!stop.load(std::memory_order_acquire))
            {
                eglWaitUntilWorkScheduledANGLE(display);
                EGLint err = eglGetError();
                EXPECT_TRUE(err == EGL_SUCCESS || err == EGL_NOT_INITIALIZED)
                    << "Unexpected EGL error: 0x" << std::hex << err;
                std::this_thread::yield();
            }

            EXPECT_EGL_TRUE(eglReleaseThread());
        });
    }

    for (int i = 0; i < kLoops; ++i)
    {
        glClearColor(static_cast<GLfloat>(i & 1), 0.5f, 0.25f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        if ((i % 2) == 0)
        {
            glFlush();
        }

        // Exercise concurrent context creation and destruction while workers call
        // eglWaitUntilWorkScheduledANGLE().
        EGLContext tempCtx = eglCreateContext(display, config, EGL_NO_CONTEXT, ctxAttrs);
        EXPECT_NE(tempCtx, EGL_NO_CONTEXT);
        if (tempCtx != EGL_NO_CONTEXT)
        {
            EXPECT_EGL_TRUE(eglDestroyContext(display, tempCtx));
        }
    }

    while (readyForTerminate.load(std::memory_order_acquire) < kNumThreads)
    {
        std::this_thread::yield();
    }

    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    EXPECT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
    EXPECT_EGL_TRUE(eglDestroyContext(display, ctx1));

    // Redundant eglInitialize() and eglTerminate() while workers are still calling
    // eglWaitUntilWorkScheduledANGLE().
    EXPECT_EGL_TRUE(eglInitialize(display, nullptr, nullptr));
    EXPECT_EGL_TRUE(eglTerminate(display));

    stop.store(true, std::memory_order_release);
    for (std::thread &thread : threads)
    {
        thread.join();
    }

    // Calling on a terminated display must fail with EGL_NOT_INITIALIZED.
    eglWaitUntilWorkScheduledANGLE(display);
    EXPECT_EGL_ERROR(EGL_NOT_INITIALIZED);
}

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(EGLWaitUntilWorkScheduledTest);
ANGLE_INSTANTIATE_TEST(EGLWaitUntilWorkScheduledTest,
                       ES2_METAL(),
                       ES3_METAL(),
                       ES2_WEBGPU(),
                       ES3_WEBGPU(),
                       ES2_OPENGL(),
                       ES3_OPENGL());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(EGLWaitUntilWorkScheduledNoFixtureTest);
ANGLE_INSTANTIATE_TEST(EGLWaitUntilWorkScheduledNoFixtureTest,
                       WithNoFixture(ES2_METAL()),
                       WithNoFixture(ES2_OPENGL()));
