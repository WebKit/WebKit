//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

// EGLDeviceLossTest: Tests that a backend reports the loss of its device as a context reset,
// through GL_EXT_robustness, GL_KHR_robustness and EGL_CONTEXT_LOST. The tests lose the device with
// EGL_ANGLE_lose_device, which loses it as a GPU failure would, so the backend detects the loss
// as it detects a real one. GL_CHROMIUM_lose_context would only mark the context lost in the front
// end.

#ifdef UNSAFE_BUFFERS_BUILD
#    pragma allow_unsafe_buffers
#endif

#include "test_utils/ANGLETest.h"
#include "test_utils/gl_raii.h"

#include <array>
#include <condition_variable>
#include <mutex>
#include <sstream>
#include <thread>
#include <tuple>

using namespace angle;

namespace
{
// The platform, and the reset notification strategy of the contexts.
using DeviceLossTestParams = std::tuple<PlatformParameters, EGLint>;

std::string DeviceLossTestPrint(const ::testing::TestParamInfo<DeviceLossTestParams> &paramsInfo)
{
    const DeviceLossTestParams &params = paramsInfo.param;
    std::ostringstream out;
    out << std::get<0>(params) << "__"
        << (std::get<1>(params) == EGL_LOSE_CONTEXT_ON_RESET_EXT ? "LoseContextOnReset"
                                                                 : "NoResetNotification");
    return out.str();
}

// Each test runs on a new display, which creates its device.
class EGLDeviceLossTest : public ANGLETest<DeviceLossTestParams>
{
  protected:
    void testSetUp() override { initialize(); }

    void testTearDown() override { terminate(); }

    const PlatformParameters &platform() const { return std::get<0>(GetParam()); }
    EGLint resetStrategy() const { return std::get<1>(GetParam()); }
    bool notifiesReset() const { return resetStrategy() == EGL_LOSE_CONTEXT_ON_RESET_EXT; }

    void initialize()
    {
        const EGLAttrib displayAttributes[] = {EGL_PLATFORM_ANGLE_TYPE_ANGLE,
                                               platform().getRenderer(), EGL_NONE};
        mDisplay =
            eglGetPlatformDisplay(EGL_PLATFORM_ANGLE_ANGLE,
                                  reinterpret_cast<void *>(EGL_DEFAULT_DISPLAY), displayAttributes);
        ASSERT_NE(mDisplay, EGL_NO_DISPLAY);
        ASSERT_NO_FATAL_FAILURE(initializeDisplay());
    }

    void initializeDisplay()
    {
        ASSERT_EGL_TRUE(eglInitialize(mDisplay, nullptr, nullptr));
        ASSERT_TRUE(IsEGLDisplayExtensionEnabled(mDisplay, "EGL_ANGLE_lose_device"));
        ASSERT_TRUE(IsEGLDisplayExtensionEnabled(mDisplay, "EGL_EXT_create_context_robustness"));

        const EGLint configAttributes[] = {
            EGL_SURFACE_TYPE,
            EGL_PBUFFER_BIT,
            EGL_RENDERABLE_TYPE,
            platform().majorVersion >= 3 ? EGL_OPENGL_ES3_BIT : EGL_OPENGL_ES2_BIT,
            EGL_RED_SIZE,
            8,
            EGL_NONE};
        EGLint configCount = 0;
        ASSERT_EGL_TRUE(eglChooseConfig(mDisplay, configAttributes, &mConfig, 1, &configCount));
        ASSERT_EQ(configCount, 1);

        mContext = createContext(EGL_NO_CONTEXT);
        ASSERT_NE(mContext, EGL_NO_CONTEXT);
        ASSERT_TRUE(IsEGLDisplayExtensionEnabled(mDisplay, "EGL_KHR_surfaceless_context"));
        ASSERT_EGL_TRUE(eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, mContext));
        glGenTextures(1, &mTexture);
        glBindTexture(GL_TEXTURE_2D, mTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers(1, &mFramebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, mTexture, 0);
        ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE, glCheckFramebufferStatus(GL_FRAMEBUFFER));
        // The contexts have both robustness extensions. The test asks for the reset status with
        // GL_KHR_robustness; ANGLE implements both extensions with the same reset status.
        ASSERT_TRUE(IsGLExtensionEnabled("GL_EXT_robustness"));
        ASSERT_TRUE(IsGLExtensionEnabled("GL_KHR_robustness"));
        ASSERT_GL_NO_ERROR();
        EXPECT_GLENUM_EQ(GL_NO_ERROR, glGetGraphicsResetStatusKHR());
    }

