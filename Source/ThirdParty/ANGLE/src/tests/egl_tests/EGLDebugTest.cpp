//
// Copyright 2018 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// EGLDebugTest.cpp:
//   Tests of EGL_KHR_debug extension

#include <gtest/gtest.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include "test_utils/ANGLETest.h"
#include "test_utils/angle_test_configs.h"
#include "test_utils/gl_raii.h"
#include "util/EGLWindow.h"

namespace angle
{
class EGLDebugTest : public ANGLETest<>
{
  protected:
    void testTearDown() override { eglDebugMessageControlKHR(nullptr, nullptr); }

    bool hasExtension() const { return IsEGLClientExtensionEnabled("EGL_KHR_debug"); }

    static void EGLAPIENTRY StubCallback(EGLenum error,
                                         const char *command,
                                         EGLint messageType,
                                         EGLLabelKHR threadLabel,
                                         EGLLabelKHR objectLabel,
                                         const char *message)
    {}

    static void EGLAPIENTRY CheckBadBindAPIError(EGLenum error,
                                                 const char *command,
                                                 EGLint messageType,
                                                 EGLLabelKHR threadLabel,
                                                 EGLLabelKHR objectLabel,
                                                 const char *message)
    {
        EXPECT_STREQ("eglBindAPI", command);
        ASSERT_EGLENUM_EQ(EGL_BAD_PARAMETER, error);
        EXPECT_STREQ("Thread", static_cast<const char *>(threadLabel));
    }

    static void EGLAPIENTRY ConcurrentCallback(EGLenum error,
                                               const char *command,
                                               EGLint messageType,
                                               EGLLabelKHR threadLabel,
                                               EGLLabelKHR objectLabel,
                                               const char *message)
    {
        if (error != EGL_BAD_PARAMETER)
        {
            sSawUnexpectedCallbackArgs.store(true, std::memory_order_relaxed);
        }
    }

    static void EGLAPIENTRY ReentrantQueryCallback(EGLenum error,
                                                   const char *command,
                                                   EGLint messageType,
                                                   EGLLabelKHR threadLabel,
                                                   EGLLabelKHR objectLabel,
                                                   const char *message)
    {
        EGLAttrib enabled = EGL_FALSE;
        if (eglQueryDebugKHR(EGL_DEBUG_MSG_ERROR_KHR, &enabled) == EGL_TRUE && enabled == EGL_TRUE)
        {
            sReentrantQuerySucceeded.store(true, std::memory_order_relaxed);
        }
    }

    static std::atomic<bool> sSawUnexpectedCallbackArgs;
    static std::atomic<bool> sReentrantQuerySucceeded;

    static EGLDEBUGPROCKHR EGLAttribToDebugCallback(EGLAttrib attrib)
    {
        return reinterpret_cast<EGLDEBUGPROCKHR>(static_cast<uintptr_t>(attrib));
    }

    static EGLAttrib DebugCallbackToEGLAttrib(EGLDEBUGPROCKHR callback)
    {
        return static_cast<EGLAttrib>(reinterpret_cast<intptr_t>(callback));
    }
};

std::atomic<bool> EGLDebugTest::sSawUnexpectedCallbackArgs{false};
std::atomic<bool> EGLDebugTest::sReentrantQuerySucceeded{false};

// Test that the extension is always available (it is implemented in ANGLE's frontend).
TEST_P(EGLDebugTest, ExtensionAlwaysAvailable)
{
    ASSERT_TRUE(hasExtension());
}

// Check that the default message filters and callbacks are correct
TEST_P(EGLDebugTest, DefaultParameters)
{
    ANGLE_SKIP_TEST_IF(!hasExtension());

    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS), eglDebugMessageControlKHR(nullptr, nullptr));

    EGLAttrib result = 0;

    EXPECT_EGL_TRUE(eglQueryDebugKHR(EGL_DEBUG_MSG_ERROR_KHR, &result));
    EXPECT_EGL_TRUE(result);

    EXPECT_EGL_TRUE(eglQueryDebugKHR(EGL_DEBUG_MSG_WARN_KHR, &result));
    EXPECT_EGL_FALSE(result);

    EXPECT_EGL_TRUE(eglQueryDebugKHR(EGL_DEBUG_MSG_INFO_KHR, &result));
    EXPECT_EGL_FALSE(result);

    EXPECT_EGL_TRUE(eglQueryDebugKHR(EGL_DEBUG_CALLBACK_KHR, &result));
    EXPECT_EQ(nullptr, EGLAttribToDebugCallback(result));
}

