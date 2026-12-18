//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// VulkanMultithreadingEnd2EndTest.cpp : End2end tests of multithreaded rendering with Vulkan
// interop.
//

#include "test_utils/ANGLETest.h"
#include "test_utils/VulkanHelper.h"
#include "test_utils/gl_raii.h"
#include "util/EGLWindow.h"

#include <array>
#include <atomic>
#include <thread>
#include <vector>

namespace angle
{

class VulkanMultithreadingEnd2EndTest : public ANGLETest<>
{
  protected:
    VulkanMultithreadingEnd2EndTest()
    {
        setWindowWidth(kSize);
        setWindowHeight(kSize);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setPbuffer(true);
    }

    EGLContext createMultithreadedContext(EGLWindow *window, EGLContext shareCtx)
    {
        EGLint attribs[] = {EGL_CONTEXT_VIRTUALIZATION_GROUP_ANGLE, mVirtualizationGroup++,
                            EGL_NONE};
        if (!IsEGLDisplayExtensionEnabled(getEGLWindow()->getDisplay(),
                                          "EGL_ANGLE_context_virtualization"))
        {
            attribs[0] = EGL_NONE;
        }

        return window->createContext(shareCtx, attribs);
    }

    static constexpr uint32_t kSize = 512;
    std::atomic<EGLint> mVirtualizationGroup{0};
};

// Test that multiple contexts of the same share group could call glFinish() concurrently on
// different threads. glFinish() in each thread should block until all the previous commands have
// finished execution on GPU, and each thread cleans deleted semaphore properly
TEST_P(VulkanMultithreadingEnd2EndTest, ConcurrentGLFinishAmongSharedContextsProperlyCleanResource)
{
    ANGLE_SKIP_TEST_IF(!platformSupportsMultithreading());
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_EXT_semaphore_fd"));

    VulkanHelper helper;
    helper.initialize(isSwiftshader(), enableDebugLayers());
    ANGLE_SKIP_TEST_IF(!helper.canCreateSemaphoreOpaqueFd());

    EGLWindow *window             = getEGLWindow();
    EGLDisplay dpy                = window->getDisplay();
    EGLConfig config              = window->getConfig();
    constexpr size_t kThreadCount = 4;
    constexpr size_t kIterations  = 4;
    constexpr EGLint kSurfaceSize = 64;
    constexpr GLint kTexSize      = 64;
    constexpr GLint kLoopCount    = 500;
    constexpr int kInvalidFd      = -1;

    EGLint pbufferAttributes[] = {
        EGL_WIDTH, kSurfaceSize, EGL_HEIGHT, kSurfaceSize, EGL_NONE,
    };
    std::vector<EGLSurface> surfaces(kThreadCount, EGL_NO_SURFACE);
    std::vector<EGLContext> contexts(kThreadCount, EGL_NO_CONTEXT);
    for (size_t i = 0; i < kThreadCount; ++i)
    {
        surfaces[i] = eglCreatePbufferSurface(dpy, config, pbufferAttributes);
        ASSERT_NE(EGL_NO_SURFACE, surfaces[i]);
        EXPECT_EGL_SUCCESS();
        // Share with the main context so all worker contexts belong to the same share group.
        contexts[i] = createMultithreadedContext(window, window->getContext());
        ASSERT_NE(EGL_NO_CONTEXT, contexts[i]);
        EXPECT_EGL_SUCCESS();
    }
    const GLColor kColors[kThreadCount] = {
        GLColor::red,
        GLColor::green,
        GLColor::blue,
        GLColor::yellow,
    };
    constexpr std::array<GLfloat, 12> kQuadVertices = {
        -1.0f, -1.0f, 0.0f, 1.0f, -1.0f, 0.0f, -1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f,
    };
    // Create and export Vulkan semaphores up front on the main thread.
    constexpr size_t kTotalSemaphores = kThreadCount * kIterations;
    std::vector<VkSemaphore> vkSemaphores(kTotalSemaphores, VK_NULL_HANDLE);
    std::vector<int> semFds(kTotalSemaphores, kInvalidFd);
    for (size_t i = 0; i < kTotalSemaphores; ++i)
    {
        VkResult result = helper.createSemaphoreOpaqueFd(&vkSemaphores[i]);
        ASSERT_EQ(result, VK_SUCCESS);
        result = helper.exportSemaphoreOpaqueFd(vkSemaphores[i], &semFds[i]);
        ASSERT_EQ(result, VK_SUCCESS);
        ASSERT_NE(semFds[i], kInvalidFd);
    }
    std::vector<std::thread> threads;
    threads.reserve(kThreadCount);
    for (size_t threadIdx = 0; threadIdx < kThreadCount; ++threadIdx)
    {
        threads.emplace_back([&, threadIdx]() {
            EXPECT_EGL_TRUE(
                eglMakeCurrent(dpy, surfaces[threadIdx], surfaces[threadIdx], contexts[threadIdx]));
            EXPECT_EGL_SUCCESS();
            // Use a heavy fragment shader so each draw takes long enough on the GPU that multiple
            // threads are likely to overlap inside glFinish() waiting on GPU completion.
            constexpr char kHeavyFS[] = R"(#version 300 es
precision highp float;
uniform vec4 u_color;
uniform int u_loopCount;
out vec4 my_FragColor;
void main()
{
    vec4 acc = u_color;
    for (int i = 0; i < u_loopCount; ++i)
    {
        acc = sin(acc + float(i) * 0.001);
    }
    my_FragColor = u_color + acc * 1e-6;
})";
            ANGLE_GL_PROGRAM(program, essl3_shaders::vs::Simple(), kHeavyFS);
            glUseProgram(program);
            GLint colorLocation     = glGetUniformLocation(program, "u_color");
            GLint loopCountLocation = glGetUniformLocation(program, "u_loopCount");
            GLint positionLocation  = glGetAttribLocation(program, essl3_shaders::PositionAttrib());
            ASSERT_NE(-1, colorLocation);
            ASSERT_NE(-1, loopCountLocation);
            ASSERT_NE(-1, positionLocation);
            const GLColor expectedColor = kColors[threadIdx % kThreadCount];
            const Vector4 colorVec      = expectedColor.toNormalizedVector();
            glUniform4fv(colorLocation, 1, colorVec.data());
            glUniform1i(loopCountLocation, kLoopCount);
            for (size_t iter = 0; iter < kIterations; ++iter)
            {
                GLTexture tex;
                glBindTexture(GL_TEXTURE_2D, tex);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kTexSize, kTexSize, 0, GL_RGBA,
                             GL_UNSIGNED_BYTE, nullptr);
                GLFramebuffer fbo;
                glBindFramebuffer(GL_FRAMEBUFFER, fbo);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
                ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
                GLBuffer vbo;
                glBindBuffer(GL_ARRAY_BUFFER, vbo);
                glBufferData(GL_ARRAY_BUFFER, sizeof(kQuadVertices), kQuadVertices.data(),
                             GL_STATIC_DRAW);
                glEnableVertexAttribArray(positionLocation);
                glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
                glViewport(0, 0, kTexSize, kTexSize);
                // Issue a glDrawArray() command, followed by glSignalSemaphoreEXT() to force
                // flush and submit the draw command together with the semaphore. Call
                // glDeleteSemaphoresEXT() right after to move the semaphore to the
                // ContextVk::mCurrentGarbage. On vulkan backend, when glFinish() is called
                // after,there is no new command to submit to GPU, but ContextVk::mCurrentGarbage
                // destroy is properly deferred until all previously submitted GPU commands
                // finished.
                const size_t semIdx = threadIdx * kIterations + iter;
                GLuint semaphore    = 0;
                glGenSemaphoresEXT(1, &semaphore);
                glImportSemaphoreFdEXT(semaphore, GL_HANDLE_TYPE_OPAQUE_FD_EXT, semFds[semIdx]);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                // Place a fence before glFinish(), so we can verify all commands submitted to GPU
                // prior to glFinish() indeed completes execution on GPU when glFinish() returns.
                GLsync sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
                ASSERT_NE(nullptr, sync);
                glSignalSemaphoreEXT(semaphore, 0, nullptr, 0, nullptr, nullptr);
                glDeleteSemaphoresEXT(1, &semaphore);
                glFinish();
                // Verify all commands have indeed finished.
                GLint syncStatus = GL_UNSIGNALED;
                glGetSynciv(sync, GL_SYNC_STATUS, 1, nullptr, &syncStatus);
                EXPECT_EQ(GL_SIGNALED, syncStatus);
                glDeleteSync(sync);
                // Verify the draw result
                EXPECT_PIXEL_COLOR_EQ(0, 0, expectedColor);
                EXPECT_PIXEL_COLOR_EQ(kTexSize - 1, kTexSize - 1, expectedColor);
                EXPECT_GL_NO_ERROR();
            }
            EXPECT_EGL_TRUE(eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
            EXPECT_EGL_SUCCESS();
        });
    }
    for (std::thread &thread : threads)
    {
        thread.join();
    }

    for (VkSemaphore vkSemaphore : vkSemaphores)
    {
        vkDestroySemaphore(helper.getDevice(), vkSemaphore, nullptr);
    }

    for (size_t i = 0; i < kThreadCount; ++i)
    {
        eglDestroyContext(dpy, contexts[i]);
        eglDestroySurface(dpy, surfaces[i]);
    }
    EXPECT_EGL_SUCCESS();
}

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(VulkanMultithreadingEnd2EndTest);
ANGLE_INSTANTIATE_TEST_ES3(VulkanMultithreadingEnd2EndTest);

}  // namespace angle