    void terminate()
    {
        if (mDisplay != EGL_NO_DISPLAY)
        {
            EXPECT_EGL_TRUE(
                eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
            EXPECT_EGL_TRUE(eglTerminate(mDisplay));
        }
        mContext     = EGL_NO_CONTEXT;
        mTexture     = 0;
        mFramebuffer = 0;
        mDisplay     = EGL_NO_DISPLAY;
    }

    EGLContext createContext(EGLContext shareContext)
    {
        const EGLint attributes[] = {EGL_CONTEXT_MAJOR_VERSION,
                                     platform().majorVersion,
                                     EGL_CONTEXT_MINOR_VERSION,
                                     platform().minorVersion,
                                     EGL_CONTEXT_OPENGL_RESET_NOTIFICATION_STRATEGY_EXT,
                                     resetStrategy(),
                                     EGL_NONE};
        return eglCreateContext(mDisplay, mConfig, shareContext, attributes);
    }

    // The status that a context reports once it has seen the loss. The backends do not say which
    // context caused the loss, and the status stays the same.
    GLenum lostStatus() const { return notifiesReset() ? GL_UNKNOWN_CONTEXT_RESET : GL_NO_ERROR; }

    void loseDevice()
    {
        ASSERT_EGL_TRUE(eglLoseDeviceANGLE(mDisplay));
        ASSERT_EGL_SUCCESS();
    }

    // The last call saw the loss, so the context and the display are lost before anything asks
    // for the reset status, which also sees the loss. A context that notifies resets rejects its
    // calls, and EGL reports EGL_CONTEXT_LOST. Had EGL seen the loss itself, it would fail to
    // restore the device of a display whose contexts do not notify resets with EGL_BAD_DISPLAY.
    void expectCallSawLoss()
    {
        if (notifiesReset())
        {
            glBindTexture(GL_TEXTURE_2D, 0);
            EXPECT_GL_ERROR(GL_CONTEXT_LOST);
        }
        EXPECT_EQ(createContext(EGL_NO_CONTEXT), EGL_NO_CONTEXT);
        EXPECT_EGL_ERROR(EGL_CONTEXT_LOST);
    }

    // The current context has seen the loss.
    void expectLost()
    {
        EXPECT_GLENUM_EQ(lostStatus(), glGetGraphicsResetStatusKHR());
        EXPECT_GLENUM_EQ(lostStatus(), glGetGraphicsResetStatusKHR());

        // The loss is not reported as an internal error.
        for (GLenum error = glGetError(); error != GL_NO_ERROR; error = glGetError())
        {
            EXPECT_GLENUM_EQ(GL_CONTEXT_LOST, error);
        }
        if (notifiesReset())
        {
            glBindTexture(GL_TEXTURE_2D, 0);
            EXPECT_GL_ERROR(GL_CONTEXT_LOST);
        }

        // Once a context has seen the loss, the display is lost, whatever the reset notification
        // strategy: EGL reports EGL_CONTEXT_LOST. The current context can be released.
        EXPECT_EQ(createContext(EGL_NO_CONTEXT), EGL_NO_CONTEXT);
        EXPECT_EGL_ERROR(EGL_CONTEXT_LOST);

        EXPECT_EGL_TRUE(eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
        // Whether a lost context can be made current again is up to the implementation. If it can,
        // it still reports the loss; otherwise EGL reports EGL_CONTEXT_LOST.
        if (eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, mContext))
        {
            EXPECT_EGL_SUCCESS();
            EXPECT_GLENUM_EQ(lostStatus(), glGetGraphicsResetStatusKHR());
        }
        else
        {
            EXPECT_EGL_ERROR(EGL_CONTEXT_LOST);
        }
    }

    // The loss that the current context sees is reported by another context of the display that
    // is current on another thread, without that context using the device.
    void expectOtherContextReportsLoss(EGLContext shareContext)
    {
        EGLContext otherContext = createContext(shareContext);
        ASSERT_NE(otherContext, EGL_NO_CONTEXT);

        enum class Step
        {
            Start,
            OtherContextCurrent,
            LossSeen,
        };
        std::mutex mutex;
        std::condition_variable condition;
        Step step      = Step::Start;
        auto advanceTo = [&](Step next) {
            std::lock_guard<std::mutex> lock(mutex);
            step = next;
            condition.notify_all();
        };
        auto waitFor = [&](Step expected) {
            std::unique_lock<std::mutex> lock(mutex);
            condition.wait(lock, [&] { return step == expected; });
        };

        std::thread otherThread([&]() {
            EXPECT_EGL_TRUE(eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, otherContext));
            advanceTo(Step::OtherContextCurrent);
            waitFor(Step::LossSeen);

            // The display marked the other context lost. Its calls on this thread are not rejected
            // with GL_CONTEXT_LOST until the thread makes a context current again: marking a
            // context lost only resets the valid context of the thread that sees the loss.
            EXPECT_GLENUM_EQ(lostStatus(), glGetGraphicsResetStatusKHR());
            EXPECT_GLENUM_EQ(lostStatus(), glGetGraphicsResetStatusKHR());

            // The lost context is released.
            EXPECT_EGL_TRUE(
                eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
            // As for the current context, making the lost context current again either succeeds
            // and reports the loss, or fails with EGL_CONTEXT_LOST.
            if (eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, otherContext))
            {
                EXPECT_EGL_SUCCESS();
                EXPECT_GLENUM_EQ(lostStatus(), glGetGraphicsResetStatusKHR());
            }
            else
            {
                EXPECT_EGL_ERROR(EGL_CONTEXT_LOST);
            }
            eglReleaseThread();
        });

        waitFor(Step::OtherContextCurrent);
        clearAndFinish();
        ASSERT_NO_FATAL_FAILURE(loseDevice());
        expectLost();
        advanceTo(Step::LossSeen);
        otherThread.join();
    }