// Check that the message control and callback parameters can be set and then queried back
TEST_P(EGLDebugTest, SetMessageControl)
{
    ANGLE_SKIP_TEST_IF(!hasExtension());

    EGLAttrib controls[] = {
        EGL_DEBUG_MSG_CRITICAL_KHR,
        EGL_FALSE,
        // EGL_DEBUG_MSG_ERROR_KHR left unset
        EGL_DEBUG_MSG_WARN_KHR,
        EGL_TRUE,
        EGL_DEBUG_MSG_INFO_KHR,
        EGL_FALSE,
        EGL_NONE,
        EGL_NONE,
    };

    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS), eglDebugMessageControlKHR(&StubCallback, controls));

    EGLAttrib result = 0;

    EXPECT_EGL_TRUE(eglQueryDebugKHR(EGL_DEBUG_MSG_CRITICAL_KHR, &result));
    EXPECT_EGL_FALSE(result);

    EXPECT_EGL_TRUE(eglQueryDebugKHR(EGL_DEBUG_MSG_ERROR_KHR, &result));
    EXPECT_EGL_TRUE(result);

    EXPECT_EGL_TRUE(eglQueryDebugKHR(EGL_DEBUG_MSG_WARN_KHR, &result));
    EXPECT_EGL_TRUE(result);

    EXPECT_EGL_TRUE(eglQueryDebugKHR(EGL_DEBUG_MSG_INFO_KHR, &result));
    EXPECT_EGL_FALSE(result);

    EXPECT_EGL_TRUE(eglQueryDebugKHR(EGL_DEBUG_CALLBACK_KHR, &result));
    EXPECT_EQ(DebugCallbackToEGLAttrib(&StubCallback), result);
}

// Set a thread label and then trigger a callback to verify the callback parameters are correct
TEST_P(EGLDebugTest, CorrectCallbackParameters)
{
    ANGLE_SKIP_TEST_IF(!hasExtension());

    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS), eglDebugMessageControlKHR(nullptr, nullptr));

    EXPECT_EQ(EGL_SUCCESS, eglLabelObjectKHR(EGL_NO_DISPLAY, EGL_OBJECT_THREAD_KHR, nullptr,
                                             const_cast<char *>("Thread")));

    // Enable all messages
    EGLAttrib controls[] = {
        EGL_DEBUG_MSG_CRITICAL_KHR,
        EGL_TRUE,
        EGL_DEBUG_MSG_ERROR_KHR,
        EGL_TRUE,
        EGL_DEBUG_MSG_WARN_KHR,
        EGL_TRUE,
        EGL_DEBUG_MSG_INFO_KHR,
        EGL_TRUE,
        EGL_NONE,
        EGL_NONE,
    };

    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
              eglDebugMessageControlKHR(&CheckBadBindAPIError, controls));

    // Generate an error and trigger the callback
    EXPECT_EGL_FALSE(eglBindAPI(0xBADDBADD));
}

