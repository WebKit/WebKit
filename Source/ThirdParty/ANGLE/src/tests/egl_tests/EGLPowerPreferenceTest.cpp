//
// Copyright 2022 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// EGLPowerPreferenceTest.cpp:
//   Checks the implementation of EGL_ANGLE_power_preference.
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

class EGLPowerPreferenceTest : public ANGLETest<>
{
  public:
    void testSetUp() override { (void)GetSystemInfo(&mSystemInfo); }

  protected:
    auto getGpuIdParts(size_t gpuIndex) const
    {
        uint64_t deviceId = mSystemInfo.gpus[gpuIndex].systemDeviceId;
        return std::make_tuple(GetSystemDeviceIdHighPart(deviceId),
                               GetSystemDeviceIdLowPart(deviceId));
    }

    EGLDisplay getDisplay() const { return getEGLWindow()->getDisplay(); }

    SystemInfo mSystemInfo;
};

class EGLPowerPreferenceNoFixtureTest : public ANGLETest<>
{};

TEST_P(EGLPowerPreferenceTest, ForceGPUSwitch)
{
    ANGLE_SKIP_TEST_IF(!IsEGLDisplayExtensionEnabled(getDisplay(), "EGL_ANGLE_power_preference"));
    size_t lowPower   = FindLowPowerGPU(mSystemInfo);
    size_t highPower  = FindHighPowerGPU(mSystemInfo);
    size_t initialGPU = FindActiveOpenGLGPU(mSystemInfo);
    ASSERT_TRUE(lowPower == initialGPU || highPower == initialGPU);

    EGLint hi = 0;
    EGLint lo = 0;

    for (int i = 0; i < 5; ++i)
    {
        std::tie(hi, lo) = getGpuIdParts(lowPower);
        eglForceGPUSwitchANGLE(getDisplay(), hi, lo);
        EXPECT_EQ(lowPower, FindActiveOpenGLGPU(mSystemInfo));
        std::tie(hi, lo) = getGpuIdParts(highPower);
        eglForceGPUSwitchANGLE(getDisplay(), hi, lo);
        EXPECT_EQ(highPower, FindActiveOpenGLGPU(mSystemInfo));
    }
}

TEST_P(EGLPowerPreferenceTest, HandleGPUSwitchAfterForceGPUSwitch)
{
    ANGLE_SKIP_TEST_IF(!IsEGLDisplayExtensionEnabled(getDisplay(), "EGL_ANGLE_power_preference"));
    size_t initialGPU = FindActiveOpenGLGPU(mSystemInfo);
    size_t changedGPU = FindLowPowerGPU(mSystemInfo);
    // On all platforms the extension is implemented (e.g. CGL): If we start with integrated, and
    // force DGPU, we cannot eglHandleGPUSwitchANGLE() from DGPU to integrated.
    // eglHandleGPUSwitchANGLE() will switch to the "default", which will be DGPU.
    // If we start with DGPU and switch to integrated, we *can* eglHandleGPUSwitchANGLE() back
    // to the default, DGPU.
    ANGLE_SKIP_TEST_IF(initialGPU == changedGPU);

    EGLint hi = 0;
    EGLint lo = 0;
    for (int i = 0; i < 5; ++i)
    {
        std::tie(hi, lo) = getGpuIdParts(changedGPU);
        eglForceGPUSwitchANGLE(getDisplay(), hi, lo);
        ASSERT_EQ(changedGPU, FindActiveOpenGLGPU(mSystemInfo));
        eglHandleGPUSwitchANGLE(getDisplay());
        ASSERT_EQ(initialGPU, FindActiveOpenGLGPU(mSystemInfo));
    }
}