    void clearAndFinish()
    {
        glClearColor(1, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glFinish();
        EXPECT_GL_NO_ERROR();
    }

    EGLDisplay mDisplay = EGL_NO_DISPLAY;
    EGLConfig mConfig   = nullptr;
    GLuint mTexture     = 0;
    GLuint mFramebuffer = 0;
    EGLContext mContext = EGL_NO_CONTEXT;
};

// A device that is lost before any work is seen at glFinish().
TEST_P(EGLDeviceLossTest, LossBeforeAnyWorkIsSeenAtFinish)
{
    ASSERT_NO_FATAL_FAILURE(loseDevice());
    glFinish();
    expectCallSawLoss();
    expectLost();
}

// A device that is lost between draws is seen when the draws are submitted.
TEST_P(EGLDeviceLossTest, LossBetweenDrawsIsSeenAtFlush)
{
    clearAndFinish();
    ASSERT_NO_FATAL_FAILURE(loseDevice());
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glFlush();
    expectCallSawLoss();
    expectLost();
}

// A device that is lost before glReadPixels() is seen by glReadPixels().
TEST_P(EGLDeviceLossTest, LossIsSeenAtReadPixels)
{
    clearAndFinish();
    ASSERT_NO_FATAL_FAILURE(loseDevice());
    GLColor color;
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &color);
    expectCallSawLoss();
    expectLost();
}

// A device that is lost before glBufferData() is seen by glBufferData(), or by glFinish() after
// it. The backend cannot create the data store on the lost device.
TEST_P(EGLDeviceLossTest, LossIsSeenAtBufferData)
{
    clearAndFinish();
    GLBuffer buffer;
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    ASSERT_NO_FATAL_FAILURE(loseDevice());
    const std::array<GLfloat, 4> data = {1.0f, 2.0f, 3.0f, 4.0f};
    glBufferData(GL_ARRAY_BUFFER, sizeof(data), data.data(), GL_STATIC_DRAW);
    glFinish();
    expectLost();
}