// Test that labels can be set and that errors are generated if the wrong object type is used
TEST_P(EGLDebugTest, SetLabel)
{
    ANGLE_SKIP_TEST_IF(!hasExtension());

    EGLDisplay display = getEGLWindow()->getDisplay();
    EGLSurface surface = getEGLWindow()->getSurface();

    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS), eglDebugMessageControlKHR(nullptr, nullptr));

    // Display display and object must be equal when setting a display label
    EXPECT_EQ(
        static_cast<EGLint>(EGL_SUCCESS),
        eglLabelObjectKHR(display, EGL_OBJECT_DISPLAY_KHR, display, const_cast<char *>("Display")));
    EXPECT_NE(static_cast<EGLint>(EGL_SUCCESS),
              eglLabelObjectKHR(nullptr, EGL_OBJECT_DISPLAY_KHR, getEGLWindow()->getDisplay(),
                                const_cast<char *>("Display")));

    //  Set a surface label
    EXPECT_EQ(
        static_cast<EGLint>(EGL_SUCCESS),
        eglLabelObjectKHR(display, EGL_OBJECT_SURFACE_KHR, surface, const_cast<char *>("Surface")));
    EXPECT_EGL_ERROR(EGL_SUCCESS);

    // Provide a surface but use an image label type
    EXPECT_EQ(
        static_cast<EGLint>(EGL_BAD_PARAMETER),
        eglLabelObjectKHR(display, EGL_OBJECT_IMAGE_KHR, surface, const_cast<char *>("Image")));
    EXPECT_EGL_ERROR(EGL_BAD_PARAMETER);
}

// Test that labels can be set on contexts, images and syncs, and that errors are generated for
// invalid objects of these types and for streams.
TEST_P(EGLDebugTest, SetLabelOnContextImageSyncAndStream)
{
    ANGLE_SKIP_TEST_IF(!hasExtension());

    EGLDisplay display         = getEGLWindow()->getDisplay();
    EGLContext context         = getEGLWindow()->getContext();
    EGLLabelKHR label          = const_cast<char *>("Label");
    EGLObjectKHR invalidObject = reinterpret_cast<EGLObjectKHR>(static_cast<uintptr_t>(0xBAD));

    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS), eglDebugMessageControlKHR(nullptr, nullptr));

    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
              eglLabelObjectKHR(display, EGL_OBJECT_CONTEXT_KHR, context, label));
    EXPECT_EQ(static_cast<EGLint>(EGL_BAD_CONTEXT),
              eglLabelObjectKHR(display, EGL_OBJECT_CONTEXT_KHR, invalidObject, label));

    if (IsEGLDisplayExtensionEnabled(display, "EGL_KHR_gl_texture_2D_image"))
    {
        GLTexture texture;
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        EGLImageKHR image = eglCreateImageKHR(
            display, context, EGL_GL_TEXTURE_2D_KHR,
            reinterpret_cast<EGLClientBuffer>(static_cast<uintptr_t>(texture.get())), nullptr);
        ASSERT_NE(image, EGL_NO_IMAGE_KHR);
        EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
                  eglLabelObjectKHR(display, EGL_OBJECT_IMAGE_KHR, image, label));
        EXPECT_EGL_TRUE(eglDestroyImageKHR(display, image));
        EXPECT_EQ(static_cast<EGLint>(EGL_BAD_PARAMETER),
                  eglLabelObjectKHR(display, EGL_OBJECT_IMAGE_KHR, image, label));
    }

    if (IsEGLDisplayExtensionEnabled(display, "EGL_KHR_fence_sync"))
    {
        EGLSyncKHR sync = eglCreateSyncKHR(display, EGL_SYNC_FENCE_KHR, nullptr);
        ASSERT_NE(sync, EGL_NO_SYNC_KHR);
        EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
                  eglLabelObjectKHR(display, EGL_OBJECT_SYNC_KHR, sync, label));
        EXPECT_EGL_TRUE(eglDestroySyncKHR(display, sync));
        EXPECT_EQ(static_cast<EGLint>(EGL_BAD_PARAMETER),
                  eglLabelObjectKHR(display, EGL_OBJECT_SYNC_KHR, sync, label));
    }

    // |invalidObject| is not a stream, so this fails even if EGL_KHR_stream is supported.
    const EGLint expectedStreamError = IsEGLDisplayExtensionEnabled(display, "EGL_KHR_stream")
                                           ? EGL_BAD_STREAM_KHR
                                           : EGL_BAD_ACCESS;
    EXPECT_EQ(expectedStreamError,
              eglLabelObjectKHR(display, EGL_OBJECT_STREAM_KHR, invalidObject, label));
}