// Tests that eglReleaseHighPowerGPUANGLE() and eglReacquireHighPowerGPUANGLE() are thread-safe
// when called concurrently across multiple threads on shared and distinct contexts, alongside
// eglMakeCurrent(), context creation/destruction, and races against eglDestroyContext(),
// eglInitialize(), and eglTerminate().
TEST_P(EGLPowerPreferenceNoFixtureTest, ConcurrentReleaseAndReacquireHighPowerGPU)
{
    const EGLAttrib displayAttribs[] = {EGL_PLATFORM_ANGLE_TYPE_ANGLE, GetParam().getRenderer(),
                                        EGL_PLATFORM_ANGLE_DEVICE_TYPE_ANGLE,
                                        GetParam().getDeviceType(), EGL_NONE};
    EGLDisplay display               = eglGetPlatformDisplay(
        GetEglPlatform(), reinterpret_cast<void *>(EGL_DEFAULT_DISPLAY), displayAttribs);
    ASSERT_NE(display, EGL_NO_DISPLAY);
    ASSERT_EGL_TRUE(eglInitialize(display, nullptr, nullptr));

    const bool powerPreferenceSupported =
        IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_power_preference");
    if (!powerPreferenceSupported)
    {
        EXPECT_EGL_TRUE(eglTerminate(display));
    }
    ANGLE_SKIP_TEST_IF(!powerPreferenceSupported);
    ASSERT_NE(eglReleaseHighPowerGPUANGLE, nullptr);
    ASSERT_NE(eglReacquireHighPowerGPUANGLE, nullptr);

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
                               EGL_PBUFFER_BIT,
                               EGL_NONE};
    ASSERT_EGL_TRUE(eglChooseConfig(display, cfgAttrs, &config, 1, &numConfigs));
    ASSERT_GT(numConfigs, 0);

    const EGLint pbufferAttrs[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    EGLSurface pbuffer          = eglCreatePbufferSurface(display, config, pbufferAttrs);
    ASSERT_NE(pbuffer, EGL_NO_SURFACE);

    const EGLint highPowerCtxAttrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_POWER_PREFERENCE_ANGLE,
                                        EGL_HIGH_POWER_ANGLE, EGL_NONE};
    const EGLint lowPowerCtxAttrs[]  = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};

    constexpr int kNumThreads = 4;
    constexpr int kLoops      = 16;

    EGLContext sharedCtx = eglCreateContext(display, config, EGL_NO_CONTEXT, highPowerCtxAttrs);
    ASSERT_NE(sharedCtx, EGL_NO_CONTEXT);

    EGLContext lowPowerCtx = eglCreateContext(display, config, EGL_NO_CONTEXT, lowPowerCtxAttrs);
    ASSERT_NE(lowPowerCtx, EGL_NO_CONTEXT);

    EGLContext mainCtx = eglCreateContext(display, config, EGL_NO_CONTEXT, highPowerCtxAttrs);
    ASSERT_NE(mainCtx, EGL_NO_CONTEXT);

    EGLContext destroyRaceCtx =
        eglCreateContext(display, config, EGL_NO_CONTEXT, highPowerCtxAttrs);
    ASSERT_NE(destroyRaceCtx, EGL_NO_CONTEXT);

    std::vector<EGLContext> perThreadCtxs(kNumThreads, EGL_NO_CONTEXT);
    for (int t = 0; t < kNumThreads; ++t)
    {
        perThreadCtxs[t] = eglCreateContext(display, config, EGL_NO_CONTEXT, highPowerCtxAttrs);
        ASSERT_NE(perThreadCtxs[t], EGL_NO_CONTEXT);
    }

    std::atomic<int> phase1Done(0);
    std::atomic<int> phase2Entered(0);
    std::atomic<bool> startPhase2(false);
    std::atomic<bool> finishPhase2(false);
    std::atomic<int> phase2Done(0);
    std::atomic<bool> startPhase3(false);
    std::atomic<int> phase3Entered(0);
    std::atomic<bool> stop(false);

    std::vector<std::thread> threads;
    threads.reserve(kNumThreads);

    for (int t = 0; t < kNumThreads; ++t)
    {
        threads.emplace_back([&, t]() {
            // Phase 1: steady-state concurrent release/reacquire on shared, per-thread, and
            // low-power contexts while the main thread calls eglMakeCurrent(), renders, and
            // creates/destroys contexts.
            for (int i = 0; i < kLoops; ++i)
            {
                eglReleaseHighPowerGPUANGLE(display, sharedCtx);
                EXPECT_EGL_SUCCESS();
                eglReacquireHighPowerGPUANGLE(display, sharedCtx);
                EXPECT_EGL_SUCCESS();

                eglReleaseHighPowerGPUANGLE(display, perThreadCtxs[t]);
                EXPECT_EGL_SUCCESS();
                eglReacquireHighPowerGPUANGLE(display, perThreadCtxs[t]);
                EXPECT_EGL_SUCCESS();

                eglReleaseHighPowerGPUANGLE(display, lowPowerCtx);
                EXPECT_EGL_SUCCESS();
                eglReacquireHighPowerGPUANGLE(display, lowPowerCtx);
                EXPECT_EGL_SUCCESS();

                eglReleaseHighPowerGPUANGLE(display, mainCtx);
                EXPECT_EGL_SUCCESS();
                eglReacquireHighPowerGPUANGLE(display, mainCtx);
                EXPECT_EGL_SUCCESS();
            }

            if (t == 0)
            {
                eglReleaseHighPowerGPUANGLE(EGL_NO_DISPLAY, sharedCtx);
                EXPECT_EGL_ERROR(EGL_BAD_DISPLAY);
                eglReacquireHighPowerGPUANGLE(EGL_NO_DISPLAY, sharedCtx);
                EXPECT_EGL_ERROR(EGL_BAD_DISPLAY);
                eglReleaseHighPowerGPUANGLE(display, EGL_NO_CONTEXT);
                EXPECT_EGL_ERROR(EGL_BAD_CONTEXT);
                eglReacquireHighPowerGPUANGLE(display, EGL_NO_CONTEXT);
                EXPECT_EGL_ERROR(EGL_BAD_CONTEXT);
            }

            phase1Done.fetch_add(1, std::memory_order_release);

            while (!startPhase2.load(std::memory_order_acquire))
            {
                std::this_thread::yield();
            }

            // Phase 2: race release/reacquire against eglDestroyContext() on the same context.
            phase2Entered.fetch_add(1, std::memory_order_release);
            while (!finishPhase2.load(std::memory_order_acquire))
            {
                eglReleaseHighPowerGPUANGLE(display, destroyRaceCtx);
                EGLint err = eglGetError();
                EXPECT_TRUE(err == EGL_SUCCESS || err == EGL_BAD_CONTEXT)
                    << "Unexpected EGL error in release during destroy race: 0x" << std::hex << err;

                eglReacquireHighPowerGPUANGLE(display, destroyRaceCtx);
                err = eglGetError();
                EXPECT_TRUE(err == EGL_SUCCESS || err == EGL_BAD_CONTEXT)
                    << "Unexpected EGL error in reacquire during destroy race: 0x" << std::hex
                    << err;

                std::this_thread::yield();
            }

            phase2Done.fetch_add(1, std::memory_order_release);

            while (!startPhase3.load(std::memory_order_acquire))
            {
                std::this_thread::yield();
            }

            // Phase 3: race release/reacquire against redundant eglInitialize() and
            // eglTerminate().
            phase3Entered.fetch_add(1, std::memory_order_release);
            while (!stop.load(std::memory_order_acquire))
            {
                eglReleaseHighPowerGPUANGLE(display, sharedCtx);
                EGLint err = eglGetError();
                EXPECT_TRUE(err == EGL_SUCCESS || err == EGL_NOT_INITIALIZED)
                    << "Unexpected EGL error in release during terminate race: 0x" << std::hex
                    << err;

                eglReacquireHighPowerGPUANGLE(display, sharedCtx);
                err = eglGetError();
                EXPECT_TRUE(err == EGL_SUCCESS || err == EGL_NOT_INITIALIZED)
                    << "Unexpected EGL error in reacquire during terminate race: 0x" << std::hex
                    << err;

                std::this_thread::yield();
            }

            EXPECT_EGL_TRUE(eglReleaseThread());
        });
    }

    // Main thread work during Phase 1: exercise eglMakeCurrent() (which checks discrete GPU status
    // on CGL), rendering, and concurrent high-power context creation/destruction.
    for (int i = 0; i < kLoops; ++i)
    {
        EXPECT_EGL_TRUE(eglMakeCurrent(display, pbuffer, pbuffer, mainCtx));
        glClearColor(static_cast<GLfloat>(i & 1), 0.5f, 0.25f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glFlush();
        EXPECT_GL_NO_ERROR();
        EXPECT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));

        eglReleaseHighPowerGPUANGLE(display, mainCtx);
        EXPECT_EGL_SUCCESS();
        eglReacquireHighPowerGPUANGLE(display, mainCtx);
        EXPECT_EGL_SUCCESS();

        EGLContext tempCtx = eglCreateContext(display, config, EGL_NO_CONTEXT, highPowerCtxAttrs);
        EXPECT_NE(tempCtx, EGL_NO_CONTEXT);
        if (tempCtx != EGL_NO_CONTEXT)
        {
            EXPECT_EGL_TRUE(eglDestroyContext(display, tempCtx));
        }
    }

    while (phase1Done.load(std::memory_order_acquire) < kNumThreads)
    {
        std::this_thread::yield();
    }

    // Tear down contexts that aren't needed for Phases 2 and 3.
    EXPECT_EGL_TRUE(eglDestroyContext(display, mainCtx));
    EXPECT_EGL_TRUE(eglDestroyContext(display, lowPowerCtx));
    for (EGLContext ctx : perThreadCtxs)
    {
        EXPECT_EGL_TRUE(eglDestroyContext(display, ctx));
    }
    EXPECT_EGL_TRUE(eglDestroySurface(display, pbuffer));

    // Phase 2: destroy destroyRaceCtx while workers call release/reacquire on it.
    startPhase2.store(true, std::memory_order_release);
    while (phase2Entered.load(std::memory_order_acquire) < kNumThreads)
    {
        std::this_thread::yield();
    }
    EXPECT_EGL_TRUE(eglDestroyContext(display, destroyRaceCtx));
    finishPhase2.store(true, std::memory_order_release);
    while (phase2Done.load(std::memory_order_acquire) < kNumThreads)
    {
        std::this_thread::yield();
    }

    // Phase 3: redundant eglInitialize() and eglTerminate() while workers call release/reacquire
    // on sharedCtx (which is not current on any thread, so eglTerminate() terminates immediately).
    startPhase3.store(true, std::memory_order_release);
    while (phase3Entered.load(std::memory_order_acquire) < kNumThreads)
    {
        std::this_thread::yield();
    }
    EXPECT_EGL_TRUE(eglInitialize(display, nullptr, nullptr));
    EXPECT_EGL_TRUE(eglTerminate(display));

    stop.store(true, std::memory_order_release);
    for (std::thread &thread : threads)
    {
        thread.join();
    }

    // Calling on a terminated display must fail with EGL_NOT_INITIALIZED.
    eglReleaseHighPowerGPUANGLE(display, sharedCtx);
    EXPECT_EGL_ERROR(EGL_NOT_INITIALIZED);
    eglReacquireHighPowerGPUANGLE(display, sharedCtx);
    EXPECT_EGL_ERROR(EGL_NOT_INITIALIZED);
}