// A device that is lost before a draw of vertices in client memory is seen by the draw, or by
// glFinish() after it. The backend cannot create the buffers that it streams the vertices and the
// uniforms of the draw to on the lost device.
TEST_P(EGLDeviceLossTest, LossIsSeenAtDrawOfClientVertices)
{
    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::Red());
    clearAndFinish();
    ASSERT_NO_FATAL_FAILURE(loseDevice());
    drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f);
    glFinish();
    expectLost();
}

// A device that is lost before a copy within a buffer is seen by the copy. The WebGPU backend
// copies through a temporary buffer, which it cannot create on the lost device.
TEST_P(EGLDeviceLossTest, LossIsSeenAtCopyBufferSubDataWithinBuffer)
{
    ANGLE_SKIP_TEST_IF(platform().majorVersion < 3);
    GLBuffer buffer;
    glBindBuffer(GL_COPY_WRITE_BUFFER, buffer);
    const std::array<GLfloat, 4> data = {1.0f, 2.0f, 3.0f, 4.0f};
    glBufferData(GL_COPY_WRITE_BUFFER, sizeof(data), data.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_COPY_READ_BUFFER, buffer);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, sizeof(data) / 2,
                        sizeof(data) / 2);
    clearAndFinish();
    ASSERT_NO_FATAL_FAILURE(loseDevice());
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, sizeof(data) / 2,
                        sizeof(data) / 2);
    expectCallSawLoss();
    expectLost();
}

// A context that does no work sees the loss when it asks for the reset status.
TEST_P(EGLDeviceLossTest, LossIsSeenAtGetGraphicsResetStatus)
{
    clearAndFinish();
    ASSERT_NO_FATAL_FAILURE(loseDevice());
    expectLost();
}

// EGL sees the loss when it creates an object, before any context sees it, and the contexts of
// the display report it.
TEST_P(EGLDeviceLossTest, LossIsSeenByEGL)
{
    clearAndFinish();
    ASSERT_NO_FATAL_FAILURE(loseDevice());

    // The display creates nothing more. A context that asks for reset notifications has to be
    // destroyed first; otherwise the lost device cannot be restored.
    EXPECT_EQ(createContext(EGL_NO_CONTEXT), EGL_NO_CONTEXT);
    EXPECT_EGL_ERROR(notifiesReset() ? EGL_CONTEXT_LOST : EGL_BAD_DISPLAY);

    expectLost();
}

// Once a context has seen the loss, the display is lost, and EGL rejects the calls that use it
// with EGL_CONTEXT_LOST, as it does on the Vulkan backend.
TEST_P(EGLDeviceLossTest, LostDisplayReportsContextLost)
{
    clearAndFinish();
    ASSERT_NO_FATAL_FAILURE(loseDevice());
    EXPECT_GLENUM_EQ(lostStatus(), glGetGraphicsResetStatusKHR());

    const EGLint pbufferAttributes[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    EXPECT_EQ(eglCreatePbufferSurface(mDisplay, mConfig, pbufferAttributes), EGL_NO_SURFACE);
    EXPECT_EGL_ERROR(EGL_CONTEXT_LOST);

    EXPECT_EQ(createContext(mContext), EGL_NO_CONTEXT);
    EXPECT_EGL_ERROR(EGL_CONTEXT_LOST);

    // The device cannot be lost again once EGL has reported the loss.
    EXPECT_EGL_FALSE(eglLoseDeviceANGLE(mDisplay));
    EXPECT_EGL_ERROR(EGL_CONTEXT_LOST);

    // The current context is released, and cannot be made current again.
    EXPECT_EGL_TRUE(eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
    EXPECT_EGL_FALSE(eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, mContext));
    EXPECT_EGL_ERROR(EGL_CONTEXT_LOST);
}

// A context that was not current when the loss was seen cannot be made current.
TEST_P(EGLDeviceLossTest, LostDisplayRejectsMakeCurrentOfOtherContext)
{
    EGLContext otherContext = createContext(mContext);
    ASSERT_NE(otherContext, EGL_NO_CONTEXT);
    clearAndFinish();
    ASSERT_NO_FATAL_FAILURE(loseDevice());
    expectLost();

    EXPECT_EGL_FALSE(eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, otherContext));
    EXPECT_EGL_ERROR(EGL_CONTEXT_LOST);
}