// Test that concurrent EGL errors, eglDebugMessageControlKHR(), and eglQueryDebugKHR() do not race
// or deadlock.
TEST_P(EGLDebugTest, ConcurrentDebugMessageControlAndErrors)
{
    ANGLE_SKIP_TEST_IF(!hasExtension());

    sSawUnexpectedCallbackArgs.store(false, std::memory_order_relaxed);
    sReentrantQuerySucceeded.store(false, std::memory_order_relaxed);

    EGLDisplay display = getEGLWindow()->getDisplay();

    constexpr size_t kWorkerCount = 2;
    constexpr size_t kIterations  = 8;

    std::mutex startMutex;
    std::condition_variable startCondVar;
    size_t readyCount = 0;
    bool go           = false;

    std::vector<std::thread> workers;
    workers.reserve(kWorkerCount);
    for (size_t w = 0; w < kWorkerCount; ++w)
    {
        workers.emplace_back([&]() {
            {
                std::unique_lock<std::mutex> lock(startMutex);
                ++readyCount;
                startCondVar.notify_all();
                startCondVar.wait(lock, [&]() { return go; });
            }

            for (size_t i = 0; i < kIterations; ++i)
            {
                // eglQueryString uses ThreadSafeDisplay without taking the global or display lock,
                // so validation errors exercise Thread::setError() and egl::Debug::insertMessage()
                // concurrently with eglDebugMessageControlKHR() and eglQueryDebugKHR().
                EXPECT_EQ(nullptr, eglQueryString(display, 0xBAD));
                EXPECT_EQ(EGL_BAD_PARAMETER, eglGetError());
            }
        });
    }

    {
        std::unique_lock<std::mutex> lock(startMutex);
        startCondVar.wait(lock, [&]() { return readyCount == kWorkerCount; });
        go = true;
    }
    startCondVar.notify_all();

    const EGLAttrib enableControls[] = {
        EGL_DEBUG_MSG_CRITICAL_KHR,
        EGL_TRUE,
        EGL_DEBUG_MSG_ERROR_KHR,
        EGL_TRUE,
        EGL_DEBUG_MSG_WARN_KHR,
        EGL_FALSE,
        EGL_DEBUG_MSG_INFO_KHR,
        EGL_FALSE,
        EGL_NONE,
    };

    for (size_t i = 0; i < kIterations; ++i)
    {
        if (i % 2 == 0)
        {
            EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
                      eglDebugMessageControlKHR(&ConcurrentCallback, enableControls));
        }
        else
        {
            EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
                      eglDebugMessageControlKHR(nullptr, nullptr));
        }

        EGLAttrib queriedCallback = 0;
        EXPECT_EGL_TRUE(eglQueryDebugKHR(EGL_DEBUG_CALLBACK_KHR, &queriedCallback));
    }

    for (std::thread &worker : workers)
    {
        worker.join();
    }

    EXPECT_FALSE(sSawUnexpectedCallbackArgs.load(std::memory_order_relaxed));

    // Verify that egl::Debug::mMutex is released before invoking the debug callback so
    // re-entering eglQueryDebugKHR() from inside the callback does not deadlock.
    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
              eglDebugMessageControlKHR(&ReentrantQueryCallback, enableControls));
    EXPECT_EQ(nullptr, eglQueryString(display, 0xBAD));
    EXPECT_TRUE(sReentrantQuerySucceeded.load(std::memory_order_relaxed));

    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS), eglDebugMessageControlKHR(nullptr, nullptr));
}