// Tests that eglHandleGPUSwitchANGLE() and eglForceGPUSwitchANGLE() are thread-safe when called
// concurrently across multiple threads alongside eglQueryString(EGL_VENDOR),
// eglWaitUntilWorkScheduledANGLE(), glGetString(GL_VENDOR/GL_RENDERER), rendering,
// eglMakeCurrent(), context creation/destruction, and races against eglInitialize() and
// eglTerminate().
TEST_P(EGLPowerPreferenceNoFixtureTest, ConcurrentHandleAndForceGPUSwitch)
{
    const EGLAttrib displayAttribs[] = {EGL_PLATFORM_ANGLE_TYPE_ANGLE, GetParam().getRenderer(),
                                        EGL_PLATFORM_ANGLE_DEVICE_TYPE_ANGLE,
                                        GetParam().getDeviceType(), EGL_NONE};
    EGLDisplay display               = eglGetPlatformDisplay(
        GetEglPlatform(), reinterpret_cast<void *>(EGL_DEFAULT_DISPLAY), displayAttribs);
    ASSERT_NE(display, EGL_NO_DISPLAY);
    ASSERT_EGL_TRUE(eglInitialize(display, nullptr, nullptr));

    const bool powerPreferenceSupported =
        IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_power_preference");
    if (!powerPreferenceSupported)
    {
        EXPECT_EGL_TRUE(eglTerminate(display));
    }
    ANGLE_SKIP_TEST_IF(!powerPreferenceSupported);
    ASSERT_NE(eglHandleGPUSwitchANGLE, nullptr);
    ASSERT_NE(eglForceGPUSwitchANGLE, nullptr);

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
                               EGL_PBUFFER_BIT,
                               EGL_NONE};
    ASSERT_EGL_TRUE(eglChooseConfig(display, cfgAttrs, &config, 1, &numConfigs));
    ASSERT_GT(numConfigs, 0);

    const EGLint pbufferAttrs[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    EGLSurface pbuffer          = eglCreatePbufferSurface(display, config, pbufferAttrs);
    ASSERT_NE(pbuffer, EGL_NO_SURFACE);

    const EGLint ctxAttrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLContext mainCtx      = eglCreateContext(display, config, EGL_NO_CONTEXT, ctxAttrs);
    ASSERT_NE(mainCtx, EGL_NO_CONTEXT);
    EGLContext bgCtx = eglCreateContext(display, config, EGL_NO_CONTEXT, ctxAttrs);
    ASSERT_NE(bgCtx, EGL_NO_CONTEXT);

    SystemInfo systemInfo;
    (void)GetSystemInfo(&systemInfo);
    ASSERT_GE(systemInfo.gpus.size(), 2u);
    uint64_t lowID  = systemInfo.gpus[FindLowPowerGPU(systemInfo)].systemDeviceId;
    uint64_t highID = systemInfo.gpus[FindHighPowerGPU(systemInfo)].systemDeviceId;
    EGLint lowHi    = GetSystemDeviceIdHighPart(lowID);
    EGLint lowLo    = GetSystemDeviceIdLowPart(lowID);
    EGLint highHi   = GetSystemDeviceIdHighPart(highID);
    EGLint highLo   = GetSystemDeviceIdLowPart(highID);

#if !defined(EGL_EGLEXT_PROTOTYPES) || !EGL_EGLEXT_PROTOTYPES
    const bool waitUntilWorkScheduledSupported =
        IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_wait_until_work_scheduled") &&
        eglWaitUntilWorkScheduledANGLE != nullptr;
#else
    const bool waitUntilWorkScheduledSupported =
        IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_wait_until_work_scheduled");
#endif

    constexpr int kNumThreads = 4;
    constexpr int kLoops      = 8;

    std::atomic<int> readyForTerminate(0);
    std::atomic<bool> stop(false);
    std::vector<std::thread> threads;
    threads.reserve(kNumThreads);

    for (int t = 0; t < kNumThreads; ++t)
    {
        threads.emplace_back([&, t]() {
            // Phase 1: steady-state concurrent GPU switch calls, vendor string queries, and
            // work-scheduled waits while the main thread renders and creates/destroys contexts.
            for (int i = 0; i < kLoops; ++i)
            {
                const bool useHighPower = ((t + i) & 1) != 0;
                eglForceGPUSwitchANGLE(display, useHighPower ? highHi : lowHi,
                                       useHighPower ? highLo : lowLo);
                EXPECT_EGL_SUCCESS();

                eglHandleGPUSwitchANGLE(display);
                EXPECT_EGL_SUCCESS();

                const char *vendor = eglQueryString(display, EGL_VENDOR);
                EXPECT_NE(vendor, nullptr);
                EXPECT_EGL_SUCCESS();

                if (waitUntilWorkScheduledSupported)
                {
                    eglWaitUntilWorkScheduledANGLE(display);
                    EXPECT_EGL_SUCCESS();
                }
            }

            if (t == 0)
            {
                eglHandleGPUSwitchANGLE(EGL_NO_DISPLAY);
                EXPECT_EGL_ERROR(EGL_BAD_DISPLAY);
                eglForceGPUSwitchANGLE(EGL_NO_DISPLAY, 0, 0);
                EXPECT_EGL_ERROR(EGL_BAD_DISPLAY);
            }

            readyForTerminate.fetch_add(1, std::memory_order_release);

            // Phase 2: race GPU switch calls against context teardown, redundant eglInitialize(),
            // and eglTerminate().
            while (!stop.load(std::memory_order_acquire))
            {
                eglHandleGPUSwitchANGLE(display);
                EGLint err = eglGetError();
                EXPECT_TRUE(err == EGL_SUCCESS || err == EGL_NOT_INITIALIZED)
                    << "Unexpected EGL error in handleGPUSwitch: 0x" << std::hex << err;

                eglForceGPUSwitchANGLE(display, highHi, highLo);
                err = eglGetError();
                EXPECT_TRUE(err == EGL_SUCCESS || err == EGL_NOT_INITIALIZED)
                    << "Unexpected EGL error in forceGPUSwitch: 0x" << std::hex << err;

                std::this_thread::yield();
            }

            EXPECT_EGL_TRUE(eglReleaseThread());
        });
    }

    for (int i = 0; i < kLoops; ++i)
    {
        EXPECT_EGL_TRUE(eglMakeCurrent(display, pbuffer, pbuffer, mainCtx));
        EXPECT_NE(glGetString(GL_VENDOR), nullptr);
        EXPECT_NE(glGetString(GL_RENDERER), nullptr);
        glClearColor(static_cast<GLfloat>(i & 1), 0.5f, 0.25f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glFlush();
        EXPECT_GL_NO_ERROR();
        EXPECT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));

        // Exercise first-time context makeCurrent (string initialization) and destruction
        // concurrently with GPU switch calls.
        EGLContext tempCtx = eglCreateContext(display, config, EGL_NO_CONTEXT, ctxAttrs);
        EXPECT_NE(tempCtx, EGL_NO_CONTEXT);
        if (tempCtx != EGL_NO_CONTEXT)
        {
            EXPECT_EGL_TRUE(eglMakeCurrent(display, pbuffer, pbuffer, tempCtx));
            EXPECT_NE(glGetString(GL_VENDOR), nullptr);
            EXPECT_NE(glGetString(GL_RENDERER), nullptr);
            EXPECT_GL_NO_ERROR();
            EXPECT_EGL_TRUE(
                eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
            EXPECT_EGL_TRUE(eglDestroyContext(display, tempCtx));
        }
    }

    while (readyForTerminate.load(std::memory_order_acquire) < kNumThreads)
    {
        std::this_thread::yield();
    }

    EXPECT_EGL_TRUE(eglDestroyContext(display, bgCtx));
    EXPECT_EGL_TRUE(eglDestroyContext(display, mainCtx));
    EXPECT_EGL_TRUE(eglDestroySurface(display, pbuffer));

    EXPECT_EGL_TRUE(eglInitialize(display, nullptr, nullptr));
    EXPECT_EGL_TRUE(eglTerminate(display));

    stop.store(true, std::memory_order_release);
    for (std::thread &thread : threads)
    {
        thread.join();
    }

    // Calling on a terminated display must fail with EGL_NOT_INITIALIZED.
    eglHandleGPUSwitchANGLE(display);
    EXPECT_EGL_ERROR(EGL_NOT_INITIALIZED);
    eglForceGPUSwitchANGLE(display, 0, 0);
    EXPECT_EGL_ERROR(EGL_NOT_INITIALIZED);
}

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(EGLPowerPreferenceTest);
ANGLE_INSTANTIATE_TEST(EGLPowerPreferenceTest, ES2_OPENGL(), ES3_OPENGL());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(EGLPowerPreferenceNoFixtureTest);
ANGLE_INSTANTIATE_TEST(EGLPowerPreferenceNoFixtureTest, WithNoFixture(ES2_OPENGL()));