// A device that is lost again before the loss is seen stays lost, and once EGL has reported the
// loss, the device cannot be lost again.
TEST_P(EGLDeviceLossTest, LosingTheDeviceAgainKeepsItLost)
{
    clearAndFinish();
    ASSERT_NO_FATAL_FAILURE(loseDevice());
    ASSERT_NO_FATAL_FAILURE(loseDevice());
    expectLost();
    EXPECT_EGL_FALSE(eglLoseDeviceANGLE(mDisplay));
    EXPECT_EGL_ERROR(EGL_CONTEXT_LOST);
}

// A display whose device is lost works again once it is terminated and initialized again, with a
// new device.
TEST_P(EGLDeviceLossTest, DisplayWorksAfterItIsInitializedAgain)
{
    clearAndFinish();
    ASSERT_NO_FATAL_FAILURE(loseDevice());
    expectLost();

    // The same display, without eglGetPlatformDisplay() in between.
    EGLDisplay display = mDisplay;
    terminate();
    mDisplay = display;
    ASSERT_NO_FATAL_FAILURE(initializeDisplay());
    clearAndFinish();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
    EXPECT_GLENUM_EQ(GL_NO_ERROR, glGetGraphicsResetStatusKHR());
}

// The loss is reported by a context in the share group of the context that sees it.
TEST_P(EGLDeviceLossTest, LossIsReportedByContextInShareGroup)
{
    expectOtherContextReportsLoss(mContext);
}

// The loss is reported by a context outside the share group of the context that sees it.
TEST_P(EGLDeviceLossTest, LossIsReportedByContextOutsideShareGroup)
{
    expectOtherContextReportsLoss(EGL_NO_CONTEXT);
}

// Tests the errors of eglLoseDeviceANGLE().
class EGLLoseDeviceTest : public ANGLETest<>
{};

// eglLoseDeviceANGLE() needs an initialized display.
TEST_P(EGLLoseDeviceTest, NeedsAnInitializedDisplay)
{
    EXPECT_EGL_FALSE(eglLoseDeviceANGLE(EGL_NO_DISPLAY));
    EXPECT_EGL_ERROR(EGL_BAD_DISPLAY);

    const EGLAttrib displayAttributes[] = {EGL_PLATFORM_ANGLE_TYPE_ANGLE, GetParam().getRenderer(),
                                           EGL_NONE};
    EGLDisplay display                  = eglGetPlatformDisplay(
        EGL_PLATFORM_ANGLE_ANGLE, reinterpret_cast<void *>(EGL_DEFAULT_DISPLAY), displayAttributes);
    ASSERT_NE(display, EGL_NO_DISPLAY);
    EXPECT_EGL_FALSE(eglLoseDeviceANGLE(display));
    EXPECT_EGL_ERROR(EGL_NOT_INITIALIZED);
}

constexpr EGLint kResetStrategies[] = {EGL_LOSE_CONTEXT_ON_RESET_EXT,
                                       EGL_NO_RESET_NOTIFICATION_EXT};

}  // anonymous namespace

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(EGLDeviceLossTest);
ANGLE_INSTANTIATE_TEST_COMBINE_1(EGLDeviceLossTest,
                                 DeviceLossTestPrint,
                                 testing::ValuesIn(kResetStrategies),
                                 WithNoFixture(ES2_METAL()),
                                 WithNoFixture(ES3_METAL()),
                                 WithNoFixture(ES2_WEBGPU()),
                                 WithNoFixture(ES3_WEBGPU()));

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(EGLLoseDeviceTest);
ANGLE_INSTANTIATE_TEST(EGLLoseDeviceTest,
                       WithNoFixture(ES2_METAL()),
                       WithNoFixture(ES3_METAL()),
                       WithNoFixture(ES2_WEBGPU()),
                       WithNoFixture(ES3_WEBGPU()));