namespace
{
char kConcurrentLabelA[] = "ConcurrentLabelA";
char kConcurrentLabelB[] = "ConcurrentLabelB";
std::atomic<bool> gSawInvalidConcurrentLabel{false};
std::atomic<const void *> gLastObservedObjectLabel{nullptr};

void EGLAPIENTRY CheckConcurrentLabelCallback(EGLenum error,
                                              const char *command,
                                              EGLint messageType,
                                              EGLLabelKHR threadLabel,
                                              EGLLabelKHR objectLabel,
                                              const char *message)
{
    gLastObservedObjectLabel.store(objectLabel, std::memory_order_relaxed);
    if (objectLabel != nullptr && objectLabel != kConcurrentLabelA &&
        objectLabel != kConcurrentLabelB)
    {
        gSawInvalidConcurrentLabel.store(true, std::memory_order_relaxed);
    }
    if (threadLabel != nullptr && threadLabel != kConcurrentLabelA &&
        threadLabel != kConcurrentLabelB)
    {
        gSawInvalidConcurrentLabel.store(true, std::memory_order_relaxed);
    }
}
}  // namespace

// Test that concurrent eglLabelObjectKHR() calls across object types do not race with each other,
// with error callbacks reading labels, or with concurrent object destruction.
TEST_P(EGLDebugTest, ConcurrentLabelObject)
{
    ANGLE_SKIP_TEST_IF(!hasExtension());

    gSawInvalidConcurrentLabel.store(false, std::memory_order_relaxed);
    gLastObservedObjectLabel.store(nullptr, std::memory_order_relaxed);

    EGLDisplay display = getEGLWindow()->getDisplay();
    EGLSurface surface = getEGLWindow()->getSurface();
    EGLContext context = getEGLWindow()->getContext();
    EGLConfig config   = getEGLWindow()->getConfig();

    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
              eglLabelObjectKHR(EGL_NO_DISPLAY, EGL_OBJECT_THREAD_KHR, nullptr, nullptr));

    const EGLAttrib enableControls[] = {
        EGL_DEBUG_MSG_CRITICAL_KHR,
        EGL_TRUE,
        EGL_DEBUG_MSG_ERROR_KHR,
        EGL_TRUE,
        EGL_DEBUG_MSG_WARN_KHR,
        EGL_FALSE,
        EGL_DEBUG_MSG_INFO_KHR,
        EGL_FALSE,
        EGL_NONE,
    };
    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
              eglDebugMessageControlKHR(&CheckConcurrentLabelCallback, enableControls));

    // Verify setting a display label takes effect and is observed by the debug callback.
    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
              eglLabelObjectKHR(display, EGL_OBJECT_DISPLAY_KHR, display, kConcurrentLabelA));
    EXPECT_EQ(nullptr, eglQueryString(display, 0xBAD));
    EXPECT_EQ(EGL_BAD_PARAMETER, eglGetError());
    EXPECT_EQ(kConcurrentLabelA, gLastObservedObjectLabel.load(std::memory_order_relaxed));

    GLTexture texture;
    EGLImageKHR image = EGL_NO_IMAGE_KHR;
    if (IsEGLDisplayExtensionEnabled(display, "EGL_KHR_gl_texture_2D_image"))
    {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        image = eglCreateImageKHR(
            display, context, EGL_GL_TEXTURE_2D_KHR,
            reinterpret_cast<EGLClientBuffer>(static_cast<uintptr_t>(texture.get())), nullptr);
        ASSERT_NE(image, EGL_NO_IMAGE_KHR);
    }

    EGLSyncKHR sync = EGL_NO_SYNC_KHR;
    if (IsEGLDisplayExtensionEnabled(display, "EGL_KHR_fence_sync"))
    {
        sync = eglCreateSyncKHR(display, EGL_SYNC_FENCE_KHR, nullptr);
        ASSERT_NE(sync, EGL_NO_SYNC_KHR);
    }

    constexpr size_t kWorkerCount = 2;
    constexpr size_t kIterations  = 8;

    std::mutex startMutex;
    std::condition_variable startCondVar;
    size_t readyCount = 0;
    bool go           = false;

    std::vector<std::thread> workers;
    workers.reserve(kWorkerCount);
    for (size_t w = 0; w < kWorkerCount; ++w)
    {
        workers.emplace_back([&, w]() {
            {
                std::unique_lock<std::mutex> lock(startMutex);
                ++readyCount;
                startCondVar.notify_all();
                startCondVar.wait(lock, [&]() { return go; });
            }

            for (size_t i = 0; i < kIterations; ++i)
            {
                EGLLabelKHR label = ((w + i) % 2 == 0) ? kConcurrentLabelA : kConcurrentLabelB;

                EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
                          eglLabelObjectKHR(display, EGL_OBJECT_DISPLAY_KHR, display, label));
                EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
                          eglLabelObjectKHR(display, EGL_OBJECT_SURFACE_KHR, surface, label));
                EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
                          eglLabelObjectKHR(display, EGL_OBJECT_CONTEXT_KHR, context, label));
                if (image != EGL_NO_IMAGE_KHR)
                {
                    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
                              eglLabelObjectKHR(display, EGL_OBJECT_IMAGE_KHR, image, label));
                }
                if (sync != EGL_NO_SYNC_KHR)
                {
                    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
                              eglLabelObjectKHR(display, EGL_OBJECT_SYNC_KHR, sync, label));
                }
                EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
                          eglLabelObjectKHR(EGL_NO_DISPLAY, EGL_OBJECT_THREAD_KHR, nullptr, label));

                // Trigger concurrent label reads via Thread::setError() without the display lock.
                EXPECT_EQ(nullptr, eglQueryString(display, 0xBAD));
                EXPECT_EQ(EGL_BAD_PARAMETER, eglGetError());
            }

            EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
                      eglLabelObjectKHR(EGL_NO_DISPLAY, EGL_OBJECT_THREAD_KHR, nullptr, nullptr));
        });
    }

    {
        std::unique_lock<std::mutex> lock(startMutex);
        startCondVar.wait(lock, [&]() { return readyCount == kWorkerCount; });
        go = true;
    }
    startCondVar.notify_all();

    for (std::thread &worker : workers)
    {
        worker.join();
    }

    if (sync != EGL_NO_SYNC_KHR)
    {
        EXPECT_EGL_TRUE(eglDestroySyncKHR(display, sync));
    }
    if (image != EGL_NO_IMAGE_KHR)
    {
        EXPECT_EGL_TRUE(eglDestroyImageKHR(display, image));
    }

    // Race eglLabelObjectKHR() against concurrent object destruction so ScopedLabeledObjectRef
    // exercises releasing the last object reference without holding the display lock.
    constexpr size_t kDestroyRaceRounds = 4;

    auto raceLabelWithDestroy = [&](EGLenum objectType, EGLObjectKHR object, EGLint invalidError,
                                    auto destroyFn) {
        std::atomic<bool> started(false);
        std::atomic<bool> stop(false);
        std::thread labeler([&]() {
            started.store(true, std::memory_order_release);
            while (!stop.load(std::memory_order_relaxed))
            {
                EGLint result = eglLabelObjectKHR(display, objectType, object, kConcurrentLabelA);
                EXPECT_TRUE(result == EGL_SUCCESS || result == invalidError);
                if (result != EGL_SUCCESS)
                {
                    break;
                }
            }
        });

        while (!started.load(std::memory_order_acquire))
        {
            std::this_thread::yield();
        }
        destroyFn();
        stop.store(true, std::memory_order_relaxed);
        labeler.join();
    };

    if (IsEGLDisplayExtensionEnabled(display, "EGL_KHR_fence_sync"))
    {
        for (size_t round = 0; round < kDestroyRaceRounds; ++round)
        {
            EGLSyncKHR racingSync = eglCreateSyncKHR(display, EGL_SYNC_FENCE_KHR, nullptr);
            ASSERT_NE(racingSync, EGL_NO_SYNC_KHR);
            raceLabelWithDestroy(EGL_OBJECT_SYNC_KHR, racingSync, EGL_BAD_PARAMETER, [&]() {
                EXPECT_EGL_TRUE(eglDestroySyncKHR(display, racingSync));
            });
        }
    }

    if (IsEGLDisplayExtensionEnabled(display, "EGL_KHR_gl_texture_2D_image"))
    {
        for (size_t round = 0; round < kDestroyRaceRounds; ++round)
        {
            EGLImageKHR racingImage = eglCreateImageKHR(
                display, context, EGL_GL_TEXTURE_2D_KHR,
                reinterpret_cast<EGLClientBuffer>(static_cast<uintptr_t>(texture.get())), nullptr);
            ASSERT_NE(racingImage, EGL_NO_IMAGE_KHR);
            raceLabelWithDestroy(EGL_OBJECT_IMAGE_KHR, racingImage, EGL_BAD_PARAMETER, [&]() {
                EXPECT_EGL_TRUE(eglDestroyImageKHR(display, racingImage));
            });
        }
    }

    EGLint surfaceType = 0;
    if (eglGetConfigAttrib(display, config, EGL_SURFACE_TYPE, &surfaceType) &&
        (surfaceType & EGL_PBUFFER_BIT) != 0)
    {
        const EGLint pbufferAttribs[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
        for (size_t round = 0; round < kDestroyRaceRounds; ++round)
        {
            EGLSurface racingSurface = eglCreatePbufferSurface(display, config, pbufferAttribs);
            ASSERT_NE(racingSurface, EGL_NO_SURFACE);
            raceLabelWithDestroy(EGL_OBJECT_SURFACE_KHR, racingSurface, EGL_BAD_SURFACE, [&]() {
                EXPECT_EGL_TRUE(eglDestroySurface(display, racingSurface));
            });
        }
    }

    if (platformSupportsMultithreading())
    {
        EGLint contextAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, getClientMajorVersion(),
                                   EGL_CONTEXT_VIRTUALIZATION_GROUP_ANGLE, 1, EGL_NONE};
        if (!IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_context_virtualization"))
        {
            contextAttribs[2] = EGL_NONE;
        }
        for (size_t round = 0; round < kDestroyRaceRounds; ++round)
        {
            EGLContext racingContext =
                eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttribs);
            ASSERT_NE(racingContext, EGL_NO_CONTEXT);
            raceLabelWithDestroy(EGL_OBJECT_CONTEXT_KHR, racingContext, EGL_BAD_CONTEXT, [&]() {
                EXPECT_EGL_TRUE(eglDestroyContext(display, racingContext));
            });
        }
    }

    EXPECT_FALSE(gSawInvalidConcurrentLabel.load(std::memory_order_relaxed));

    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
              eglLabelObjectKHR(display, EGL_OBJECT_DISPLAY_KHR, display, nullptr));
    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
              eglLabelObjectKHR(display, EGL_OBJECT_SURFACE_KHR, surface, nullptr));
    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS),
              eglLabelObjectKHR(display, EGL_OBJECT_CONTEXT_KHR, context, nullptr));
    EXPECT_EQ(static_cast<EGLint>(EGL_SUCCESS), eglDebugMessageControlKHR(nullptr, nullptr));
}

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(EGLDebugTest);
ANGLE_INSTANTIATE_TEST(EGLDebugTest,
                       ES2_D3D11(),
                       ES3_D3D11(),
                       ES2_OPENGL(),
                       ES3_OPENGL(),
                       ES2_VULKAN(),
                       ES2_VULKAN_SWIFTSHADER());

}  // namespace angle
